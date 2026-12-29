#include "Controller.h"
#include "Glass.h"
#include "Panel.h"
#include <cwchar>


namespace {
constexpr wchar_t hostClass[]=L"Taskbar.App.1";
constexpr wchar_t runKey[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t prefsKey[]=L"Software\\Taskbar";
constexpr UINT trayMsg=WM_APP+1, settingsMsg=WM_APP+2, quitMsg=WM_APP+3;
constexpr UINT timerPoll=11,timerRecover=12,timerGlass=13,timerStatus=14;
const UINT explorerCreated=RegisterWindowMessageW(L"TaskbarCreated");
HWND host{};
HICON icon{};
bool gotTray=false, gotHotkey=false, exiting=false, quiet=false;
int restarts=0;
Prefs prefs;
dock::Controller engine;

DWORD readNumber(const wchar_t* key,DWORD fallback){
    DWORD out=0,cb=sizeof(out);
    return RegGetValueW(HKEY_CURRENT_USER,prefsKey,key,RRF_RT_REG_DWORD,nullptr,&out,&cb)==ERROR_SUCCESS?
      out:fallback;
}
bool startup(){
    wchar_t value[32768]{};
    DWORD cb=sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,runKey,L"Taskbar",RRF_RT_REG_SZ,nullptr,value,&cb)==ERROR_SUCCESS &&
        !_wcsicmp(value,(L"\""+dock::modulePath()+L"\" --background").c_str());
}
bool setStartup(bool enable){
    if(enable==startup())return true;
    if(!enable)return RegDeleteKeyValueW(HKEY_CURRENT_USER,runKey,L"Taskbar")==ERROR_SUCCESS;
    auto line=L"\""+dock::modulePath()+L"\" --background";
    return RegSetKeyValueW(HKEY_CURRENT_USER,runKey,L"Taskbar",REG_SZ,line.c_str(),
        (DWORD)((line.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}
Prefs loadPrefs(){
    Prefs s;
    s.startup=startup();
    s.active=readNumber(L"Active",1)!=0;
    s.fullscreen=readNumber(L"Fullscreen",0)!=0;
    s.glass=readNumber(L"Glass",1)!=0;
    int px=(int)readNumber(L"Edge",1);
    s.edge=(px==2||px==4||px==8)?px:1;
    s.showMs=(int)std::min<DWORD>(400,readNumber(L"ShowMs",320));
    s.hideMs=(int)std::min<DWORD>(400,readNumber(L"HideMs",320));
    return s;
}
bool persist(){
    bool success=true;
    auto save=[&](const wchar_t* key,DWORD value){
        if(RegSetKeyValueW(HKEY_CURRENT_USER,prefsKey,key,REG_DWORD,&value,sizeof(value))!=ERROR_SUCCESS)
            success=false;
    };
    save(L"Active",prefs.active);save(L"Fullscreen",prefs.fullscreen);save(L"Glass",prefs.glass);
    save(L"Edge",prefs.edge);save(L"ShowMs",prefs.showMs);save(L"HideMs",prefs.hideMs);
    return success;
}
NOTIFYICONDATAW notification(){
    NOTIFYICONDATAW n{sizeof(n)};
    n.hWnd=host;n.uID=1;
    return n;
}
void notify(const wchar_t* body){
    auto n=notification();
    n.uFlags=NIF_INFO; n.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
    lstrcpynW(n.szInfoTitle,L"Taskbar",ARRAYSIZE(n.szInfoTitle));
    lstrcpynW(n.szInfo,body,ARRAYSIZE(n.szInfo));
    Shell_NotifyIconW(NIM_MODIFY,&n);
}
void tray(){
    auto n=notification();
    n.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP|NIF_SHOWTIP;
    n.uCallbackMessage=trayMsg; n.hIcon=icon;
    std::wstring t=L"Taskbar  •  ";
    t+=engine.active?L"У нижнего края, "+std::to_wstring(prefs.edge)+L" px":
        (prefs.active?L"Ожидание панели":L"Пауза");
    t+=L"\nЛКМ — настройки, ПКМ — меню";
    lstrcpynW(n.szTip,t.c_str(),ARRAYSIZE(n.szTip));
    if(gotTray&&Shell_NotifyIconW(NIM_MODIFY,&n))return;
    gotTray=Shell_NotifyIconW(NIM_ADD,&n)!=FALSE;
    if(gotTray){n.uVersion=NOTIFYICON_VERSION_4;Shell_NotifyIconW(NIM_SETVERSION,&n);}
}
void schedule(){
    KillTimer(host,timerPoll);
    if(engine.active)SetTimer(host,timerPoll,engine.raw?170:15,nullptr);
}
void syncState(bool reconnect=false){
    if(!prefs.active || reconnect)engine.disconnect();
    if(!prefs.active)KillTimer(host,timerRecover);
    if(prefs.active && !engine.active) {
        if(!engine.connect(host)){
            // Explorer may take longer than the initial retry window at logon.
            // Keep trying at a lower rate until connected or paused.
            const bool early=restarts<15;
            if(early)++restarts;
            SetTimer(host,timerRecover,early?1300:8000,nullptr);
        }
    }
    if(engine.active){
        KillTimer(host,timerRecover);
        restarts=0;
        engine.update(prefs,true);
    }
    tray();schedule();
}
void apply(const Prefs& next){
    bool openGlass=next.glass&&!prefs.glass;
    prefs=next;
    if(!setStartup(prefs.startup)){
        prefs.startup=startup();
        notify(L"Не удалось изменить запуск при входе в Windows.");
    }
    if(!persist())notify(L"Не удалось сохранить все настройки.");
    restarts=0;
    syncState();
    if(openGlass&&!edge::glass::ensure())notify(L"Не найден TranslucentTB. Автоскрытие работает без него.");
    if(!engine.active&&prefs.active)notify(engine.issue);
}
void settings(){
    prefs.startup=startup();
    panel::open(host,prefs,apply);
}
enum Action {Settings=100,Toggle,StartLogin,Games,Recover,Close,GlassStart,GlassEdit,Info,
             Zone=200,Fast=210,Normal,Slow,Instant};
void menu(POINT p){
    engine.menu=true;
    const bool trans=edge::glass::running();
    HMENU m=CreatePopupMenu(),edge=CreatePopupMenu(),speed=CreatePopupMenu(),glass=CreatePopupMenu();
    auto item=[](HMENU dest,int id,const wchar_t* name,bool tick=false){
        AppendMenuW(dest,MF_STRING|(tick?MF_CHECKED:0),id,name);
    };
    auto split=[](HMENU dest){AppendMenuW(dest,MF_SEPARATOR,0,nullptr);};
    item(m,Settings,L"Настройки Taskbar…");SetMenuDefaultItem(m,Settings,FALSE);
    item(m,Toggle,L"Скрывать до наведения",prefs.active);
    split(m);
    for(int i=0;i<4;i++){
        int v=1<<i;
        auto name=v==1?std::wstring(L"1 px — самый край"):std::to_wstring(v)+L" px";
        item(edge,Zone+i,name.c_str(),prefs.edge==v);
    }
    AppendMenuW(m,MF_POPUP,(UINT_PTR)edge,L"Зона срабатывания");
    item(speed,Instant,L"Без анимации",!prefs.showMs&&!prefs.hideMs);
    item(speed,Fast,L"Быстро   ·   180 / 180 мс",prefs.showMs==180&&prefs.hideMs==180);
    item(speed,Normal,L"Плавно   ·   320 / 320 мс",prefs.showMs==320&&prefs.hideMs==320);
    item(speed,Slow,L"Медленно   ·   400 / 400 мс",prefs.showMs==400&&prefs.hideMs==400);
    AppendMenuW(m,MF_POPUP,(UINT_PTR)speed,L"Анимация");
    item(m,Games,L"Показывать поверх полноэкранных игр",prefs.fullscreen);
    item(m,StartLogin,L"Запускать при входе в Windows",prefs.startup);
    AppendMenuW(glass,MF_GRAYED,0,trans?(edge::glass::isClear()?L"TranslucentTB · прозрачный фон":L"TranslucentTB · запущен"):L"TranslucentTB · не запущен");
    item(glass,GlassStart,L"Запустить TranslucentTB");
    if(trans)EnableMenuItem(glass,GlassStart,MF_BYCOMMAND|MF_GRAYED);
    if(edge::glass::canEdit())item(glass,GlassEdit,L"Открыть настройки TranslucentTB в Блокноте");
    AppendMenuW(m,MF_POPUP,(UINT_PTR)glass,L"Прозрачность");
    split(m);
    item(m,Recover,L"Переподключить панель");
    item(m,Info,L"О программе");
    item(m,Close,L"Выход");
    if(p.x==-1&&p.y==-1)GetCursorPos(&p);
    SetForegroundWindow(host);
    int selected=TrackPopupMenuEx(m,TPM_RETURNCMD|TPM_LEFTALIGN|TPM_BOTTOMALIGN|TPM_RIGHTBUTTON,p.x,p.y,host,nullptr);
    DestroyMenu(m);PostMessageW(host,WM_NULL,0,0);
    engine.menu=false;
    Prefs v=prefs;
    switch(selected){
    case Settings:settings();break;
    case Toggle:v.active=!v.active;apply(v);break;
    case StartLogin:v.startup=!v.startup;apply(v);break;
    case Games:v.fullscreen=!v.fullscreen;apply(v);break;
    case Instant:v.showMs=v.hideMs=0;apply(v);break;
    case Fast:v.showMs=180;v.hideMs=180;apply(v);break;
    case Normal:v.showMs=320;v.hideMs=320;apply(v);break;
    case Slow:v.showMs=400;v.hideMs=400;apply(v);break;
    case GlassStart:if(!edge::glass::ensure())notify(L"Установите TranslucentTB из Microsoft Store для прозрачности.");break;
    case GlassEdit:if(!edge::glass::openSettings())notify(L"Не удалось открыть файл настроек TranslucentTB.");break;
    case Recover:restarts=0; syncState(true);break;
    case Close:PostMessageW(host,WM_CLOSE,0,0);break;
    case Info:{
        std::wstring t=L"Taskbar 1.0.1  •  C++20 / Windows 11\n\n";
        t+=engine.active?L"Основной монитор  ·  "+std::to_wstring(engine.bar.hz)+L" Гц\nВысота панели  ·  "+std::to_wstring(engine.bar.area.height)+L" px":(prefs.active?engine.issue:L"Пауза");
        t+=L"\n\nДвижение панели — Taskbar\nФон и цвет — TranslucentTB";
        if(gotHotkey)t+=L"\n\nCtrl + Alt + Shift + Пробел — пауза или продолжение";
        MessageBoxW(host,t.c_str(),L"О Taskbar",MB_OK|MB_ICONINFORMATION); break;}
    default: if(selected>=Zone&&selected<Zone+4){v.edge=1<<(selected-Zone);apply(v);}break;
    }
    engine.update(prefs,true);
}
void shutdown(){
    if(exiting)return;
    exiting=true;panel::close();
    if(gotHotkey)UnregisterHotKey(host,1);
    engine.disconnect();
    auto n=notification();
    Shell_NotifyIconW(NIM_DELETE,&n);
    if(icon)DestroyIcon(icon);
}
void recoverLater(){
    if(exiting)return;
    restarts=0; SetTimer(host,timerRecover,380,nullptr);
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==explorerCreated&&host&&!exiting){
        gotTray=false;
        const bool changedAutoHide=engine.active && !engine.priorAuto;
        engine.disconnect(false);
        if(changedAutoHide && dock::autoHidden())dock::changeAutoHide(false);
        tray();recoverLater();return 0;
    }
    switch(msg){
    case settingsMsg:settings();return 0;
    case quitMsg:PostMessageW(h,WM_CLOSE,0,0);return 0;
    case trayMsg:
        if(LOWORD(l)==NIN_SELECT||LOWORD(l)==NIN_KEYSELECT||LOWORD(l)==WM_LBUTTONUP)settings();
        else if(LOWORD(l)==WM_CONTEXTMENU||LOWORD(l)==WM_RBUTTONUP)
            menu({(short)LOWORD(w),(short)HIWORD(w)});
        return 0;
    case WM_HOTKEY:
        if(w==1){auto v=prefs;v.active=!v.active;apply(v);
            notify(v.active?L"Автоскрытие Taskbar включено.":L"Пауза. Панелью снова управляет Windows.");}
        return 0;
    case WM_DISPLAYCHANGE:case WM_DPICHANGED: recoverLater();break;
    case WM_POWERBROADCAST:
        if(w==PBT_APMRESUMEAUTOMATIC || w==PBT_APMRESUMESUSPEND)recoverLater();break;
    case WM_INPUT:engine.update(prefs);break;
    case dock::locationMsg:dock::queued=false;engine.repair(prefs,false);return 0;
    case WM_TIMER:
        if(w==timerPoll){
            if(engine.active){
                RECT r{};
                if(!GetWindowRect(engine.bar.hwnd,&r) || r.bottom-r.top!=engine.bar.area.height){
                    KillTimer(h,timerPoll);recoverLater();
                }else engine.repair(prefs,true);
            }
        }else if(w==timerRecover){
            KillTimer(h,timerRecover);syncState(true);
        }else if(w==timerGlass){
            KillTimer(h,timerGlass);
            if(prefs.glass)edge::glass::ensure();
        }else if(w==timerStatus){
            if(!gotTray)tray();
            if(engine.active && !engine.menu && !dock::autoHidden())recoverLater();
        }
        return 0;
    case WM_QUERYENDSESSION:return TRUE;
    case WM_ENDSESSION:if(w){shutdown();PostQuitMessage(0);}return 0;
    case WM_CLOSE:shutdown();DestroyWindow(h);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
} // namespace


int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR cmd,int){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    DWORD pid=0;int autoHide=0,lip=2;
    if(swscanf(cmd,L"--safety %lu %d %d",&pid,&autoHide,&lip)==3 && pid)
        return dock::rescue(pid,autoHide!=0,lip);
    const bool quit=wcscmp(cmd,L"--exit")==0;
    quiet=wcscmp(cmd,L"--background")==0;
    HANDLE single=CreateMutexW(nullptr,FALSE,L"Local\\Taskbar.OneInstance.1");
    if(!single)return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS || quit){
        if(HWND other=FindWindowW(hostClass,nullptr);other && !quiet){
            DWORD id=0;GetWindowThreadProcessId(other,&id);
            AllowSetForegroundWindow(id);
            PostMessageW(other,quit?quitMsg:settingsMsg,0,0);
        }
        CloseHandle(single);return 0;
    }
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=hostClass;
    if(!RegisterClassW(&wc))return 2;
    host=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,hostClass,L"Taskbar",WS_POPUP,
        0,0,0,0,nullptr,nullptr,instance,nullptr);
    if(!host)return 3;
    icon=(HICON)LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),LR_DEFAULTCOLOR);
    prefs=loadPrefs();
    gotHotkey=RegisterHotKey(host,1,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,VK_SPACE)!=FALSE;
    syncState();
    SetTimer(host,timerStatus,4000,nullptr);
    if(prefs.glass)SetTimer(host,timerGlass,quiet?6000:600,nullptr);
    if(!quiet)PostMessageW(host,settingsMsg,0,0);
    MSG m{};
    bool run=true;
    while(run){
        HANDLE wait=engine.framePending?engine.tick:nullptr;
        DWORD r=MsgWaitForMultipleObjectsEx(wait?1:0,wait?&wait:nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(r==WAIT_FAILED)break;
        if(wait && r==WAIT_OBJECT_0)engine.pulse(prefs);
        for(int i=0;i<48 && PeekMessageW(&m,nullptr,0,0,PM_REMOVE);i++){
            if(m.message==WM_QUIT){run=false;break;}
            if(panel::translate(m))continue;
            TranslateMessage(&m);DispatchMessageW(&m);
        }
    }
    shutdown();
    CoUninitialize();
    CloseHandle(single);
    return 0;
}
