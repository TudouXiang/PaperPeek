#include "check.hpp"
#include <windows.h>
#include <commctrl.h>
#include <psapi.h>
#include "fixtures.hpp"
#include "windows/desktop.hpp"
#include <filesystem>
#include <fstream>
namespace fs=std::filesystem;

class Process {
public:
    PROCESS_INFORMATION info{};
    ~Process() {
        if(info.hProcess) {
            if(WaitForSingleObject(info.hProcess,800)!=WAIT_OBJECT_0) TerminateProcess(info.hProcess,99);
            CloseHandle(info.hProcess);
            CloseHandle(info.hThread);
        }
    }
};

int main() {
    try {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        std::wstring deskName=L"PaperPeekUITest"+std::to_wstring(GetCurrentProcessId());
        auto desk=CreateDesktopW(deskName.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
        CHECK(desk && SetThreadDesktop(desk));
        auto data=fs::temp_directory_path()/deskName;
        CHECK(fs::create_directories(data));
        SetEnvironmentVariableW(L"LOCALAPPDATA",data.c_str());
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr,path,MAX_PATH);
        auto exe=fs::path(path).parent_path()/"PaperPeek.exe";
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        startup.lpDesktop=deskName.data();
        Process app;
        auto args=L"\""+exe.wstring()+L"\" --demo";
        CHECK(CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,
                             &startup,&app.info));
        WaitForInputIdle(app.info.hProcess,6000);
        HWND control=nullptr,demo=nullptr;
        for(int i=0;i<120;++i) {
            control=FindWindowW(L"PaperPeek.Control",nullptr);
            demo=FindWindowW(L"PaperPeek.Practice",L"PaperPeek · 地址录入");
            if(control && demo && IsWindowVisible(demo)) break;
            Sleep(40);
        }
        CHECK(control && demo && IsWindowVisible(demo));
        CHECK(FindWindowExW(demo,nullptr,L"EDIT",nullptr));
        HWND messages=FindWindowW(L"PaperPeek.Practice",L"PaperPeek · 消息");
        HWND notes=FindWindowW(L"PaperPeek.Practice",L"PaperPeek · 便笺");
        CHECK(messages && notes);
        // This is a second process. Verify the same DWM checks and visible
        // window discovery used with an independent editor and chat client.
        CHECK(peek::win::allowed(demo) && peek::win::allowed(messages));
        auto rect=peek::win::bounds(demo);
        RECT client{};
        POINT origin{};
        CHECK(GetClientRect(demo,&client) && ClientToScreen(demo,&origin));
        const double scale=client.right/820.;
        auto point=[&](double x,double y){return peek::Point{origin.x+x*scale,origin.y+y*scale};};
        auto mark=point(604,222);
        auto fast=peek::quick(rect,mark,GetDpiForWindow(demo)/96.);
        // The whole message and its clock should be readable together.
        for(double y:{206.,241.,277.}) for(double x:{581.,758.}) {
            CHECK(fast.revealed(point(x,y)));
            CHECK((fast.ink(point(x,y))>>24)<80);
        }
        CHECK(!fast.revealed(point(371,250)));
        CHECK(fast.ink(point(371,250))==0);
        peek::win::Activity activity;
        CHECK(activity.start(demo,mark,peek::Settings{},0));
        CHECK(activity.advance(121,true) && activity.source()==messages);
        CHECK(activity.mouse(peek::Action::middleDown,mark,128));
        CHECK(activity.advance(155,false) && activity.pinned());
        CHECK(activity.mouse(peek::Action::wheel,mark,164,-120));
        CHECK(activity.advance(176,false) && activity.source()==notes);
        activity.dismiss(180);
        CHECK(!activity.advance(420,false));
        CHECK(peek::win::bounds(demo)==rect);
        auto form=snapshot(demo,app.info.dwProcessId,L"form.bmp");
        auto message=snapshot(messages,app.info.dwProcessId,L"message.bmp");
        illustrate(form,message,origin,fast,L"preview.bmp");
        illustrate(form,message,origin,peek::drag(rect,{double(rect.right()),double(rect.y)},
                   point(250,350),scale),L"corner.bmp");
        SendMessageW(demo,WM_CLOSE,0,0);
        SendMessageW(control,WM_COMMAND,401,0);
        auto settings=FindWindowW(L"PaperPeek.Settings",nullptr);
        CHECK(settings && IsWindowVisible(settings));
        snapshot(settings,app.info.dwProcessId,L"settings.bmp");
        HWND hotkey=GetDlgItem(settings,101);
        CHECK(hotkey);
        auto prospective=MAKEWORD(VK_F23,HOTKEYF_CONTROL|HOTKEYF_ALT);
        HWND owner=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1,1,nullptr,nullptr,
                                 GetModuleHandleW(nullptr),nullptr);
        CHECK(owner && RegisterHotKey(owner,71,MOD_CONTROL|MOD_ALT,VK_F23));
        SendMessageW(hotkey,HKM_SETHOTKEY,prospective,0);
        SendMessageW(settings,WM_COMMAND,102,0);
        CHECK(IsWindowVisible(settings));
        CHECK(UnregisterHotKey(owner,71));
        SendMessageW(settings,WM_COMMAND,102,0);
        CHECK(!IsWindowVisible(settings));
        CHECK(!RegisterHotKey(owner,72,MOD_CONTROL|MOD_ALT,VK_F23));
        auto config=data/"PaperPeek"/"settings.ini";
        std::ifstream input(config);
        std::string line;
        CHECK(std::getline(input,line) && line.starts_with("hotkey=Ctrl+Alt+F23"));
        input.close();
        if(GetEnvironmentVariableW(L"PAPERPEEK_MEASURE",nullptr,0)) {
            auto cpu=[&](){
                FILETIME created{},exited{},kernel{},user{};
                CHECK(GetProcessTimes(app.info.hProcess,&created,&exited,&kernel,&user));
                auto ticks=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)+t.dwLowDateTime;};
                return ticks(user)+ticks(kernel);
            };
            // Exclude delayed input service initialization and final paints.
            Sleep(5000);
            auto before=cpu(), clock=uint64_t(GetTickCount64());
            Sleep(60000);
            auto elapsed=GetTickCount64()-clock;
            double cpuPct=(cpu()-before)/10000./elapsed*100.;
            PROCESS_MEMORY_COUNTERS counters{};
            CHECK(GetProcessMemoryInfo(app.info.hProcess,&counters,sizeof(counters)));
            std::cout<<"{\"idleSingleCorePercent\":"<<cpuPct<<",\"workingSetMiB\":"
                     <<counters.WorkingSetSize/1048576.<<",\"sampleMs\":"<<elapsed<<"}\n";
        }
        SendMessageW(control,WM_COMMAND,403,0);
        CHECK(WaitForSingleObject(app.info.hProcess,4000)==WAIT_OBJECT_0);
        CHECK(RegisterHotKey(owner,73,MOD_CONTROL|MOD_ALT,VK_F23));
        UnregisterHotKey(owner,73);
        DestroyWindow(owner);
        fs::remove(config);
        fs::remove(config.parent_path());
        fs::remove(data);
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<", Windows error "<<GetLastError()<<"\n";
        return 1;
    }
}
