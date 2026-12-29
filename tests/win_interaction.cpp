// Only run in a disposable GitHub-hosted Windows VM. SendInput targets the
// active desktop. Never enable this on a developer workstation.
#include "windows/desktop.hpp"
#include "check.hpp"
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {
namespace fs=std::filesystem;
using namespace peek::win;
using Clock=std::chrono::steady_clock;
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}

// Poll with a one-shot high-resolution wait, without changing the system or
// application timer resolution. GetPixel and virtual scan-out can add delay.
struct SampleTimer {
    HANDLE handle=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE|SYNCHRONIZE);
    ~SampleTimer() {if(handle) CloseHandle(handle);}
    void wait() {
        LARGE_INTEGER delay{};
        delay.QuadPart=-20000; // 2 ms, relative
        CHECK(handle && SetWaitableTimer(handle,&delay,0,nullptr,nullptr,FALSE));
        CHECK(WaitForSingleObject(handle,1000)==WAIT_OBJECT_0);
    }
};

struct Practice {
    PROCESS_INFORMATION info{};
    HWND control{},form{},message{},note{},edit{};
    POINT origin{},mark{};
    double scale{};
    bool keysHeld=false;
    fs::path data;
    static bool hosted() {
        wchar_t value[40]{};
        if(!GetEnvironmentVariableW(L"GITHUB_ACTIONS",value,40) || std::wstring_view(value)!=L"true") return false;
        if(!GetEnvironmentVariableW(L"RUNNER_ENVIRONMENT",value,40)) return false;
        return std::wstring_view(value)==L"github-hosted";
    }
    template<class F> static void waitFor(F condition,const char* reason) {
        static SampleTimer timer;
        auto deadline=GetTickCount64()+4500;
        while(GetTickCount64()<deadline) {
            if(condition()) return;
            timer.wait();
        }
        throw std::runtime_error(reason);
    }
    void start() {
        CHECK(hosted());
        data=fs::temp_directory_path()/(L"PaperPeekInputTest"+std::to_wstring(GetCurrentProcessId()));
        CHECK(fs::create_directories(data));
        SetEnvironmentVariableW(L"LOCALAPPDATA",data.c_str());
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr,path,MAX_PATH);
        auto exe=fs::path(path).parent_path()/"PaperPeek.exe";
        auto args=L"\""+exe.wstring()+L"\" --demo";
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        CHECK(!FindWindowW(L"PaperPeek.Control",nullptr));
        CHECK(CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&info));
        waitFor([&]{
            control=FindWindowW(L"PaperPeek.Control",nullptr);
            form=FindWindowW(L"PaperPeek.Practice",L"PaperPeek · 地址录入");
            message=FindWindowW(L"PaperPeek.Practice",L"PaperPeek · 消息");
            note=FindWindowW(L"PaperPeek.Practice",L"PaperPeek · 便笺");
            return form && control && message && note && IsWindowVisible(form);
        },"Practice windows unavailable");
        DWORD owner{};
        GetWindowThreadProcessId(form,&owner);
        CHECK(owner==info.dwProcessId);
        edit=GetDlgItem(form,110);
        CHECK(edit);
        waitFor([&]{
            GUITHREADINFO gui{};
            gui.cbSize=sizeof(gui);
            return GetForegroundWindow()==form &&
                GetGUIThreadInfo(GetWindowThreadProcessId(form,nullptr),&gui) && gui.hwndFocus==edit;
        },"Practice form did not finish focusing its address field");
        focus();
        RECT area{};
        CHECK(GetClientRect(form,&area) && ClientToScreen(form,&origin));
        scale=area.right/820.;
        mark=at(604,222);
        move(mark);
        DwmFlush();
    }
    void focus() const {
        CHECK(GetForegroundWindow()==form);
        GUITHREADINFO gui{};
        gui.cbSize=sizeof(gui);
        CHECK(GetGUIThreadInfo(GetWindowThreadProcessId(form,nullptr),&gui));
        CHECK(gui.hwndFocus==edit);
    }
    POINT at(double x,double y) const {return {origin.x+LONG(x*scale),origin.y+LONG(y*scale)};}
    void move(POINT p,DWORD pause=45) const {
        focus();
        auto i=mouse(MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE);
        i.mi.dx=MulDiv(p.x,65535,GetSystemMetrics(SM_CXSCREEN)-1);
        i.mi.dy=MulDiv(p.y,65535,GetSystemMetrics(SM_CYSCREEN)-1);
        send({i},pause);
        waitFor([&]{
            POINT result{};
            return GetCursorPos(&result) && std::abs(result.x-p.x)<=1 && std::abs(result.y-p.y)<=1;
        },"Cursor did not reach requested test point");
    }
    static INPUT key(WORD vk,bool up=false,wchar_t ch=0) {
        INPUT i{};
        i.type=INPUT_KEYBOARD;
        i.ki.wVk=vk;
        i.ki.wScan=ch;
        i.ki.dwFlags=(up?KEYEVENTF_KEYUP:0)|(ch?KEYEVENTF_UNICODE:0);
        return i;
    }
    static INPUT mouse(DWORD flags,int data=0) {
        INPUT i{};
        i.type=INPUT_MOUSE;
        i.mi.dwFlags=flags;
        i.mi.mouseData=DWORD(data);
        return i;
    }
    void send(std::initializer_list<INPUT> events,DWORD pause=45) const {
        focus();
        std::vector<INPUT> input(events);
        CHECK(SendInput(UINT(input.size()),input.data(),sizeof(INPUT))==input.size());
        if(pause) Sleep(pause);
    }
    void hold(DWORD pause=45) {
        keysHeld=true;
        send({key(VK_CONTROL),key(VK_MENU),key('P')},pause);
    }
    void release(DWORD pause=45) {
        send({key('P',true),key(VK_MENU,true),key(VK_CONTROL,true)},pause);
        keysHeld=false;
    }
    bool color(POINT p,COLORREF expected) const {
        auto dc=GetDC(nullptr);
        auto rgb=GetPixel(dc,p.x,p.y);
        ReleaseDC(nullptr,dc);
        return std::abs(int(GetRValue(rgb))-GetRValue(expected))<10 &&
               std::abs(int(GetGValue(rgb))-GetGValue(expected))<10 &&
               std::abs(int(GetBValue(rgb))-GetBValue(expected))<10;
    }
    void opened() const {
        waitFor([&]{return color(at(624,209),RGB(255,255,255)) &&
                        WindowFromPoint(mark)!=form && FindWindowW(L"PaperPeek.Surface",nullptr);},
                "Shortcut did not reveal the message");
        focus();
    }
    void closed() const {
        waitFor([&]{return !FindWindowW(L"PaperPeek.Surface",nullptr) &&
                            color(at(624,209),RGB(227,247,243));},"Preview did not close");
        focus();
    }
    // Test-only: sample the disposable VM's practice windows, never save frames.
    // The clock is on a white card and continuously repaints while occluded.
    std::vector<COLORREF> clockPixels() const {
        focus();
        auto lo=at(580,250),hi=at(784,286);
        const auto width=hi.x-lo.x,height=hi.y-lo.y;
        auto dc=GetDC(nullptr);
        auto copy=CreateCompatibleDC(dc);
        auto bmp=CreateCompatibleBitmap(dc,width,height);
        CHECK(dc && copy && bmp);
        auto prev=SelectObject(copy,bmp);
        CHECK(prev);
        CHECK(BitBlt(copy,0,0,width,height,dc,lo.x,lo.y,SRCCOPY));
        std::vector<COLORREF> result;
        for(int y=0;y<height;++y)
            for(int x=0;x<width;++x) result.push_back(GetPixel(copy,x,y));
        SelectObject(copy,prev);
        DeleteObject(bmp);
        DeleteDC(copy);
        ReleaseDC(nullptr,dc);
        return result;
    }
    ~Practice() {
        if(keysHeld && GetForegroundWindow()==form) {
            INPUT up[]={key('P',true),key(VK_MENU,true),key(VK_CONTROL,true)};
            SendInput(3,up,sizeof(INPUT));
        }
        if(info.hProcess) {
            if(control) PostMessageW(control,WM_CLOSE,0,0);
            if(WaitForSingleObject(info.hProcess,3000)!=WAIT_OBJECT_0) TerminateProcess(info.hProcess,1);
            CloseHandle(info.hProcess);
            CloseHandle(info.hThread);
        }
        std::error_code ignored;
        if(!data.empty()) fs::remove(data,ignored);
    }
};
// A separate native receiver counts the actual messages delivered after the
// overlay disappears. It runs only on the disposable hosted test desktop.
struct ClickTarget {
    int presses{},releases{};
    HWND window{};
    static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM wp,LPARAM lp) {
        if(m==WM_NCCREATE)
            SetWindowLongPtrW(w,GWLP_USERDATA,LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto* self=reinterpret_cast<ClickTarget*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(self) {
            if(m==WM_LBUTTONDOWN || m==WM_RBUTTONDOWN || m==WM_MBUTTONDOWN) ++self->presses;
            if(m==WM_LBUTTONUP || m==WM_RBUTTONUP || m==WM_MBUTTONUP) ++self->releases;
        }
        return DefWindowProcW(w,m,wp,lp);
    }
    void pump() const {
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    void verify(int n) const {
        pump();
        std::cout<<"Delivered "<<presses<<" presses and "<<releases<<" releases, expected "<<n<<" pairs\n";
        CHECK(presses==n && releases==n);
    }
    ~ClickTarget() { if(window) DestroyWindow(window); }
};
void longClicks(Practice& app) {
    std::cout<<"Testing press and release delivery after the overlay has closed\n";
    ClickTarget target;
    WNDCLASSW wc{};
    wc.lpfnWndProc=ClickTarget::proc;
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=L"PaperPeek.ClickTarget";
    wc.hbrBackground=reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    CHECK(RegisterClassW(&wc));
    RECT r{};
    CHECK(GetClientRect(app.form,&r));
    target.window=CreateWindowW(wc.lpszClassName,L"PaperPeek click test",WS_POPUP,
        app.origin.x,app.origin.y,r.right,r.bottom,nullptr,nullptr,wc.hInstance,&target);
    CHECK(target.window);
    ShowWindow(target.window,SW_SHOW);
    SetForegroundWindow(target.window);
    SetFocus(target.window);
    app.form=app.edit=target.window;
    target.pump();
    app.focus();
    auto waitSurface=[&](bool visible) {
        app.waitFor([&]{
            target.pump();
            return (FindWindowW(L"PaperPeek.Surface",nullptr)!=nullptr)==visible;
        },"Unexpected preview visibility during click test");
        Sleep(155);
        app.focus();
    };
    app.move(app.mark);
    CHECK(WindowFromPoint(app.mark)==target.window);
    app.hold();
    waitSurface(true);
    app.send({app.mouse(MOUSEEVENTF_MIDDLEDOWN)});
    app.release();
    app.move(app.at(80,350));
    app.send({app.mouse(MOUSEEVENTF_MIDDLEUP)});
    target.verify(0);
    app.move(app.mark);
    CHECK(WindowFromPoint(app.mark)!=target.window);
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN)});
    waitSurface(false);
    CHECK(WindowFromPoint(app.mark)==target.window);
    app.send({app.mouse(MOUSEEVENTF_LEFTUP)});
    target.verify(0);
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN),app.mouse(MOUSEEVENTF_LEFTUP)});
    target.verify(1);
    app.move(app.at(12,12));
    app.hold();
    waitSurface(true);
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN)});
    app.move(app.at(360,200));
    app.release();
    waitSurface(false);
    app.send({app.mouse(MOUSEEVENTF_LEFTUP)});
    target.verify(1);
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN),app.mouse(MOUSEEVENTF_LEFTUP)});
    target.verify(2);
    app.move(app.mark);
    app.hold();
    waitSurface(true);
    app.send({app.mouse(MOUSEEVENTF_RIGHTDOWN)});
    app.release();
    waitSurface(false);
    app.send({app.mouse(MOUSEEVENTF_RIGHTUP)});
    target.verify(2);
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN),app.mouse(MOUSEEVENTF_LEFTUP)});
    target.verify(3);
    app.focus();
}

