#pragma once
#include <windows.h>

namespace taskbareffect {
// Windows 10 composition attribute used to blur the background without fading icons.
inline bool Set(HWND window, bool translucent) {
    struct AccentPolicy { int state; int flags; DWORD color; int animation; };
    struct AttributeData { int attribute; void* data; SIZE_T size; };
    using SetAttribute = BOOL (WINAPI*)(HWND, AttributeData*);
    static auto apply = reinterpret_cast<SetAttribute>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
    if (!apply || !IsWindow(window)) return false;
    AccentPolicy policy{translucent ? 3 : 0, 0, 0x703B1B2C, 0};
    AttributeData data{19, &policy, sizeof(policy)};
    const bool success = apply(window, &data) != FALSE;
    if (!translucent && success) PostMessageW(window, WM_DWMCOMPOSITIONCHANGED, 0, 0);
    return success;
}
}
