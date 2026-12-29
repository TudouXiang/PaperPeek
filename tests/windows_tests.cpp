#include "check.hpp"
#include "peek.hpp"
#include <windows.h>
#include <dwmapi.h>
#include <chrono>
#include <string_view>

#include "windows/desktop.hpp"
#include "windows_child.hpp"
using namespace peek;
using namespace peek::win;
namespace {
constexpr Rect area{48,48,432,300};
constexpr COLORREF red=RGB(209,68,55), blue=RGB(36,112,209), green=RGB(31,175,101);
void paint(HWND w,COLORREF color) {
    auto dc=GetDC(w);
    RECT r{};
    GetClientRect(w,&r);
    auto brush=CreateSolidBrush(color);
    FillRect(dc,&r,brush);
    DeleteObject(brush);
    ReleaseDC(w,dc);
    ValidateRect(w,nullptr);
}
struct Sample {
    HWND hwnd;
    Sample(COLORREF color,bool normal=false) {
        static const auto sampleClass=[]{
            WNDCLASSW wc{};
            wc.lpfnWndProc=DefWindowProcW;
            wc.lpszClassName=L"PaperPeek.Test";
            wc.hInstance=GetModuleHandleW(nullptr);
            return RegisterClassW(&wc);
        }();
        hwnd=CreateWindowExW(normal?WS_EX_TOPMOST:WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST,
                              MAKEINTATOM(sampleClass),L"",WS_POPUP,area.x,area.y,
                              area.w,area.h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        CHECK(hwnd);
        ShowWindow(hwnd,SW_SHOWNOACTIVATE);
        paint(hwnd,color);
    }
    ~Sample() { DestroyWindow(hwnd); }
};
void settle() {
    MSG event;
    for(int i=0;i<3;++i) {
        while(PeekMessageW(&event,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&event);
            DispatchMessageW(&event);
        }
        DwmFlush();
    }
}
COLORREF colorAt(int x,int y) {
    auto screen=GetDC(nullptr);
    auto color=GetPixel(screen,x+area.x,y+area.y);
    ReleaseDC(nullptr,screen);
    return color;
}
bool similar(COLORREF a, COLORREF b) {
    return std::abs(int(GetRValue(a))-int(GetRValue(b)))<15 &&
           std::abs(int(GetGValue(a))-int(GetGValue(b)))<15 &&
           std::abs(int(GetBValue(a))-int(GetBValue(b)))<15;
}
struct Pair {
    Sample under{blue}, front{red};
    Overlay view;
    Fold fold=quick(area,{235,90},1);
    void show() {
        CHECK(view.open(front.hwnd,under.hwnd,area));
        CHECK(view.paint(fold));
        settle();
    }
};
void live() {
    Pair p;
    settle();
    CHECK(similar(colorAt(200,34),red));
    CHECK(similar(colorAt(220,260),red));
    CHECK(WindowFromPoint({268,308})==p.front.hwnd);
    p.show();
    CHECK(similar(colorAt(200,34),blue));
    CHECK(similar(colorAt(220,260),red));
    CHECK(!similar(colorAt(200,106),red));
    CHECK(WindowFromPoint({248,82})!=p.front.hwnd);
    CHECK(WindowFromPoint({268,308})==p.front.hwnd);
    paint(p.under.hwnd,green);
    settle();
    CHECK(similar(colorAt(200,34),green));
    CHECK(similar(colorAt(220,260),red));
    p.view.close();
    settle();
    CHECK(similar(colorAt(200,34),red));
    CHECK(WindowFromPoint({248,82})==p.front.hwnd);
}
void focus() {
    Pair p;
    auto fg=GetForegroundWindow();
    auto before=bounds(p.front.hwnd);
    CHECK(GetWindow(p.front.hwnd,GW_HWNDNEXT)==p.under.hwnd);
    p.show();
    CHECK(GetForegroundWindow()==fg);
    CHECK(bounds(p.front.hwnd)==before);
    CHECK(GetWindow(p.front.hwnd,GW_HWNDNEXT)==p.under.hwnd);
    HWND hit=WindowFromPoint({248,82});
    CHECK(hit!=p.under.hwnd && hit!=p.front.hwnd);
    CHECK(GetWindowLongPtrW(hit,GWL_EXSTYLE)&WS_EX_NOACTIVATE);
    CHECK(SendMessageW(hit,WM_MOUSEACTIVATE,WPARAM(hit),MAKELPARAM(HTCLIENT,WM_LBUTTONDOWN))
          == MA_NOACTIVATE);
    p.view.close();
    CHECK(GetForegroundWindow()==fg);
    CHECK(GetWindow(p.front.hwnd,GW_HWNDNEXT)==p.under.hwnd);
    CHECK(bounds(p.front.hwnd)==before);
}
void protect() {
    Pair p;
    CHECK(SetWindowDisplayAffinity(p.under.hwnd, WDA_EXCLUDEFROMCAPTURE));
    CHECK(!p.view.open(p.front.hwnd,p.under.hwnd,area));
    CHECK(SetWindowDisplayAffinity(p.under.hwnd, WDA_NONE));
    p.show();
    CHECK(SetWindowDisplayAffinity(p.under.hwnd, WDA_MONITOR));
    CHECK(!p.view.valid());
    p.view.close();
    CHECK(SetWindowDisplayAffinity(p.under.hwnd, WDA_NONE));
    CHECK(SetWindowDisplayAffinity(p.front.hwnd, WDA_EXCLUDEFROMCAPTURE));
    CHECK(!p.view.open(p.front.hwnd,p.under.hwnd,area));
}
void conflict() {
    Sample p(red);
    Shortcut a(p.hwnd);
    CHECK(a.apply(*parseChord("Ctrl+Alt+F23")));
    CHECK(RegisterHotKey(p.hwnd,198,MOD_CONTROL|MOD_SHIFT,VK_F22));
    CHECK(!a.apply(*parseChord("Ctrl+Shift+F22")));
    CHECK(!RegisterHotKey(p.hwnd,199,MOD_CONTROL|MOD_ALT,VK_F23));
    CHECK(UnregisterHotKey(p.hwnd,198));
    CHECK(a.apply(*parseChord("Ctrl+Shift+F22")));
    CHECK(RegisterHotKey(p.hwnd,199,MOD_CONTROL|MOD_ALT,VK_F23));
    UnregisterHotKey(p.hwnd,199);
}
std::wstring privateDesktop() {
    auto name=L"PeekTest"+std::to_wstring(GetCurrentProcessId());
    auto desk=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    CHECK(desk && SetThreadDesktop(desk));
    return name;
}
void lifetime() {
    privateDesktop();
    Pair p;
    p.show();
    p.view.close();
    settle();
    auto count=[](DWORD what){return GetGuiResources(GetCurrentProcess(),what);};
    auto gdi=count(GR_GDIOBJECTS), user=count(GR_USEROBJECTS);
    for(int i=0;i<500;++i) {
        CHECK(p.view.open(p.front.hwnd,p.under.hwnd,area));
        CHECK(p.view.paint(p.fold.scaled(0.5+(i%5)*0.125)));
        p.view.close();
        CHECK(WindowFromPoint({248,82})==p.front.hwnd);
    }
    settle();
    CHECK(count(GR_GDIOBJECTS)<=gdi+1);
    CHECK(count(GR_USEROBJECTS)<=user+1);
    CHECK(IsWindowVisible(p.front.hwnd));
    CHECK(bounds(p.front.hwnd)==area);
}
// Same arrangement as a short floating window across the middle of a
// larger document, with another application visible above and below it.
void stacked(bool pixels) {
    if(!pixels) privateDesktop();
    Sample bottom(green,true), middle(blue,true), front(red,true);
    CHECK(SetWindowPos(middle.hwnd,nullptr,area.x-25,area.y+86,180,128,
                       SWP_NOACTIVATE|SWP_NOZORDER));
    paint(middle.hwnd,blue);
    SetActiveWindow(front.hwnd);
    SetFocus(front.hwnd);
    auto before=GetFocus();
    const Point mark{area.x+99.,area.y+140.};
    Activity app;
    CHECK(app.start(front.hwnd,mark,Settings{},0));
    CHECK(app.advance(125,true));
    auto check=[&](int dx,int dy,COLORREF color) {
        if(pixels) CHECK(similar(colorAt(dx,dy),color));
        else CHECK((WindowFromPoint({area.x+dx,area.y+dy})==front.hwnd)==(color==red));
    };
    settle();
    check(30,32,green);
    check(30,145,blue);
    check(30,265,green);
    check(315,145,red);
    CHECK(app.mouse(Action::leftDown,mark,130) && app.dragging());
    app.mouse(Action::motion,{mark.x+220,mark.y},136);
    CHECK(app.advance(144,true));
    settle();
    check(30,145,blue);
    check(250,145,green);
    app.mouse(Action::motion,{mark.x-48,mark.y},149);
    CHECK(app.advance(155,true));
    CHECK(app.mouse(Action::leftUp,{mark.x-48,mark.y},160));
    CHECK(app.mouse(Action::middleDown,mark,170));
    CHECK(app.advance(175,false) && app.pinned());
    settle();
    check(250,145,red);
    check(20,145,blue);
    check(20,25,green);
    CHECK(app.mouse(Action::wheel,{area.x+20.,mark.y},185,-120));
    CHECK(app.advance(190,false));
    settle();
    check(20,145,green);
    CHECK(app.mouse(Action::wheel,{area.x+20.,mark.y},200,120));
    CHECK(app.advance(210,false));
    if(pixels) {
        paint(bottom.hwnd,RGB(125,75,185));
        settle();
        check(20,25,RGB(125,75,185));
        check(20,145,blue);
    }
    CHECK(GetFocus()==before);
    CHECK(SetWindowDisplayAffinity(bottom.hwnd,WDA_EXCLUDEFROMCAPTURE));
    CHECK(!app.advance(350,false));
    CHECK(GetFocus()==before && bounds(front.hwnd)==area);
    CHECK(GetWindow(front.hwnd,GW_HWNDNEXT)==middle.hwnd);
    CHECK(GetWindow(middle.hwnd,GW_HWNDNEXT)==bottom.hwnd);
    settle();
    check(30,145,red);
    check(30,265,red);
    // A protected window behind the small one must block everything behind
    // it. The uncovered background must not leak the lifted document either.
    CHECK(app.start(front.hwnd,mark,Settings{},420));
    CHECK(app.advance(555,true));
    settle();
    check(30,145,blue);
    if(pixels) CHECK(similar(colorAt(30,32),GetSysColor(COLOR_BACKGROUND)));
    CHECK(app.mouse(Action::wheel,mark,560,-120));
    CHECK(app.advance(570,true) && app.source()==middle.hwnd);
    CHECK(app.mouse(Action::leftDown,{area.x+30.,area.y+32.},580));
    CHECK(app.mouse(Action::leftUp,{area.x+30.,area.y+32.},582));
    CHECK(!app.advance(800,true));
    CHECK(SetWindowDisplayAffinity(bottom.hwnd,WDA_NONE));
    CHECK(app.start(front.hwnd,mark,Settings{},900));
    CHECK(app.advance(1020,true));
    CHECK(SetWindowPos(bottom.hwnd,nullptr,area.x-10,area.y-10,area.w+20,area.h+20,
                       SWP_NOACTIVATE|SWP_NOZORDER));
    CHECK(app.mouse(Action::wheel,mark,1025,-120));
    CHECK(!app.advance(1030,true));
    CHECK(GetFocus()==before);
}
void multiple() {stacked(false);}
void composite() {stacked(true);}
void typing() {
    privateDesktop();
    Sample bottom(green,true), under(blue,true), front(red,true);
    HWND edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_BORDER,32,200,260,38,
                              front.hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
    CHECK(edit);
    SetActiveWindow(front.hwnd);
    SetFocus(edit);
    CHECK(GetFocus()==edit);
    Activity preview;
    const Point pointer{235,90};
    Settings s;
    s.exclude="native_tests.exe";
    CHECK(!preview.start(front.hwnd,pointer,s,100));
    s.exclude.clear();
    CHECK(preview.start(front.hwnd,pointer,s,200));
    CHECK(preview.advance(320,true));
    CHECK(preview.source()==under.hwnd);
    CHECK(preview.mouse(Action::middleDown,pointer,325));
    CHECK(preview.advance(355,false));
    CHECK(preview.pinned() && GetFocus()==edit);
    std::wstring address=L"\u9752\u5c71\u8def 26 \u53f7";
    for(wchar_t c:address) {
        CHECK(GetFocus()==edit);
        SendMessageW(GetFocus(),WM_CHAR,c,0);
    }
    wchar_t typed[64]{};
    GetWindowTextW(edit,typed,64);
    CHECK(typed==address);
    CHECK(preview.mouse(Action::wheel,pointer,360,-120));
    CHECK(preview.advance(375,false) && preview.source()==bottom.hwnd);
    CHECK(preview.mouse(Action::wheel,pointer,390,120));
    CHECK(preview.advance(405,false) && preview.source()==under.hwnd);
    CHECK(preview.mouse(Action::leftDown,pointer,410));
    CHECK(!preview.advance(650,false));
    CHECK(GetFocus()==edit && bounds(front.hwnd)==area);
    CHECK(GetWindow(front.hwnd,GW_HWNDNEXT)==under.hwnd);
    CHECK(GetWindow(under.hwnd,GW_HWNDNEXT)==bottom.hwnd);
    CHECK(preview.start(front.hwnd,pointer,s,750));
    CHECK(preview.advance(900,true));
    CHECK(!preview.mouse(Action::horizontal,{145,304},901,120));
    CHECK(preview.mouse(Action::horizontal,pointer,902,40) && !preview.pinned());
    CHECK(preview.mouse(Action::horizontal,pointer,920,80) && preview.pinned());
    CHECK(preview.advance(940,false) && preview.source()==under.hwnd);
    CHECK(preview.mouse(Action::horizontal,pointer,1010,120) && preview.pinned());
    CHECK(preview.advance(1400,false));
    CHECK(!preview.mouse(Action::horizontal,{145,304},1410,-120));
    CHECK(preview.pinned() && GetFocus()==edit);
    CHECK(preview.mouse(Action::horizontal,pointer,1420,-120));
    CHECK(!preview.advance(1650,false));
    CHECK(GetFocus()==edit);
    CHECK(preview.start(front.hwnd,pointer,s,1700));
    CHECK(preview.advance(1850,true));
    preview.dismiss(1851);
    CHECK(!preview.advance(2070,true));
    CHECK(preview.start(front.hwnd,pointer,s,2200));
    ShowWindow(under.hwnd,SW_HIDE);
    CHECK(!preview.advance(2360,true));
    CHECK(!preview.active());
}

// The focus owner initializes input method services asynchronously. Keep it
// in another process so these handles cannot skew the overlay measurements.
void checkTestDesktop() {
    wchar_t name[80]{};
    DWORD n{};
    CHECK(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,name,sizeof(name),&n));
    CHECK(std::wstring_view(name).starts_with(L"PeekTest"));
}
void fixture() {
    checkTestDesktop();
    Sample bottom(green,true),under(blue,true),front(red,true);
    // Keep part of the back window visible in every stress cycle. This
    // exercises thumbnail registration and teardown for both sources.
    CHECK(SetWindowPos(under.hwnd,nullptr,area.x+88,area.y,area.w-176,area.h,
                       SWP_NOACTIVATE|SWP_NOZORDER));
    HWND edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE,90,210,260,35,
                              front.hwnd,reinterpret_cast<HMENU>(INT_PTR(10)),GetModuleHandleW(nullptr),nullptr);
    CHECK(edit);
    SetActiveWindow(front.hwnd);
    SetFocus(edit);
    CHECK(GetFocus()==edit);
    SetWindowTextW(front.hwnd,L"PaperPeek.Fixture");
    const auto deadline=GetTickCount64()+180000;
    while(IsWindow(front.hwnd) && GetTickCount64()<deadline) {
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_ALLINPUT);
    }
}

