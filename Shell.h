#pragma once
#include "Motion.h"
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <string>
#include <cstdint>

namespace dock {
inline double clockMs() {
    static const double rate=[](){ LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart/1000.; }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t); return t.QuadPart / rate;
}
inline std::wstring modulePath(){
    wchar_t buf[32768]{};
    auto len=GetModuleFileNameW(nullptr,buf,32768);
    return {buf,len};
}
inline bool isClass(HWND h,const wchar_t* name){
    wchar_t cls[96]{};
    return h && GetClassNameW(h,cls,96) && lstrcmpiW(cls,name)==0;
}
inline bool autoHidden() {
    APPBARDATA a{sizeof(a)};
    a.hWnd=FindWindowW(L"Shell_TrayWnd",nullptr);
    return (SHAppBarMessage(ABM_GETSTATE,&a)&ABS_AUTOHIDE)!=0;
}
inline void changeAutoHide(bool enable) {
    APPBARDATA a{sizeof(a)};
    a.hWnd=FindWindowW(L"Shell_TrayWnd",nullptr);
    if(!a.hWnd) return;
    auto value=SHAppBarMessage(ABM_GETSTATE,&a);
    a.lParam=static_cast<LPARAM>(enable?(value|ABS_AUTOHIDE):(value&~UINT_PTR(ABS_AUTOHIDE)));
    SHAppBarMessage(ABM_SETSTATE,&a);
}
struct Bar {
    HWND hwnd{};
    Area area{};
    RECT monitor{};
    DWORD tid{}, pid{};
    int hz=60, lip=2;
    bool find() {
        hwnd=FindWindowW(L"Shell_TrayWnd",nullptr);
        if(!hwnd || !IsWindowVisible(hwnd))return false;
        tid=GetWindowThreadProcessId(hwnd,&pid);
        MONITORINFOEXW mi{}; mi.cbSize=sizeof(mi);
        if(!GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTOPRIMARY),&mi))return false;
        monitor=mi.rcMonitor;
        RECT r{};
        if(!GetWindowRect(hwnd,&r)) return false;
        int height=r.bottom-r.top;
        if(height<10||height>(monitor.bottom-monitor.top)/3||
           r.right-r.left<(monitor.right-monitor.left)/2||
           abs(r.left-monitor.left)>8||abs(r.top-monitor.bottom)>height+10)return false;
        area={(int)monitor.left,(int)monitor.right,(int)monitor.bottom,height};
        DEVMODEW dm{}; dm.dmSize=sizeof(dm);
        if(EnumDisplaySettingsW(mi.szDevice,ENUM_CURRENT_SETTINGS,&dm) && dm.dmDisplayFrequency>=30)
            hz=std::min<int>(dm.dmDisplayFrequency,360);
        int visible=area.bottom-r.top;
        if (visible>=1 && visible<10) lip=visible;
        return true;
    }
    int actual()const{
        RECT r{};
        return GetWindowRect(hwnd,&r)?r.top:INT_MIN;
    }
    bool place(int y)const{
        // Only the taskbar may be moved. Never change Z order, size, focus, or styles.
        if(!hwnd || GetWindowThreadProcessId(hwnd,nullptr)!=tid || !isClass(hwnd,L"Shell_TrayWnd")) return false;
        return SetWindowPos(hwnd,nullptr,area.left,y,0,0,SWP_ASYNCWINDOWPOS|SWP_NOSIZE|
            SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_NOSENDCHANGING)!=FALSE;
    }
    void restore(bool wasAuto)const{
        if(!isClass(hwnd,L"Shell_TrayWnd"))return;
        if(!wasAuto && autoHidden()) changeAutoHide(false);
        POINT p{}; GetCursorPos(&p);
        if(!autoHidden())place(area.bottom-area.height);
        else if (area.inStrip(p.x,p.y,area.height) || GetForegroundWindow()==hwnd)
            place(area.bottom-area.height);
        else place(area.bottom-lip);
    }
};
// A separate, idle wait protects the user if the controller crashes while the
// taskbar is off-screen. A normal exit signals the event instead.
inline std::wstring eventName(DWORD pid) {
    return L"Local\\Taskbar.NormalExit."+std::to_wstring(pid);
}
inline int rescue(DWORD parent,bool wasAuto,int lip) {
    HANDLE done=OpenEventW(SYNCHRONIZE,FALSE,eventName(parent).c_str());
    HANDLE proc=OpenProcess(SYNCHRONIZE,FALSE,parent);
    if(!done||!proc) {if(done) CloseHandle(done);if(proc) CloseHandle(proc);return 1;}
    HANDLE events[]={done,proc};
    if(WaitForMultipleObjects(2,events,FALSE,INFINITE)==WAIT_OBJECT_0+1){
        Bar b;
        if(b.find()){b.lip=std::clamp(lip,1,8);b.restore(wasAuto);}
    }
    CloseHandle(done);CloseHandle(proc);return 0;
}
struct Guard {
    HANDLE done{}, process{};
    bool start(bool wasAuto,int lip) {
        DWORD pid=GetCurrentProcessId();
        done=CreateEventW(nullptr,TRUE,FALSE,eventName(pid).c_str());
        if(!done)return false;
        auto path=modulePath();
        auto args=L"\""+path+L"\" --safety "+std::to_wstring(pid)+(wasAuto?L" 1 ":L" 0 ")+std::to_wstring(lip);
        STARTUPINFOW s{}; s.cb=sizeof(s);
        PROCESS_INFORMATION pi{};
        if(!CreateProcessW(path.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&s,&pi)){
            CloseHandle(done);done=nullptr;return false;
        }
        process=pi.hProcess;
        CloseHandle(pi.hThread);
        return true;
    }
    void stop() {
        if(done) {
            SetEvent(done);
            if(process) {WaitForSingleObject(process,500);CloseHandle(process);process=nullptr;}
            CloseHandle(done);done=nullptr;
        }
    }
};

