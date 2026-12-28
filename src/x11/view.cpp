#include "view.hpp"
#include <X11/Xutil.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/shape.h>

namespace peek::x11 {

int lastError=0;
bool sync(Display* d) {
    XSync(d,False);
    return std::exchange(lastError,0)==0;
}
Rect bounds(Display* d,Window w) {
    XWindowAttributes a{};
    int x=0,y=0;
    Window child{};
    if(w==None || !XGetWindowAttributes(d,w,&a) || a.map_state!=IsViewable ||
       a.c_class!=InputOutput ||
       !XTranslateCoordinates(d,w,DefaultRootWindow(d),0,0,&x,&y,&child)) return {};
    return {x,y,a.width,a.height};
}

View::View(Display* display):d_(display),root_(DefaultRootWindow(display)) {}

bool View::mapSource() {
    XWindowAttributes a{};
    if(!XGetWindowAttributes(d_,source_,&a)) return false;
    auto format=XRenderFindVisualFormat(d_,a.visual);
    if(!format) return false;
    // With a compositor the backing pixmap may exist already. Otherwise ask
    // XComposite for automatic redirection and undo our request at close.
    stream_=XCompositeNameWindowPixmap(d_,source_);
    if(!sync(d_)) {
        stream_=None;
        XCompositeRedirectWindow(d_,source_,CompositeRedirectAutomatic);
        if(!sync(d_)) return false;
        redirected_=true;
        stream_=XCompositeNameWindowPixmap(d_,source_);
        if(!sync(d_)) {stream_=None;return false;}
    }
    live_=XRenderCreatePicture(d_,stream_,format,0,nullptr);
    return sync(d_);
}

bool View::open(Window front,Window source) {
    close();
    front_=front;
    source_=source;
    area_=bounds(d_,front);
    under_=bounds(d_,source);
    clip_=intersect(area_,under_);
    if(clip_.empty() || area_.w>32767 || area_.h>32767 ||
       int64_t(area_.w)*area_.h>32*1024*1024 || !mapSource()) {
        close();
        return false;
    }

    int screen=DefaultScreen(d_);
    Visual* visual=DefaultVisual(d_,screen);
    int depth=DefaultDepth(d_,screen);
    std::string atom="_NET_WM_CM_S"+std::to_string(screen);
    auto compositor=XGetSelectionOwner(d_,XInternAtom(d_,atom.c_str(),False));
    XVisualInfo info{};
    if(compositor!=None && XMatchVisualInfo(d_,screen,32,TrueColor,&info)) {
        auto fmt=XRenderFindVisualFormat(d_,info.visual);
        if(fmt && fmt->direct.alphaMask) {
            argb_=true;
            visual=info.visual;
            depth=32;
        }
    }
    XSetWindowAttributes flags{};
    flags.override_redirect=True;
    flags.background_pixel=0;
    flags.border_pixel=0;
    flags.event_mask=ExposureMask|ButtonPressMask|ButtonReleaseMask|PointerMotionMask;
    flags.colormap=map_=XCreateColormap(d_,root_,visual,AllocNone);
    window_=XCreateWindow(d_,root_,area_.x,area_.y,area_.w,area_.h,0,depth,InputOutput,visual,
        CWColormap|CWOverrideRedirect|CWBackPixel|CWBorderPixel|CWEventMask,&flags);
    XWMHints hints{};
    hints.flags=InputHint;
    hints.input=False;
    XSetWMHints(d_,window_,&hints);
    XStoreName(d_,window_,"PaperPeek");
    XClassHint kind{const_cast<char*>("paperpeek"),const_cast<char*>("PaperPeek")};
    XSetClassHint(d_,window_,&kind);
    gc_=XCreateGC(d_,window_,0,nullptr);
    XSetGraphicsExposures(d_,gc_,False);
    frame_=XCreatePixmap(d_,root_,area_.w,area_.h,depth);
    auto format=XRenderFindVisualFormat(d_,visual);
    if(!format) {close();return false;}
    back_=XRenderCreatePicture(d_,frame_,format,0,nullptr);
    if(!sync(d_)) {close();return false;}
    return true;
}

bool View::valid() const {
    return window_ && bounds(d_,front_)==area_ && bounds(d_,source_)==under_;
}
void View::clearPage() {
    if(paper_) XRenderFreePicture(d_,paper_);
    if(page_) XFreePixmap(d_,page_);
    page_=paper_=None;
}
bool View::upload(const Fold& fold) {
    std::vector<XRectangle> mask;
    mask.reserve(size_t(area_.h)*2);
    auto span=[&](int x,int y,int right) {
        if(right<=x) return;
        mask.push_back({short(x-area_.x),short(y-area_.y),static_cast<unsigned short>(right-x),1});
    };
    for(int y=clip_.y; y<clip_.bottom(); ++y) {
        auto [l,r]=fold.span(clip_,y);
        span(l,y,r);
    }
    reveal_=mask;

    clearPage();
    pageRect_=fold.band();
    Rect b=pageRect_;
    if(!b.empty()) {
        std::vector<uint32_t> pixels(size_t(b.w)*b.h);
        fold.raster(b,pixels.data(),b.w);
        // On a desktop without a compositing manager only the fully opaque
        // backside and the revealed area can be included in the window shape.
        for(int y=0;y<b.h;y++) {
            auto row=pixels.data()+size_t(y)*b.w;
            int start=-1;
            for(int x=0;x<b.w;x++) {
                bool visible=(row[x]>>24)>=(argb_?1u:255u);
                if(visible && start<0) start=x;
                if(!visible && start>=0) {span(b.x+start,b.y+y,b.x+x);start=-1;}
            }
            if(start>=0) span(b.x+start,b.y+y,b.right());
        }
        auto format=XRenderFindStandardFormat(d_,PictStandardARGB32);
        if(!format) return false;
        page_=XCreatePixmap(d_,root_,b.w,b.h,32);
        auto image=XCreateImage(d_,DefaultVisual(d_,DefaultScreen(d_)),32,ZPixmap,0,
                                reinterpret_cast<char*>(pixels.data()),b.w,b.h,32,b.w*4);
        if(!image) return false;
        auto gc=XCreateGC(d_,page_,0,nullptr);
        XPutImage(d_,page_,gc,image,0,0,0,0,b.w,b.h);
        XFreeGC(d_,gc);
        image->data=nullptr;
        XDestroyImage(image);
        paper_=XRenderCreatePicture(d_,page_,format,0,nullptr);
    }
    if(mask.empty()) {
        if(mapped_) XUnmapWindow(d_,window_);
        mapped_=false;
        return true;
    }
    XShapeCombineRectangles(d_,window_,ShapeBounding,0,0,mask.data(),int(mask.size()),ShapeSet,Unsorted);
    if(!mapped_) { XMapRaised(d_,window_);mapped_=true; }
    return true;
}

bool View::paint(const Fold& fold) {
    if(!window_ || !upload(fold)) return false;
    return refresh();
}

bool View::refresh() {
    if(!window_ || !mapped_) return true;
    XRenderColor clear{};
    XRenderFillRectangle(d_,PictOpSrc,back_,&clear,0,0,area_.w,area_.h);
    if(!reveal_.empty()) {
        XRenderSetPictureClipRectangles(d_,back_,0,0,reveal_.data(),int(reveal_.size()));
        XRenderComposite(d_,PictOpSrc,live_,None,back_,clip_.x-under_.x,clip_.y-under_.y,0,0,
                         clip_.x-area_.x,clip_.y-area_.y,clip_.w,clip_.h);
        XRenderPictureAttributes attrs{};
        attrs.clip_mask=None;
        XRenderChangePicture(d_,back_,CPClipMask,&attrs);
    }
    if(paper_) XRenderComposite(d_,PictOpOver,paper_,None,back_,0,0,0,0,pageRect_.x-area_.x,
                                pageRect_.y-area_.y,pageRect_.w,pageRect_.h);
    XCopyArea(d_,frame_,window_,gc_,0,0,area_.w,area_.h,0,0);
    XFlush(d_);
    return !lastError;
}
void View::close() {
    reveal_.clear();
    clearPage();
    if(window_) XDestroyWindow(d_,window_);
    if(live_) XRenderFreePicture(d_,live_);
    if(stream_) XFreePixmap(d_,stream_);
    if(redirected_) XCompositeUnredirectWindow(d_,source_,CompositeRedirectAutomatic);
    if(back_) XRenderFreePicture(d_,back_);
    if(frame_) XFreePixmap(d_,frame_);
    if(gc_) XFreeGC(d_,gc_);
    if(map_) XFreeColormap(d_,map_);
    gc_=nullptr;
    frame_=map_=live_=back_=window_=stream_=front_=source_=None;
    mapped_=redirected_=argb_=false;
    sync(d_);
}
} // namespace peek::x11
