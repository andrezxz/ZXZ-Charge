#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <vector>

namespace traymirror {
std::vector<RECT> RunningButtons();

class Mirror {
public:
    ~Mirror();
    int Update(HINSTANCE instance, HWND taskbar, bool enabled);
    bool UpdateRegion(HINSTANCE instance, HWND taskbar, const RECT& sourceArea, const RECT& screenArea);
    void Hide();
    void Reset();
private:
    HWND window = nullptr;
    HWND source = nullptr;
    HWND sourceTray = nullptr;
    HTHUMBNAIL thumbnail = nullptr;
    RECT sourceRect{};
    SIZE destination{};
    RECT lastPosition{};
    RECT lastSource{};
    bool visible = false;
    bool EnsureWindow(HINSTANCE instance, HWND taskbar, const wchar_t* className);
    bool Commit(const RECT& screenArea, bool show);
    void Forward(UINT message, WPARAM keys, LPARAM point);
    static LRESULT CALLBACK Proc(HWND h, UINT message, WPARAM wp, LPARAM lp);
};
}
