#include "panels.hpp"
#include <commctrl.h>
#include <iterator>

namespace peek::win {
namespace {
constexpr COLORREF ink=RGB(14,49,65), muted=RGB(76,101,111), accent=RGB(0,111,100),
                   mint=RGB(227,247,243), light=RGB(242,247,249), white=RGB(255,255,255);
constexpr DWORD style=WS_OVERLAPPED|WS_SYSMENU|WS_CAPTION|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
constexpr int hot=101,accept=102,ms=103,exclude=104,tryDemo=105;
constexpr wchar_t settingsClass[]=L"PaperPeek.Settings", sheetClass[]=L"PaperPeek.Practice";

HFONT font(int size,int weight) {
    return CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
              OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
}

struct Canvas {
    HDC dc;
    double scale;
    int px(int x) const {return int(std::round(x*scale));}
    void box(int x,int y,int w,int h,COLORREF color, int radius=0) {
        RECT r{px(x),px(y),px(x+w),px(y+h)};
        auto brush=CreateSolidBrush(color);
        if(radius) {
            auto old=SelectObject(dc,brush);
            auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
            RoundRect(dc,r.left,r.top,r.right,r.bottom,px(radius*2),px(radius*2));
            SelectObject(dc,pen);
            SelectObject(dc,old);
        } else FillRect(dc,&r,brush);
        DeleteObject(brush);
    }
    void text(int x,int y,int w,int h,const std::wstring& s,int size=14,COLORREF color=ink,
              int weight=FW_NORMAL,UINT align=DT_LEFT) {
        auto f=font(px(size),weight);
        auto old=SelectObject(dc,f);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,color);
        RECT r{px(x),px(y),px(x+w),px(y+h)};
        DrawTextW(dc,s.c_str(),-1,&r,DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS|align);
        SelectObject(dc,old);
        DeleteObject(f);
    }
};

RECT centerRect(HWND w, bool settings) {
    POINT p{};
    GetCursorPos(&p);
    MONITORINFO monitor{};
    monitor.cbSize=sizeof(monitor);
    GetMonitorInfoW(MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST),&monitor);
    auto r=monitor.rcWork;
    int dpi=w?GetDpiForWindow(w):GetDpiForSystem();
    int width=settings?488:820, height=settings?548:462;
    double scale=std::min({dpi/96.,(r.right-r.left-24.)/width,(r.bottom-r.top-70.)/height});
    RECT window{0,0,LONG(std::round(width*scale)),LONG(std::round(height*scale))};
    AdjustWindowRectExForDpi(&window,style,FALSE,0,dpi);
    OffsetRect(&window,(r.left+r.right-window.left-window.right)/2,
                       (r.top+r.bottom-window.top-window.bottom)/2);
    return window;
}
double factor(HWND w,bool cfg) {
    RECT r{};GetClientRect(w,&r);
    return r.right/(cfg?488.:820.);
}
std::wstring value(HWND w,int id) {
    auto control=GetDlgItem(w,id);
    std::wstring s(GetWindowTextLengthW(control)+1,L'\0');
    s.resize(GetWindowTextW(control,s.data(),int(s.size())));
    return s;
}
HWND child(HWND parent,const wchar_t* cls,const wchar_t* title,int id,DWORD flags,bool border=true) {
    return CreateWindowExW(border?WS_EX_CLIENTEDGE:0,cls,title,WS_CHILD|WS_VISIBLE|WS_TABSTOP|flags,
                        0,0,1,1,parent,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
}

std::optional<Chord> fromControl(HWND w) {
    auto key=SendMessageW(w,HKM_GETHOTKEY,0,0);
    BYTE vk=LOBYTE(key), mods=HIBYTE(key);
    Chord c;
    c.ctrl=(mods&HOTKEYF_CONTROL)!=0;
    c.alt=(mods&HOTKEYF_ALT)!=0;
    c.shift=(mods&HOTKEYF_SHIFT)!=0;
    if(vk>=VK_F1 && vk<=VK_F24) c.key="F"+std::to_string(vk-VK_F1+1);
    else if((vk>='0' && vk<='9') || (vk>='A' && vk<='Z')) c.key=char(vk);
    else return {};
    return parseChord(c.str());
}

} // namespace