void resizePreview(Practice& app) {
    std::cout<<"Testing quick-edge resize before and after pinning\n";
    const auto probe=app.at(360,366);
    const auto original=RGB(255,255,255),under=RGB(242,247,249);
    app.move(app.mark);
    app.hold();
    app.opened();
    Sleep(145);
    CHECK(app.color(probe,original));
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN)});
    app.move(app.at(265,222));
    app.waitFor([&]{return app.color(probe,under);},"Dragging the reveal did not expand it");
    app.move(app.mark);
    app.send({app.mouse(MOUSEEVENTF_LEFTUP)});
    app.waitFor([&]{return app.color(probe,original);},"Dragging back did not reduce the reveal");
    app.opened();
    app.send({app.mouse(MOUSEEVENTF_MIDDLEDOWN),app.mouse(MOUSEEVENTF_MIDDLEUP)});
    app.release();
    app.opened();
    app.move(app.at(502,222));
    CHECK(WindowFromPoint(app.at(502,222))!=app.form);
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN)});
    app.move(app.at(165,222));
    app.send({app.mouse(MOUSEEVENTF_LEFTUP)});
    app.waitFor([&]{return app.color(probe,under);},"Pinned paper did not resize");
    app.focus();
    app.send({app.key(VK_ESCAPE),app.key(VK_ESCAPE,true)});
    app.closed();
    CHECK(app.color(probe,original));
    app.move(app.mark);
}

