#include "panels.hpp"
#include <commctrl.h>
#include <shellapi.h>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace peek::win {
namespace {
namespace fs=std::filesystem;
constexpr wchar_t controlClass[]=L"PaperPeek.Control";
constexpr UINT trayMessage=WM_APP+1;
constexpr UINT renderMessage=WM_APP+2;
constexpr UINT releaseMessage=WM_APP+3;
constexpr UINT_PTR pulse=1;
constexpr UINT_PTR releaseTimeout=2;
constexpr int cancelId=12;

double now() {
    return std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
bool down(int vk) {return (GetAsyncKeyState(vk)&0x8000)!=0;}
bool held(const Chord& c) {
    return down(virtualKey(c)) && (!c.alt || down(VK_MENU)) &&
           (!c.ctrl || down(VK_CONTROL)) && (!c.shift || down(VK_SHIFT));
}

fs::path settingsPath() {
    wchar_t path[32768]{};
    DWORD size=GetEnvironmentVariableW(L"LOCALAPPDATA",path,DWORD(std::size(path)));
    if(!size || size>=std::size(path)) return {};
    return fs::path(path)/"PaperPeek"/"settings.ini";
}

bool writeSettings(const fs::path& path,const Settings& cfg) {
    if(path.empty()) return false;
    std::error_code ec;
    fs::create_directories(path.parent_path(),ec);
    if(ec) return false;
    auto temp=path;
    temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    out<<cfg.text();
    out.close();
    if(!out || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH|MOVEFILE_REPLACE_EXISTING)) {
        fs::remove(temp,ec);
        return false;
    }
    return true;
}

class Application {
public:
    explicit Application(HWND window) :
        window_(window), shortcut_(window), panels_(window,[this](const Settings& s){return save(s);}) {
        instance_=this;
        tray_.cbSize=sizeof(tray_);
        tray_.hWnd=window_;
        tray_.uID=1;
        tray_.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE;
        tray_.uCallbackMessage=trayMessage;
        tray_.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(10));
        taskbar_=RegisterWindowMessageW(L"TaskbarCreated");
    }
    ~Application() {
        end(true);
        if(tick_) CloseHandle(tick_);
        Shell_NotifyIconW(NIM_DELETE,&tray_);
        instance_=nullptr;
    }
    int run(std::wstring_view command) {
        std::ifstream file(path_,std::ios::binary);
        bool first=!file;
        std::wstring reason;
        if(file) {
            std::string contents(std::istreambuf_iterator<char>(file),{});
            auto parsed=readSettings(contents);
            if(parsed) cfg_=*parsed;
            else reason=L"配置无效。请检查设置后保存。";
        }
        if(!shortcut_.apply(cfg_.chord)) reason=L"快捷键已被占用，请选择其他组合。";
        updateTray(true);
        if(command==L"--demo" && reason.empty()) panels_.demo(cfg_);
        else if(command==L"--settings" || !reason.empty() || (first && command!=L"--background"))
            panels_.settings(cfg_,reason);
        MSG msg{};
        for(;;) {
            if(ticking_) {
                // Dispatch pending input even when painting took a whole frame.
                if(!PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
                    // A sent window message may have closed the preview.
                    if(!ticking_) continue;
                    const DWORD state=MsgWaitForMultipleObjectsEx(1,&tick_,INFINITE,QS_ALLINPUT,
                                                                  MWMO_INPUTAVAILABLE);
                    if(state==WAIT_OBJECT_0) frame();
                    else if(state==WAIT_FAILED) end(true);
                    continue;
                }
                if(msg.message==WM_QUIT) break;
            } else if(GetMessageW(&msg,nullptr,0,0)<=0) break;
            if(panels_.route(msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return int(msg.wParam);
    }
    static LRESULT CALLBACK procedure(HWND w,UINT m,WPARAM wp,LPARAM lp) {
        if(instance_ && instance_->window_==w) return instance_->handle(m,wp,lp);
        return DefWindowProcW(w,m,wp,lp);
    }
private:
    static inline Application* instance_{};
    HWND window_{};
    Shortcut shortcut_;
    Panels panels_;
    Settings cfg_;
    Activity activity_;
    HHOOK mouse_{};
    UINT taskbar_{};
    NOTIFYICONDATAW tray_{};
    fs::path path_=settingsPath();
    unsigned consumed_{};
    bool escRegistered_{};
    bool frameQueued_{};
    HANDLE tick_{};
    bool ticking_{},slowTimer_{};

    bool startTimer(bool slow=false) {
        // DWM keeps pinned thumbnails live. Only poll that the foreground
        // and sources are still valid while no drag or animation is running.
        slowTimer_=slow;
        const int period=slow?80:8;
        if(!tick_) tick_=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                TIMER_MODIFY_STATE|SYNCHRONIZE);
        LARGE_INTEGER due{};
        due.QuadPart=-10000LL*period;
        KillTimer(window_,pulse);
        ticking_=tick_ && SetWaitableTimer(tick_,&due,period,nullptr,nullptr,FALSE);
        return ticking_ || SetTimer(window_,pulse,period,nullptr);
    }

    // Coalesce mouse packets on the UI queue. Rendering inside WH_MOUSE_LL
    // would delay delivery of unrelated input to other processes.
    void requestFrame() {
        if(!frameQueued_ && activity_.active())
            frameQueued_=PostMessageW(window_,renderMessage,0,0)!=FALSE;
    }

    void updateTray(bool add) {
        auto tip=L"PaperPeek   ·   "+wide(cfg_.chord.str());
        auto n=std::min(tip.size(),std::size(tray_.szTip)-1);
        std::copy_n(tip.data(),n,tray_.szTip);
        tray_.szTip[n]=0;
        Shell_NotifyIconW(add?NIM_ADD:NIM_MODIFY,&tray_);
    }
    std::wstring save(const Settings& s) {
        end(true);
        auto previous=cfg_;
        if(!shortcut_.apply(s.chord)) return L"快捷键注册失败，可能已被其他程序占用。";
        if(!writeSettings(path_,s)) {
            shortcut_.apply(previous.chord);
            return L"无法写入设置文件，请检查本地应用数据目录。";
        }
        cfg_=s;
        updateTray(false);
        return {};
    }
    void menu() {
        end(true);
        auto popup=CreatePopupMenu();
        std::wstring title=L"PaperPeek    "+wide(cfg_.chord.str());
        AppendMenuW(popup,MF_STRING|MF_GRAYED,0,title.c_str());
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING,openSettings,L"设置与用法(&S)");
        AppendMenuW(popup,MF_STRING,practice,L"打开练习(&D)");
        AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        AppendMenuW(popup,MF_STRING,quit,L"退出 PaperPeek(&X)");
        POINT p{};
        GetCursorPos(&p);
        SetForegroundWindow(window_);
        TrackPopupMenu(popup,TPM_RIGHTBUTTON|TPM_RIGHTALIGN,p.x,p.y,0,window_,nullptr);
        DestroyMenu(popup);
        PostMessageW(window_,WM_NULL,0,0);
    }
    void begin() {
        if(activity_.active()) {
            if(activity_.pinned()) {activity_.dismiss(now());requestFrame();}
            return;
        }
        if(consumed_) return;
        KillTimer(window_,releaseTimeout);
        POINT pos{};
        HWND fg=GetForegroundWindow();
        if(!GetCursorPos(&pos) || !fg || panels_.isSettings(fg)) return;
        if(GetAncestor(WindowFromPoint(pos),GA_ROOT)!=fg) return;
        if(!activity_.start(fg,{double(pos.x),double(pos.y)},cfg_,now())) return;
        if(!mouse_) mouse_=SetWindowsHookExW(WH_MOUSE_LL,mouseProc,GetModuleHandleW(nullptr),0);
        escRegistered_=RegisterHotKey(window_,cancelId,MOD_NOREPEAT,VK_ESCAPE)!=FALSE;
        if(!mouse_ || !escRegistered_ || !startTimer()) { end(true); return; }
        if(!activity_.advance(now()+2.,true)) end(true);
    }
    void end(bool force) {
        activity_.stop();
        if(escRegistered_) UnregisterHotKey(window_,cancelId);
        escRegistered_=false;
        if(ticking_) CancelWaitableTimer(tick_);
        ticking_=false;
        KillTimer(window_,pulse);
        // An intercepted down may never appear in GetAsyncKeyState. Wait for
        // its actual up, without ticking or retaining any preview surfaces.
        // The watchdog also releases the hook if the mouse is unplugged.
        if(!force && consumed_ && SetTimer(window_,releaseTimeout,10000,nullptr)) return;
        KillTimer(window_,releaseTimeout);
        consumed_=0;
        if(mouse_) UnhookWindowsHookEx(mouse_);
        mouse_=nullptr;
    }
    void frame(bool pollCursor=true) {
        if(!activity_.active()) {
            end(false);
            return;
        }
        if(GetForegroundWindow()!=activity_.front()) {end(true);return;}
        if(pollCursor && activity_.dragging()) {
            POINT cursor{};
            if(!GetCursorPos(&cursor)) {end(true);return;}
            if(cursor.x!=lastDrag_.x || cursor.y!=lastDrag_.y) {
                lastDrag_=cursor;
                activity_.mouse(Action::motion,{double(cursor.x),double(cursor.y)},now());
            }
        }
        if(down(VK_ESCAPE)) activity_.dismiss(now());
        if(!activity_.advance(now(),activity_.pinned() || held(cfg_.chord))) {end(false);return;}
        bool slow=activity_.pinned() && !activity_.dragging();
        if(slow!=slowTimer_ && !startTimer(slow)) end(true);
    }
    bool mouse(UINT message,const MSLLHOOKSTRUCT& e) {
        const Point p{double(e.pt.x),double(e.pt.y)};
        if(message==WM_MOUSEMOVE) {
            if(activity_.dragging()) {
                lastDrag_=e.pt;
                activity_.mouse(Action::motion,p,now());
                requestFrame();
            }
            return false;
        }
        if(message==WM_MOUSEWHEEL || message==WM_MOUSEHWHEEL) {
            auto action=message==WM_MOUSEHWHEEL?Action::horizontal:Action::wheel;
            if(!activity_.mouse(action,p,now(),short(HIWORD(e.mouseData)))) return false;
            requestFrame();
            return true;
        }
        if(message==WM_LBUTTONUP || message==WM_RBUTTONUP || message==WM_MBUTTONUP) {
            unsigned bit=message==WM_LBUTTONUP ? 1u : message==WM_RBUTTONUP ? 2u : 4u;
            if(!(consumed_&bit)) return false;
            consumed_&=~bit;
            if(bit==1) activity_.mouse(Action::leftUp,p,now());
            if(!consumed_ && !activity_.active())
                PostMessageW(window_,releaseMessage,0,0);
            requestFrame();
            return true;
        }
        if(message!=WM_LBUTTONDOWN && message!=WM_RBUTTONDOWN && message!=WM_MBUTTONDOWN) return false;
        unsigned bit=message==WM_LBUTTONDOWN?1u:message==WM_RBUTTONDOWN?2u:4u;
        // A fresh down of the same button starts a new pair even if the
        // device dropped the preceding up.
        if(!activity_.active()) {
            consumed_&=~bit;
            if(!consumed_) PostMessageW(window_,releaseMessage,0,0);
            return false;
        }
        Action action=message==WM_LBUTTONDOWN?Action::leftDown:
                      message==WM_RBUTTONDOWN?Action::rightDown:Action::middleDown;
        if(!activity_.mouse(action,p,now())) return false;
        if(action==Action::leftDown) lastDrag_=e.pt;
        consumed_|=bit;
        requestFrame();
        return true;
    }
    POINT lastDrag_{};
    static LRESULT CALLBACK mouseProc(int code,WPARAM wp,LPARAM lp) {
        if(code==HC_ACTION && instance_ && instance_->mouse(UINT(wp),*reinterpret_cast<MSLLHOOKSTRUCT*>(lp)))
            return 1;
        return CallNextHookEx(nullptr,code,wp,lp);
    }
    LRESULT handle(UINT m,WPARAM wp,LPARAM lp) {
        if(m==taskbar_) {updateTray(true);return 0;}
        switch(m) {
        case renderMessage:
            frameQueued_=false;
            // WH_MOUSE_LL receives the new coordinates before GetCursorPos
            // necessarily reflects them. Only poll on the fallback timer.
            if(activity_.active()) frame(false);
            return 0;
        case releaseMessage:
            if(!activity_.active() && !consumed_) end(true);
            return 0;
        case WM_TIMER:
            if(wp==pulse && activity_.active()) frame();
            if(wp==releaseTimeout && !activity_.active()) end(true);
            return 0;
        case WM_HOTKEY:
            if(wp==cancelId) {activity_.dismiss(now());requestFrame();}
            else if(int(wp)==shortcut_.id()) begin();
            return 0;
        case trayMessage:
            if(lp==WM_RBUTTONUP) menu();
            if(lp==WM_LBUTTONUP) PostMessageW(window_,WM_COMMAND,openSettings,0);
            return 0;
        case WM_COMMAND:
            end(true);
            switch(LOWORD(wp)) {
            case openSettings: panels_.settings(cfg_); break;
            case practice: panels_.demo(cfg_);break;
            case quit: PostQuitMessage(0);break;
            }
            return 0;
        case WM_DISPLAYCHANGE: case WM_POWERBROADCAST: case WM_ENDSESSION:
            end(true); return TRUE;
        case WM_CLOSE: PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(window_,m,wp,lp);
    }
};
} // namespace
} // namespace peek::win

int WINAPI wWinMain(HINSTANCE module,HINSTANCE,LPWSTR arg,int) {
    using namespace peek::win;
    std::wstring_view command=arg?arg:L"";
    if(auto other=FindWindowW(controlClass,nullptr)) {
        if(command!=L"--background")
            PostMessageW(other,WM_COMMAND,command==L"--demo"?practice:openSettings,0);
        return 0;
    }
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_HOTKEY_CLASS|ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&init);
    WNDCLASSW wc{};
    wc.lpfnWndProc=Application::procedure;
    wc.hInstance=module;
    wc.lpszClassName=controlClass;
    if(!RegisterClassW(&wc)) return 1;
    HWND receiver=CreateWindowExW(WS_EX_TOOLWINDOW,controlClass,L"PaperPeek",WS_POPUP,
                      0,0,0,0,nullptr,nullptr,module,nullptr);
    if(!receiver) return 1;
    int result=0;
    {
        Application app(receiver);
        result=app.run(command);
    }
    DestroyWindow(receiver);
    return result;
}
