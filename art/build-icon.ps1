# Run with Windows PowerShell or PowerShell 7. No external assets or packages.
param([switch] $Preview)
$ErrorActionPreference = 'Stop'

if (-not ('TaskbarArt.IconBuilder' -as [type])) {
Add-Type -Language CSharp -TypeDefinition @'
using System;
using System.IO;

namespace TaskbarArt {
    public static class IconBuilder {
        public static readonly int[] Sizes = {16, 20, 24, 28, 32, 36, 40, 48, 56, 64, 72, 80, 96, 128, 256};

        static double Unit(double n) { return Math.Max(0, Math.Min(1, n)); }
        static double Sq(double n) { return n*n; }
        static byte Byte(double n) { return (byte)Math.Round(255 * Unit(n/255)); }
        static double Segment(double x, double y, double x1, double y1, double x2, double y2) {
            double dx = x2-x1, dy = y2-y1;
            double t = Unit(((x-x1)*dx + (y-y1)*dy)/(dx*dx + dy*dy));
            return Math.Sqrt(Sq(x-x1-t*dx) + Sq(y-y1-t*dy));
        }

        // All geometry is authored on a 16-unit grid. Hint the dock to exact
        // pixel boundaries and slightly embolden the smallest tray sizes.
        static byte[] Draw(int n) {
            var data = new byte[n*n*4];
            int sample = n <= 48 ? 12 : 5;
            double weight = 1.44 + Unit((32-n)/16.0) * .38;
            double dockWidth = Math.Round(n * weight / 16);
            double dockY = (Math.Round(11.5*n/16 - dockWidth/2) + dockWidth/2)*16/n;
            double dockRadius = dockWidth*8/n;
            for (int y=0; y<n; y++) for (int x=0; x<n; x++) {
                double r=0, g=0, b=0;
                int count=0;
                for (int sy=0; sy<sample; sy++) for (int sx=0; sx<sample; sx++) {
                    double u=(x+(sx+.5)/sample)*16/n, v=(y+(sy+.5)/sample)*16/n;
                    double h=Math.Abs(u-8);
                    double dx=h-4.03, dy=Math.Abs(v-8)-4.03;
                    double edge=3.84 - Math.Sqrt(Sq(Math.Max(0,dx))+Sq(Math.Max(0,dy)))
                                     - Math.Min(0, Math.Max(dx,dy));
                    if (edge < 0) continue;
                    count++;
                    double chevron=Segment(h,v,0,4.7,3.15,7.83)-weight*.5;
                    double dock=Segment(h,v,0,dockY,3.9,dockY)-dockRadius;
                    if (Math.Min(chevron,dock)<=0) { r+=255; g+=255; b+=255; continue; }
                    double t=Unit((v+.4*u)/22.4);
                    double glow=Unit(1-Sq((u-3)/13)-Sq((v+1)/12));
                    double rim=.24*Unit(1-edge/.29)*Unit(1-v/14);
                    double shade=.15*Unit(1-edge/.35)*Unit((v-5)/11);
                    double k=(1-rim)*(1-shade);
                    r+=k*(5+34*t*t)+255*rim;
                    g+=k*(161-93*t+50*glow)+255*rim;
                    b+=k*(242+11*glow+10*t)+255*rim;
                }
                if (count==0) continue;
                int i=((n-y-1)*n+x)*4;
                data[i]=Byte(b/count); data[i+1]=Byte(g/count); data[i+2]=Byte(r/count);
                data[i+3]=Byte(255.0*count/(sample*sample));
            }
            return data;
        }

        // Use classic 32-bit BGRA DIBs with AND masks, including for legacy
        // shell image lists. ICO encodes a 256-pixel dimension as zero.
        public static void Build(string path) {
            using (var w = new BinaryWriter(File.Create(path))) {
                w.Write((ushort)0); w.Write((ushort)1); w.Write((ushort)Sizes.Length);
                int offset=6+16*Sizes.Length;
                foreach (int n in Sizes) {
                    int size=40+4*n*n+4*((n+31)/32)*n;
                    w.Write((byte)(n%256)); w.Write((byte)(n%256)); w.Write((ushort)0);
                    w.Write((ushort)1); w.Write((ushort)32); w.Write(size); w.Write(offset);
                    offset+=size;
                }
                foreach (int n in Sizes) {
                    var pixels=Draw(n);
                    w.Write(40); w.Write(n); w.Write(n*2); w.Write((ushort)1); w.Write((ushort)32);
                    w.Write(0); w.Write(pixels.Length); w.Write(new byte[16]);
                    w.Write(pixels);
                    int stride=4*((n+31)/32);
                    var mask = new byte[stride*n];
                    for(int y=0;y<n;y++) for(int x=0;x<n;x++)
                        if (pixels[(y*n+x)*4+3]==0) mask[y*stride+x/8]|=(byte)(128>>(x%8));
                    w.Write(mask);
                }
            }
        }
    }
}
'@
}

$file = Join-Path $PSScriptRoot 'Taskbar.ico'
[TaskbarArt.IconBuilder]::Build($file)
if ($Preview) {
    Add-Type -AssemblyName System.Drawing
    $sheet = [System.Drawing.Bitmap]::new(640, 288)
    $g = [System.Drawing.Graphics]::FromImage($sheet)
    $g.Clear([System.Drawing.Color]::FromArgb(24, 26, 30))
    $g.FillRectangle([System.Drawing.Brushes]::White, 288, 144, 352, 144)
    foreach ($n in [TaskbarArt.IconBuilder]::Sizes) {
        if ($n -eq 256) {
            # System.Drawing.Icon may skip the 0x00 dimension entry.
            $raw = [System.IO.File]::ReadAllBytes($file)
            $offset = [BitConverter]::ToInt32($raw, 6+16*([TaskbarArt.IconBuilder]::Sizes.Length-1)+12)
            if ([BitConverter]::ToInt32($raw, $offset+4) -ne 256) { throw 'Invalid 256px entry' }
            $bitmap = [System.Drawing.Bitmap]::new(256,256)
            $area = [System.Drawing.Rectangle]::new(0,0,256,256)
            $bits = $bitmap.LockBits($area, [System.Drawing.Imaging.ImageLockMode]::WriteOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
            [Runtime.InteropServices.Marshal]::Copy($raw, ($offset+40), $bits.Scan0, (256*256*4))
            $bitmap.UnlockBits($bits)
            $bitmap.RotateFlip([System.Drawing.RotateFlipType]::RotateNoneFlipY)
            $g.DrawImageUnscaled($bitmap,16,16)
            $bitmap.Dispose()
            continue
        }
        $icon = [System.Drawing.Icon]::new($file, $n, $n)
        if ($icon.Width -ne $n -or $icon.Height -ne $n) { throw "Invalid icon size: $n" }
        $icon.Dispose()
    }
    $x = 304
    foreach ($n in 16,20,24,32,40,48,64) {
        $icon = [System.Drawing.Icon]::new($file, $n, $n)
        foreach ($cy in 72,216) {
            $g.DrawIconUnstretched($icon, [System.Drawing.Rectangle]::new($x,($cy-$n/2),$n,$n))
        }
        $icon.Dispose()
        $x += $n+12
    }
    $sheet.Save((Join-Path $PSScriptRoot 'preview.png'), [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose()
    $sheet.Dispose()
}