Panels::Panels(HWND parent, Save save) : receiver_(parent), save_(std::move(save)) {
    for(auto name:{settingsClass,sheetClass}) {
        WNDCLASSW wc{};
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.lpfnWndProc=dispatch;
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        wc.hIcon=LoadIconW(wc.hInstance,MAKEINTRESOURCEW(10));
        wc.lpszClassName=name;
        RegisterClassW(&wc);
    }
}
Panels::~Panels() {
    closeDemo();
    if(settings_) DestroyWindow(settings_);
    if(uiFont_) DeleteObject(uiFont_);
}

void Panels::settings(const Settings& cfg,std::wstring status) {
    if(!settings_) {
        auto r=centerRect(nullptr,true);
        settings_=CreateWindowW(settingsClass,L"PaperPeek · 设置",style,r.left,r.top,
               r.right-r.left,r.bottom-r.top,nullptr,nullptr,GetModuleHandleW(nullptr),this);
        if(!settings_) return;
        addControls(settings_);
        r=centerRect(settings_,true);
        MoveWindow(settings_,r.left,r.top,r.right-r.left,r.bottom-r.top,FALSE);
        layout(settings_);
    }
    status_=std::move(status);
    auto c=cfg.chord;
    int mods=(c.ctrl?HOTKEYF_CONTROL:0)|(c.alt?HOTKEYF_ALT:0)|(c.shift?HOTKEYF_SHIFT:0);
    SendDlgItemMessageW(settings_,hot,HKM_SETHOTKEY,MAKEWORD(virtualKey(c),mods),0);
    SetDlgItemInt(settings_,ms,cfg.restoreMs,FALSE);
    SetDlgItemTextW(settings_,exclude,wide(cfg.exclude).c_str());
    ShowWindow(settings_,IsIconic(settings_)?SW_RESTORE:SW_SHOW);
    SetForegroundWindow(settings_);
    InvalidateRect(settings_,nullptr,FALSE);
    SetFocus(GetDlgItem(settings_,accept));
}

void Panels::addControls(HWND w) {
    child(w,HOTKEY_CLASSW,L"",hot,0);
    child(w,L"EDIT",L"",ms,ES_NUMBER|ES_CENTER);
    SendDlgItemMessageW(w,ms,EM_SETLIMITTEXT,3,0);
    child(w,L"EDIT",L"",exclude,ES_AUTOHSCROLL);
    SendDlgItemMessageW(w,exclude,EM_SETCUEBANNER,FALSE,LPARAM(L"例如  private.exe, meeting.exe"));
    SendDlgItemMessageW(w,exclude,EM_SETLIMITTEXT,1024,0);
    child(w,L"BUTTON",L"打开练习",tryDemo,BS_PUSHBUTTON,false);
    child(w,L"BUTTON",L"保存并最小化到托盘",accept,BS_DEFPUSHBUTTON,false);
}

void Panels::layout(HWND w) {
    bool cfg=w==settings_;
    double s=factor(w,cfg);
    auto px=[s](int n){return int(std::round(n*s));};
    if(s<0.2) return;
    if(cfg) {
        auto previous=uiFont_;
        uiFont_=font(px(14),FW_NORMAL);
        auto move=[&](int id,int x,int y,int width,int height) {
            auto control=GetDlgItem(w,id);
            SetWindowPos(control,nullptr,px(x),px(y),px(width),px(height),SWP_NOZORDER|SWP_NOACTIVATE);
            SendMessageW(control,WM_SETFONT,WPARAM(uiFont_),TRUE);
        };
        move(hot,28,146,282,32);
        move(ms,328,146,132,32);
        move(exclude,28,246,432,32);
        move(tryDemo,28,483,134,40);
        move(accept,242,483,218,40);
        if(previous) DeleteObject(previous);
    } else if(w==sheets_[0] && address_) {
        auto previous=demoFont_;
        demoFont_=font(px(19),FW_NORMAL);
        SetWindowPos(address_,nullptr,px(44),px(213),px(328),px(40),SWP_NOZORDER|SWP_NOACTIVATE);
        SendMessageW(address_,WM_SETFONT,WPARAM(demoFont_),TRUE);
        SendMessageW(address_,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(px(8),px(8)));
        if(previous) DeleteObject(previous);
    }
    InvalidateRect(w,nullptr,FALSE);
}
void Panels::saveSettings() {
    auto chord=fromControl(GetDlgItem(settings_,hot));
    auto duration=GetDlgItemInt(settings_,ms,nullptr,FALSE);
    if(!chord) status_=L"请组合 Ctrl 或 Alt 与字母、数字或功能键。";
    else if(duration<150 || duration>250) status_=L"请将恢复时长设在 150 到 250 毫秒之间。";
    else {
        Settings cfg{*chord,int(duration),utf8(value(settings_,exclude))};
        status_=save_(cfg);
        if(status_.empty()) {ShowWindow(settings_,SW_HIDE);return;}
    }
    InvalidateRect(settings_,nullptr,FALSE);
}

