#define TASKBAR_TEST
#include "Controller.h"
#include <cstdio>
#include <cmath>
#include <vector>
int main(int argc,char**argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc==5 && std::string(argv[1])=="--safety")return dock::rescue(atoi(argv[2]),atoi(argv[3]),atoi(argv[4]));
    int failed=0;
    auto check=[&](bool good, const char* name){
        printf("%s %s\n",good?"OK":"FAIL",name);
        if(!good)failed++;
    };
    dock::Area a{0,3840,2160,72};
    check(a.wants(0,2159,false,1)&&a.wants(3839,2159,false,1)&&!a.wants(3840,2159,false,1)
       && !a.wants(2500,2158,false,1)&&!a.wants(0,2160,false,1),"exact bottom pixel");
    check(a.wants(0,2088,true,1)&&!a.wants(0,2087,true,1),"exit hit test");
    check(dock::Area{-1920,0,0,48}.wants(-50,-1,false,1),"offset monitor");
    dock::Motion rise,fall;
    fall.snap(true);
    rise.aim(true,0,Prefs{}.showMs);
    fall.aim(false,0,Prefs{}.hideMs);
    bool symmetric=true;
    for(int i=0;i<=320;i++){
        rise.advance(i);fall.advance(i);
        symmetric &= std::abs(rise.pos+fall.pos-1.)<1.e-7 && rise.moving==(i<320) && fall.moving==(i<320);
    }
    check(symmetric,"matching 320ms transitions");
    dock::Motion paced;
    paced.aim(true,0,320);
    paced.pace(16,7,false);paced.advance(16);
    const double before=paced.pos;
    paced.pace(204,7,true);paced.advance(204);
    check(paced.pos==before && paced.moving,"shell stall keeps current frame");
    paced.pace(490,7,false);paced.advance(490);
    check(paced.pos>before && paced.pos<0.15 && paced.moving,"bounded frame after scheduler stall");
    for(int ms=497;ms<800;ms+=7){paced.pace(ms,7,false);paced.advance(ms);}
    check(!paced.moving && paced.pos==1,"finish after stall");
    dock::Motion f;
    f.aim(true,0,180);f.advance(47);double v=f.pos;
    f.aim(false,47,150);
    check(v==f.pos && v>0 && v<1,"continuous turn");
    f.advance(210);check(!f.moving && f.pos==0,"finished hiding");
    f.aim(true,215,0);check(f.pos==1&&!f.moving,"instant mode");
    bool ok=true;
    for(int n=1;n<5000;n++) {
        f.aim((n%7)<4,n*3,100+(n%90));
        ok&=f.pos>=0&&f.pos<=1;
    }
    check(ok,"interruption stress");
    if(argc==1)return !!failed;
    dock::Bar b;
    if(!b.find()||!dock::autoHidden())return 2;
    int top=b.actual();
    printf("panel top=%d height=%d bottom=%d hz=%d, fullscreen=%d\n",top,b.area.height,b.area.bottom,b.hz,
        dock::isFullApp(GetForegroundWindow(),b));
    if(std::string(argv[1])=="--info")return 0;
    if(std::string(argv[1])=="--integration"){
        HWND window=CreateWindowW(L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        dock::Controller ctl;
        Prefs pref;
        pref.fullscreen=true;
        if(!ctl.connect(window))return 4;
        auto sample=[&](int fromEdge,int milliseconds){
            ctl.testMouse={b.area.left+400,b.area.bottom-fromEdge};
            ctl.update(pref,true);
            double start=dock::clockMs(),t=start;
            int frames=0;
            while((t=dock::clockMs())<start+milliseconds){
                auto handle=ctl.tick;
                auto timeout=std::min<int>(20,(int)(start+milliseconds-t)+1);
                auto r=MsgWaitForMultipleObjectsEx(ctl.framePending?1:0,&handle,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                if(r==WAIT_OBJECT_0&&ctl.framePending){ctl.pulse(pref);frames++;}
                MSG msg{};
                while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
                    if(msg.message==dock::locationMsg){dock::queued=false;ctl.repair(pref,false);}
                    else DispatchMessageW(&msg);
                }
                if(r==WAIT_TIMEOUT)ctl.repair(pref,true);
            }
            printf("test y = bottom - %d, frames=%d, panel top=%d, corrections=%d\n",fromEdge,frames,b.actual(),ctl.repairs);
        };
        sample(2,120);
        check(b.actual()==b.area.bottom,"2nd px dormant");
        ctl.testMouse={b.area.left+400,b.area.bottom-700};
        ctl.update(pref);
        ctl.testMouse.y=b.area.bottom-1;
        ctl.update(pref);
        check(ctl.anim.revealed && ctl.framePending,"fast swipe without poll");
        // Simulate an overwritten request: this position will never be seen.
        ctl.waiting=true;ctl.requestedTop=b.area.bottom+3;ctl.dispatchedAt=dock::clockMs();
        sample(1,80);
        check(b.actual()<b.area.bottom && b.actual()>b.area.bottom-b.area.height/2,
              "intermediate position despite lost acknowledgement");
        sample(1,310);
        check(b.actual()==b.area.bottom-b.area.height,"last pixel activation");
        sample(b.area.height,100);
        check(b.actual()==b.area.bottom-b.area.height,"active to last row");
        sample(b.area.height+1,390);
        check(b.actual()==b.area.bottom,"leave");
        b.place(b.area.bottom-b.area.height);
        sample(700,100);
        check(b.actual()==b.area.bottom&&ctl.active,"reject unsolicited reveal");
        ctl.repairs=34;ctl.lastRepair=dock::clockMs();
        b.place(b.area.bottom-b.area.height);
        Sleep(25);
        ctl.repair(pref,false);
        ctl.repair(pref,true);
        Sleep(35);
        check(ctl.active&&b.actual()==b.area.bottom,"shell burst recovery");
        sample(1,52);
        sample(500,30);
        sample(1,375);
        check(b.actual()==b.area.bottom-b.area.height&&ctl.active,"reverse twice");
        sample(700,390);
        ctl.disconnect();DestroyWindow(window);
        Sleep(120);
        check(b.actual()==top,"controller restoration");
        return !!failed;
    }
    dock::Guard guard;
    if(!guard.start(true,b.lip))return 3;
    if(std::string(argv[1])=="--crash-test"){
        b.place(b.area.bottom);Sleep(40);ExitProcess(0);
    }
    RECT original{},after{};
    SystemParametersInfoW(SPI_GETWORKAREA,0,&original,0);
    bool valid=true;
    for(bool reveal:{true,false}){
        f.snap(!reveal);
        auto t=dock::clockMs();
        f.aim(reveal,t,320);
        int samples=0,last=f.top(b.area);
        b.place(last); DwmFlush();
        while(f.moving) {
            f.advance(dock::clockMs());
            int y=f.top(b.area);
            b.place(y);
            DwmFlush();
            int actual=b.actual();
            if(reveal?actual>last:actual<last)valid=false;
            last=actual;
            samples++;
        }
        Sleep(40);
        printf("transition %s %.1f ms incl 40ms settle; %d DWM frames, final=%d expected=%d\n",
            reveal?"in":"out",dock::clockMs()-t,samples,b.actual(),f.top(b.area));
        check(b.actual()==f.top(b.area),"reached target");
        POINT pt{b.area.left+150,b.area.bottom-b.area.height/2};
        check((GetAncestor(WindowFromPoint(pt),GA_ROOT)==b.hwnd)==reveal,"taskbar hit test");
    }
    check(valid,"native movement monotonic");
    SystemParametersInfoW(SPI_GETWORKAREA,0,&after,0);
    check(EqualRect(&original,&after)&&after.bottom==b.area.bottom,"stable full work area");
    b.place(top);
    Sleep(90);guard.stop();
    check(b.actual()==top,"restore");
    return !!failed;
}
