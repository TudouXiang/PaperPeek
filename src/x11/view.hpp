#pragma once
#include "peek.hpp"
#include <X11/Xlib.h>
#include <X11/extensions/Xrender.h>
#include <functional>
#ifdef PAPERPEEK_XDAMAGE
#include <X11/extensions/Xdamage.h>
#endif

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
    bool open(Window front,const std::vector<Piece>& pieces);
    bool valid(const std::function<bool(Window)>& excluded) const;
    bool event(const XEvent& e);
    bool watchesChanges() const {return damageEvent_>=0;}
    bool paint(const Fold& fold);
    bool refresh();
    void close();
private:
    struct Source {
        Window window{};
        Rect bounds{};
        std::vector<Rect> parts;
        Pixmap stream{};
        Picture live{};
        bool redirected{};
#ifdef PAPERPEEK_XDAMAGE
        Damage damage{};
        bool changed{};
#endif
    };
    bool mapSource(Source& source);
    bool upload(const Fold& fold);
    bool present(bool shapeChanged);
    void clearPage();
    Display* d_;
    Window root_,front_{},window_{};
    bool mapped_{},argb_{},invalid_{};
    int damageEvent_{-1};
    Rect area_{},pageRect_{},paintRect_{};
    std::vector<Source> sources_;
    Colormap map_{};
    Pixmap frame_{},page_{};
    Picture back_{},paper_{};
    GC gc_{},pageGC_{};
    int pageWidth_{},pageHeight_{};
    std::vector<uint32_t> pixels_;
    std::vector<XRectangle> reveal_,mask_;
};
} // namespace peek::x11
