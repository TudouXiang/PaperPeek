#pragma once
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#include "peek.hpp"

namespace peek::mac {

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
bool valid(const Selection& chosen,size_t index,const std::vector<Entry>& windows,pid_t app);
std::vector<Entry> windows(const Settings& settings);

} // namespace peek::mac