void interact(bool baseline,bool preview6) {
    Practice app;
    app.start();
    auto rect=bounds(app.form);
    app.closed();
    DEVMODEW display{};
    display.dmSize=sizeof(display);
    CHECK(EnumDisplaySettingsW(nullptr,ENUM_CURRENT_SETTINGS,&display));
    const auto start=Clock::now();
    app.hold(0);
    app.opened();
    const double first=elapsed(start);
    Sleep(170); // begin the close measurement from a fully open view
    auto beginClose=Clock::now();
    app.release(0);
    app.closed();
    auto restore=elapsed(beginClose);
    app.hold();
    app.opened();
    app.send({app.mouse(MOUSEEVENTF_MIDDLEDOWN),app.mouse(MOUSEEVENTF_MIDDLEUP)});
    app.release();
    Sleep(300);
    app.opened();
    auto before=app.clockPixels();
    Sleep(1200);
    app.opened();
    auto after=app.clockPixels();
    CHECK(before.size()==after.size());
    size_t different=0;
    for(size_t i=0;i<before.size();++i) different+=before[i]!=after[i];
    CHECK(different>5);
    const std::wstring text=L"映月路 26 号 3 楼";
    for(auto ch:text) app.send({app.key(0,false,ch),app.key(0,true,ch)});
    wchar_t value[100]{};
    SendMessageW(app.edit,WM_GETTEXT,100,reinterpret_cast<LPARAM>(value));
    CHECK(std::wstring_view(value)==text);
    app.send({app.mouse(MOUSEEVENTF_WHEEL,-120)});
    app.waitFor([&]{return app.color(app.at(720,270),RGB(255,247,214));},"Note did not appear");
    app.send({app.mouse(MOUSEEVENTF_WHEEL,120)});
    app.opened();
    app.send({app.key(VK_ESCAPE),app.key(VK_ESCAPE,true)});
    app.closed();
    if(!baseline) {
        // Preview 1 has no horizontal gesture. Keep this new interaction
        // separate from the four-corner measurements shared by both builds.
        std::cout<<"Testing horizontal scrolling in the preview and outside it\n";
        app.hold();
        app.opened();
        Sleep(140);
        app.send({app.mouse(MOUSEEVENTF_HWHEEL,60),app.mouse(MOUSEEVENTF_HWHEEL,60)});
        app.send({app.mouse(MOUSEEVENTF_HWHEEL,120)});
        app.release();
        Sleep(450);
        app.opened();
        app.move(app.at(65,390));
        app.send({app.mouse(MOUSEEVENTF_HWHEEL,-120)});
        Sleep(300);
        app.opened();
        app.move(app.mark);
        app.send({app.mouse(MOUSEEVENTF_HWHEEL,-120)});
        app.closed();
    }
    app.hold();
    app.opened();
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN),app.mouse(MOUSEEVENTF_LEFTUP)});
    app.closed();
    app.release();
    constexpr int samples=12;
    double moves[samples]{},regions[samples]{};
    for(int i=0;i<samples;++i) {
        const int c=i%4;
        std::cout<<"Testing drag from corner "<<c<<"\n";
        POINT p{LONG(c&1?rect.right()-11:rect.x+11),LONG(c&2?rect.bottom()-11:rect.y+11)};
        app.move(p);
        app.hold();
        app.waitFor([&]{return FindWindowW(L"PaperPeek.Surface",nullptr)!=nullptr;},"Corner failed to open");
        Sleep(125);
        auto test=app.at(c&1?671:149,c&2?328:104);
        CHECK(!app.color(test,RGB(242,247,249)));
        CHECK(WindowFromPoint(test)==app.form);
        app.send({app.mouse(MOUSEEVENTF_LEFTDOWN)});
        auto dragStart=Clock::now();
        app.move(app.at(410,215),0);
        app.waitFor([&]{return WindowFromPoint(test)!=app.form;},"Overlay did not reach the test point");
        regions[i]=elapsed(dragStart);
        app.waitFor([&]{
            // During a drag check a patch of the message background well
            // outside the text, the clock and the rounded address panel.
            return app.color(test,RGB(242,247,249));
        },"Corner did not follow drag");
        moves[i]=elapsed(dragStart);
        app.send({app.mouse(MOUSEEVENTF_LEFTUP)});
        app.release();
        app.closed();
        CHECK(bounds(app.form)==rect);
    }
    CHECK(GetWindow(app.form,GW_HWNDNEXT)==app.message);
    CHECK(GetWindow(app.message,GW_HWNDNEXT)==app.note);
    std::cout<<std::fixed<<std::setprecision(2)
             <<"{\"width\":"<<display.dmPelsWidth<<",\"height\":"<<display.dmPelsHeight
             <<",\"refreshHz\":"<<display.dmDisplayFrequency<<",\"windowWidth\":"<<rect.w
             <<",\"windowHeight\":"<<rect.h<<",\"firstPixelMs\":"<<first
             <<",\"restoreMs\":"<<restore<<",\"dragPixelMs\":[";
    for(int i=0;i<samples;++i) std::cout<<(i?",":"")<<moves[i];
    std::cout<<"],\"dragRegionMs\":[";
    for(int i=0;i<samples;++i) std::cout<<(i?",":"")<<regions[i];
    std::cout<<"],\"clockChangedPixels\":"<<different<<"}\n";
    if(!baseline && !preview6) resizePreview(app);
    if(!baseline) longClicks(app);
}
} // namespace

int main(int argc,char** argv) try {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool baseline=argc==2 && std::string_view(argv[1])=="--preview-1";
    const bool preview6=argc==2 && std::string_view(argv[1])=="--preview-6";
    CHECK(argc==1 || baseline || preview6);
    interact(baseline,preview6);
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
