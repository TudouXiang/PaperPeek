#include "check.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <vector>

#include "peek.hpp"
using namespace peek;

namespace {
constexpr Rect area{-1100, 80, 1000, 700};

void nearest() {
    for (auto [p, axis] : std::array<std::pair<Point,Point>, 5>{{
             {{-1020, 430}, {1, 0}}, {{-110, 450}, {-1, 0}},
             {{-650, 115}, {0, 1}}, {{-565, 665}, {0, -1}},
             {{-600, 430}, {0, 1}}
         }}) {
        const auto f = quick(area, p, 1.5);
        CHECK(dot(f.normal, axis) > 0.94);
        CHECK(f.revealed(p));
        CHECK(f.revealed(p + axis * 20));
        CHECK(!f.revealed(p + axis * 180));
    }
    for (int x = -1100; x < -100; x += 13)
        for (int y = 80; y < 780; y += 7) {
            const Point p{double(x),double(y)};
            CHECK(quick(area, p, 1).revealed(p));
        }
}

void corners() {
    for (auto [at, toward] : std::array<std::pair<Point, Point>,4>{{
            {{-1099,82},{-700,380}}, {{-103,82},{-500,380}},
            {{-1098,778},{-700,480}}, {{-103,778},{-500,480}}
         }}) {
        auto c = corner(area, at, 1);
        CHECK(c.has_value());
        auto f = drag(area, *c, toward, 1.25);
        CHECK(f.revealed(at));
        CHECK(!f.revealed(toward));
        CHECK(std::abs(f.along(toward) - f.depth - f.back) < 0.01);
        CHECK(f.ink(toward - f.normal * 3) >> 24 == 255);
        CHECK(f.ink(toward + f.normal * 100) == 0);
        CHECK(!drag(area, *c, *c, 1).revealed(at));
    }
    CHECK(!corner(area, {-1000,250}, 1));
    CHECK(!corner(area, {-1101,80}, 1));
}

void clipped() {
    const Rect source{-980, 98, 510, 500};
    for (Point to : {Point{-400,650},Point{-1000,740},Point{-1099,180},Point{-20,10}}) {
        auto f = drag(area, {-1100,80}, to, 1);
        auto poly = f.polygon(source);
        CHECK(poly.size() <= 5);
        for (auto p : poly) {
            CHECK(p.x >= -980.001 && p.x <= -469.999);
            CHECK(p.y >= 97.999 && p.y <= 598.001);
            CHECK(f.along(p) <= f.depth + 0.001);
        }
        for (int y = 80; y < 780; y += 3) {
            const auto [l,r] = f.span(source, y);
            for (int x = -1100; x < -100; x += 5) {
                Point p{x+0.5, y+0.5};
                CHECK((l <= x && x < r) == (source.contains(p) && f.revealed(p)));
            }
        }
    }
    CHECK((intersect({0,0,1,1}, {1,0,3,2}).empty()));
}

void lighting() {
    const auto f = quick(area, {-600,150},1);
    Point crease = f.origin + f.normal * f.depth;
    CHECK(f.ink({-701,700}) == 0);
    CHECK(f.ink({-600,80}) == 0);
    CHECK(f.ink({-601, 150}) == 0);
    const Point at = {-600,crease.y};
    const auto sample = [&](double distance) {
        return f.ink(at + f.normal * (distance + f.depth - f.along(at)));
    };
    CHECK((sample(-3) >> 24) > (sample(-20) >> 24));
    CHECK((sample(1) >> 24) == 255);
    CHECK((sample(1) & 255) < (sample(f.radius * 0.65) & 255));
    CHECK((sample(f.back + 10) >> 24) < 200);
    CHECK(sample(f.back + 90) == 0);
    CHECK(f.scaled(0).ink(crease) == 0);
    CHECK(f.scaled(0).polygon(area).empty());
}

void tiles() {
    // The crease runs exactly through this pixel center. Projection along
    // the dominant axis must agree with ink() even after rounding.
    auto seam=drag({-366,-403,681,324},{-366,-403},{-252,-244},2.75);
    seam.depth=(681*seam.normal.x+324*seam.normal.y)*.51;
    for(auto t:seam.tiles(seam.area)) {
        const Point p{205.5,-398.5};
        CHECK(!t.contains(p) || seam.revealed(p) || (seam.ink(p)>>24)==255);
    }
    // A broad opaque flap allows the compositor to merge long neighboring
    // strips. Keep the number of synchronous DWM property updates bounded.
    const Rect desktop{0,0,1920,1080};
    auto broad=drag(desktop,{0,0},{1400,700},1);
    CHECK(broad.tiles(desktop).size()<=11);
    const Rect source{-1030,85,890,660};
    auto verify = [&](Fold f) {
        std::vector<int> count(source.w*source.h,0);
        auto strips=f.tiles(source);
        for(auto r: strips) {
            CHECK(!r.empty() && intersect(source,r)==r);
            for(int y=r.y; y<r.bottom(); ++y)
                for(int x=r.x; x<r.right(); ++x)
                    ++count[(y-source.y)*source.w+x-source.x];
        }
        for(int y=source.y; y<source.bottom(); ++y)
            for(int x=source.x; x<source.right(); ++x) {
                int n=count[(y-source.y)*source.w+x-source.x];
                Point p{x+0.5,y+0.5};
                CHECK(n<=1);
                if(f.revealed(p)) CHECK(n==1);
                if(n && !f.revealed(p)) CHECK((f.ink(p)>>24)==255);
            }
    };
    for (auto at : {Point{-1099,82}, Point{-103,82},Point{-1098,778},Point{-103,778}}) {
        for (auto p : {Point{-470,380},Point{-571,415},Point{-509,763},Point{-680,150}}) {
            verify(drag(area,*corner(area,at,1),p,1));
            verify(drag(area,*corner(area,at,1),p,1).scaled(0.08));
        }
        verify(quick(area,at,1));
    }
    verify(drag(area,{-1100,80},{-401,779},1));
    verify(drag(area,{-100,780},{-261,93},2));
    verify(quick(area,{-606,432},2));
}

void pin() {
    Session s;
    CHECK(!s.active());
    s.begin(area, {-771, 199}, 1, 100);
    s.tick(230);
    s.pin();
    s.release(234);
    s.tick(700);
    CHECK(s.pinned());
    CHECK(s.fold().revealed({-771, 199}));
    auto before = s.fold().depth;
    s.move({-610, 352});
    CHECK(s.fold().depth == before);
    s.dismiss(750);
    s.tick(1000);
    CHECK(!s.active());
    s.begin(area, {-1099,81}, 1, 1050);
    CHECK(s.press({-1099,81}));
    s.move({-701,381});
    CHECK(s.fold().revealed({-1002,145}));
    s.lift(1150);
    s.pin();
    s.release(1160);
    CHECK(s.pinned());
    s.abort();
    CHECK(!s.active());
}

void restore() {
    Session s;
    s.begin(area, {-556,142}, 1, 0);
    s.tick(150);
    CHECK(!s.press({-556,142}));
    auto depth = s.fold().depth;
    s.release(155);
    s.release(180);
    s.tick(255);
    CHECK(s.active());
    CHECK(s.fold().depth > 0 && s.fold().depth < depth);
    CHECK(!s.pin());
    s.tick(356);
    CHECK(!s.active());
    s.begin(area, {-499,100}, 1, 500);
    s.tick(530);
    depth = s.fold().depth;
    s.dismiss(530);
    s.tick(531);
    CHECK(s.fold().depth <= depth + 0.01);
    s.begin(area, {-1098,779}, 1, 550);
    s.tick(760);
    CHECK(s.fold().revealed({-1099,775}));
}

void wheel() {
    Session s;
    s.begin(area, {-550,190}, 1, 100);
    s.pin();
    CHECK(!s.scroll(120, 3));
    CHECK(!s.scroll(-45, 3));
    CHECK(s.scroll(-75, 3));
    CHECK(s.index() == 1);
    CHECK(s.scroll(-120, 3));
    CHECK(!s.scroll(-120, 3));
    CHECK(s.index() == 2);
    CHECK(s.scroll(240, 3));
    CHECK(s.index() == 0);
    s.dismiss(300);
    CHECK(!s.scroll(-120, 3));
}

void swipe() {
    Session s;
    Point p{-550,190};
    auto slide=[&](double t,int delta,bool covered=true) {
        return s.input(Action::horizontal,p,covered,t,delta);
    };
    CHECK(!slide(0,120).consume);
    s.begin(area,p,1,10);
    s.tick(125);
    CHECK(!slide(130,120,false).consume && !s.pinned());
    CHECK(!s.input(Action::horizontal,{0,0},true,135,120).consume);
    CHECK(slide(140,65).consume && s.held());
    CHECK(!slide(150,-40).repaint && s.held());
    CHECK(!slide(160,15).repaint && s.held());
    // A small drift does not carry over into the next gesture.
    CHECK(!slide(620,95).repaint && s.held());
    CHECK(slide(630,25).repaint && s.pinned());
    s.release(635);
    CHECK(!slide(690,120).repaint && s.pinned());
    CHECK(!slide(960,-120).repaint && s.pinned());
    CHECK(!slide(1270,-120).repaint && s.pinned());
    CHECK(s.scroll(-120,3) && s.index()==1);
    CHECK(!slide(1650,120,false).consume && s.pinned());
    CHECK(slide(1720,-120).repaint && s.closing());
    CHECK(slide(1730,-120).consume && s.closing());
    s.tick(1950);
    CHECK(!s.active());
    s.begin(area,p,1,2000);
    s.tick(2150);
    CHECK(slide(2160,-120).repaint && s.pinned());
    CHECK(s.index()==0);
    s.dismiss(2200);
    s.tick(2500);
    CHECK(!slide(2600,120).consume);
}

void chord() {
    auto parsed = parseChord(" alt + Ctrl + p ");
    CHECK(parsed && parsed->str() == "Ctrl+Alt+P");
    CHECK(parseChord("Shift+Ctrl+F11")->str() == "Ctrl+Shift+F11");
    CHECK(parseChord("Alt+5")->str() == "Alt+5");
    for (auto bad : {"", "Ctrl", "P", "Ctrl+P+T", "Ctrl++F1", "Ctrl+Alt+",
                     "Win+L", "Alt+Tab", "Ctrl+F12", "Ctrl+F25", "Alt+Alt+A",
                     "Ctrl+F01", "Shift+K", "Alt+F4", "Ctrl+Shift+Esc"})
        CHECK(!parseChord(bad));
}

void privacy() {
    const Rect left{0,0,200,300}, right{200,0,500,300}, full{0,0,700,300};
    const std::vector<Surface> windows{{1,left,false}, {2,right,false},
                                       {3,full,true}, {4,full,false}};
    const auto stack = layers(full, windows);
    CHECK(stack.size()==2 && stack[0].id==1 && stack[1].id==2);
    CHECK(layers(full, {{1,full,true},{2,full,false}}).empty());
    CHECK(layers(full, {{1,right,false},{2,{100,100,150,150},false}}).size() == 2);
    CHECK(layers(full, {{1,{900,10,10,10},false}}).empty());
}

void repeat() {
    Session s;
    for(int i=0; i<500; ++i) {
        const double t=i*1000;
        s.begin(area, {-990,445}, 1, t);
        s.tick(t+120);
        CHECK(s.index()==0 && !s.pinned());
        if (i%2) s.pin();
        s.scroll(-120,3);
        s.release(t+125);
        if(i%2) s.dismiss(t+140);
        s.tick(t+400);
        CHECK(!s.active());
        CHECK(s.fold().polygon(area).empty());
        CHECK(!s.scroll(-120,2));
    }
}

void config() {
    Settings s;
    CHECK(s.chord.str()=="Ctrl+Alt+P");
    auto v=readSettings("# comment\nhotkey=Alt+Shift+F9\r\nrestore_ms=230\nexclude=One.exe, notes, org.example.App\n");
    CHECK(v && v->chord.str()=="Alt+Shift+F9" && v->restoreMs==230);
    CHECK(v->excluded("oNe.ExE") && v->excluded("NOTES") && v->excluded("org.example.App"));
    CHECK(!v->excluded("someone.exe") && !v->excluded(""));
    CHECK(readSettings(v->text())->text()==v->text());
    for(auto invalid : {"hotkey=oops","restore_ms=20","restore_ms=220junk","bad line","unknown_key=value"}) {
        CHECK(!readSettings(invalid));
    }
}

void input() {
    Session s;
    CHECK(!s.input(Action::leftDown,{-680,151},true,0).consume);
    s.begin(area,{-680,151},1,100);
    s.tick(250);
    CHECK(!s.input(Action::leftDown,{-620,541},false,255).consume);
    CHECK(s.input(Action::middleDown,{-620,541},false,260).consume && s.pinned());
    s.release(270);
    CHECK(!s.input(Action::wheel,{-620,541},false,275).consume);
    CHECK(s.input(Action::wheel,{-680,151},true,276).consume);
    CHECK(s.input(Action::leftDown,{-680,151},true,280).consume);
    CHECK(s.closing());
    CHECK(s.input(Action::rightDown,{-680,151},true,281).consume);
    s.begin(area,{-1090,93},1,500);
    s.tick(620);
    CHECK(s.input(Action::leftDown,{-1090,93},true,625).consume && s.dragging());
    CHECK(s.input(Action::motion,{-700,380},false,630).repaint);
    CHECK(s.input(Action::leftUp,{-700,380},false,640).consume);
    CHECK(s.held() && !s.dragging());
    CHECK(!s.input(Action::middleDown,{90,90},false,650).consume);
}

void band() {
    Rect a{-160,-160,320,320};
    std::vector<Fold> folds;
    for(auto p: {Point{-125,-125},Point{-81,60},Point{149,-59},Point{0,0},Point{-70,125},Point{-160,55},Point{48,160}}) {
        folds.push_back(quick(a,p,1.25));
        folds.push_back(drag(a,{-160,-160},p,1.25));
        folds.push_back(drag(a,{160,160},p,1.25));
    }
    for(auto f:folds) {
        if(f.depth<=0) continue;
        auto r=f.band();
        CHECK(!r.empty());
        std::vector<uint32_t> pixels((r.w+4)*r.h,0xaaaaaaaa);
        f.raster(r,pixels.data(),r.w+4);
        for(int y=a.y;y<a.bottom();++y) for(int x=a.x;x<a.right();++x) {
            Point sample{x+0.5,y+0.5};
            auto pixel=r.contains(sample)?pixels[(y-r.y)*(r.w+4)+(x-r.x)]:0;
            const auto ref=f.ink(sample);
            for(unsigned shift: {0u,8u,16u,24u}) {
                CHECK(std::abs(int((pixel>>shift)&255)-int((ref>>shift)&255))<=1);
            }
        }
        for(int y=0;y<r.h;y++) CHECK(pixels[(y+1)*(r.w+4)-1]==0xaaaaaaaa);
    }
}

void composition() {
    const Rect screen{-120,40,300,150};
    const std::vector<Surface> stack{{1,{-180,72,187,83},false},{2,{0,18,80,240},false},
        {3,{-230,15,500,180},false},{4,screen,false}};
    for(size_t first=0;first<stack.size();++first) {
        auto parts=compose(screen,stack,first);
        CHECK(!parts.empty());
        for(auto& part:parts) {
            CHECK(!part.bounds.empty() && part.bounds==intersect(screen,part.bounds));
            CHECK(part.source.id>=first+1 && part.source.id<=4);
            CHECK(part.source.bounds==stack[part.source.id-1].bounds);
        }
        for(int y=40;y<190;y++) for(int x=-120;x<180;x++) {
            uintptr_t actual=0;
            for(auto& part:parts) if(part.bounds.contains({x+.5,y+.5})) {
                CHECK(!actual); // overlapping thumbnail destinations would bleed through
                actual=part.source.id;
            }
            const uintptr_t expected=first==0 && x<7 && y>=72 && y<155 ? 1 :
                first<=1 && x>=0 && x<80 ? 2 : first<=2 ? 3 : 4;
            CHECK(actual==expected);
        }
    }
    const std::vector<Surface> barrier{{1,{-80,60,110,90},false},{2,screen,true},{3,screen,false}};
    auto safe=compose(screen,barrier,0);
    CHECK(safe.size()==1 && safe.front().source.id==1);
    CHECK(compose(screen,barrier,1).empty());
    CHECK(compose(screen,barrier,2).empty());
    CHECK(compose(screen,stack,stack.size()).empty());
}

void resize() {
    for(Point p:{Point{-970,410},Point{-215,380},Point{-676,189},Point{-610,704}}) {
        Session s;
        s.begin(area,p,1,0);
        CHECK(s.tick(120));
        const auto original=s.fold();
        auto n=original.normal;
        CHECK(s.input(Action::leftDown,p,true,130).consume && s.dragging());
        CHECK(!s.input(Action::motion,p+n,false,131).repaint);
        CHECK(s.input(Action::motion,p+n*105,false,145).repaint);
        CHECK(std::abs(s.fold().depth-original.depth-105)<0.001);
        CHECK(s.fold().revealed(p+n*110) && !original.revealed(p+n*110));
        CHECK(s.input(Action::motion,p-n*70,false,151).repaint);
        CHECK(!s.fold().revealed(p));
        CHECK(s.input(Action::leftUp,p-n*70,false,165).consume);
        CHECK(!s.dragging() && !s.tick(170));
        const auto adjusted=s.fold();
        CHECK(std::abs(adjusted.depth-original.depth+70)<0.001);
        CHECK(s.pin());
        s.release(182);
        const auto paper=p+n*(adjusted.depth-adjusted.along(p)+6);
        CHECK((adjusted.ink(paper)>>24)==255);
        CHECK(s.input(Action::leftDown,paper,true,190).consume && s.dragging());
        CHECK(s.input(Action::motion,paper+n*200,false,196).repaint);
        CHECK(s.input(Action::leftUp,paper+n*200,false,208).consume);
        CHECK(!s.dragging() && s.pinned() && s.fold().revealed(p));
        CHECK(std::abs(s.fold().back-original.back)<0.001);
        CHECK(std::abs(s.fold().radius-original.radius)<0.001);
        CHECK(s.input(Action::leftDown,p,true,211).consume && s.closing());
        CHECK(s.tick(425) && !s.active());
    }
    Session s;
    s.begin(area,{-910,390},1,0);
    s.tick(110);
    CHECK(s.input(Action::leftDown,{-910,390},true,115).consume);
    CHECK(s.input(Action::leftUp,{-910,390},true,118).consume && s.closing());
    s.begin(area,{-910,390},1,0);
    s.tick(110);
    CHECK(s.input(Action::leftDown,{-910,390},true,115).consume);
    CHECK(s.input(Action::motion,{4000,590},false,125).repaint);
    CHECK(s.fold().revealed({-280,490}));
    CHECK(s.input(Action::motion,{-4000,590},false,135).repaint);
    CHECK(!s.fold().revealed({-950,390}) && s.fold().depth>0);
    s.release(140);
    CHECK(!s.dragging() && s.closing());
    // Motion may have been coalesced. Apply the release coordinates too.
    s.begin(area,{-910,390},1,0);
    s.tick(110);
    const auto start=s.fold();
    CHECK(s.input(Action::leftDown,{-910,390},true,115).consume);
    CHECK(s.input(Action::leftUp,{-610,390},false,120).repaint);
    CHECK(s.held() && !s.dragging() && s.fold().depth>start.depth+250);

    // Catch a press at the trigger point before the opening animation reaches
    // the pointer. Never send that click through to the front application.
    s.begin(area,{-910,390},1,0);
    CHECK(s.tick(5) && !s.fold().revealed({-910,390}));
    CHECK(s.input(Action::leftDown,{-910,390},false,6).consume && s.dragging());
    CHECK(s.input(Action::leftUp,{-700,390},false,30).repaint);
    CHECK(s.held() && s.fold().depth>start.depth+190);
    s.release(40);
    CHECK(s.tick(260) && !s.active());
}

void stationary() {
    Session s;
    s.begin(area,{-1099,81},1,0);
    CHECK(s.tick(150));
    CHECK(s.press({-1099,81}));
    auto motion=[&](Point p) {return s.input(Action::motion,p,false,160).repaint;};
    CHECK(!motion({-1098,82})); // still inside the drag threshold
    CHECK(motion({-720,450}));
    CHECK(!motion({-720,450}));
    CHECK(motion({-721,450}));
    CHECK(motion({-50,450}));
    CHECK(!motion({120,450})); // both positions clamp to the same edge
    CHECK(motion({-330,450}));
    CHECK(s.input(Action::leftUp,{-330,450},true,170).consume);
    CHECK(!s.tick(171));
    s.dismiss(172);
    CHECK(s.tick(200));
    CHECK(!s.tick(200));
    CHECK(s.tick(373) && !s.active());
}

void bounds() {
    // A diagonal pull has a triangular flap. A full-width upload would
    // carry mostly transparent pixels beyond its two free edges.
    const Rect screen{0,0,1920,1080};
    auto diagonal=drag(screen,{0,0},{801,800},1);
    auto box=diagonal.band();
    CHECK(box.w<1000 && box.h<1000);
    // Exercise the real material, including the thin rim and both shadows,
    // independently of the optimized scan line limits and pixel writer.
    const Rect a{-391,-78,379,251};
    for(Point c:{Point{-391,-78},Point{-12,-78},Point{-391,173},Point{-12,173}}) {
        for(Point p:{Point{-140,130},Point{-220,92},Point{-390,172},Point{-13,-77},
                     Point{-20,159},Point{-390,45},Point{-391,42},Point{-218,173}}) {
            for(auto f:{drag(a,c,p,0.5),drag(a,c,p,2),drag(a,c,p,1.25).scaled(.18),
                        quick(a,p,1.5),quick(a,p,.75).scaled(.2)}) {
                if(f.depth<=0) continue;
                auto b=f.band();
                CHECK(b.empty() || intersect(a,b)==b);
                const int stride=b.w+3;
                std::vector<uint32_t> buffer(size_t(stride)*b.h,0xfefefefe);
                if(!b.empty()) f.raster(b,buffer.data(),stride);
                for(int y=a.y;y<a.bottom();y++) {
                    for(int x=a.x;x<a.right();x++) {
                        const Point sample{x+.5,y+.5};
                        const auto ref=f.ink(sample);
                        const auto pixel=b.contains(sample)?buffer[(y-b.y)*stride+x-b.x]:0u;
                        CHECK((pixel>>24)==(ref>>24));
                        for(unsigned shift: {0u,8u,16u})
                            CHECK(std::abs(int((pixel>>shift)&255)-int((ref>>shift)&255))<=1);
                    }
                }
                for(int y=0;y<b.h;y++) CHECK(buffer[y*stride+b.w]==0xfefefefe);
            }
        }
    }
}

void retina() {
    const Rect frame{-1200,-200,840,630};
    CHECK((localBottomUp({-1170,-140,250,170},frame)==Rect{30,400,250,170}));
    CHECK((localBottomUp({-1260,-400,780,520},frame)==Rect{-60,310,780,520}));
    auto f=quick(frame,{-450,-100},1);
    auto twice=f.pixels(2);
    CHECK((twice.area==Rect{-2400,-400,1680,1260}));
    for(int y=-195;y<430;y+=7)
        for(int x=-1195;x<-360;x+=5) {
            Point p{double(x),double(y)};
            CHECK(f.revealed(p)==twice.revealed(p*2));
            CHECK(f.ink(p)==twice.ink(p*2));
        }
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
#define CASE(name) if (std::string_view(argv[1]) == #name) { name(); return 0; }
        CASE(nearest) CASE(corners) CASE(clipped) CASE(lighting) CASE(tiles)
        CASE(pin) CASE(restore) CASE(wheel) CASE(swipe) CASE(chord) CASE(privacy) CASE(repeat)
        CASE(config) CASE(input) CASE(band) CASE(retina) CASE(bounds) CASE(stationary) CASE(resize)
        CASE(composition)
        throw std::runtime_error(std::string(argv[1]) + " unknown case");
    } catch(const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
