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
    case WM_ERASEBKGND: {
        // Real gaps between windows must not show the document being lifted.
        RECT r{};
        GetClientRect(h,&r);
        FillRect(reinterpret_cast<HDC>(wp),&r,GetSysColorBrush(COLOR_BACKGROUND));
        return 1;
    }
    case WM_SETCURSOR: {
        auto cursor=reinterpret_cast<HCURSOR>(GetWindowLongPtrW(h,GWLP_USERDATA));
        SetCursor(cursor?cursor:LoadCursorW(nullptr,IDC_ARROW));
        return TRUE;
    }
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

// Only worker threads touch the page bitmap while the UI thread updates
// thumbnails. Always join them before upload or teardown, even on failure.
class PageJob {
public:
    PageJob(const Fold& fold,Rect band,uint32_t* bits,int stride)
        :fold_(fold),band_(band),bits_(bits),stride_(stride) {
        if(band.w*band.h<145000 || band.h<65) return;
        static const unsigned threads=std::min(6u,unsigned(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
        if(threads<2) return;
        work_=CreateThreadpoolWork(work,this,nullptr);
        if(work_) for(unsigned i=1;i<threads;++i) SubmitThreadpoolWork(work_);
    }
    ~PageJob() {
        if(work_) {
            WaitForThreadpoolWorkCallbacks(work_,FALSE);
            CloseThreadpoolWork(work_);
        }
    }
    PageJob(const PageJob&)=delete;
    void paintRows() {
        if(!work_) {fold_.raster(band_,bits_,stride_);return;}
        for(;;) {
            int offset=row_.fetch_add(32,std::memory_order_relaxed);
            if(offset>=band_.h) break;
            Rect part{band_.x,band_.y+offset,band_.w,std::min(32,band_.h-offset)};
            fold_.raster(part,bits_+offset*stride_,stride_);
        }
    }
private:
    static void CALLBACK work(PTP_CALLBACK_INSTANCE,void* context,PTP_WORK) {
        static_cast<PageJob*>(context)->paintRows();
    }
    const Fold fold_;
    Rect band_;
    uint32_t* bits_;
    int stride_;
    std::atomic<int> row_{0};
    PTP_WORK work_{};
};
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
    Surface layer{reinterpret_cast<uintptr_t>(source),bounds(source),false};
    return open(front,{{layer,intersect(area,layer.bounds)}},area);
}

bool Overlay::open(HWND front,const std::vector<Piece>& pieces,Rect area) {
    close();
    if(!front || pieces.empty() || !allowed(front)) return false;
    front_=front;
    frontBounds_=bounds(front);
    frontPid_=process(front);
    area_=intersect(area,frontBounds_);
    if(area_.empty()) return false;
    view_=surface(area_,false);
    page_=surface(area_,true);
    auto fail=[this]{close();return false;};
    if(!view_ || !page_) return fail();
    for(const auto& piece:pieces) {
        auto w=reinterpret_cast<HWND>(piece.source.id);
        if(piece.source.blocked || !w || w==front || piece.bounds.empty()) return fail();
        // compose() groups all visible pieces of a single window together.
        if(sources_.empty() || sources_.back().hwnd!=w) {
            if(!allowed(w)) return fail();
            auto& src=sources_.emplace_back();
            src.hwnd=w;
            src.bounds=src.frame=piece.source.bounds;
            src.pid=process(w);
            HTHUMBNAIL thumb{};
            if(FAILED(DwmRegisterThumbnail(view_,w,&thumb))) return fail();
            src.thumbs.push_back(thumb);
            auto& size=src.size;
            if(FAILED(DwmQueryThumbnailSourceSize(thumb,&size)) || size.cx<=0 || size.cy<=0) return fail();
            // Some styles include invisible resize borders in the thumbnail.
            RECT raw{};
            if(!GetWindowRect(w,&raw)) return fail();
            auto outer=toRect(raw);
            if(std::abs(outer.w-size.cx)+std::abs(outer.h-size.cy) <
               std::abs(src.frame.w-size.cx)+std::abs(src.frame.h-size.cy)) src.frame=outer;
        }
        auto& src=sources_.back();
        if(intersect(src.bounds,piece.bounds)!=piece.bounds || intersect(area_,piece.bounds)!=piece.bounds)
            return fail();
        src.parts.push_back(piece.bounds);
    }
    mem_=CreateCompatibleDC(nullptr);
    if(!mem_) return fail();
    return valid() || fail();
}

bool Overlay::valid() const {
    if(sources_.empty() || !allowed(front_) || process(front_)!=frontPid_ || frontBounds_!=bounds(front_))
        return false;
    for(const auto& s:sources_)
        if(!allowed(s.hwnd) || process(s.hwnd)!=s.pid || s.bounds!=bounds(s.hwnd)) return false;
    return true;
}

bool Overlay::hit(Point p,const Fold& fold) const {
    return fold.revealed(p) || (fold.ink(p)>>24)!=0;
}

bool Overlay::update(Source& src,const std::vector<Rect>& strips) {
    auto& tiles=src.tiles;
    tiles.clear();
    for(auto part:src.parts) for(auto strip:strips) {
        auto t=intersect(part,strip);
        if(!t.empty()) tiles.push_back(t);
    }
    while(src.thumbs.size()<tiles.size()) {
        HTHUMBNAIL thumb{};
        if(FAILED(DwmRegisterThumbnail(view_,src.hwnd,&thumb))) return false;
        src.thumbs.push_back(thumb);
    }
    auto x=[&](int i){ return LONG(std::lround(double(i-src.frame.x)*src.size.cx/src.frame.w)); };
    auto y=[&](int i){ return LONG(std::lround(double(i-src.frame.y)*src.size.cy/src.frame.h)); };
    for(size_t i=0;i<std::max(src.previous.size(),tiles.size());++i) {
        if(i<tiles.size() && i<src.previous.size() && tiles[i]==src.previous[i]) continue;
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags=DWM_TNP_VISIBLE;
        if(i<tiles.size()) {
            Rect t=tiles[i];
            props.dwFlags|=DWM_TNP_RECTDESTINATION|DWM_TNP_RECTSOURCE|DWM_TNP_OPACITY|
                           DWM_TNP_SOURCECLIENTAREAONLY;
            props.rcDestination={t.x-area_.x,t.y-area_.y,t.right()-area_.x,t.bottom()-area_.y};
            props.rcSource={x(t.x),y(t.y),x(t.right()),y(t.bottom())};
            props.opacity=255;
            props.fVisible=TRUE;
        }
        if(FAILED(DwmUpdateThumbnailProperties(src.thumbs[i],&props))) return false;
    }
    src.previous.swap(tiles);
    return true;
}

bool Overlay::paint(const Fold& fold,bool pinned) {
    if(sources_.empty()) return false;
    static const auto vertical=LoadCursorW(nullptr,IDC_SIZENS);
    static const auto horizontal=LoadCursorW(nullptr,IDC_SIZEWE);
    static const auto arrow=LoadCursorW(nullptr,IDC_ARROW);
    auto cursor=std::abs(fold.normal.x)>std::abs(fold.normal.y)?horizontal:vertical;
    auto setCursor=[](HWND w,HCURSOR& current,HCURSOR next) {
        if(current==next) return;
        SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(next));
        current=next;
    };
    setCursor(page_,pageCursor_,cursor);
    setCursor(view_,viewCursor_,pinned?arrow:cursor);
    const Rect band=fold.band();
    if(band.empty()) {
        ShowWindow(page_,SW_HIDE);
        return updateView(fold);
    }
    if(!preparePage(band)) return false;
    {
        PageJob job(fold,band,bits_,stride_);
        if(!updateView(fold)) return false;
        job.paintRows();
    }
    return showPage(band);
}

bool Overlay::updateView(const Fold& fold) {
    auto tiles=fold.tiles(area_);
    if(tiles==region_) return true;
    for(auto& src:sources_) if(!update(src,tiles)) return false;
    if(!tiles.empty()) {
        auto region=CreateRectRgn(0,0,0,0);
        if(!region) return false;
        for(Rect t:tiles) {
            auto strip=CreateRectRgn(t.x-area_.x,t.y-area_.y,t.right()-area_.x,t.bottom()-area_.y);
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
    region_=std::move(tiles);
    return true;
}

bool Overlay::preparePage(Rect band) {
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
    return true;
}
bool Overlay::showPage(Rect band) {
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
    for(auto& src:sources_) for(auto thumb:src.thumbs) DwmUnregisterThumbnail(thumb);
    sources_.clear();
    region_.clear();
    if(page_) DestroyWindow(page_);
    if(view_) DestroyWindow(view_);
    page_=view_=front_=nullptr;
    pageCursor_=viewCursor_=nullptr;
    freeBitmap();
    if(mem_) DeleteDC(mem_);
    mem_=nullptr;
}
} // namespace peek::win
