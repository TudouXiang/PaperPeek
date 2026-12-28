#import "macos/Desktop.h"
#include "check.hpp"

int main() {
    @autoreleasepool {
        try {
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
