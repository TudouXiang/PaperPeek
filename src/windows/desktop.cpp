#include "desktop.hpp"
#include <atomic>

namespace peek::win {
namespace {
Rect toRect(const RECT& r) {
    return {int(r.left),int(r.top),int(r.right-r.left),int(r.bottom-r.top)};
}
DWORD process(HWND w) {
    DWORD pid{};
    GetWindowThreadProcessId(w,&pid);
    return pid;
}
LRESULT CALLBACK surfaceProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch(msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr,IDC_ARROW)); return TRUE;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
HWND surface(Rect rect, bool layered) {
    static const auto atom=[] {
        WNDCLASSW wc{};
        wc.lpfnWndProc=surfaceProc;
        wc.lpszClassName=L"PaperPeek.Surface";
        wc.hInstance=GetModuleHandleW(nullptr);
        return RegisterClassW(&wc);
    }();
    if(!atom) return nullptr;
    const DWORD style=WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST|
                      (layered ? WS_EX_LAYERED : 0);
    HWND w=CreateWindowExW(style,MAKEINTATOM(atom),L"",WS_POPUP,
                         rect.x,rect.y,rect.w,rect.h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(w) {
        // Disable system animations and rounded corners on our cut-out only.
        BOOL yes=TRUE;
        DwmSetWindowAttribute(w,DWMWA_TRANSITIONS_FORCEDISABLED,&yes,sizeof(yes));
        const DWORD square=1;
        DwmSetWindowAttribute(w,33,&square,sizeof(square));
    }
    return w;
}
void showQuietly(HWND w) {
    if(!IsWindowVisible(w)) {
        SetWindowPos(w,HWND_TOPMOST,0,0,0,0,
            SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_SHOWWINDOW|SWP_NOOWNERZORDER);
    }
}

// Rows are independent. Let the Windows worker pool help with large curls,
// and keep the UI thread working on a share of the buffer as well.
void render(const Fold& fold,Rect band,uint32_t* bits,int stride) {
    struct Job {
        const Fold& f;
        const Rect band;
        uint32_t* bits;
        int stride;
        std::atomic<int> row{0};
        void paintRows() {
            for(;;) {
                int offset=row.fetch_add(32,std::memory_order_relaxed);
                if(offset>=band.h) break;
                Rect part{band.x,band.y+offset,band.w,std::min(32,band.h-offset)};
                f.raster(part,bits+offset*stride,stride);
            }
        }
        static void CALLBACK work(PTP_CALLBACK_INSTANCE,void* context,PTP_WORK) {
            static_cast<Job*>(context)->paintRows();
        }
    };
    const unsigned threads=std::min(6u,unsigned(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
    if(threads<2 || band.w*band.h<145000 || band.h<65) {
        fold.raster(band,bits,stride);
        return;
    }
    Job job{fold,band,bits,stride};
    auto work=CreateThreadpoolWork(Job::work,&job,nullptr);
    if(!work) {fold.raster(band,bits,stride);return;}
    for(unsigned i=1;i<threads;++i) SubmitThreadpoolWork(work);
    job.paintRows();
    WaitForThreadpoolWorkCallbacks(work,FALSE);
    CloseThreadpoolWork(work);
}
} // namespace

unsigned virtualKey(const Chord& c) {
    if(c.key.empty()) return 0;
    if(c.key.size()==1) return unsigned(c.key.front());
    return VK_F1-1+std::stoi(c.key.substr(1));
}
Shortcut::~Shortcut() {
    if(id_) UnregisterHotKey(window_,id_);
}
bool Shortcut::apply(const Chord& requested) {
    if(id_ && requested==chord_) return true;
    const UINT mods=MOD_NOREPEAT | (requested.alt?MOD_ALT:0) |
                    (requested.ctrl?MOD_CONTROL:0) | (requested.shift?MOD_SHIFT:0);
    int next=id_==1?2:1;
    if(!RegisterHotKey(window_,next,mods,virtualKey(requested))) return false;
    if(id_) UnregisterHotKey(window_,id_);
    id_=next;
    chord_=requested;
    return true;
}

Rect bounds(HWND w) {
    RECT r{};
    if(FAILED(DwmGetWindowAttribute(w,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r))) &&
       !GetWindowRect(w,&r)) return {};
    return toRect(r);
}

bool allowed(HWND w) {
    if(!IsWindow(w) || !IsWindowVisible(w) || IsIconic(w)) return false;
    DWORD cloaked=0,affinity=0;
    if(FAILED(DwmGetWindowAttribute(w,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) || cloaked)
        return false;
    return GetWindowDisplayAffinity(w,&affinity) && affinity==WDA_NONE;
}

bool Overlay::open(HWND front, HWND source, Rect area) {
    close();
    if(!front || front==source || !allowed(front) || !allowed(source)) return false;
    front_=front;
    source_=source;
    frontBounds_=bounds(front);
    sourceBounds_=bounds(source);
    frontPid_=process(front);
    sourcePid_=process(source);
    overlap_=intersect(intersect(area,frontBounds_),sourceBounds_);
    if(overlap_.empty()) return false;
    view_=surface(overlap_,false);
    page_=surface(area,true);
    auto fail=[this]{close();return false;};
    HTHUMBNAIL first{};
    if(!view_ || !page_ || FAILED(DwmRegisterThumbnail(view_,source,&first))) return fail();
    thumbs_.push_back(first);
    auto& size=sourceSize_;
    if(FAILED(DwmQueryThumbnailSourceSize(first,&size)) || size.cx<=0 || size.cy<=0) return fail();

    // Some window styles include the invisible resize border in the thumbnail.
    // Select the corresponding source origin before clipping in physical pixels.
    RECT raw{};
    if(!GetWindowRect(source,&raw)) return fail();
    Rect frame=sourceBounds_, outer=toRect(raw);
    if(std::abs(outer.w-size.cx)+std::abs(outer.h-size.cy) <
       std::abs(frame.w-size.cx)+std::abs(frame.h-size.cy)) frame=outer;
    frame_=frame;
    mem_=CreateCompatibleDC(nullptr);
    if(!mem_) return fail();
    return valid();
}

bool Overlay::valid() const {
    return !thumbs_.empty() && allowed(front_) && allowed(source_) && process(front_)==frontPid_ &&
           process(source_)==sourcePid_ && frontBounds_==bounds(front_) && sourceBounds_==bounds(source_);
}

bool Overlay::hit(Point p,const Fold& fold) const {
    return (overlap_.contains(p) && fold.revealed(p)) || (fold.ink(p)>>24)!=0;
}

bool Overlay::paint(const Fold& fold) {
    if(thumbs_.empty()) return false;
    auto tiles=fold.tiles(overlap_);
    while(thumbs_.size()<tiles.size()) {
        HTHUMBNAIL thumb{};
        if(FAILED(DwmRegisterThumbnail(view_,source_,&thumb))) return false;
        thumbs_.push_back(thumb);
    }
    auto x=[&](int i){ return LONG(std::lround(double(i-frame_.x)*sourceSize_.cx/frame_.w)); };
    auto y=[&](int i){ return LONG(std::lround(double(i-frame_.y)*sourceSize_.cy/frame_.h)); };
    for(size_t i=0;i<std::max(visibleCount_,tiles.size());++i) {
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags=DWM_TNP_VISIBLE;
        if(i<tiles.size()) {
            Rect t=tiles[i];
            props.dwFlags|=DWM_TNP_RECTDESTINATION|DWM_TNP_RECTSOURCE|DWM_TNP_OPACITY|
                           DWM_TNP_SOURCECLIENTAREAONLY;
            props.rcDestination={t.x-overlap_.x,t.y-overlap_.y,
                                 t.right()-overlap_.x,t.bottom()-overlap_.y};
            props.rcSource={x(t.x),y(t.y),x(t.right()),y(t.bottom())};
            props.opacity=255;
            props.fVisible=TRUE;
        }
        if(FAILED(DwmUpdateThumbnailProperties(thumbs_[i],&props))) return false;
    }
    visibleCount_=tiles.size();
    if(!tiles.empty()) {
        auto region=CreateRectRgn(0,0,0,0);
        if(!region) return false;
        for(Rect t:tiles) {
            auto strip=CreateRectRgn(t.x-overlap_.x,t.y-overlap_.y,
                                     t.right()-overlap_.x,t.bottom()-overlap_.y);
            int ok=strip ? CombineRgn(region,region,strip,RGN_OR) : ERROR;
            if(strip) DeleteObject(strip);
            if(ok==ERROR) { DeleteObject(region); return false; }
        }
        if(!SetWindowRgn(view_,region,TRUE)) {
            DeleteObject(region);
            return false;
        }
        if(!IsWindowVisible(view_)) {
            showQuietly(view_);
            if(IsWindowVisible(page_)) SetWindowPos(page_,HWND_TOPMOST,0,0,0,0,
                SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOOWNERZORDER);
        }
    } else ShowWindow(view_,SW_HIDE);
    return paintPage(fold);
}

bool Overlay::paintPage(const Fold& fold) {
    Rect band=fold.band();
    if(band.empty()) {
        ShowWindow(page_,SW_HIDE);
        return true;
    }
    if(band.w>stride_ || band.h>height_) {
        int width=std::max((band.w+63)&~63,stride_);
        int height=std::max((band.h+63)&~63,height_);
        if(int64_t(width)*height>32*1024*1024) return false;
        freeBitmap();
        BITMAPINFO info{};
        auto& h=info.bmiHeader;
        h.biSize=sizeof(h);
        h.biWidth=width;
        h.biHeight=-height;
        h.biPlanes=1;
        h.biBitCount=32;
        h.biCompression=BI_RGB;
        void* data=nullptr;
        bmp_=CreateDIBSection(mem_,&info,DIB_RGB_COLORS,&data,nullptr,0);
        if(!bmp_ || !data) return false;
        bits_=static_cast<uint32_t*>(data);
        original_=SelectObject(mem_,bmp_);
        if(!original_) return false;
        stride_=width;
        height_=height;
    }
    render(fold,band,bits_,stride_);
    POINT at{band.x,band.y}, zero{};
    SIZE size{band.w,band.h};
    BLENDFUNCTION alpha{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    if(!UpdateLayeredWindow(page_,nullptr,&at,&size,mem_,&zero,0,&alpha,ULW_ALPHA)) return false;
    showQuietly(page_);
    return true;
}
void Overlay::freeBitmap() {
    if(original_) SelectObject(mem_,original_);
    if(bmp_) DeleteObject(bmp_);
    original_=nullptr;
    bmp_=nullptr;
    bits_=nullptr;
    stride_=height_=0;
}
void Overlay::close() {
    for(auto thumb:thumbs_) DwmUnregisterThumbnail(thumb);
    thumbs_.clear();
    visibleCount_=0;
    if(page_) DestroyWindow(page_);
    if(view_) DestroyWindow(view_);
    page_=view_=front_=source_=nullptr;
    freeBitmap();
    if(mem_) DeleteDC(mem_);
    mem_=nullptr;
}
} // namespace peek::win
