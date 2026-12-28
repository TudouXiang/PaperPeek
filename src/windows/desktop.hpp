#pragma once
#include "peek.hpp"
#include <windows.h>
#include <dwmapi.h>

namespace peek::win {

Rect bounds(HWND hwnd);
bool allowed(HWND window);
unsigned virtualKey(const Chord& c);
std::string utf8(std::wstring_view text);
std::wstring wide(std::string_view text);
std::string applicationName(HWND hwnd);

class Shortcut {
public:
    explicit Shortcut(HWND receiver) : window_(receiver) {}
    ~Shortcut();
    Shortcut(const Shortcut&)=delete;
    bool apply(const Chord& requested);
    const Chord& chord() const { return chord_; }
    int id() const { return id_; }
private:
    HWND window_{};
    int id_{};
    Chord chord_{};
};

// Both windows belong to PaperPeek. The source and foreground HWNDs are
// read-only throughout the session, including failure and shutdown paths.
class Overlay {
public:
    Overlay()=default;
    Overlay(const Overlay&)=delete;
    ~Overlay() { close(); }
    bool open(HWND front, HWND source, Rect area);
    bool paint(const Fold& fold);
    bool valid() const;
    void close();
    bool owns(HWND h) const { return h && (h==page_ || h==view_); }
    bool hit(Point p,const Fold& fold) const;
private:
    bool paintPage(const Fold& fold);
    void freeBitmap();
    HWND front_{},source_{},view_{},page_{};
    DWORD sourcePid_{},frontPid_{};
    std::vector<HTHUMBNAIL> thumbs_;
    size_t visibleCount_{};
    Rect frame_{};
    SIZE sourceSize_{};
    HDC mem_{};
    HBITMAP bmp_{};
    HGDIOBJ original_{};
    uint32_t* bits_{};
    int stride_{},height_{};
    Rect frontBounds_{},sourceBounds_{},overlap_{};
};
class Activity {
public:
    bool start(HWND front, Point pointer, const Settings& settings, double now);
    bool mouse(Action action, Point pointer, double now, int delta=0);
    bool advance(double now, bool hotkeyDown);
    bool active() const { return session_.active(); }
    bool pinned() const { return session_.pinned(); }
    bool dragging() const { return session_.dragging(); }
    HWND source() const { return source_; }
    HWND front() const { return front_; }
    void dismiss(double now) { session_.dismiss(now); }
    void stop();
private:
    Session session_;
    Overlay overlay_;
    HWND front_{},source_{};
    Rect area_{};
    bool dirty_{};
    double checkAt_{};
    std::vector<Surface> stack_;
};
} // namespace peek::win
