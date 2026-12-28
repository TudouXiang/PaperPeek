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
    CHECK(!buttons.release(session,kCGEventRightMouseUp,510));
    CHECK(buttons.release(session,kCGEventOtherMouseUp,520));
    CHECK(buttons.pending());
    CHECK(buttons.release(session,kCGEventLeftMouseUp,530));
    CHECK(!buttons.pending());
    CHECK(!buttons.release(session,kCGEventLeftMouseUp,540));
    session.begin(area,p,1,600);
    session.tick(720);
    CHECK(buttons.press(session,Action::leftDown,{2,2},true,730).consume);
    CHECK(buttons.drag(session,{350,190}));
    session.release(740);
    CHECK(session.tick(1000) && !session.active());
    CHECK(buttons.drag(session,{500,300}));
    CHECK(buttons.release(session,kCGEventLeftMouseUp,1010));
    CHECK(!buttons.drag(session,p));
    session.begin(area,p,1,1200);
    session.tick(1320);
    CHECK(buttons.press(session,Action::rightDown,p,true,1325).consume);
    buttons.clear();
    CHECK(!buttons.pending() && !buttons.release(session,kCGEventRightMouseUp,1340));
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
