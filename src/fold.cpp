#include "fold.hpp"

namespace peek {
namespace {
double clamp01(double x) { return std::clamp(x,0.,1.); }
uint32_t shadowPixel(double x) {
    unsigned a=unsigned(clamp01(x)*255+0.5);
    return (a<<24) | ((a*17/255)<<16) | ((a*27/255)<<8) | (a*43/255);
}
} // namespace

uint32_t Fold::ink(Point p) const {
    if(depth<=0 || back<=0 || radius<=0 || !area.contains(p)) return 0;
    const double t=along(p)-depth;
    const double penumbra=shadow();
    if(t<=-penumbra || t>=back+penumbra) return 0;
    if(t<0) {
        double k=1.+t/penumbra;
        return shadowPixel(k*k*(0.32+0.18*k));
    }
    // Reverse project onto the flat piece of paper. The two source edges
    // truncate the flap when pulling a corner diagonally across the page.
    double s=std::min(t,back);
    double u=clamp01(s/radius);
    double cosine=std::sqrt(u*(2.-u));
    double arc = s<radius ? radius*(std::numbers::pi-std::asin(1.-u)) :
        std::numbers::pi*radius + (s-radius)*
        (depth-(std::numbers::pi-1.)*radius)/std::max(0.001,back-radius);
    const Point flat = p-normal*(t+arc-radius);
    const double edge=std::min({flat.x-area.x, area.right()-flat.x,
                                flat.y-area.y, area.bottom()-flat.y, back-t});
    if(edge<0) {
        double k=clamp01(1.+edge/penumbra);
        return shadowPixel(0.24*k*k);
    }
    double light=cosine*0.86+0.14;
    const double gloss=std::max(0.,1.-std::abs(u-0.59)*2.4);
    const double taper=clamp01((s-radius)/std::max(1.,back-radius));
    double luminance=158.+77.*light+25.*gloss*gloss-17.*taper*taper;
    // A thin, bright free edge with a darker rim makes the turn legible on
    // both black and white applications.
    if(edge<scale*1.9) luminance=edge<scale*0.75 ? 154. : 252.;
    auto channel=[&](double value) {return uint32_t(std::clamp(value,0.,255.));};
    return 0xff000000u | (channel(luminance-4)<<16) | (channel(luminance+1)<<8) |
           channel(luminance+7);
}

// DWM ignores polygonal window regions when compositing thumbnails. Cover
// every visible pixel with disjoint rectangles. Adjacent scan lines can use
// one rectangle exactly when any extra pixels lie under the opaque paper.
std::vector<Rect> Fold::tiles(Rect clip) const {
    std::vector<Rect> result;
    clip=intersect(area,clip);
    if(clip.empty() || depth<=0) return result;
    const bool flip=std::abs(normal.y)>std::abs(normal.x);
    auto swap=[](Rect r){return Rect{r.y,r.x,r.h,r.w};};
    Fold f=*this;
    if(flip) {
        f.area=swap(area);
        clip=swap(clip);
        std::swap(f.origin.x,f.origin.y);
        std::swap(f.normal.x,f.normal.y);
    }
    const bool left=f.normal.x>0;
    // Visit rows from widest to narrowest. A run can never grow wider,
    // so only its original width (not a search for the maximum) matters.
    const bool down=f.normal.y>=0;
    int start=0,need=0;
    auto flush=[&](int end){
        if(need>0) {
            Rect r{left?clip.x:clip.right()-need,down?clip.y+start:clip.bottom()-end,need,end-start};
            result.push_back(flip?swap(r):r);
        }
        start=end;
    };
    for(int row=0;row<clip.h;++row) {
        const int y=down?clip.y+row:clip.bottom()-row-1;
        auto [l,r]=f.span(clip,y);
        if(l>=r) {flush(row);return result;}
        const int width=r-l;
        if(width==need) continue;
        auto opaqueAt=[&](int offset) {
            int x=left?clip.x+offset:clip.right()-offset-1;
            return (f.ink({x+0.5,y+0.5})>>24)==255;
        };
        // The projected back on the dominant axis has a single opaque
        // interval. Never extend into its translucent rim or its shadow.
        if(need>width && opaqueAt(width) && opaqueAt(need-1)) continue;
        flush(row);
        need=width;
    }
    flush(clip.h);
    return result;
}

// Only allocate/upload the curl and its shadows. The reveal is supplied
// by the OS compositor, so a pinned curl never needs to be rasterized again.
Rect Fold::band() const {
    if(depth<=0 || area.empty()) return {};
    const double blur=shadow(),end=back+blur,start=-blur;
    // The free edges of the flap can cut off most of the enclosing strip.
    // In corner-local coordinates u,v the projection satisfies
    // ax*u + ay*v = depth+t. On the flat back and its shadow a visible
    // sample also needs v >= ay*offset(t)-blur. That bound is affine on
    // [radius,back] and [back,back+blur], so check just the endpoints.
    const double stretch=(depth-(std::numbers::pi-1.)*radius)/std::max(.001,back-radius);
    const double tip=back+(std::numbers::pi-1.)*radius+(back-radius)*stretch;
    auto limit=[&](double ax,double ay,int length) {
        if(ax<1.e-10 || radius>back) return length;
        const double curved=depth+radius;
        const double flat=depth+end-ay*(ay*(tip+blur)-blur);
        const double far=std::max({curved,curved+ay*(blur-ay*std::numbers::pi*radius),flat});
        return int(std::min(double(length),std::ceil(far/ax)+1.));
    };
    const auto ax=std::abs(normal.x),ay=std::abs(normal.y);
    Rect clip=area;
    clip.w=limit(ax,ay,area.w);
    clip.h=limit(ay,ax,area.h);
    if(normal.x<0) clip.x=area.right()-clip.w;
    if(normal.y<0) clip.y=area.bottom()-clip.h;
    int l=area.right(), top=area.bottom(), r=area.x, bot=area.y;
    for(int y=clip.y; y<clip.bottom(); ++y) {
        auto [a,b]=span(clip,y,end);
        auto [c,d]=span(clip,y,start);
        if(c<d) {
            if(a==c) a=d;
            else b=c;
        }
        if(a>=b) continue;
        l=std::min(l,a);
        r=std::max(r,b);
        top=std::min(top,y);
        bot=y+1;
    }
    if(l>=r || top>=bot) return {};
    return {l,top,r-l,bot-top};
}

void Fold::raster(Rect region, uint32_t* dst, int stride) const {
    const double blur=shadow();
    if(depth<=0 || blur<=0 || radius<=0) return;
    const double straight=std::max(0.001,back-radius);
    const double stretch=(depth-(std::numbers::pi-1.)*radius)/straight;
    const double cornerRadius=(std::numbers::pi-1.)*radius;
    const double nx=normal.x,ny=normal.y, l=area.x, r=area.right();
    const double top=area.y,bottom=area.bottom();
    for(int y=region.y; y<region.bottom(); ++y, dst+=stride) {
        auto [a,b]=span(region,y,back+blur);
        auto [c,d]=span(region,y,-blur);
        if(c<d) {
            if(a==c) a=d;
            else b=c;
        }
        if(a>=b) {std::fill_n(dst,region.w,0u);continue;}
        std::fill_n(dst,a-region.x,0u);
        std::fill_n(dst+b-region.x,region.right()-b,0u);
        const double yy=y+0.5;
        const double off=(yy-origin.y)*ny;
        for(int x=a;x<b;++x) {
            uint32_t& pixel=dst[x-region.x];
            const double xx=x+0.5;
            double t=(xx-origin.x)*nx+off-depth;
            if(t<0) {
                double k=1.+t/blur;
                pixel=shadowPixel(k*k*(0.32+0.18*k));
                continue;
            }
            if(t<radius) {
                pixel=ink({xx,yy});
                continue;
            }
            // Beyond the curved section both the inverse projection and
            // the shade reduce to simple polynomials.
            const double s=std::min(t,back)-radius;
            const double offset=t+cornerRadius+s*stretch;
            const double fx=xx-nx*offset, fy=yy-ny*offset;
            double edge=std::min(std::min(fx-l,r-fx),std::min(fy-top,bottom-fy));
            edge=std::min(edge,back-t);
            if(edge<0) {
                if(edge<=-blur) pixel=0;
                else {
                    double k=1.+edge/blur;
                    pixel=shadowPixel(0.24*k*k);
                }
                continue;
            }
            const double taper=s/std::max(1.,straight);
            unsigned lum=unsigned(235.-17.*taper*taper);
            if(edge<1.9*scale) lum=edge<0.75*scale?154:252;
            pixel=0xff000000u|((lum-4)<<16)|((lum+1)<<8)|std::min(lum+7,255u);
        }
    }
}
} // namespace peek