inline bool isFullApp(HWND fg, const Bar& b){
    if(!fg || fg==b.hwnd || fg==GetShellWindow() || IsIconic(fg)
       || isClass(fg,L"Progman") || isClass(fg,L"WorkerW") || isClass(fg,L"Windows.UI.Core.CoreWindow"))return false;
    if(IsZoomed(fg))return false;
    RECT w{};
    if(FAILED(DwmGetWindowAttribute(fg,DWMWA_EXTENDED_FRAME_BOUNDS,&w,sizeof(w))) && !GetWindowRect(fg,&w))return false;
    return w.left<=b.monitor.left && w.top<=b.monitor.top && w.right>=b.monitor.right && w.bottom>=b.monitor.bottom;
}
// Do not retract the bar while following the cursor into a taskbar popup.
inline bool shellPopup(HWND h, const Bar& b) {
    if(!h)return false;
    if(h==b.hwnd)return true;
    if(GetAncestor(h,GA_ROOTOWNER)==b.hwnd)return true;
    wchar_t c[96]{};
    GetClassNameW(h,c,96);
    for (const auto* name:{L"TopLevelWindowForOverflowXamlIsland",L"NotifyIconOverflowWindow",
         L"TaskListThumbnailWnd",L"TaskListThumbnailWndClass",L"XamlExplorerHostIslandWindow",
         L"Windows.UI.Core.CoreWindow",L"Windows.UI.Input.InputSite.WindowClass",L"MultitaskingViewFrame",
         L"Windows.UI.Composition.DesktopWindowContentBridge",L"#32768"})
        if(lstrcmpiW(c,name)==0)return true;
    return false;
}
inline bool popupAt(POINT p,const Bar& b){
    HWND w=WindowFromPoint(p);
    HWND root=GetAncestor(w,GA_ROOT);
    if(!root || root==b.hwnd)return false;
    return shellPopup(root,b);
}
}