void Panels::demo(const Settings& cfg) {
    closeDemo();
    ShowWindow(settings_,SW_HIDE);
    combo_=wide(cfg.chord.str());
    const wchar_t* titles[]={L"PaperPeek · 地址录入",L"PaperPeek · 消息",L"PaperPeek · 便笺"};
    auto r=centerRect(nullptr,false);
    for(int i=2; i>=0; --i) {
        sheets_[i]=CreateWindowW(sheetClass,titles[i],style,r.left,r.top,r.right-r.left,r.bottom-r.top,
                        nullptr,nullptr,GetModuleHandleW(nullptr),this);
        if(!sheets_[i]) {closeDemo(); return;}
        r=centerRect(sheets_[i],false);
        MoveWindow(sheets_[i],r.left,r.top,r.right-r.left,r.bottom-r.top,FALSE);
        if(i==0) {
            address_=child(sheets_[i],L"EDIT",L"",110,ES_AUTOHSCROLL);
            SendMessageW(address_,EM_SETCUEBANNER,TRUE,LPARAM(L"在这里输入地址"));
            layout(sheets_[0]);
        }
        ShowWindow(sheets_[i],SW_SHOW);
        UpdateWindow(sheets_[i]);
    }
    SetTimer(sheets_[1],1,1000,nullptr);
    SetForegroundWindow(sheets_[0]);
    SetFocus(address_);
}
void Panels::closeDemo() {
    for(auto& w:sheets_) {
        if(w) DestroyWindow(w);
        w=nullptr;
    }
    address_=nullptr;
    if(demoFont_) DeleteObject(demoFont_);
    demoFont_=nullptr;
}

