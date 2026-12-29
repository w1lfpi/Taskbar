#pragma once
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <algorithm>
#include <cwchar>

// Native controls retain their accessibility, keyboard and input semantics.
namespace panel {
inline HWND window{}, hot{};
inline HFONT normal{}, heading{}, medium{}, small{};
inline HICON icon{};
inline int dpi=96, frameDpi=96;
inline void (*callback)(const Prefs&)=nullptr;
constexpr int W=500,H=586, first=5100, radio=5110, show=5120,hide=5121;
constexpr int edges[]={1,2,4,8};
constexpr COLORREF bg=RGB(20,23,30), card=RGB(32,36,46), line=RGB(52,58,70),
                   text=RGB(245,248,255), muted=RGB(173,185,205),
                   blue=RGB(99,205,255), ink=RGB(9,33,49), hover=RGB(46,53,67);
inline int px(int n){return MulDiv(n,dpi,96);}
// Keep Save/Cancel reachable on short displays at high scaling. Windows
// draws the caption and border at the real monitor DPI independently.
inline void scaleFor(HWND h,int actual,POINT origin){
    frameDpi=actual; dpi=actual;
    MONITORINFO m{};m.cbSize=sizeof(m);
    if(!GetMonitorInfoW(MonitorFromPoint(origin,MONITOR_DEFAULTTONEAREST),&m)) return;
    RECT extra{};
    AdjustWindowRectExForDpi(&extra,(DWORD)GetWindowLongPtrW(h,GWL_STYLE),FALSE,
        (DWORD)GetWindowLongPtrW(h,GWL_EXSTYLE),actual);
    auto a=m.rcWork;
    int availableH=(a.bottom-a.top)-(extra.bottom-extra.top)-8;
    int availableW=(a.right-a.left)-(extra.right-extra.left)-8;
    dpi=std::max(64,std::min({actual,availableH*96/H,availableW*96/W}));
}
inline RECT rect(int x,int y,int w,int h){return {px(x),px(y),px(x+w),px(y+h)};}
inline HWND child(int id){return GetDlgItem(window,id);}
inline HFONT font(int h,int weight){return CreateFontW(-px(h),0,0,0,weight,0,0,0,DEFAULT_CHARSET,
    OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");}
inline void box(HDC d,RECT r,COLORREF c,int radius=0){
    HGDIOBJ p=SelectObject(d,GetStockObject(NULL_PEN)),b=SelectObject(d,GetStockObject(DC_BRUSH));
    SetDCBrushColor(d,c);
    if(radius)RoundRect(d,r.left,r.top,r.right+1,r.bottom+1,px(radius*2),px(radius*2));
    else FillRect(d,&r,(HBRUSH)GetStockObject(DC_BRUSH));
    SelectObject(d,p);SelectObject(d,b);
}
inline void label(HDC d,const wchar_t* str,RECT r,HFONT f,COLORREF c,UINT align=DT_LEFT){
    HGDIOBJ old=SelectObject(d,f);SetBkMode(d,TRANSPARENT);SetTextColor(d,c);
    DrawTextW(d,str,-1,&r,align|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(d,old);
}
inline void paintControl(HWND h,HDC d){
    int id=GetDlgCtrlID(h);RECT r;GetClientRect(h,&r);
    bool active=GetFocus()==h,over=hot==h;
    wchar_t title[160]{};GetWindowTextW(h,title,160);
    box(d,r,id==IDOK||id==IDCANCEL?bg:card);
    if(id==show||id==hide){
        RECT thumb{};SendMessageW(h,TBM_GETTHUMBRECT,0,(LPARAM)&thumb);
        int cy=r.bottom/2,cx=(thumb.left+thumb.right)/2,margin=(thumb.right-thumb.left)/2+px(2);
        if(cx<=0)cx=margin+MulDiv((int)SendMessageW(h,TBM_GETPOS,0,0),r.right-2*margin,400);
        box(d,{margin,cy-px(2),r.right-margin,cy+px(2)},RGB(77,86,102),2);
        if(cx>margin)box(d,{margin,cy-px(2),cx,cy+px(2)},blue,2);
        int a=px(over?8:7);
        box(d,{cx-a,cy-a,cx+a,cy+a},text,9);
        a=px(4);box(d,{cx-a,cy-a,cx+a,cy+a},RGB(0,140,215),5);
    }else{
        bool check=SendMessageW(h,BM_GETCHECK,0,0)==BST_CHECKED;
        bool down=(SendMessageW(h,BM_GETSTATE,0,0)&BST_PUSHED)!=0;
        if(id>=first&&id<first+4){
            if(over||down)box(d,r,hover,7);
            label(d,title,rect(7,0,370,40),normal,text);
            box(d,rect(403,9,42,22),check?blue:RGB(92,103,120),11);
            box(d,rect(check?426:406,12,16,16),check?ink:text,8);
        }else{
            bool selected=check||id==IDOK;
            RECT button=r;InflateRect(&button,-px(2),-px(2));
            box(d,button,selected?(down?RGB(66,170,218):over?RGB(143,221,255):blue):
                (over||down?RGB(66,77,96):RGB(46,53,66)),8);
            if(id>=radio&&id<radio+4)swprintf(title,160,L"%d px",edges[id-radio]);
            label(d,title,r,medium,selected?ink:text,DT_CENTER);
        }
    }
    if(active&&(SendMessageW(h,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)==0){
        InflateRect(&r,-px(2),-px(2));SetTextColor(d,RGB(0,0,0));SetBkColor(d,RGB(255,255,255));DrawFocusRect(d,&r);
    }
}
inline LRESULT CALLBACK controlProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_PAINT||msg==WM_PRINTCLIENT){
        PAINTSTRUCT ps{};HDC d=msg==WM_PAINT?BeginPaint(h,&ps):(HDC)wp;
        paintControl(h,d);if(msg==WM_PAINT)EndPaint(h,&ps);return 0;
    }
    if(msg==WM_MOUSEMOVE&&hot!=h){
        hot=h;TRACKMOUSEEVENT m{sizeof(m),TME_LEAVE,h,0};TrackMouseEvent(&m);InvalidateRect(h,nullptr,FALSE);
    }
    if(msg==WM_MOUSELEAVE){if(hot==h)hot=nullptr;InvalidateRect(h,nullptr,FALSE);}
    LRESULT v=DefSubclassProc(h,msg,wp,lp);
    if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==BM_SETCHECK||msg==BM_SETSTATE||msg==WM_UPDATEUISTATE)
        InvalidateRect(h,nullptr,FALSE);
    return v;
}
inline void releaseFonts(){for(HFONT f:{normal,heading,medium,small})if(f)DeleteObject(f);normal=heading=medium=small=nullptr;}
inline void position(int id,int x,int y,int w,int h){
    HWND c=child(id);MoveWindow(c,px(x),px(y),px(w),px(h),TRUE);SendMessageW(c,WM_SETFONT,(WPARAM)normal,TRUE);
}
inline void layout(){
    HFONT old[]={normal,heading,medium,small};
    normal=font(15,400);medium=font(15,600);heading=font(24,650);small=font(13,400);
    for(int i=0;i<4;i++){
        position(first+i,24,86+i*46,452,40);
        position(radio+i,238+i*58,326,54,36);
    }
    position(show,32,401,436,30);position(hide,32,463,436,30);
    position(IDCANCEL,245,526,104,40);position(IDOK,353,526,127,40);
    for(auto f:old)if(f)DeleteObject(f);
    InvalidateRect(window,nullptr,TRUE);
}
inline void init(){
    auto make=[](int id,const wchar_t* t,DWORD style,LPCWSTR cls=L"BUTTON"){
        HWND c=CreateWindowExW(0,cls,t,WS_VISIBLE|WS_CHILD|style,0,0,1,1,window,
            (HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
        SetWindowSubclass(c,controlProc,1,0);return c;
    };
    const wchar_t* labels[]={L"Скрывать панель задач до наведения",L"Запускать Taskbar при входе в Windows",
        L"Показывать поверх полноэкранных игр",L"Запускать TranslucentTB вместе с Taskbar"};
    for(int i=0;i<4;i++)make(first+i,labels[i],WS_GROUP|WS_TABSTOP|BS_AUTOCHECKBOX);
    for(int i=0;i<4;i++){
        wchar_t b[64];swprintf(b,64,L"Зона у нижнего края, %d px",edges[i]);
        make(radio+i,b,BS_AUTORADIOBUTTON|(i==0?WS_GROUP|WS_TABSTOP:0));
    }
    for(int id:{show,hide}){
        HWND c=make(id,id==show?L"Появление, мс":L"Скрытие, мс",WS_GROUP|WS_TABSTOP|TBS_NOTICKS,TRACKBAR_CLASSW);
        SendMessageW(c,TBM_SETRANGE,FALSE,MAKELPARAM(0,400));
        SendMessageW(c,TBM_SETLINESIZE,0,5);SendMessageW(c,TBM_SETPAGESIZE,0,25);
    }
    make(IDCANCEL,L"Отмена",WS_GROUP|WS_TABSTOP|BS_PUSHBUTTON);
    make(IDOK,L"Сохранить",WS_TABSTOP|BS_DEFPUSHBUTTON);
    layout();
}
inline void draw(HWND h){
    PAINTSTRUCT ps{};HDC d=BeginPaint(h,&ps);RECT r;GetClientRect(h,&r);box(d,r,bg);
    if(icon)DrawIconEx(d,px(24),px(20),icon,px(42),px(42),0,nullptr,DI_NORMAL);
    label(d,L"Taskbar",rect(79,12,380,32),heading,text);
    label(d,L"Настройки панели задач",rect(80,43,380,21),normal,muted);
    box(d,rect(20,80,460,216),card,14);
    for(int i=0;i<3;i++)box(d,rect(35,128+i*46,430,1),line);
    label(d,L"Прозрачность настраивается в самом TranslucentTB.",rect(31,261,435,23),small,muted);
    box(d,rect(20,311,460,198),card,14);
    label(d,L"Зона у нижнего края",rect(33,326,203,36),medium,text);
    box(d,rect(35,371,430,1),line);
    for(int i=0;i<2;i++){
        int y=378+i*62;
        label(d,i==0?L"Появление":L"Скрытие",rect(33,y,270,21),normal,text);
        int value=(int)SendMessageW(child(show+i),TBM_GETPOS,0,0);
        wchar_t b[40];swprintf(b,40,L"%d мс",value);
        label(d,value?b:L"Мгновенно",rect(300,y,165,21),medium,blue,DT_RIGHT);
    }
    EndPaint(h,&ps);
}
inline RECT size(){
    RECT r=rect(0,0,W,H);
    AdjustWindowRectExForDpi(&r,(DWORD)GetWindowLongPtrW(window,GWL_STYLE),FALSE,
                            (DWORD)GetWindowLongPtrW(window,GWL_EXSTYLE),frameDpi);return r;
}
inline void close(){if(window)DestroyWindow(window);}
inline void save(){
    Prefs p{};
    p.active=IsDlgButtonChecked(window,first)==BST_CHECKED;
    p.startup=IsDlgButtonChecked(window,first+1)==BST_CHECKED;
    p.fullscreen=IsDlgButtonChecked(window,first+2)==BST_CHECKED;
    p.glass=IsDlgButtonChecked(window,first+3)==BST_CHECKED;
    for(int i=0;i<4;i++)if(IsDlgButtonChecked(window,radio+i))p.edge=edges[i];
    p.showMs=(int)SendMessageW(child(show),TBM_GETPOS,0,0);
    p.hideMs=(int)SendMessageW(child(hide),TBM_GETPOS,0,0);
    auto apply=callback;close();if(apply)apply(p);
}
inline LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:{
        window=h; auto start=(CREATESTRUCTW*)lp;
        scaleFor(h,(int)GetDpiForWindow(h),{start->x,start->y});init();return 0;
    }
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:draw(h);return 0;
    case WM_COMMAND:
        if(HIWORD(wp)==BN_CLICKED){
            if(LOWORD(wp)==IDOK){save();return 0;}
            if(LOWORD(wp)==IDCANCEL){close();return 0;}
            for(int i=0;i<4;i++)InvalidateRect(child(radio+i),nullptr,FALSE);
        }break;
    case WM_HSCROLL:{
        RECT r=rect(289,374,180,114);InvalidateRect(h,&r,FALSE);InvalidateRect((HWND)lp,nullptr,FALSE);
        return 0;
    }
    case WM_DPICHANGED:{
        auto q=(RECT*)lp;
        scaleFor(h,HIWORD(wp),{(q->left+q->right)/2,(q->top+q->bottom)/2});
        RECT r=size();
        SetWindowPos(h,nullptr,q->left,q->top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
        layout();return 0;
    }
    case WM_SETFOCUS:if(child(first))SetFocus(child(first));return 0;
    case WM_DESTROY:releaseFonts();hot=nullptr;window=nullptr;callback=nullptr;return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
inline bool translate(MSG& m){
    if(!window||!(m.hwnd==window||IsChild(window,m.hwnd)))return false;
    if(m.message==WM_KEYDOWN){
        if(m.wParam==VK_ESCAPE){close();return true;}
        if(m.wParam==VK_RETURN){if(m.hwnd==child(IDCANCEL))close();else save();return true;}
        if(m.wParam==VK_TAB)SendMessageW(window,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    }
    return IsDialogMessageW(window,&m)!=FALSE;
}
inline void open(HWND owner,const Prefs& p,void (*apply)(const Prefs&)){
    if(!window){
        INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_BAR_CLASSES};InitCommonControlsEx(&cc);
        HINSTANCE instance=GetModuleHandleW(nullptr);
        icon=LoadIconW(instance,MAKEINTRESOURCEW(101));
        WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=L"Taskbar.Settings";
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hIcon=icon;RegisterClassW(&wc);
        POINT pt{};GetCursorPos(&pt);MONITORINFO m{};m.cbSize=sizeof(m);
        GetMonitorInfoW(MonitorFromPoint(pt,MONITOR_DEFAULTTONEAREST),&m);
        RECT a=m.rcWork;
        HWND h=CreateWindowExW(WS_EX_APPWINDOW,wc.lpszClassName,L"Taskbar — Настройки",
            WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,a.left+5,a.top+5,200,200,owner,nullptr,instance,nullptr);
        if(!h)return;
        BOOL dark=TRUE;int corner=2;COLORREF colour=bg;
        DwmSetWindowAttribute(h,20,&dark,sizeof(dark));DwmSetWindowAttribute(h,33,&corner,sizeof(corner));
        DwmSetWindowAttribute(h,35,&colour,sizeof(colour));
        RECT r=size();int w=r.right-r.left,height=r.bottom-r.top;
        SetWindowPos(h,nullptr,a.left+(a.right-a.left-w)/2,a.top+(a.bottom-a.top-height)/2,
                     w,height,SWP_NOZORDER|SWP_NOACTIVATE);
    }
    callback=apply;
    bool values[]={p.active,p.startup,p.fullscreen,p.glass};
    for(int i=0;i<4;i++)CheckDlgButton(window,first+i,values[i]?BST_CHECKED:BST_UNCHECKED);
    for(int i=0;i<4;i++)if(edges[i]==p.edge)CheckRadioButton(window,radio,radio+3,radio+i);
    SendMessageW(child(show),TBM_SETPOS,TRUE,p.showMs);SendMessageW(child(hide),TBM_SETPOS,TRUE,p.hideMs);
    ShowWindow(window,SW_SHOWNORMAL);SetForegroundWindow(window);InvalidateRect(window,nullptr,TRUE);
}
}
