#import "Desktop.h"
#include <unistd.h>

namespace peek::mac {
Response Buttons::press(Session& session,Action action,Point p,bool hit,double t) {
    const auto response=session.input(action,p,hit,t);
    if(response.consume)
        consumed_|=action==Action::leftDown?1u:action==Action::rightDown?2u:4u;
    return response;
}
bool Buttons::release(Session& session,CGEventType type,double t) {
    const unsigned bit=type==kCGEventLeftMouseUp?1u:type==kCGEventRightMouseUp?2u:4u;
    if(!(consumed_&bit)) return false;
    consumed_&=~bit;
    if(bit==1u) session.lift(t);
    return true;
}
bool Buttons::drag(Session& session,Point p) {
    if(!(consumed_&1u)) return false;
    session.move(p);
    return true;
}

std::optional<UInt32> keyCode(const Chord& c) {
    static const UInt32 letters[]={
        kVK_ANSI_A,kVK_ANSI_B,kVK_ANSI_C,kVK_ANSI_D,kVK_ANSI_E,kVK_ANSI_F,kVK_ANSI_G,
        kVK_ANSI_H,kVK_ANSI_I,kVK_ANSI_J,kVK_ANSI_K,kVK_ANSI_L,kVK_ANSI_M,kVK_ANSI_N,
        kVK_ANSI_O,kVK_ANSI_P,kVK_ANSI_Q,kVK_ANSI_R,kVK_ANSI_S,kVK_ANSI_T,kVK_ANSI_U,
        kVK_ANSI_V,kVK_ANSI_W,kVK_ANSI_X,kVK_ANSI_Y,kVK_ANSI_Z
    };
    static const UInt32 numbers[]={kVK_ANSI_0,kVK_ANSI_1,kVK_ANSI_2,kVK_ANSI_3,kVK_ANSI_4,
                                   kVK_ANSI_5,kVK_ANSI_6,kVK_ANSI_7,kVK_ANSI_8,kVK_ANSI_9};
    static const UInt32 functions[]={kVK_F1,kVK_F2,kVK_F3,kVK_F4,kVK_F5,kVK_F6,kVK_F7,kVK_F8,
        kVK_F9,kVK_F10,kVK_F11,kVK_F12,kVK_F13,kVK_F14,kVK_F15,kVK_F16,kVK_F17,kVK_F18,
        kVK_F19,kVK_F20};
    if(c.key.empty()) return {};
    auto k=c.key.front();
    if(c.key.size()==1 && k>='A' && k<='Z') return letters[k-'A'];
    if(c.key.size()==1 && k>='0' && k<='9') return numbers[k-'0'];
    for(unsigned i=0;i<std::size(functions);++i)
        if(c.key=="F"+std::to_string(i+1)) return functions[i];
    return {};
}

std::optional<Selection> select(const std::vector<Entry>& list,pid_t app,Point p) {
    auto first=std::find_if(list.begin(),list.end(),[&](const Entry& e){return e.bounds.contains(p);});
    if(first==list.end() || first->blocked || first->pid!=app || !app) return {};
    Selection chosen{*first,{},p};
    std::vector<Entry> overlap;
    for(auto i=first+1;i!=list.end();++i) {
        if(intersect(first->bounds,i->bounds).empty()) continue;
        if(i->blocked) break;
        overlap.push_back(*i);
        if(i->bounds.contains(p)) chosen.below.push_back(*i);
    }
    if(chosen.below.empty()) chosen.below=std::move(overlap);
    if(chosen.below.empty()) return {};
    return chosen;
}
bool valid(const Selection& chosen,size_t index,const std::vector<Entry>& list,pid_t app) {
    auto next=select(list,app,chosen.point);
    return next && index<chosen.below.size() && index<next->below.size() &&
           next->front==chosen.front && next->below[index]==chosen.below[index];
}

std::vector<Entry> windows(const Settings& settings) {
    NSArray* rows=CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID));
    std::vector<Entry> list;
    for(NSDictionary* row in rows) {
        if([row[(__bridge NSString*)kCGWindowLayer] intValue]!=0 ||
           [row[(__bridge NSString*)kCGWindowAlpha] doubleValue]<=0) continue;
        pid_t pid=[row[(__bridge NSString*)kCGWindowOwnerPID] intValue];
        auto window=[row[(__bridge NSString*)kCGWindowNumber] unsignedIntValue];
        if(pid<=0 || pid==getpid() || !window) continue;
        CGRect r{};
        if(!CGRectMakeWithDictionaryRepresentation(
              (__bridge CFDictionaryRef)row[(__bridge NSString*)kCGWindowBounds],&r) ||
              CGRectIsEmpty(r) || CGRectIsInfinite(r)) continue;
        r=CGRectIntegral(r);
        Rect frame{int(r.origin.x),int(r.origin.y),int(r.size.width),int(r.size.height)};
        NSNumber* sharing=row[(__bridge NSString*)kCGWindowSharingState];
        bool blocked=!sharing || sharing.intValue==kCGWindowSharingNone;
        if(!blocked && !settings.exclude.empty()) {
            auto owner=[NSRunningApplication runningApplicationWithProcessIdentifier:pid];
            auto bundle=owner.bundleIdentifier.UTF8String;
            blocked=!bundle || settings.excluded(bundle);
        }
        list.push_back({window,pid,frame,blocked});
    }
    return list;
}
} // namespace peek::mac