void Panels::paint(HWND w,HDC dc) {
    bool cfg=w==settings_;
    Canvas c{dc,factor(w,cfg)};
    c.box(0,0,cfg?488:820,cfg?548:462,white);
    if(cfg) {
        c.box(0,0,488,96,light);
        auto icon=static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(10),
                                                IMAGE_ICON,c.px(56),c.px(56),LR_SHARED));
        DrawIconEx(dc,c.px(25),c.px(20),icon,
                   c.px(56),c.px(56),0,nullptr,DI_NORMAL);
        c.text(94,16,340,36,L"PaperPeek",24,ink,FW_BOLD);
        c.text(95,50,365,24,L"掀开当前窗口，继续在原处输入。",14,muted);
        c.text(28,113,250,26,L"触发快捷键",14,ink,FW_BOLD);
        c.text(328,113,140,26,L"恢复时长（毫秒）",14,ink,FW_BOLD);
        c.text(28,180,295,26,L"点入后按下新组合，需包含 Ctrl 或 Alt。",12,muted);
        c.text(328,180,132,26,L"150 – 250",12,muted);
        c.text(28,213,200,26,L"排除应用",14,ink,FW_BOLD);
        c.text(117,213,345,26,L"输入进程名，用英文逗号分隔",12,muted);
        c.box(28,298,432,126,mint,12);
        c.text(46,309,385,26,L"按住快捷键查看，松开还原。",15,accent,FW_BOLD);
        c.text(46,340,394,22,L"调整范围　左键拖动卷边或预览区，也可从四角掀开。",13);
        c.text(46,364,394,22,L"固定预览　按中键或双指横滑。固定后仍可拖动纸背。",13);
        c.text(46,388,394,22,L"逐层查看　在预览上滚动。按 Esc 或单击预览收起。",13);
        c.text(28,432,432,36,status_.empty()?L"仅在预览时显示窗口内容。关闭此页后可从托盘打开。":status_,
               13,status_.empty()?muted:RGB(171,42,24));
        return;
    }
    if(w==sheets_[0]) {
        c.text(44,38,400,32,L"PAPERPEEK     /     练习",14,accent,FW_BOLD);
        c.text(44,86,485,49,L"填写收件地址",30,ink,FW_BOLD);
        c.text(44,171,342,28,L"地址",16,ink,FW_BOLD);
        c.text(44,269,374,26,L"左键拖动卷边，向内拉大，往回缩小。",15,muted);
        c.text(44,302,374,26,L"按中键或双指横滑固定，松开快捷键后输入。",15,muted);
        c.text(44,335,374,26,L"滚轮可翻到便笺，按 Esc 恢复。",15,muted);
        c.box(478,162,253,120,mint,16);
        c.text(484,183,240,35,L"将指针放在这里",17,accent,FW_BOLD,DT_CENTER);
        c.text(484,219,240,36,L"按住 "+combo_,16,ink,FW_NORMAL,DT_CENTER);
        c.text(44,399,712,28,L"练习内容仅在内存中，关闭任一练习窗口即可全部退出。",13,muted);
    } else if(w==sheets_[1]) {
        c.box(0,0,820,462,light);
        c.text(44,42,330,40,L"消息",28,ink,FW_BOLD);
        c.box(561,155,238,145,white,14);
        c.text(581,171,196,33,L"收件地址",15,muted);
        c.text(581,206,205,36,L"映月路 26 号 3 楼",20,ink,FW_BOLD);
        SYSTEMTIME t{};
        GetLocalTime(&t);
        wchar_t clock[30]{};
        swprintf(clock,30,L"实时  %02u:%02u:%02u",t.wHour,t.wMinute,t.wSecond);
        c.text(581,251,202,32,clock,14,accent);
    } else {
        c.box(0,0,820,462,RGB(255,247,214));
        c.text(44,42,330,40,L"便笺",28,ink,FW_BOLD);
        c.text(576,188,212,36,L"门牌号 302",21,ink,FW_BOLD);
        c.text(576,230,212,28,L"向上滚动，回到消息",14,muted);
    }
}

LRESULT CALLBACK Panels::dispatch(HWND w,UINT m,WPARAM wp,LPARAM lp) {
    if(m==WM_NCCREATE) SetWindowLongPtrW(w,GWLP_USERDATA,LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto* self=reinterpret_cast<Panels*>(GetWindowLongPtrW(w,GWLP_USERDATA));
    return self?self->handle(w,m,wp,lp):DefWindowProcW(w,m,wp,lp);
}

LRESULT Panels::handle(HWND w,UINT m,WPARAM wp,LPARAM lp) {
    switch(m) {
    case WM_ERASEBKGND: return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(w,&ps);
        paint(w,dc);
        EndPaint(w,&ps);
        return 0;
    }
    case WM_PRINTCLIENT: paint(w,reinterpret_cast<HDC>(wp)); return 0;
    case WM_DPICHANGED: {
        auto* r=reinterpret_cast<RECT*>(lp);
        SetWindowPos(w,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
        layout(w);
        return 0;
    }
    case WM_TIMER:
        if(w==sheets_[1]) InvalidateRect(w,nullptr,FALSE);
        return 0;
    case WM_COMMAND:
        if(w==settings_) {
            if(LOWORD(wp)==accept || LOWORD(wp)==IDOK) saveSettings();
            if(LOWORD(wp)==tryDemo) PostMessageW(receiver_,WM_COMMAND,practice,0);
            if(LOWORD(wp)==IDCANCEL) ShowWindow(w,SW_HIDE);
        }
        return 0;
    case WM_CLOSE:
        if(w==settings_) ShowWindow(w,SW_HIDE);
        else closeDemo();
        return 0;
    }
    return DefWindowProcW(w,m,wp,lp);
}

bool Panels::route(MSG& msg) {
    return settings_ && IsWindowVisible(settings_) && IsDialogMessageW(settings_,&msg);
}
} // namespace peek::win
