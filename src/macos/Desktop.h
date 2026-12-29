#pragma once
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#include "peek.hpp"

namespace peek::mac {

// A press belongs to a pointer sequence even after its preview has closed.
class Buttons {
public:
    Response press(Session& session,Action action,Point p,bool hit,double t);
    Response release(Session& session,CGEventType type,Point p,double t);
    Response drag(Session& session,Point p);
    bool pending() const { return consumed_!=0; }
    void clear() { consumed_=0; }
private:
    unsigned consumed_{};
};

struct Entry {
    CGWindowID id{};
    pid_t pid{};
    Rect bounds;
    bool blocked{};
    bool operator==(const Entry&) const = default;
};
struct Selection {
    Entry front;
    std::vector<Entry> below;
    Point point;
};
std::optional<UInt32> keyCode(const Chord&);
std::optional<Selection> select(const std::vector<Entry>& windows,pid_t app,Point p);
std::vector<Entry> visible(const Selection& chosen,size_t index);
bool valid(const Selection& chosen,size_t index,const std::vector<Entry>& windows,pid_t app);
std::vector<Entry> windows(const Settings& settings);

} // namespace peek::mac
