#pragma once
#include "Shell.h"

namespace dock {
constexpr UINT locationMsg=WM_APP+32;
inline HWND ownerWindow=nullptr, targetWindow=nullptr;
inline bool queued=false;
inline void CALLBACK locationHook(HWINEVENTHOOK, DWORD,HWND h,LONG obj,LONG child,DWORD,DWORD) {
    if(h==targetWindow && obj==OBJID_WINDOW && child==CHILDID_SELF && !queued && ownerWindow)
        queued=PostMessageW(ownerWindow,locationMsg,0,0)!=FALSE;
}

struct Controller {
#ifdef TASKBAR_TEST
    POINT testMouse{};
#endif
    Bar bar;
    Guard guard;
    Motion anim;
    bool active=false, priorAuto=true;
    bool menu=false, raw=false, keyboard=false, blocked=false;
    HWINEVENTHOOK watch{};
    HANDLE tick{};
    double period=7, next=0, lastRepair=0, lastForegroundCheck=0;
    int scheduledTop=INT_MIN, repairs=0;
    double dispatchedAt=0;
    int requestedTop=INT_MIN;
    double busyUntil=0, transitionStart=0;
    bool waiting=false;
    double pendingLimit()const{return std::clamp(period*2.,12.,32.);}
    void pace(double now){
        if(!anim.moving)return;
        if(waiting && bar.actual()==requestedTop)waiting=false;
        // Acknowledge the last frame before spending more animation time.
        // Give up high-frequency polling if Explorer has actually hung.
        if(now-transitionStart>anim.duration+750.){anim.snap(anim.revealed);return;}
        anim.pace(now,period,busyUntil!=0 || (waiting && now-dispatchedAt>=period*1.5));
    }
    // Explorer handles positioning on a different thread. Do not enqueue many
    // asynchronous positions while it is executing a native slide of its own.
    void placeFrame(double now){
        int actual=bar.actual();
        if(actual==INT_MIN)return;
        int target=anim.top(bar.area);
        if(waiting && actual==requestedTop)waiting=false;
        if(actual==target && !waiting){busyUntil=0;scheduledTop=target;return;}
        // A coalesced position can never be observed. Retry on a responsive
        // shell after two refreshes, rather than holding all later frames.
        if(waiting && now-dispatchedAt<pendingLimit())return;
        if(now<busyUntil)return;
        // Explorer can perform its own 200 ms blocking slide on 23H2. If it
        // cannot acknowledge an empty message, don't send even one stale
        // asynchronous position. No system animation flags are modified.
        DWORD_PTR ack{};
        if(!SendMessageTimeoutW(bar.hwnd,WM_NULL,0,0,
             SMTO_BLOCK|SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,3,&ack)){
            busyUntil=clockMs()+std::min(period*0.55,6.0);
            return;
        }
        busyUntil=0;
        waiting=false;
        actual=bar.actual();
        if(actual==INT_MIN)return;
        if(anim.moving) {
            // Avoid parking the very top resize border under the pointer.
            if(anim.revealed && target<bar.area.bottom && !keyboard){
                const int lip=std::clamp(bar.area.height/12,3,8);
                target=std::min(target,bar.area.bottom-lip);
            }
            // Never undo progress made by Explorer in the desired direction.
            if(anim.revealed)target=std::min({target,actual,scheduledTop==INT_MIN?bar.area.bottom:scheduledTop});
            else target=std::max({target,actual,scheduledTop==INT_MIN?bar.area.bottom-bar.area.height:scheduledTop});
            target=std::clamp(target,bar.area.bottom-bar.area.height,bar.area.bottom);
        }
        if(actual==target){scheduledTop=target;return;}
        if(bar.place(target)){
            scheduledTop=target;
            waiting=true;
            requestedTop=target;
            dispatchedAt=clockMs();
        }
    }
    HWND seenForeground=nullptr;
    POINT lastMouse{INT_MIN,INT_MIN};
    bool framePending=false;
    const wchar_t* issue=L"";

