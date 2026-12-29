#pragma once

#include "fold.hpp"
#include <string>
#include <string_view>

namespace peek {

struct Surface {
    uintptr_t id{};
    Rect bounds{};
    bool blocked{};
};

struct Piece {
    Surface source;
    Rect bounds;
};

// Front-to-back order. An excluded or protected surface is a barrier, never
// a hint to search behind it.
std::vector<Surface> layers(Rect front, const std::vector<Surface>& stack);
// Return the disjoint visible pieces of the stack after peeling 'first'
// complete windows. Bounds remain in desktop coordinates for source cropping.
std::vector<Piece> compose(Rect front, const std::vector<Surface>& stack, size_t first);

struct Chord {
    bool ctrl{}, alt{}, shift{};
    std::string key;
    std::string str() const;
    bool operator==(const Chord&) const = default;
};
std::optional<Chord> parseChord(std::string_view value);
inline constexpr const char* defaultChord = "Ctrl+Alt+P";

struct Settings {
    Chord chord=*parseChord(defaultChord);
    int restoreMs=200;
    std::string exclude;
    bool excluded(std::string_view application) const;
    std::string text() const;
};
std::optional<Settings> readSettings(std::string_view value);

enum class Action { motion, leftDown, leftUp, rightDown, middleDown, wheel, horizontal };
struct Response { bool consume{},repaint{}; };

class Session {
public:
    void begin(Rect area, Point pointer, double scale, double now, int returnMs = 200);
    bool active() const { return state_!=State::Idle; }
    bool pinned() const { return state_==State::Pinned; }
    bool held() const { return state_==State::Held; }
    bool closing() const { return state_==State::Closing; }
    bool dragging() const { return anchor_.has_value() || resizing_; }
    bool animating() const {return closing() || (held() && !resizing_ && current_.depth!=target_.depth);}
    const Fold& fold() const { return current_; }
    size_t index() const { return index_; }
    bool press(Point pointer);
    bool move(Point pointer);
    void lift(double now);
    bool pin();
    void release(double now);
    void dismiss(double now);
    void abort();
    bool scroll(int delta, size_t count);
    Response input(Action action, Point pointer, bool covered, double now, int delta=0);
    // Returns true when a changed frame needs to be submitted.
    bool tick(double now);
private:
    enum class State { Idle, Held, Pinned, Closing };
    State state_{};
    Rect area_{};
    std::optional<Point> anchor_;
    Point down_{};
    Fold profile_{};
    double grabDepth_{};
    bool moved_{},resizing_{};
    int remainder_{}, duration_{200};
    int horizontal_{};
    double lastHorizontal_{};
    bool swiped_{};
    size_t index_{};
    double started_{}, scale_{1};
    Fold target_{}, current_{};
};

} // namespace peek
