#pragma once
#include "desktop.hpp"
#include <functional>

namespace peek::win {

inline constexpr int openSettings=401, practice=402, quit=403;
using Save = std::function<std::wstring(const Settings&)>;

class Panels {
public:
    Panels(HWND receiver, Save save);
    Panels(const Panels&)=delete;
    ~Panels();
    void settings(const Settings& cfg,std::wstring status={});
    void demo(const Settings& cfg);
    bool route(MSG& message);
    bool isSettings(HWND window) const { return settings_ && settings_==window; }
private:
    static LRESULT CALLBACK dispatch(HWND,UINT,WPARAM,LPARAM);
    LRESULT handle(HWND,UINT,WPARAM,LPARAM);
    void closeDemo();
    void addControls(HWND w);
    void saveSettings();
    void paint(HWND,HDC);
    void layout(HWND);
    HWND receiver_{},settings_{},sheets_[3]{},address_{};
    HFONT uiFont_{},demoFont_{};
    Save save_;
    std::wstring status_,combo_;
};
} // namespace peek::win
