#include "view.hpp"
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/signalfd.h>
#include <unistd.h>

namespace peek::x11 {
namespace {
namespace fs=std::filesystem;
double now() {
    return std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
fs::path configFile() {
    auto xdg=getenv("XDG_CONFIG_HOME");
    auto home=getenv("HOME");
    if(xdg && *xdg) return fs::path(xdg)/"paperpeek/settings.ini";
    if(home && *home) return fs::path(home)/".config/paperpeek/settings.ini";
    return {};
}

struct Key {
    int code{};
    unsigned mask{};
    bool operator==(const Key&) const=default;
};

Key translate(Display* d,const Chord& chord) {
    return {XKeysymToKeycode(d,XStringToKeysym(chord.key.c_str())),
            unsigned((chord.ctrl?ControlMask:0)|(chord.alt?Mod1Mask:0)|(chord.shift?ShiftMask:0))};
}
unsigned numberLock(Display* d) {
    unsigned mask=0;
    int code=XKeysymToKeycode(d,XK_Num_Lock);
    auto map=XGetModifierMapping(d);
    if(!map || !code) {if(map) XFreeModifiermap(map);return 0;}
    for(int i=0;i<8*map->max_keypermod;++i)
        if(map->modifiermap[i]==code) mask|=1u<<(i/map->max_keypermod);
    XFreeModifiermap(map);
    return mask;
}

class KeyGrabs {
public:
    KeyGrabs(Display* d,Window root):d_(d),root_(root) {
        unsigned num=numberLock(d);
        masks_={0,LockMask};
        if(num) {masks_.push_back(num);masks_.push_back(num|LockMask);}
    }
    bool get(Key key) {
        if(!key.code) return false;
        sync(d_);
        for(auto extra:masks_)
            XGrabKey(d_,key.code,key.mask|extra,root_,False,GrabModeAsync,GrabModeAsync);
        if(sync(d_)) return true;
        release(key);
        return false;
    }
    void release(Key key) {
        if(key.code) for(auto extra:masks_) XUngrabKey(d_,key.code,key.mask|extra,root_);
        XFlush(d_);
    }
private:
    Display* d_;
    Window root_;
    std::vector<unsigned> masks_;
};

std::vector<unsigned long> property(Display* d,Window w,Atom key,Atom type) {
    Atom actual{};
    int format{};
    unsigned long count{},remainder{};
    unsigned char* ptr{};
    std::vector<unsigned long> values;
    if(XGetWindowProperty(d,w,key,0,8192,False,type,&actual,&format,&count,&remainder,&ptr)==Success &&
       actual==type && format==32 && ptr) {
        auto data=reinterpret_cast<unsigned long*>(ptr);
        values.assign(data,data+count);
    }
    if(ptr) XFree(ptr);
    return values;
}

class Desktop {
public:
    explicit Desktop(Display* d) : d_(d),root_(DefaultRootWindow(d)),keys_(d,root_),view_(d) {
        selection_=XInternAtom(d,("_PAPERPEEK_S"+std::to_string(DefaultScreen(d))).c_str(),False);
        stacking_=XInternAtom(d,"_NET_CLIENT_LIST_STACKING",False);
        skip_=XInternAtom(d,"_PAPERPEEK_EXCLUDE",False);
        kind_=XInternAtom(d,"_NET_WM_WINDOW_TYPE",False);
        for(auto suffix:{"DOCK","DESKTOP","NOTIFICATION","TOOLTIP","MENU","DROPDOWN_MENU","POPUP_MENU"})
            ignore_.push_back(XInternAtom(d,(std::string("_NET_WM_WINDOW_TYPE_")+suffix).c_str(),False));
        esc_={XKeysymToKeycode(d,XK_Escape),0};
    }
    ~Desktop() {
        finish();
        keys_.release(trigger_);
        if(owner_) XDestroyWindow(d_,owner_);
        if(watch_>=0) close(watch_);
        if(signals_>=0) close(signals_);
    }

    int run() {
        // A signal may arrive while processing the very last X event before
        // sleeping. Queue it on a descriptor so an idle poll cannot miss it.
        sigset_t mask;
        sigemptyset(&mask);
        sigaddset(&mask,SIGTERM);
        sigaddset(&mask,SIGINT);
        if(sigprocmask(SIG_BLOCK,&mask,nullptr)<0 ||
           (signals_=signalfd(-1,&mask,SFD_CLOEXEC|SFD_NONBLOCK))<0) return 1;
        if(XGetSelectionOwner(d_,selection_)!=None) {
            std::cerr<<"PaperPeek is already running on this display.\n";
            return 1;
        }
        if(!configure()) return 1;
        owner_=XCreateSimpleWindow(d_,root_,0,0,1,1,0,0,0);
        XSetSelectionOwner(d_,selection_,owner_,CurrentTime);
        if(XGetSelectionOwner(d_,selection_)!=owner_) return 1;
        if(!config_.empty()) {
            std::error_code ec;
            fs::create_directories(config_.parent_path(),ec);
            if(!ec) {
                if(!fs::exists(config_,ec)) std::ofstream(config_)<<settings_.text();
                watch_=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
                if(watch_>=0 && inotify_add_watch(watch_,config_.parent_path().c_str(),
                     IN_CLOSE_WRITE|IN_MOVED_TO|IN_DELETE)<0) {
                    close(watch_);
                    watch_=-1;
                }
            }
        }
        Bool detect=False;
        XkbSetDetectableAutoRepeat(d_,True,&detect);
        detectableRepeat_=detect;
        std::cerr<<"PaperPeek · "<<settings_.chord.str()<<" · "<<config_<<"\n";
        while(true) {
            while(XPending(d_)) {
                XEvent e{};
                XNextEvent(d_,&e);
                if(e.type==SelectionClear) return 0;
                event(e);
            }
            double t=now();
            if(view_.window() && (dirty_ || t>=due_)) frame(t);
            if(buttons_ && t>=buttonCheckAt_) checkButtons(t);
            if(lastError) {
                if(view_.window()) finish();
                sync(d_);
            }
            XFlush(d_);
            if(XPending(d_)) continue;
            pollfd fds[]={{ConnectionNumber(d_),POLLIN,0},{watch_,POLLIN,0},{signals_,POLLIN,0}};
            int timeout=view_.window()?std::max(0,int(std::ceil(due_-now()))):-1;
            if(buttons_ && (timeout<0 || timeout>100)) timeout=100;
            if(poll(fds,3,timeout)>0) {
                if(fds[2].revents&POLLIN) return 0;
                if(fds[1].revents&POLLIN) reload();
            }
        }
        return 0;
    }
private:
    Display* d_;
    Window root_,owner_{},front_{},source_{};
    Atom selection_{},stacking_{},skip_{},kind_{};
    std::vector<Atom> ignore_;
    KeyGrabs keys_;
    Key trigger_{},esc_{};
    View view_;
    Session session_;
    Settings settings_;
    fs::path config_=configFile();
    int watch_=-1,signals_=-1;
    bool pointerGrab_{},escGrab_{},dirty_{},detectableRepeat_{};
    unsigned triggerDown_{};
    unsigned buttons_{};
    double buttonCheckAt_{};
    double due_{},checkAt_{},nextFrame_{};
    std::vector<Surface> stack_;
    Rect area_{};

    bool configure() {
        Settings prospective;
        std::ifstream file(config_,std::ios::binary);
        if(file) {
            std::string contents(std::istreambuf_iterator<char>(file),{});
            auto parsed=readSettings(contents);
            if(!parsed) {std::cerr<<"Invalid settings in "<<config_<<"\n";return false;}
            prospective=*parsed;
        }
        Key k=translate(d_,prospective.chord);
        if(k!=trigger_) {
            if(!keys_.get(k)) {
                std::cerr<<"Shortcut unavailable: "<<prospective.chord.str()<<"\n";
                return false;
            }
            keys_.release(trigger_);
            trigger_=k;
        }
        settings_=prospective;
        return true;
    }
    void reload() {
        alignas(inotify_event) char buffer[8192];
        ssize_t n=0;
        bool changed=false;
        while((n=read(watch_,buffer,sizeof(buffer)))>0) {
            for(ssize_t offset=0;offset<n;) {
                auto* e=reinterpret_cast<const inotify_event*>(buffer+offset);
                if(e->len && e->name==config_.filename()) changed=true;
                offset+=sizeof(inotify_event)+e->len;
            }
        }
        if(changed) {finish();configure();}
    }
    bool excluded(Window w) {
        auto blocked=property(d_,w,skip_,XA_CARDINAL);
        if(!blocked.empty() && blocked[0]) return true;
        if(settings_.exclude.empty()) return false;
        XClassHint hint{};
        if(!XGetClassHint(d_,w,&hint)) return false;
        bool result=(hint.res_class && settings_.excluded(hint.res_class)) ||
                    (hint.res_name && settings_.excluded(hint.res_name));
        if(hint.res_class) XFree(hint.res_class);
        if(hint.res_name) XFree(hint.res_name);
        return result;
    }
    bool suitable(Window w) {
        if(w==owner_ || w==view_.window()) return false;
        XWindowAttributes info{};
        if(!XGetWindowAttributes(d_,w,&info) || info.override_redirect ||
           info.map_state!=IsViewable || info.c_class!=InputOutput) return false;
        auto types=property(d_,w,kind_,XA_ATOM);
        for(auto type:types) if(std::find(ignore_.begin(),ignore_.end(),type)!=ignore_.end()) return false;
        return true;
    }
    std::vector<Window> order() {
        auto windows=property(d_,root_,stacking_,XA_WINDOW);
        if(windows.empty()) {
            Window r{},parent{},*children{};
            unsigned n{};
            if(XQueryTree(d_,root_,&r,&parent,&children,&n) && children) {
                windows.assign(children,children+n);
                XFree(children);
            }
        }
        std::reverse(windows.begin(),windows.end());
        return windows;
    }
    bool focused(Window w) {
        Window focus{};
        int revert{};
        XGetInputFocus(d_,&focus,&revert);
        if(focus==None || focus==PointerRoot) {
            auto active=property(d_,root_,XInternAtom(d_,"_NET_ACTIVE_WINDOW",False),XA_WINDOW);
            return !active.empty() && active[0]==w;
        }
        for(int i=0;i<64 && focus!=root_ && focus!=None;++i) {
            if(focus==w) return true;
            Window r{},parent{},*children{};
            unsigned n{};
            if(!XQueryTree(d_,focus,&r,&parent,&children,&n)) return false;
            if(children) XFree(children);
            focus=parent;
        }
        return false;
    }
    bool showLayer(size_t index) {
        auto pieces=compose(area_,stack_,index);
        Window previous=None;
        for(const auto& piece:pieces) {
            if(piece.source.id!=previous && excluded(piece.source.id)) return false;
            previous=piece.source.id;
        }
        if(bounds(d_,front_)!=area_ || !view_.open(front_,pieces)) return false;
        source_=stack_[index].id;
        return true;
    }
    void start(Point p) {
        if(buttons_) return;
        if(session_.active()) {
            if(session_.pinned()) {session_.dismiss(now());due_=0;}
            return;
        }
        finish();
        auto windows=order();
        std::vector<Surface> visible;
        for(auto w:windows) {
            if(!suitable(w)) continue;
            Rect b=bounds(d_,w);
            if(b.empty()) continue;
            if(!front_) {
                if(!b.contains(p)) continue;
                if(!focused(w) || excluded(w)) return;
                front_=w;area_=b;
                continue;
            }
            if(intersect(area_,b).empty()) continue;
            bool blocked=excluded(w);
            visible.push_back({w,b,blocked});
            if(blocked) break;
        }
        if(!front_) return;
        stack_=layers(area_,visible);
        if(stack_.empty()) {finish();return;}
        if(!showLayer(0)) {finish();return;}
        if(!(escGrab_=keys_.get(esc_))) {finish();return;}
        if(!grabPointer()) {finish();return;}
        double scale=1.;
        if(auto s=XGetDefault(d_,"Xft","dpi")) {
            double dpi=std::strtod(s,nullptr);
            if(dpi>=72 && dpi<=576) scale=dpi/96.;
        }
        session_.begin(area_,p,scale,now()-1,settings_.restoreMs);
        dirty_=true;
        due_=checkAt_=0;
    }
    // An implicit grab on the shaped surface disappears if a layer changes
    // or the close animation ends. Own the pair on the persistent root
    // until all intercepted presses have received their releases.
    bool grabPointer() {
        if(!pointerGrab_)
            pointerGrab_=XGrabPointer(d_,root_,False,ButtonPressMask|ButtonReleaseMask|PointerMotionMask,
                                       GrabModeAsync,GrabModeAsync,None,None,CurrentTime)==GrabSuccess;
        return pointerGrab_;
    }
    void releasePointer() {
        if(buttons_) return;
        if(pointerGrab_) XUngrabPointer(d_,CurrentTime);
        pointerGrab_=false;
    }
    void checkButtons(double t) {
        // Recover if an input device disappears. Core X11 reports state for
        // the first five buttons. Buttons 6/7 are discrete horizontal ticks.
        Window root{},child{};
        int x{},y{},localX{},localY{};
        unsigned state{};
        XQueryPointer(d_,root_,&root,&child,&x,&y,&localX,&localY,&state);
        static constexpr unsigned tracked=Button1Mask|Button2Mask|Button3Mask|Button4Mask|Button5Mask;
        buttons_&=(state&tracked)/Button1Mask;
        buttonCheckAt_=t+100.;
        if(!session_.held()) releasePointer();
    }
    void finish() {
        releasePointer();
        if(escGrab_) keys_.release(esc_);
        escGrab_=false;
        if(view_.window()) view_.close();
        session_.abort();
        front_=source_=None;
        dirty_=false;
        stack_.clear();
    }
    void frame(double t) {
        if(t>=checkAt_) {
            if(!view_.valid([this](Window w){return excluded(w);}) || !focused(front_)) {finish();return;}
            checkAt_=t+80.;
        }
        if(session_.tick(t)) dirty_=true;
        if(!session_.active()) {finish();return;}
        auto next=stack_[session_.index()].id;
        if(next!=source_) {
            if(!showLayer(session_.index())) {finish();return;}
            dirty_=true;
        }
        if(!(dirty_?view_.paint(session_.fold()):view_.refresh())) {finish();return;}
        dirty_=false;
        nextFrame_=t+1000./60.;
        due_=session_.animating() || !view_.watchesChanges()?nextFrame_:checkAt_;
    }
    void event(const XEvent& e) {
        if(view_.window() && view_.event(e)) {
            due_=std::min(due_,nextFrame_);
            return;
        }
        if(e.type==ButtonPress || e.type==ButtonRelease) {
            unsigned b=e.xbutton.button;
            if(b>=1 && b<=7) {
                const unsigned bit=1u<<(b-1);
                if(e.type==ButtonPress && (session_.active() || buttons_)) {
                    if(!grabPointer()) {finish();return;}
                    buttons_|=bit;
                    buttonCheckAt_=now()+100.;
                } else if(e.type==ButtonRelease) {
                    buttons_&=~bit;
                    if(!session_.held()) releasePointer();
                }
            }
        }
        // A held shortcut can outlive the preview (click, Escape, or loss
        // of a source). Only a real release rearms the shortcut. Older X
        // servers may encode a repeat as a release/press at the same time.
        if(e.type==KeyRelease && e.xkey.keycode==triggerDown_) {
            if(!detectableRepeat_ && XPending(d_)) {
                XEvent next{};
                XPeekEvent(d_,&next);
                if(next.type==KeyPress && next.xkey.keycode==triggerDown_ &&
                   next.xkey.time==e.xkey.time) return;
            }
            triggerDown_=0;
        }
        if(e.type==KeyPress) {
            if(int(e.xkey.keycode)==trigger_.code) {
                if(triggerDown_==e.xkey.keycode) return;
                triggerDown_=e.xkey.keycode;
                start({double(e.xkey.x_root),double(e.xkey.y_root)});
            } else if(int(e.xkey.keycode)==esc_.code) {session_.dismiss(now());due_=0;}
            return;
        }
        if(!session_.active()) return;
        if(e.type==KeyRelease) {
            KeySym code=XkbKeycodeToKeysym(d_,e.xkey.keycode,0,0);
            if(int(e.xkey.keycode)==trigger_.code ||
                (settings_.chord.ctrl && (code==XK_Control_L || code==XK_Control_R)) ||
                (settings_.chord.alt && (code==XK_Alt_L || code==XK_Alt_R)) ||
                (settings_.chord.shift && (code==XK_Shift_L || code==XK_Shift_R))) {
                session_.release(now());
                due_=0;
                releasePointer();
            }
        } else if(e.type==MotionNotify && session_.dragging()) {
            dirty_|=session_.move({double(e.xmotion.x_root),double(e.xmotion.y_root)});
        } else if(e.type==ButtonPress || e.type==ButtonRelease) {
            unsigned b=e.xbutton.button;
            bool press=e.type==ButtonPress;
            if(!press && b!=1) return;
            if(b>7) return;
            Point p{double(e.xbutton.x_root),double(e.xbutton.y_root)};
            bool covered=e.xbutton.window==view_.window() ||
                session_.fold().revealed(p) ||
                (session_.fold().ink(p)>>24)!=0;
            Action action=!press?Action::leftUp:b==1?Action::leftDown:
                         b==2?Action::middleDown:b==3?Action::rightDown:
                         b>=6?Action::horizontal:Action::wheel;
            auto r=session_.input(action,p,covered,now(),b==6?-120:120);
            if(r.consume && action==Action::wheel && session_.scroll(b==4?120:-120,stack_.size()))
                dirty_=true;
            // XGrabKey ends the keyboard grab on the trigger's own release.
            // Ending it early would turn auto-repeat into a fresh shortcut
            // and prevent us from reliably receiving the real release.
            if(session_.pinned() && pointerGrab_) releasePointer();
            dirty_|=r.repaint;
        }
    }
};
} // namespace
} // namespace peek::x11

int main(int argc,char** argv) {
    using namespace peek::x11;
    if(argc>1) {
        std::cout<<"PaperPeek · X11\nRun paperpeek with no arguments. Edit "<<configFile()
                 <<" to change hotkey, restore_ms and exclude. Changes apply on save.\n";
        return std::string_view(argv[1])=="--help"?0:2;
    }
    auto type=getenv("XDG_SESSION_TYPE");
    if(type && std::string_view(type)=="wayland") {
        std::cerr<<"This executable needs an X11 session. Xwayland cannot access native Wayland windows.\n";
        return 1;
    }
    Display* display=XOpenDisplay(nullptr);
    if(!display) {std::cerr<<"Cannot open X11 display.\n";return 1;}
    XSetErrorHandler([](Display*,XErrorEvent* e){lastError=e->error_code;return 0;});
    int event=0,error=0,major=0,minor=0;
    if(!XCompositeQueryExtension(display,&event,&error) ||
        !XCompositeQueryVersion(display,&major,&minor) || (major==0 && minor<2) ||
        !XRenderQueryExtension(display,&event,&error) || !XShapeQueryExtension(display,&event,&error)) {
        std::cerr<<"XComposite 0.2, Render and Shape are required.\n";
        XCloseDisplay(display);
        return 1;
    }
    int status=0;
    {Desktop app(display);status=app.run();}
    XCloseDisplay(display);
    return status;
}
