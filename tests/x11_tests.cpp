#include "check.hpp"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using namespace std::chrono_literals;
namespace fs=std::filesystem;
Display* d;
Window root,base,middle,top,field;
constexpr unsigned red=0xd14437, blue=0x2470d1, green=0x1faf65, gold=0xfcbe0a;
constexpr int x=260,y=170,width=750,height=540,px=x+390,py=y+72;
template<class Pred> bool until(Pred pred,int attempts=200) {
    for(int i=0;i<attempts;++i) {
        XSync(d,False);
        if(pred()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return false;
}
unsigned long pixel(int x0=px,int y0=py) {
    auto image=XGetImage(d,root,x0,y0,1,1,AllPlanes,ZPixmap);
    CHECK(image);
    auto result=XGetPixel(image,0,0)&0xffffffu;
    XDestroyImage(image);
    return result;
}
Window sample(unsigned color,const char* name) {
    auto w=XCreateSimpleWindow(d,root,x,y,width,height,0,0,color);
    XClassHint hint{const_cast<char*>(name),const_cast<char*>(name)};
    XSetClassHint(d,w,&hint);
    XStoreName(d,w,name);
    XMapRaised(d,w);
    XSelectInput(d,w,ButtonPressMask|ButtonReleaseMask);
    return w;
}
void key(KeySym symbol,bool on) {
    CHECK(XTestFakeKeyEvent(d,XKeysymToKeycode(d,symbol),on?True:False,CurrentTime));
    XFlush(d);
}
void combo(bool on,KeySym main=XK_p) {
    if(on) { key(XK_Control_L,true); key(XK_Alt_L,true); key(main,true); }
    else { key(main,false); key(XK_Alt_L,false); key(XK_Control_L,false); }
}
void point(int sx,int sy) {
    CHECK(XTestFakeMotionEvent(d,-1,sx,sy,CurrentTime));
    XSync(d,False);
}
void button(int b,bool on) {
    CHECK(XTestFakeButtonEvent(d,b,on,CurrentTime));
    XSync(d,False);
}
void click(int b) {button(b,true);button(b,false);}
void checkFocus() {
    Window focus;
    int revert;
    XGetInputFocus(d,&focus,&revert);
    CHECK(focus==field);
    Window r{},parent{},*children{};
    unsigned n{};
    CHECK(XQueryTree(d,root,&r,&parent,&children,&n));
    std::vector<Window> stack;
    for(unsigned i=0;i<n;++i)
        if(children[i]==base || children[i]==middle || children[i]==top) stack.push_back(children[i]);
    XFree(children);
    CHECK((stack==std::vector<Window>{base,middle,top}));
    XWindowAttributes geometry{};
    CHECK(XGetWindowAttributes(d,top,&geometry));
    CHECK(geometry.x==x && geometry.y==y && geometry.width==width && geometry.height==height);
}
struct Fixture {
    fs::path dir;
    pid_t child=-1;
    Fixture() {
        char name[]="/tmp/paperpeek-test-XXXXXX";
        auto path=mkdtemp(name);
        CHECK(path);
        dir=path;
        fs::create_directories(dir/"paperpeek");
    }
    fs::path config() const {return dir/"paperpeek"/"settings.ini";}
    void start(char* binary) {
        child=fork();
        if(child==0) {
            close(ConnectionNumber(d));
            setenv("XDG_CONFIG_HOME",dir.c_str(),1);
            setenv("XDG_SESSION_TYPE","x11",1);
            unsetenv("WAYLAND_DISPLAY");
            execl(binary,binary,nullptr);
            _exit(10);
        }
        CHECK(child>0);
        Atom selection=XInternAtom(d,"_PAPERPEEK_S0",False);
        CHECK(until([&]{return XGetSelectionOwner(d,selection)!=None;}));
    }
    bool shutdown() {
        int status{};
        kill(child,SIGTERM);
        if(!until([&]{return waitpid(child,&status,WNOHANG)==child;},120)) return false;
        child=-1;
        return WIFEXITED(status) && WEXITSTATUS(status)==0;
    }
    ~Fixture() {
        if(child>0) { kill(child,SIGKILL); waitpid(child,nullptr,0); }
        fs::remove(config());
        fs::remove(dir/"paperpeek");
        fs::remove(dir);
    }
};
void exercise(char* binary) {
    Fixture app;
    base=sample(green,"Back");
    middle=sample(blue,"Message");
    top=sample(red,"Document");
    field=XCreateSimpleWindow(d,top,120,395,420,56,0,0,0xabcdef);
    XSelectInput(d,field,KeyPressMask);
    XMapWindow(d,field);
    XSetInputFocus(d,field,RevertToParent,CurrentTime);
    point(px,py);
    CHECK(pixel()==red);
    app.start(binary);
    combo(true);
    CHECK(until([]{return pixel()==blue;}));
    CHECK(pixel(x+40,y+505)==red);
    checkFocus();
    XSetWindowBackground(d,middle,gold);
    XClearWindow(d,middle);
    XFlush(d);
    CHECK(until([]{return pixel()==gold;}));
    click(2);
    combo(false);
    std::this_thread::sleep_for(280ms);
    CHECK(pixel()==gold);
    checkFocus();
    key(XK_a,true);key(XK_a,false);
    XEvent e{};
    CHECK(until([&]{
        while(XCheckWindowEvent(d,field,KeyPressMask,&e)) {
            if(e.xkey.keycode==XKeysymToKeycode(d,XK_a)) return true;
        }
        return false;
    }));
    click(5);
    CHECK(until([]{return pixel()==green;}));
    click(4);
    CHECK(until([]{return pixel()==gold;}));
    key(XK_Escape,true);key(XK_Escape,false);
    CHECK(until([]{return pixel()==red;}));
    std::this_thread::sleep_for(260ms);
    checkFocus();
    combo(true);
    CHECK(until([]{return pixel()==gold;}));
    click(1);combo(false);
    CHECK(until([]{return pixel()==red;}));
    std::this_thread::sleep_for(250ms);
    CHECK(!XCheckMaskEvent(d,ButtonPressMask|ButtonReleaseMask,&e));
    // Common touchpad drivers report horizontal scrolling on buttons 6/7.
    combo(true);
    CHECK(until([]{return pixel()==gold;}));
    std::this_thread::sleep_for(130ms);
    click(6);
    click(6);
    combo(false);
    std::this_thread::sleep_for(450ms);
    CHECK(pixel()==gold);
    checkFocus();
    point(x+40,y+505);
    click(7);
    CHECK(until([&]{return XCheckWindowEvent(d,top,ButtonPressMask,&e) && e.xbutton.button==7;}));
    CHECK(pixel()==gold);
    point(px,py);
    click(7);
    CHECK(until([]{return pixel()==red;}));
    std::this_thread::sleep_for(260ms);
    checkFocus();
    for(int i=0;i<4;++i) {
        int cx=x+((i&1)?width-7:7), cy=y+((i&2)?height-7:7);
        point(cx,cy);
        combo(true);
        CHECK(until([&]{return pixel(cx,cy)==gold;}));
        button(1,true);
        point(x+width/2,y+height/2);
        int sx=x+((i&1)?width-168:168),sy=y+((i&2)?height-75:75);
        CHECK(until([&]{return pixel(sx,sy)==gold;}));
        // Shrink the curl to a different bounding box and grow it again.
        // A retained picture must not leave pixels from the larger fold.
        point(x+((i&1)?width-45:45),y+((i&2)?height-60:60));
        CHECK(until([&]{return pixel(sx,sy)==red && pixel(cx,cy)==gold;}));
        point(x+width/2,y+height/2);
        CHECK(until([&]{return pixel(sx,sy)==gold;}));
        checkFocus();
        button(1,false);
        combo(false);
        CHECK(until([&]{return pixel(cx,cy)==red;}));
        std::this_thread::sleep_for(250ms);
        checkFocus();
    }
    point(px,py);
    XGrabKey(d,XKeysymToKeycode(d,XK_j),ControlMask|Mod1Mask,root,False,GrabModeAsync,GrabModeAsync);
    XSync(d,False);
    std::ofstream(app.config())<<"hotkey=Ctrl+Alt+J\n";
    std::this_thread::sleep_for(120ms);
    combo(true);
    CHECK(until([]{return pixel()==gold;}));
    combo(false);
    std::this_thread::sleep_for(300ms);
    std::ofstream(app.config())<<"hotkey=Ctrl+Alt+K\n";
    std::this_thread::sleep_for(150ms);
    combo(true,XK_k);
    CHECK(until([]{return pixel()==gold;}));
    XUnmapWindow(d,middle); XSync(d,False);
    CHECK(until([]{return pixel()==red;}));
    combo(false,XK_k);
    checkFocus();
    XMapWindow(d,middle);
    XRaiseWindow(d,top);
    XSetInputFocus(d,field,RevertToParent,CurrentTime);
    XSync(d,False);
    std::ofstream(app.config())<<"hotkey=Ctrl+Alt+K\nexclude=message\n";
    std::this_thread::sleep_for(120ms);
    combo(true,XK_k);
    std::this_thread::sleep_for(220ms);
    CHECK(pixel()==red);
    combo(false,XK_k);
    CHECK(app.shutdown());
    std::ofstream(app.config())<<"hotkey=Ctrl+Alt+P\n";
    app.start(binary);
    combo(true);
    CHECK(until([]{return pixel()==gold;}));
    click(2);
    combo(false);
    std::this_thread::sleep_for(300ms);
    CHECK(pixel()==gold);
    checkFocus();
    CHECK(app.child>0 && kill(app.child,SIGKILL)==0);
    int status{};
    CHECK(waitpid(app.child,&status,0)==app.child);
    app.child=-1;
    CHECK(WIFSIGNALED(status) && WTERMSIG(status)==SIGKILL);
    CHECK(until([]{return pixel()==red;}));
    checkFocus();
    key(XK_b,true);key(XK_b,false);
    CHECK(until([&]{
        while(XCheckWindowEvent(d,field,KeyPressMask,&e)) {
            if(e.xkey.keycode==XKeysymToKeycode(d,XK_b)) return true;
        }
        return false;
    }));
    app.start(binary);
    CHECK(app.shutdown());
}
} // namespace
int main(int argc,char** argv) {
    if(argc!=2 || !getenv("PAPERPEEK_TEST_DISPLAY") ||
       std::string(getenv("PAPERPEEK_TEST_DISPLAY"))!="isolated") return 2;
    d=XOpenDisplay(nullptr);
    if(!d) return 3;
    root=DefaultRootWindow(d);
    int result=0;
    try {exercise(argv[1]);}
    catch(const std::exception& e) { std::cerr<<e.what()<<"\n"; result=1; }
    XCloseDisplay(d);
    return result;
}
