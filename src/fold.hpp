#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace peek {

// Global coordinates, origin at top left. Rectangles are half-open, including
// on monitors to the left or above the primary display.
struct Point {
    double x{}, y{};
    Point operator+(Point b) const { return {x+b.x, y+b.y}; }
    Point operator-(Point b) const { return {x-b.x, y-b.y}; }
    Point operator*(double k) const { return {x*k, y*k}; }
};
inline double dot(Point a, Point b) { return a.x*b.x + a.y*b.y; }
inline double length(Point a) { return std::hypot(a.x, a.y); }

struct Rect {
    int x{}, y{}, w{}, h{};
    int right() const { return x+w; }
    int bottom() const { return y+h; }
    bool empty() const { return w<=0 || h<=0; }
    bool contains(Point p) const {
        return x<=p.x && p.x<right() && y<=p.y && p.y<bottom();
    }
    bool operator==(const Rect&) const = default;
};
inline Rect intersect(Rect a, Rect b) {
    int x = std::max(a.x,b.x), y = std::max(a.y,b.y);
    return {x,y,std::min(a.right(),b.right())-x,std::min(a.bottom(),b.bottom())-y};
}
inline Rect localBottomUp(Rect global, Rect parent) {
    return {global.x-parent.x,parent.bottom()-global.bottom(),global.w,global.h};
}

inline std::optional<Point> corner(Rect a, Point p, double scale) {
    if(!a.contains(p)) return {};
    double x = p.x < a.x+a.w/2. ? a.x : a.right();
    double y = p.y < a.y+a.h/2. ? a.y : a.bottom();
    double hit = std::min({44*scale, a.w*0.28, a.h*0.28});
    if(std::abs(p.x-x)>hit || std::abs(p.y-y)>hit) return {};
    return Point{x,y};
}

struct Fold {
    Rect area{};
    Point origin{}, normal{};
    double depth{}, radius{}, back{}, scale{1};

    double along(Point p) const { return dot(p-origin,normal); }
    bool revealed(Point p) const { return depth>0 && area.contains(p) && along(p)<depth; }
    Fold scaled(double k) const {
        k = std::clamp(k, 0.,1.);
        return {area,origin,normal,depth*k,radius*k,back*k,scale};
    }

    // Clip a rectangle against a single moving crease. The other half remains
    // the original, fully interactive window. No capture of that half is needed.
    std::vector<Point> polygon(Rect clip, double extra = 0) const {
        clip = intersect(area,clip);
        if (clip.empty() || depth<=0) return {};
        const double x=clip.x, y=clip.y, xx=clip.right(), yy=clip.bottom();
        const Point input[] = {{x,y},{xx,y},{xx,yy},{x,yy}};
        std::vector<Point> out;
        out.reserve(5);
        Point a = input[3];
        double da = along(a)-depth-extra;
        for(auto b:input) {
            double db = along(b)-depth-extra;
            if ((da<0) != (db<0)) out.push_back(a+(b-a)*(da/(da-db)));
            if (db<0) out.push_back(b);
            a=b;
            da=db;
        }
        return out;
    }

    // Exact pixel-center intervals, shared by the X11 shape and the rasterizer.
    std::pair<int,int> span(Rect clip, int y, double extra=0) const {
        clip = intersect(area,clip);
        if(depth<=0 || clip.empty() || y<clip.y || y>=clip.bottom()) return {};
        const double dx = depth+extra-(y+0.5-origin.y)*normal.y;
        int l=clip.x, r=clip.right();
        if(std::abs(normal.x)<1.e-10) {
            if (dx<=0) return {};
        } else {
            double edge = std::clamp(origin.x + dx/normal.x - 0.5, double(l)-1., double(r));
            // Division can put a point exactly on the crease a few ulps
            // to either side. Test the nearest pixel using ink()'s dot
            // product and strict inequality, including for reversed spans.
            const int nearPixel=int(std::floor(edge+0.5));
            const bool inside=along({nearPixel+0.5,y+0.5})-depth<extra;
            const int boundary=std::clamp(nearPixel+int(inside==(normal.x>0)),l,r);
            if(normal.x>0) r=boundary;
            else l=boundary;
        }
        return {l,r};
    }

    double shadow() const { return std::min({scale*42.,radius*2.2,depth*0.65}); }
    Fold pixels(int factor) const {
        return {{area.x*factor,area.y*factor,area.w*factor,area.h*factor},
                origin*factor,normal,depth*factor,radius*factor,back*factor,scale*factor};
    }
    // Premultiplied ARGB. Geometry describes a cylindrical half turn followed
    // by the flat back. Along the cylinder, arc length is r*theta while the
    // projected coordinate is r*(1-sin(theta)).
    uint32_t ink(Point p) const;
    Rect band() const;
    std::vector<Rect> tiles(Rect source) const;
    void raster(Rect region, uint32_t* dst, int stride) const;
};

inline Fold quick(Rect a, Point p, double scale) {
    if(a.empty() || !a.contains(p)) return {};
    double top=p.y-a.y, bottom=a.bottom()-p.y, left=p.x-a.x, right=a.right()-p.x;
    const double d=std::min({top,bottom,left,right});
    bool vertical = d==top || d==bottom;
    Point o{double(left<=right ? a.x : a.right()),double(top<=bottom ? a.y : a.bottom())};
    double tilt = std::min(0.20, 0.28*(vertical ? double(a.h)/a.w : double(a.w)/a.h));
    Point n{(left<=right?1:-1)*(vertical?tilt:1.),(top<=bottom?1:-1)*(vertical?1.:tilt)};
    n=n*(1./length(n));
    double dim=vertical?a.h:a.w;
    double depth=dot(p-o,n)+std::min(dim*0.16, 58.*scale);
    double back=std::min({0.62*depth, dim*0.15, 118*scale});
    return {a,o,n,depth,std::min(back*0.54, 30*scale),back,scale};
}

inline Fold drag(Rect a, Point c, Point p, double scale) {
    p.x=std::clamp(p.x, double(a.x),double(a.right()));
    p.y=std::clamp(p.y, double(a.y),double(a.bottom()));
    auto v=p-c;
    const double distance=length(v);
    if(distance<0.5) return {};
    double r=std::min({distance*0.12, 32*scale, std::min(a.w,a.h)*0.12});
    double depth=(distance + (std::numbers::pi-2.)*r)/2;
    return {a,c,v*(1./distance),depth,r,distance-depth,scale};
}

} // namespace peek
