#pragma once
#include "peek.hpp"
#include <X11/Xlib.h>
#include <X11/extensions/Xrender.h>

namespace peek::x11 {
extern int lastError;
bool sync(Display* d);
Rect bounds(Display* d,Window w);

class View {
public:
    explicit View(Display* display);
    ~View() {close();}
    View(const View&)=delete;
    Window window() const {return window_;}
    bool open(Window front,Window source);
    bool valid() const;
    bool paint(const Fold& fold);
    bool refresh();
    void close();
private:
    bool mapSource();
    bool upload(const Fold& fold);
    bool present(bool shapeChanged);
    void clearPage();
    Display* d_;
    Window root_,front_{},source_{},window_{};
    bool redirected_{},mapped_{},argb_{};
    Rect area_{},under_{},clip_{},pageRect_{},paintRect_{};
    Colormap map_{};
    Pixmap stream_{},frame_{},page_{};
    Picture live_{},back_{},paper_{};
    GC gc_{},pageGC_{};
    int pageWidth_{},pageHeight_{};
    std::vector<uint32_t> pixels_;
    std::vector<XRectangle> reveal_,mask_;
};
} // namespace peek::x11
