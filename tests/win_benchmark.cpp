#include "windows/desktop.hpp"
#include "check.hpp"
#include <algorithm>
#include <chrono>
#include <numeric>
#include <iomanip>
#include <cmath>
using namespace peek;
using namespace peek::win;
using Clock=std::chrono::steady_clock;
static double ms(Clock::time_point since) {
    return std::chrono::duration<double,std::milli>(Clock::now()-since).count();
}
int main() try {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto name=L"PaperPeekBench"+std::to_wstring(GetCurrentProcessId());
    auto desk=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
    CHECK(desk && SetThreadDesktop(desk));
    const Rect r{0,0,1920,1080};
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpfnWndProc=DefWindowProcW;
    wc.lpszClassName=L"PaperPeek.Bench";
    CHECK(RegisterClassW(&wc));
    auto make=[&] {
        auto w=CreateWindowW(wc.lpszClassName,L"",WS_POPUP|WS_VISIBLE,0,0,r.w,r.h,nullptr,nullptr,wc.hInstance,nullptr);
        CHECK(w);
        return w;
    };
    auto source=make(),front=make();
    SetActiveWindow(front);
    CHECK(bounds(front)==r);
    double first{},avg{},p95{},fps{};
    std::vector<double> times;
    {
        Activity activity;
        Settings config;
        const auto start=Clock::now();
        CHECK(activity.start(front,{1010,530},config,0));
        CHECK(activity.advance(16,true));
        first=ms(start);
        activity.stop();
    }
    {
        Overlay overlay;
        CHECK(overlay.open(front,source,r));
        for(int i=0;i<200;i++) {
            const double x=990+510*std::sin(i*0.045);
            const double y=560+360*std::cos(i*0.06);
            auto begin=Clock::now();
            CHECK(overlay.paint(drag(r,{0,0},{x,y},1)));
            times.push_back(ms(begin));
        }
        avg=std::accumulate(times.begin(),times.end(),0.)/times.size();
        std::sort(times.begin(),times.end());
        p95=times[times.size()*95/100-1];
        fps=1000./avg;
        overlay.close();
    }
    DestroyWindow(front);
    DestroyWindow(source);
    std::cout<<std::fixed<<std::setprecision(3)
             <<"{\"firstMs\":"<<first<<",\"avgMs\":"<<avg<<",\"p95Ms\":"<<p95
             <<",\"submissionsPerSecond\":"<<fps<<",\"frames\":"<<times.size()<<"}\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
