#include "desktop.hpp"

namespace peek::win {

std::string utf8(std::wstring_view text) {
    int size=WideCharToMultiByte(CP_UTF8,0,text.data(),int(text.size()),nullptr,0,nullptr,nullptr);
    std::string out(size,'\0');
    if(size) WideCharToMultiByte(CP_UTF8,0,text.data(),int(text.size()),out.data(),size,nullptr,nullptr);
    return out;
}

std::wstring wide(std::string_view text) {
    int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0);
    std::wstring out(size,L'\0');
    if(size) MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),out.data(),size);
    return out;
}

std::string applicationName(HWND w) {
    DWORD pid{};
    GetWindowThreadProcessId(w,&pid);
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process) return {};
    std::wstring path(32768,L'\0');
    DWORD length=DWORD(path.size());
    auto ok=QueryFullProcessImageNameW(process,0,path.data(),&length);
    CloseHandle(process);
    if(!ok) return {};
    path.resize(length);
    return utf8(path.substr(path.find_last_of(L"\\/")+1));
}

namespace {
bool ordinaryWindow(HWND w) {
    if(!IsWindowVisible(w) || IsIconic(w) || GetShellWindow()==w) return false;
    if(GetWindowLongPtrW(w,GWL_EXSTYLE)&(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE)) return false;
    DWORD cloaked{};
    if(SUCCEEDED(DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) && cloaked)
        return false;
    wchar_t name[128]{};
    GetClassNameW(w,name,128);
    const std::wstring_view cls(name);
    return cls!=L"Progman" && cls!=L"WorkerW" && cls!=L"Shell_TrayWnd" &&
           cls!=L"Shell_SecondaryTrayWnd" && cls!=L"#32768" && cls!=L"PaperPeek.Surface";
}

struct Scan {
    HWND front{};
    Rect area{};
    const Settings* settings{};
    bool below{};
    std::vector<Surface> stack{};
    static BOOL CALLBACK visit(HWND w,LPARAM context) {
        auto& self=*reinterpret_cast<Scan*>(context);
        if(w==self.front) {self.below=true; return TRUE;}
        if(!self.below || !ordinaryWindow(w)) return TRUE;
        Rect rect=bounds(w);
        if(intersect(rect,self.area).empty()) return TRUE;
        const auto& settings=*self.settings;
        bool blocked=!allowed(w);
        if(!blocked && !settings.exclude.empty()) {
            auto app=applicationName(w);
            blocked=app.empty() || settings.excluded(app);
        }
        self.stack.push_back({reinterpret_cast<uintptr_t>(w),rect,blocked});
        return !blocked;
    }
};
} // namespace

bool Activity::start(HWND front, Point p, const Settings& cfg, double now) {
    stop();
    if(!front || !ordinaryWindow(front) || !allowed(front)) return false;
    if(!cfg.exclude.empty()) {
        auto app=applicationName(front);
        if(app.empty() || cfg.excluded(app)) return false;
    }
    area_=bounds(front);
    if(!area_.contains(p)) return false;
    Scan scan{front,area_,&cfg};
    EnumWindows(Scan::visit,reinterpret_cast<LPARAM>(&scan));
    stack_=layers(area_,scan.stack);
    if(stack_.empty()) return false;
    front_=front;
    source_=reinterpret_cast<HWND>(stack_.front().id);
    if(!overlay_.open(front,compose(area_,stack_,0),area_)) {stop();return false;}
    const double scale=GetDpiForWindow(front)/96.;
    session_.begin(area_,p,scale,now,cfg.restoreMs);
    checkAt_=now+90;
    dirty_=true;
    return true;
}

bool Activity::mouse(Action action,Point p,double now,int delta) {
    // Called by the short-lived mouse hook. Do not do DWM work in the hook.
    if(!active()) return false;
    bool covered=action!=Action::motion && action!=Action::leftUp && overlay_.hit(p,session_.fold());
    auto result=session_.input(action,p,covered,now,delta);
    if(result.consume && action==Action::wheel && session_.scroll(delta,stack_.size()))
        dirty_=true;
    dirty_|=result.repaint;
    return result.consume;
}

bool Activity::advance(double now,bool keyDown) {
    if(!keyDown) session_.release(now);
    if(session_.tick(now)) dirty_=true;
    if(!active()) { stop(); return false; }
    if(now>=checkAt_) {
        if(!overlay_.valid()) { stop(); return false; }
        checkAt_=now+80;
    }
    auto next=reinterpret_cast<HWND>(stack_[session_.index()].id);
    if(source_!=next) {
        if(!overlay_.open(front_,compose(area_,stack_,session_.index()),area_)) {stop();return false;}
        source_=next;
        dirty_=true;
    }
    if(dirty_ && !overlay_.paint(session_.fold(),session_.pinned())) { stop(); return false; }
    dirty_=false;
    return true;
}
void Activity::stop() {
    session_.abort();
    overlay_.close();
    stack_.clear();
    source_=front_=nullptr;
    dirty_=false;
}
} // namespace peek::win
