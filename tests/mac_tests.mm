#import "macos/Desktop.h"
#include "check.hpp"

namespace {
void pointerPairs() {
    using namespace peek;
    // No system event posting, permission prompts or desktop access.
    mac::Buttons buttons;
    Session session;
    const peek::Rect area{0,0,800,500};
    const peek::Point p{750,250};
    session.begin(area,p,1,0);
    session.tick(120);
    CHECK(!buttons.press(session,Action::leftDown,{300,290},false,121).consume);
    CHECK(!buttons.pending());
    CHECK(buttons.press(session,Action::middleDown,p,true,122).consume && session.pinned());
    CHECK(buttons.press(session,Action::leftDown,p,true,123).consume && session.closing());
    CHECK(session.tick(500) && !session.active());
    CHECK(buttons.pending());
    CHECK(!buttons.release(session,kCGEventRightMouseUp,p,510).consume);
    CHECK(buttons.release(session,kCGEventOtherMouseUp,p,520).consume);
    CHECK(buttons.pending());
    CHECK(buttons.release(session,kCGEventLeftMouseUp,p,530).consume);
    CHECK(!buttons.pending());
    CHECK(!buttons.release(session,kCGEventLeftMouseUp,p,540).consume);
    session.begin(area,p,1,600);
    session.tick(720);
    CHECK(buttons.press(session,Action::leftDown,{2,2},true,730).consume);
    CHECK(buttons.drag(session,{350,190}).repaint);
    session.release(740);
    CHECK(session.tick(1000) && !session.active());
    CHECK(buttons.drag(session,{500,300}).consume);
    CHECK(buttons.release(session,kCGEventLeftMouseUp,p,1010).consume);
    CHECK(!buttons.drag(session,p).consume);
    session.begin(area,p,1,1200);
    session.tick(1320);
    CHECK(buttons.press(session,Action::rightDown,p,true,1325).consume);
    buttons.clear();
    CHECK(!buttons.pending() && !buttons.release(session,kCGEventRightMouseUp,p,1340).consume);
    session.begin(area,p,1,1500);
    session.tick(1620);
    CHECK(buttons.press(session,Action::leftDown,p,true,1625).consume);
    const double initial=session.fold().depth;
    CHECK(buttons.drag(session,{450,250}).repaint);
    CHECK(session.fold().depth>initial+250);
    CHECK(!buttons.drag(session,{450,250}).repaint);
    CHECK(buttons.release(session,kCGEventLeftMouseUp,{565,250},1640).repaint);
    CHECK(session.held() && session.fold().depth<initial+200 && !buttons.pending());
    CHECK(session.pin());
    const peek::Point paper{490,250};
    CHECK((session.fold().ink(paper)>>24)==255);
    CHECK(buttons.press(session,Action::leftDown,paper,true,1650).consume);
    CHECK(buttons.release(session,kCGEventLeftMouseUp,{700,250},1660).repaint);
    CHECK(session.pinned() && session.fold().depth<initial);
}
}

int main(int argc, char** argv) {
    @autoreleasepool {
        try {
            if(argc==2 && std::string_view(argv[1])=="pointer") {
                pointerPairs();
                return 0;
            }
            using peek::mac::keyCode;
            CHECK(keyCode(*peek::parseChord("Ctrl+Alt+P"))==kVK_ANSI_P);
            CHECK(keyCode(*peek::parseChord("Ctrl+A"))==kVK_ANSI_A);
            CHECK(keyCode(*peek::parseChord("Alt+0"))==kVK_ANSI_0);
            CHECK(keyCode(*peek::parseChord("Ctrl+F20"))==kVK_F20);
            CHECK(!keyCode(*peek::parseChord("Ctrl+F21")));
            CHECK(!keyCode(peek::Chord{}));
            std::vector<peek::mac::Entry> windows{
                {31,7,{-400,-40,390,400},false},
                {41,2,{-600,-40,600,400},false},
                {51,5,{-600,-40,600,400},true},
                {61,5,{-600,-40,600,400},false}
            };
            auto selection=peek::mac::select(windows,7,{-160,20});
            CHECK(selection && selection->front.id==31);
            CHECK(selection->below.size()==1 && selection->below.front().id==41);
            CHECK(peek::mac::valid(*selection,0,windows,7));
            CHECK(!peek::mac::valid(*selection,0,windows,2));
            CHECK(!peek::mac::valid(*selection,1,windows,7));
            CHECK(!peek::mac::select(windows,2,{-160,20}));
            auto stack=windows;
            stack.insert(stack.begin()+1,peek::mac::Entry{37,8,{-480,80,220,130},false});
            stack.insert(stack.begin()+3,peek::mac::Entry{43,9,{-410,-40,400,400},false});
            auto layers=peek::mac::select(stack,7,{-160,20});
            CHECK(layers && layers->below.size()==3);
            auto sources=peek::mac::visible(*layers,0);
            CHECK(sources.size()==2 && sources[0].id==37 && sources[1].id==41);
            CHECK(peek::mac::visible(*layers,1).size()==1);
            CHECK(peek::mac::visible(*layers,2).front().id==43);
            CHECK(peek::mac::valid(*layers,0,stack,7));
            stack[2].bounds.w--;
            CHECK(!peek::mac::valid(*layers,0,stack,7));
            stack[2].blocked=true;
            CHECK(!peek::mac::valid(*layers,0,stack,7));
            windows[1].bounds.w++;
            CHECK(!peek::mac::valid(*selection,0,windows,7));
            windows[1].bounds.w--;
            windows[1].pid=8;
            CHECK(!peek::mac::valid(*selection,0,windows,7));
            windows[1].blocked=true;
            CHECK(!peek::mac::select(windows,7,{-160,20}));
            windows[0].blocked=true;
            CHECK(!peek::mac::select(windows,7,{-160,20}));
            return 0;
        } catch(const std::exception& e) {
            std::cerr<<e.what()<<"\n";
            return 1;
        }
    }
}
