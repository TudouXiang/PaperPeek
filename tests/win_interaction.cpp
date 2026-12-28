// Only run in a disposable GitHub-hosted Windows VM. SendInput targets the
// active desktop. Never enable this on a developer workstation.
#include "windows/desktop.hpp"
#include "check.hpp"
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {
namespace fs=std::filesystem;
using namespace peek::win;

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
        auto deadline=GetTickCount64()+4500;
        while(GetTickCount64()<deadline) {
            if(condition()) return;
            Sleep(15);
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
    void move(POINT p) const {
        focus();
        auto i=mouse(MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE);
        i.mi.dx=MulDiv(p.x,65535,GetSystemMetrics(SM_CXSCREEN)-1);
        i.mi.dy=MulDiv(p.y,65535,GetSystemMetrics(SM_CYSCREEN)-1);
        send({i});
        POINT result{};
        CHECK(GetCursorPos(&result));
        CHECK(std::abs(result.x-p.x)<=1 && std::abs(result.y-p.y)<=1);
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
    void send(std::initializer_list<INPUT> events) const {
        focus();
        std::vector<INPUT> input(events);
        CHECK(SendInput(UINT(input.size()),input.data(),sizeof(INPUT))==input.size());
        Sleep(45);
    }
    void hold() {
        keysHeld=true;
        send({key(VK_CONTROL),key(VK_MENU),key('P')});
    }
    void release() {
        send({key('P',true),key(VK_MENU,true),key(VK_CONTROL,true)});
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
void interact() {
    Practice app;
    app.start();
    auto rect=bounds(app.form);
    app.closed();
    app.hold();
    app.opened();
    app.release();
    app.closed();
    app.hold();
    app.opened();
    app.send({app.mouse(MOUSEEVENTF_MIDDLEDOWN),app.mouse(MOUSEEVENTF_MIDDLEUP)});
    app.release();
    Sleep(300);
    app.opened();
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
    app.hold();
    app.opened();
    app.send({app.mouse(MOUSEEVENTF_LEFTDOWN),app.mouse(MOUSEEVENTF_LEFTUP)});
    app.closed();
    app.release();
    for(int c=0;c<4;++c) {
        std::cout<<"Testing drag from corner "<<c<<"\n";
        POINT p{LONG(c&1?rect.right()-11:rect.x+11),LONG(c&2?rect.bottom()-11:rect.y+11)};
        app.move(p);
        app.hold();
        app.waitFor([&]{return FindWindowW(L"PaperPeek.Surface",nullptr)!=nullptr;},"Corner failed to open");
        Sleep(125);
        app.send({app.mouse(MOUSEEVENTF_LEFTDOWN)});
        app.move(app.at(410,215));
        auto test=app.at(c&1?690:130,c&2?350:85);
        app.waitFor([&]{
            // During a drag check a patch of the message background well
            // outside the text, the clock and the rounded address panel.
            return app.color(test,RGB(242,247,249)) && WindowFromPoint(test)!=app.form;
        },"Corner did not follow drag");
        app.send({app.mouse(MOUSEEVENTF_LEFTUP)});
        app.release();
        app.closed();
        CHECK(bounds(app.form)==rect);
    }
    CHECK(GetWindow(app.form,GW_HWNDNEXT)==app.message);
    CHECK(GetWindow(app.message,GW_HWNDNEXT)==app.note);
}
} // namespace

int main() try {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    interact();
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
