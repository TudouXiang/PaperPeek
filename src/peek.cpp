#include "peek.hpp"
#include <cctype>
#include <charconv>

namespace peek {

std::vector<Surface> layers(Rect front, const std::vector<Surface>& stack) {
    std::vector<Surface> overlapping;
    for(auto w : stack) {
        if(!w.id || intersect(front, w.bounds).empty()) continue;
        if(w.blocked) break;
        overlapping.push_back(w);
    }
    return overlapping;
}

std::vector<Piece> compose(Rect front,const std::vector<Surface>& stack,size_t first) {
    std::vector<Rect> gaps{front},next;
    std::vector<Piece> result;
    for(size_t i=0;i<stack.size() && !gaps.empty();++i) {
        const auto& layer=stack[i];
        if(!layer.id || intersect(front,layer.bounds).empty()) continue;
        if(layer.blocked) break;
        if(i<first) continue;
        next.clear();
        auto keep=[&](Rect r) {if(!r.empty()) next.push_back(r);};
        for(auto g:gaps) {
            auto part=intersect(g,layer.bounds);
            if(part.empty()) {next.push_back(g);continue;}
            result.push_back({layer,part});
            keep({g.x,g.y,g.w,part.y-g.y});
            keep({g.x,part.bottom(),g.w,g.bottom()-part.bottom()});
            keep({g.x,part.y,part.x-g.x,part.h});
            keep({part.right(),part.y,g.right()-part.right(),part.h});
        }
        gaps.swap(next);
    }
    return result;
}

std::string Chord::str() const {
    std::string result;
    if(ctrl) result+="Ctrl+";
    if(alt) result+="Alt+";
    if(shift) result+="Shift+";
    return result+key;
}

std::optional<Chord> parseChord(std::string_view s) {
    Chord c;
    while(true) {
        auto pos=s.find('+');
        auto piece=s.substr(0,pos);
        while(!piece.empty() && std::isspace((unsigned char)piece.front())) piece.remove_prefix(1);
        while(!piece.empty() && std::isspace((unsigned char)piece.back())) piece.remove_suffix(1);
        std::string t(piece);
        for(auto& ch:t) ch=char(std::toupper((unsigned char)ch));
        if (pos==s.npos) {
            if(!c.ctrl && !c.alt) return {};
            if(t.size()==1 && ((t[0]>='A' && t[0]<='Z') || (t[0]>='0' && t[0]<='9'))) {
                c.key=t;
            } else if(t.size()>=2 && t[0]=='F' && t[1]!='0') {
                int n=0;
                auto r=std::from_chars(t.data()+1,t.data()+t.size(),n);
                if(r.ec!=std::errc() || r.ptr!=t.data()+t.size() || n<1 || n>24 || n==12 ||
                   (n==4 && c.alt)) return {};
                c.key=t;
            } else return {};
            return c;
        }
        if(t=="CTRL" && !c.ctrl) c.ctrl=true;
        else if(t=="ALT" && !c.alt) c.alt=true;
        else if(t=="SHIFT" && !c.shift) c.shift=true;
        else return {};
        s.remove_prefix(pos+1);
    }
}

namespace {
std::string_view trim(std::string_view s) {
    while(!s.empty() && std::isspace((unsigned char)s.front())) s.remove_prefix(1);
    while(!s.empty() && std::isspace((unsigned char)s.back())) s.remove_suffix(1);
    return s;
}
} // namespace

std::optional<Settings> readSettings(std::string_view value) {
    Settings result;
    if(value.starts_with("\xef\xbb\xbf")) value.remove_prefix(3);
    while(!value.empty()) {
        size_t end=value.find('\n');
        auto line=trim(value.substr(0,end));
        value.remove_prefix(end==value.npos?value.size():end+1);
        if(line.empty() || line.front()=='#') continue;
        size_t split=line.find('=');
        if(split==line.npos) return {};
        auto key=trim(line.substr(0,split)), arg=trim(line.substr(split+1));
        if(key=="hotkey") {
            auto chord=parseChord(arg);
            if(!chord) return {};
            result.chord=*chord;
        } else if(key=="restore_ms") {
            int ms{};
            auto res=std::from_chars(arg.data(),arg.data()+arg.size(),ms);
            if(res.ec!=std::errc() || res.ptr!=arg.data()+arg.size() || ms<150 || ms>250)
                return {};
            result.restoreMs=ms;
        } else if(key=="exclude") result.exclude=arg;
        else return {};
    }
    return result;
}
std::string Settings::text() const {
    return "hotkey="+chord.str()+"\nrestore_ms="+std::to_string(restoreMs)+"\nexclude="+exclude+"\n";
}
bool Settings::excluded(std::string_view application) const {
    if(application.empty()) return false;
    std::string_view list(exclude);
    while(!list.empty()) {
        size_t split=list.find(',');
        auto item=trim(list.substr(0,split));
        if(std::equal(item.begin(),item.end(),application.begin(),application.end(),
              [](unsigned char a,unsigned char b){return std::tolower(a)==std::tolower(b);})) return true;
        if(split==list.npos) break;
        list.remove_prefix(split+1);
    }
    return false;
}

void Session::begin(Rect area, Point pointer, double scale, double now, int returnMs) {
    abort();
    if(!area.contains(pointer)) return;
    state_=State::Held;
    area_=area;
    scale_=std::clamp(scale,0.5,6.);
    started_=now;
    duration_=std::clamp(returnMs,150,250);
    profile_=target_=quick(area,pointer,scale_);
    current_=target_.scaled(0);
}

bool Session::press(Point pointer) {
    if(!held()) return false;
    anchor_=corner(area_,pointer,scale_);
    down_=pointer;
    moved_=false;
    return dragging();
}
bool Session::move(Point pointer) {
    if(!dragging()) return false;
    if(!moved_ && length(pointer-down_)<3*scale_) return false;
    Fold next;
    if(resizing_) {
        // Project the displacement onto the existing crease normal. A grab
        // anywhere on the sheet keeps its offset from the crease.
        const auto n=profile_.normal;
        const double extent=std::abs(n.x)*area_.w+std::abs(n.y)*area_.h;
        const double minDepth=std::min({12.*scale_,extent*.1,grabDepth_});
        const double depth=std::clamp(grabDepth_+dot(pointer-down_,n),minDepth,
                                      std::max(grabDepth_,extent-minDepth));
        // Shrinking temporarily narrows the paper. Keep its original profile
        // so a later grab can restore the full flap and cylinder radius.
        next=profile_.scaled(depth/profile_.depth);
        next.depth=depth;
    } else profile_=next=drag(area_,*anchor_,pointer,scale_);
    moved_=true;
    if(current_.depth==next.depth && current_.normal.x==next.normal.x &&
       current_.normal.y==next.normal.y && current_.back==next.back && current_.radius==next.radius)
        return false;
    current_=target_=next;
    return true;
}
void Session::lift(double now) {
    if(!dragging()) return;
    anchor_.reset();
    resizing_=false;
    if(!moved_ || current_.depth<1) dismiss(now);
}
bool Session::pin() {
    if(!held() || target_.depth<=0) return false;
    current_=target_;
    anchor_.reset();
    resizing_=false;
    state_=State::Pinned;
    return true;
}
void Session::release(double now) {
    if(held()) dismiss(now);
}
void Session::dismiss(double now) {
    if(!pinned() && !held()) return;
    if(current_.depth<=0) { abort(); return; }
    state_=State::Closing;
    started_=now;
    target_=current_;
    anchor_.reset();
    resizing_=false;
}
void Session::abort() { *this=Session{}; }

bool Session::scroll(int delta, size_t count) {
    if(!active() || closing() || !count) return false;
    remainder_+=std::clamp(delta,-12000,12000);
    auto next=std::clamp<long long>(static_cast<long long>(index_)-remainder_/120, 0,
                                    static_cast<long long>(count)-1);
    remainder_%=120;
    if(size_t(next)==index_) return false;
    index_=size_t(next);
    return true;
}

bool Session::tick(double now) {
    if(!active() || pinned() || resizing_) return false;
    bool close=closing();
    double t=std::clamp((now-started_)/(close?double(duration_):108.),0.,1.);
    if(close && t>=1) { abort(); return true; }
    if(!close && current_.depth==target_.depth) return false;
    double fraction=close ? 1.-t*t*(3.-2.*t) : 1.-(1.-t)*(1.-t)*(1.-t);
    if(current_.depth==target_.depth*fraction) return false;
    current_=target_.scaled(fraction);
    return true;
}

Response Session::input(Action action,Point p,bool covered,double now,int delta) {
    if(!active()) return {};
    if(action==Action::motion) {
        if(!dragging()) return {};
        return {false,move(p)};
    }
    if(action==Action::leftUp && dragging()) {
        const bool changed=move(p);
        lift(now);
        return {true,changed || closing()};
    }
    if(action==Action::leftUp || !area_.contains(p)) return {};
    if(closing()) return {covered,false};
    if(action==Action::horizontal) {
        if(!covered) return {};
        // Accept one gesture per burst, even with inertial scroll events.
        // Either direction works with natural scrolling enabled or disabled.
        if(now-lastHorizontal_>=350.) {
            horizontal_=0;
            swiped_=false;
        }
        lastHorizontal_=now;
        if(swiped_ || dragging()) return {true,false};
        horizontal_+=std::clamp(delta,-120,120);
        if(std::abs(horizontal_)<120) return {true,false};
        swiped_=true;
        if(held()) return {true,pin()};
        dismiss(now);
        return {true,true};
    }
    if(action==Action::wheel) return {covered || held(),false};
    if(action==Action::middleDown) {
        if(held()) return {true,pin()};
        return {covered,false};
    }
    if(action==Action::leftDown) {
        if(press(p)) return {true,false};
        // Fast clicks can arrive before the opening animation has reached
        // the trigger point. Anchor those to the intended fully open fold.
        const bool early=held() && current_.depth!=target_.depth && !covered && target_.revealed(p);
        if(early) {
            current_=target_;
            covered=true;
        }
        if(covered && current_.depth>0 && (held() || (current_.ink(p)>>24)==255)) {
            resizing_=true;
            down_=p;
            grabDepth_=current_.depth;
            moved_=false;
            return {true,early};
        }
    }
    if(!covered) return {};
    dismiss(now);
    return {true,true};
}
} // namespace peek