void launchChild(DesktopChild& child,std::wstring& desktop,const wchar_t* mode) {
    wchar_t exe[32768]{};
    CHECK(GetModuleFileNameW(nullptr,exe,DWORD(std::size(exe))));
    child.start(exe,L"\""+std::wstring(exe)+L"\" "+mode,desktop);
}

// Exit without unwinding the overlay, just as a process termination would.
void pinnedChild() {
    checkTestDesktop();
    auto front=FindWindowW(L"PaperPeek.Test",L"PaperPeek.CrashTest");
    CHECK(front);
    Activity app;
    const Point p{235,90};
    CHECK(app.start(front,p,Settings{},0) && app.advance(120,true));
    CHECK(app.mouse(Action::middleDown,p,125) && app.advance(150,false) && app.pinned());
    CHECK(FindWindowW(L"PaperPeek.Surface",nullptr));
    auto signal=CreateWindowW(L"STATIC",L"PaperPeek.Pinned",WS_POPUP,0,0,1,1,nullptr,nullptr,
                              GetModuleHandleW(nullptr),nullptr);
    CHECK(signal);
    MSG m{};
    while(GetMessageW(&m,nullptr,0,0)>0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

void interrupted() {
    auto desktop=privateDesktop();
    Sample under(blue,true),front(red,true);
    HWND edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE,50,200,210,35,
                             front.hwnd,nullptr,GetModuleHandleW(nullptr),nullptr);
    CHECK(edit);
    SetActiveWindow(front.hwnd);
    SetFocus(edit);
    CHECK(GetFocus()==edit && SetWindowTextW(front.hwnd,L"PaperPeek.CrashTest"));
    DesktopChild child;
    launchChild(child,desktop,L"pinnedChild");
    auto deadline=GetTickCount64()+30000;
    HWND signal=nullptr;
    while(!signal && GetTickCount64()<deadline) {
        settle();
        CHECK(WaitForSingleObject(child.info.hProcess,10)==WAIT_TIMEOUT);
        signal=FindWindowW(L"STATIC",L"PaperPeek.Pinned");
    }
    DWORD pid{};
    CHECK(signal && GetWindowThreadProcessId(signal,&pid) && pid==child.info.dwProcessId);
    CHECK(FindWindowW(L"PaperPeek.Surface",nullptr) && GetFocus()==edit);
    CHECK(TerminateProcess(child.info.hProcess,93));
    CHECK(WaitForSingleObject(child.info.hProcess,10000)==WAIT_OBJECT_0);
    settle();
    CHECK(!FindWindowW(L"PaperPeek.Surface",nullptr));
    CHECK(GetFocus()==edit && GetWindow(front.hwnd,GW_HWNDNEXT)==under.hwnd);
    CHECK(bounds(front.hwnd)==area && bounds(under.hwnd)==area);
    SendMessageW(GetFocus(),WM_CHAR,L'X',1);
    wchar_t value[4]{};
    CHECK(GetWindowTextW(edit,value,4)==1 && value[0]==L'X');
}

void repeated() {
    auto desktop=privateDesktop();
    DesktopChild child;
    launchChild(child,desktop,L"fixture");
    const auto deadline=GetTickCount64()+30000;
    HWND front=nullptr;
    while(!front && GetTickCount64()<deadline) {
        CHECK(WaitForSingleObject(child.info.hProcess,25)==WAIT_TIMEOUT);
        front=FindWindowW(L"PaperPeek.Test",L"PaperPeek.Fixture");
    }
    CHECK(front);
    auto sibling=[](HWND w){return GetWindow(w,GW_HWNDNEXT);};
    HWND under=sibling(front),bottom=sibling(under),edit=GetDlgItem(front,10);
    CHECK(edit && under && bottom);
    const auto original=bounds(under);
    CHECK(original.w==area.w-176);
    for(HWND w:{front,under,bottom,edit}) {
        DWORD pid{};
        GetWindowThreadProcessId(w,&pid);
        CHECK(pid==child.info.dwProcessId);
    }
    auto checkFocus=[&]{
        GUITHREADINFO gui{};
        gui.cbSize=sizeof(gui);
        CHECK(GetGUIThreadInfo(child.info.dwThreadId,&gui));
        CHECK(gui.hwndFocus==edit && gui.hwndActive==front);
    };
    checkFocus();
    Activity app;
    Settings settings;
    auto count=[](DWORD which){return GetGuiResources(GetCurrentProcess(),which);};
    // Windows can initialize process-level graphics objects on the first
    // DWM / layered-window operation. Warm up once, then measure 500 cycles.
    DWORD user{},gdi{};
    for(int i=0;i<=500;++i) {
        double t=i*1000.;
        bool corner=i%3==1;
        Point p=corner?Point{double(i&1?area.x+5:area.right()-5),
                            double(i&2?area.y+5:area.bottom()-5)}:Point{235,90};
        CHECK(app.start(front,p,settings,t));
        CHECK(app.advance(t+36,true));
        CHECK(app.advance(t+122,true));
        CHECK(app.source()==under);
        if(corner) {
            CHECK(app.mouse(Action::leftDown,p,t+130));
            app.mouse(Action::motion,{230,230},t+137);
            CHECK(app.advance(t+143,true));
            CHECK(app.mouse(Action::leftUp,{230,230},t+153));
        } else if(i%3==2) {
            CHECK(app.mouse(Action::leftDown,p,t+130) && app.dragging());
            app.mouse(Action::motion,{235,221},t+137);
            CHECK(app.advance(t+143,true));
            CHECK(app.mouse(Action::leftUp,p,t+153));
            CHECK(app.advance(t+156,true) && !app.dragging());
        }
        if(i%2==0) {
            CHECK(app.mouse(Action::middleDown,p,t+158));
            CHECK(app.advance(t+175,false) && app.pinned());
            CHECK(app.mouse(Action::wheel,p,t+182,-120));
            CHECK(app.advance(t+195,false) && app.source()==bottom);
            if(i%4==0) CHECK(app.mouse(Action::leftDown,p,t+201));
            else app.dismiss(t+201);
        }
        CHECK(app.advance(t+212,false));
        CHECK(app.advance(t+308,false));
        CHECK(!app.advance(t+420,false));
        CHECK(!app.active() && !FindWindowW(L"PaperPeek.Surface",nullptr));
        checkFocus();
        CHECK(bounds(front)==area && bounds(under)==original && bounds(bottom)==area);
        CHECK(sibling(front)==under && sibling(under)==bottom);
        if(i%100==0) {
            settle();
            if(!i) {user=count(GR_USEROBJECTS);gdi=count(GR_GDIOBJECTS);}
            std::cout<<i<<" USER="<<count(GR_USEROBJECTS)<<" GDI="<<count(GR_GDIOBJECTS)<<"\n";
        }
    }
    settle();
    CHECK(count(GR_USEROBJECTS)<=user+1 && count(GR_GDIOBJECTS)<=gdi+1);
    CHECK(PostMessageW(front,WM_CLOSE,0,0));
    CHECK(WaitForSingleObject(child.info.hProcess,12000)==WAIT_OBJECT_0);
    DWORD code{};
    CHECK(GetExitCodeProcess(child.info.hProcess,&code) && code==0);
}
} // namespace

int main(int argc,char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc!=2) return 2;
    try {
#define CASE(name) if(std::string_view(argv[1])==#name) { name(); return 0; }
        CASE(live) CASE(focus) CASE(protect) CASE(conflict) CASE(lifetime) CASE(typing)
        CASE(repeated) CASE(fixture) CASE(interrupted) CASE(pinnedChild) CASE(multiple) CASE(composite)
        throw std::runtime_error(std::string("unknown case: ")+argv[1]);
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
