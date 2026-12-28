#include "check.hpp"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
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
constexpr int width=750,height=540;
int x=260,y=170,px=x+390,py=y+72;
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
void checkNoButtons(const char* step) {
    XEvent event{};
    XSync(d,False);
    bool leaked=false;
    while(XCheckMaskEvent(d,ButtonPressMask|ButtonReleaseMask,&event)) {
        const auto& b=event.xbutton;
        std::cerr<<step<<": button "<<b.button<<((b.type==ButtonPress)?" down":" up")
                 <<" on "<<(b.window==top?"front":b.window==middle?"middle":"back")
                 <<" at "<<b.x_root<<","<<b.y_root<<", state="<<b.state<<"\n";
        leaked=true;
    }
    CHECK(!leaked);
}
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
std::vector<Window> rootWindows() {
    Window r{},parent{},*children{};
    unsigned count{};
    CHECK(XQueryTree(d,root,&r,&parent,&children,&count) && children && count>=3);
    std::vector<Window> ids(children,children+count);
    XFree(children);
    return ids;
}
std::vector<char> testPixels() {
    // Only the synthetic document on the isolated Xvfb display. Keep the
    // reference in memory so we can check every pixel after each restore.
    XImage* image=XGetImage(d,root,x,y,width,height,AllPlanes,ZPixmap);
    CHECK(image);
    std::vector<char> data(image->data,image->data+image->bytes_per_line*height);
    XDestroyImage(image);
    return data;
}
long residentKiB(pid_t child) {
    std::ifstream statm("/proc/"+std::to_string(child)+"/statm");
    long pages{},resident{};
    CHECK(statm>>pages>>resident);
    return resident*sysconf(_SC_PAGESIZE)/1024;
}
long cpuTicks(pid_t child) {
    std::ifstream stat("/proc/"+std::to_string(child)+"/stat");
    std::string line;
    CHECK(std::getline(stat,line));
    std::istringstream fields(line.substr(line.rfind(')')+1));
    std::string ignored;
    for(int i=3;i<=13;++i) CHECK(fields>>ignored);
    long user{},system{};
    CHECK(fields>>user>>system);
    return user+system;
}
void repeat(Fixture& app) {
    const auto windows=rootWindows();
    const auto reference=testPixels();
    XEvent event{};
    for(int i=0;i<500;++i) {
        const int mode=i%5,corner=(i/5)%4;
        int cx=mode==1 ? x+((corner&1)?width-7:7) : px;
        int cy=mode==1 ? y+((corner&2)?height-7:7) : py;
        point(cx,cy);
        combo(true);
        CHECK(until([&]{return pixel(cx,cy)==blue;}));
        if(mode==1) {
            button(1,true);
            point(x+width/2,y+height/2);
            int sx=x+((corner&1)?width-168:168),sy=y+((corner&2)?height-75:75);
            CHECK(until([&]{return pixel(sx,sy)==blue;}));
            button(1,false);
        }
        if(mode>=2) click(mode==4?6:2);
        combo(false);
        if(mode>=2) {
            std::this_thread::sleep_for(240ms);
            CHECK(pixel()==blue);
            checkFocus();
            key(XK_a,true);key(XK_a,false);
            CHECK(until([&]{
                while(XCheckWindowEvent(d,field,KeyPressMask,&event))
                    if(event.xkey.keycode==XKeysymToKeycode(d,XK_a)) return true;
                return false;
            }));
            if(mode==3) {
                click(5);
                CHECK(until([]{return pixel()==green;}));
                click(4);
                CHECK(until([]{return pixel()==blue;}));
                click(1);
            } else {key(XK_Escape,true);key(XK_Escape,false);}
        }
        CHECK(until([&]{return rootWindows()==windows;}));
        checkFocus();
        CHECK(testPixels()==reference);
        CHECK(!XCheckMaskEvent(d,ButtonPressMask|ButtonReleaseMask,&event));
        if(i==0 || (i+1)%50==0)
            std::cout<<"cycles="<<i+1<<" rssKiB="<<residentKiB(app.child)<<std::endl;
    }
    const long initial=cpuTicks(app.child);
    const auto start=std::chrono::steady_clock::now();
    std::this_thread::sleep_for(60s);
    const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    const long used=cpuTicks(app.child)-initial;
    CHECK(used>=0 && rootWindows()==windows && testPixels()==reference);
    checkFocus();
    std::cout<<"idleSeconds="<<seconds<<" ticks="<<used<<" ticksPerSecond="<<sysconf(_SC_CLK_TCK)
             <<" rssKiB="<<residentKiB(app.child)<<std::endl;
    CHECK(app.shutdown());
}
void exercise(char* binary,bool stress,int dpi) {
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
    if(stress) {repeat(app);return;}
    combo(true);
    CHECK(until([]{return pixel()==blue;}));
    if(dpi) {
        // The two seams pass through the pointer in the spanning cases.
        // Require live content on both sides and verify the DPI-dependent
        // offset of the crease on the uncomposited Xvfb display.
        std::this_thread::sleep_for(220ms);
        for(int dx:{-14,14}) for(int dy:{-14,14}) CHECK(pixel(px+dx,py+dy)==blue);
        const int offset=dpi==96 ? 59 : dpi==120 ? 74 : 88;
        // Shadow darkens the blue source before the opaque grey paper.
        const auto before=pixel(px,py+offset-2),after=pixel(px,py+offset+2);
        std::cout<<"DPI="<<dpi<<" offset="<<offset<<" shaded source="<<std::hex<<before
                 <<" paper="<<after<<std::dec<<std::endl;
        CHECK((before&255)>((before>>16)&255)+50);
        CHECK((after>>16)>=130 && (after&255)>=130);
    }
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
    checkNoButtons("pin");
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
    checkNoButtons("deeper");
    click(4);
    CHECK(until([]{return pixel()==gold;}));
    checkNoButtons("back");
    key(XK_Escape,true);key(XK_Escape,false);
    CHECK(until([]{return pixel()==red;}));
    std::this_thread::sleep_for(260ms);
    checkFocus();
    combo(true);
    CHECK(until([]{return pixel()==gold;}));
    click(1);combo(false);
    CHECK(until([]{return pixel()==red;}));
    std::this_thread::sleep_for(250ms);
    checkNoButtons("dismiss");
    // Hold a button across a change in input routing. No target should
    // receive either half of the pair, even a release after close.
    combo(true);
    CHECK(until([]{return pixel()==gold;}));
    button(2,true);
    combo(false);
    std::this_thread::sleep_for(300ms);
    CHECK(pixel()==gold);
    point(x+40,y+505);
    button(2,false);
    checkNoButtons("middle release outside after pin");
    point(px,py);
    button(5,true);
    CHECK(until([]{return pixel()==green;}));
    point(x+40,y+505);
    button(5,false);
    checkNoButtons("wheel release after replacing the surface");
    point(px,py);
    click(4);
    CHECK(until([]{return pixel()==gold;}));
    checkNoButtons("wheel back");
    button(1,true);
    std::this_thread::sleep_for(400ms);
    CHECK(pixel()==red);
    checkNoButtons("long click pressed");
    button(1,false);
    checkNoButtons("long click released");
    checkFocus();
    // The pointer is returned to ordinary applications after the release.
    auto canGrab=[] {
        if(XGrabPointer(d,root,False,ButtonPressMask,GrabModeAsync,GrabModeAsync,
                        None,None,CurrentTime)!=GrabSuccess) return false;
        XUngrabPointer(d,CurrentTime);
        XSync(d,False);
        return true;
    };
    CHECK(until(canGrab));
    // An ordinary click after the intercepted one must work normally.
    click(1);
    CHECK(until([&]{return XCheckWindowEvent(d,top,ButtonPressMask,&e) && e.xbutton.button==1;}));
    CHECK(until([&]{return XCheckWindowEvent(d,top,ButtonReleaseMask,&e) && e.xbutton.button==1;}));
    checkNoButtons("ordinary click delivered exactly once");
    for(int b:{1,3}) {
        point(x+10,y+10);
        combo(true);
        CHECK(until([]{return pixel(x+10,y+10)==gold;}));
        button(b,true);
        if(b==1) {
            point(x+width/2,y+height/2);
            CHECK(until([]{return pixel(x+168,y+75)==gold;}));
        }
        combo(false);
        std::this_thread::sleep_for(400ms);
        CHECK(pixel(x+10,y+10)==red);
        button(b,false);
        checkNoButtons("button release after shortcut release");
        CHECK(until(canGrab));
        checkFocus();
    }
    point(px,py);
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
    const bool stress=argc==3 && std::string(argv[2])=="--repeat";
    const bool layout=argc==5 && std::string(argv[2])=="--layout";
    if((argc!=2 && !stress && !layout) || !getenv("PAPERPEEK_TEST_DISPLAY") ||
       std::string(getenv("PAPERPEEK_TEST_DISPLAY"))!="isolated") return 2;
    d=XOpenDisplay(nullptr);
    if(!d) return 3;
    root=DefaultRootWindow(d);
    int result=0;
    try {
        int dpi=0;
        if(layout) {
            const std::string position=argv[3];
            if(position=="right") x+=1920;
            else if(position=="across") x=1920-390;
            else if(position=="stacked") y=1080-72;
            else CHECK(position=="left");
            px=x+390;py=y+72;
            CHECK(DisplayWidth(d,0)>=x+width && DisplayHeight(d,0)>=y+height);
            dpi=std::stoi(argv[4]);
            CHECK(dpi==96 || dpi==120 || dpi==144);
            const char* actual=XGetDefault(d,"Xft","dpi");
            CHECK(actual && std::stoi(actual)==dpi);
        }
        exercise(argv[1],stress,dpi);
    }
    catch(const std::exception& e) { std::cerr<<e.what()<<"\n"; result=1; }
    XCloseDisplay(d);
    return result;
}