    bool connect(HWND owner){
        if(active) return true;
        ownerWindow=owner;
        blocked=false;repairs=0;lastRepair=0;lastMouse={INT_MIN,INT_MIN};
        bar=Bar{};
        if(!bar.find()){
            issue=L"Не найдена основная панель задач внизу экрана.";
            return false;
        }
        priorAuto=autoHidden();
        if(!priorAuto) {
            changeAutoHide(true);
            if(!autoHidden()){issue=L"Система не включила автоскрытие.";return false;}
        }
        if(!guard.start(priorAuto,bar.lip)){
            if(!priorAuto)changeAutoHide(false);
            issue=L"Не удалось запустить восстановление панели.";
            return false;
        }
        targetWindow=bar.hwnd;
        watch=SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE,nullptr,
            locationHook,bar.pid,bar.tid,WINEVENT_OUTOFCONTEXT);
        // Only subscribe to motion notifications. No key hooks, input recording
        // or interception: we never read WM_INPUT data, only GetCursorPos.
        RAWINPUTDEVICE d{1,2,RIDEV_INPUTSINK,owner};
        raw=RegisterRawInputDevices(&d,1,sizeof(d))!=FALSE;
        tick=CreateWaitableTimerExW(nullptr,nullptr,2,TIMER_MODIFY_STATE|SYNCHRONIZE);
        if(!tick) tick=CreateWaitableTimerW(nullptr,FALSE,nullptr);
        period=1000./bar.hz;
        active=true;
        seenForeground=nullptr;
        scheduledTop=requestedTop=INT_MIN;waiting=false;busyUntil=0;
        anim.snap(false);
        issue=L"";
        return true;
    }
    void disconnect(bool restore=true) {
        if(!active)return;
        active=keyboard=framePending=false;
        targetWindow=nullptr;
        if(watch){UnhookWinEvent(watch);watch=nullptr;}
        if(raw){ RAWINPUTDEVICE d{1,2,RIDEV_REMOVE,nullptr};
            RegisterRawInputDevices(&d,1,sizeof(d));raw=false;}
        if(tick){CancelWaitableTimer(tick);CloseHandle(tick);tick=nullptr;}
        if(restore)bar.restore(priorAuto);
        guard.stop();
    }
    void frame(double now) {
        if(!tick)anim.snap(anim.revealed);
        pace(now);
        anim.advance(now);
        placeFrame(now);
        bool settling=!anim.moving && tick && (scheduledTop!=anim.top(bar.area) || waiting)
                       && now<anim.since+anim.duration+350.;
        if((!anim.moving&&!settling) || !tick){
            framePending=false;
            return;
        }
        next=anim.since+(std::floor((now-anim.since)/period)+1)*period;
        if(anim.moving)next=std::min(next,anim.since+anim.duration);
        LARGE_INTEGER due{};
        due.QuadPart=-(LONGLONG)std::max(1.,(next-clockMs())*10000.);
        framePending=SetWaitableTimer(tick,&due,0,nullptr,nullptr,FALSE)!=FALSE;
        if(!framePending){
            anim.snap(anim.revealed);
            placeFrame(clockMs());
        }
    }
    void update(const Prefs& pref,bool refresh=false) {
        if(!active||menu)return;
        double now=clockMs();
        POINT p{};
#ifdef TASKBAR_TEST
        p=testMouse;
#else
        if(!GetCursorPos(&p)) return;
#endif
        bool moved=lastMouse.x!=p.x||lastMouse.y!=p.y;
        lastMouse=p;
        if(moved)keyboard=false;
        // Always read the current point first: the final event in a fast swipe
        // may be the only report on the last pixel.
        if(!refresh && !anim.revealed && !anim.moving && !keyboard &&
            !bar.area.inStrip(p.x,p.y,pref.edge))return;
        HWND fg=GetForegroundWindow();
        if(fg!=seenForeground || now-lastForegroundCheck>200 || (refresh && !anim.moving)){
            blocked=!pref.fullscreen && isFullApp(fg,bar);
            lastForegroundCheck=now;
            seenForeground=fg;
        }
        if(fg!=bar.hwnd)keyboard=false;
        bool show=!blocked && (keyboard || bar.area.wants(p.x,p.y,anim.revealed,pref.edge));
        if(!show && !blocked && anim.moving && !anim.revealed && moved &&
           bar.area.inStrip(p.x,p.y,bar.area.bottom-anim.top(bar.area)))show=true;
        if(!show && !blocked && anim.revealed && p.y>=bar.area.bottom-bar.area.height-520){
            show=popupAt(p,bar);
        }
        if(show!=anim.revealed){
            pace(now);
            waiting=false;
            transitionStart=now;
            anim.aim(show,now,show?pref.showMs:pref.hideMs);
            scheduledTop=bar.actual();
            next=0;
            frame(now);
        } else if(anim.moving && !framePending)frame(now);
        else if(scheduledTop==INT_MIN)frame(now);
    }
    void repair(const Prefs& pref,bool periodic) {
        if(!active||menu)return;
        if(!IsWindow(bar.hwnd))return;
        // A taskbar activated via keyboard (Win+T) must remain accessible.
        if(!periodic && GetForegroundWindow()==bar.hwnd && !anim.revealed && !anim.moving &&
           bar.actual()==bar.area.bottom-bar.area.height && !blocked)keyboard=true;
        update(pref,true);
        if(scheduledTop==INT_MIN)return;
        const int actual=bar.actual();
        if(actual==requestedTop)waiting=false;
        if(anim.moving){ if(actual!=scheduledTop)placeFrame(clockMs());return; }
        if(actual==INT_MIN || actual==scheduledTop)return;
        const double now=clockMs();
        if(now-lastRepair>900){repairs=0; lastRepair=now;}
        // When Explorer repeatedly resets its own location during a slide or
        // display change, let it settle. Keep listening for mouse input and
        // retry automatically on the next regular poll instead of detaching.
        if(++repairs>34 && !periodic)return;
        frame(now);
    }
    void pulse(const Prefs& pref) {
        framePending=false;
        if(!active)return;
        if(menu){anim.snap(true);frame(clockMs());return;}
        update(pref,true);
        // update normally advances on the timer tick. Ensure a locked
        // desktop or unavailable cursor doesn't strand a pending animation.
        if(!framePending)frame(clockMs());
    }
};
}
