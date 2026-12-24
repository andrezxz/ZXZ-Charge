#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <vector>
#include <cwchar>

namespace fullscreen {
struct MonitorState {
    HMONITOR monitor = nullptr;
    RECT bounds{};
    bool resolved = false;
    bool covered = false;
};
inline std::vector<MonitorState>& States() {
    static std::vector<MonitorState> states;
    return states;
}

inline bool CoversBounds(const RECT& window, const RECT& monitor) {
    constexpr int tolerance = 2;
    return window.left <= monitor.left + tolerance && window.top <= monitor.top + tolerance &&
           window.right >= monitor.right - tolerance && window.bottom >= monitor.bottom - tolerance;
}

inline void Refresh() {
    auto& states = States();
    states.clear();
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT bounds, LPARAM data) -> BOOL {
        reinterpret_cast<std::vector<MonitorState>*>(data)->push_back({monitor, *bounds, false, false});
        return TRUE;
    }, reinterpret_cast<LPARAM>(&states));
    EnumDesktopWindows(GetThreadDesktop(GetCurrentThreadId()), [](HWND window, LPARAM data) -> BOOL {
        if (!IsWindowVisible(window) || IsIconic(window)) return TRUE;
        const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (style & (WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) return TRUE;
        wchar_t name[128]{};
        GetClassNameW(window, name, ARRAYSIZE(name));
        if (!lstrcmpW(name, L"Progman") || !lstrcmpW(name, L"WorkerW") ||
            !lstrcmpW(name, L"Shell_TrayWnd") || !lstrcmpW(name, L"Shell_SecondaryTrayWnd") ||
            !wcsncmp(name, L"ZXZCharge", 9)) return TRUE;
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
        RECT rect{};
        if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))) &&
            !GetWindowRect(window, &rect)) return TRUE;
        if (rect.right <= rect.left || rect.bottom <= rect.top) return TRUE;
        auto& monitors = *reinterpret_cast<std::vector<MonitorState>*>(data);
        bool unresolved = false;
        for (auto& monitor : monitors) {
            if (monitor.resolved) continue;
            const POINT center{monitor.bounds.left + (monitor.bounds.right - monitor.bounds.left) / 2,
                               monitor.bounds.top + (monitor.bounds.bottom - monitor.bounds.top) / 2};
            if (PtInRect(&rect, center)) {
                monitor.resolved = true;
                monitor.covered = CoversBounds(rect, monitor.bounds);
            } else unresolved = true;
        }
        return unresolved ? TRUE : FALSE;
    }, reinterpret_cast<LPARAM>(&states));
}

inline bool CoversTaskbar(HWND taskbar) {
    const HMONITOR monitor = MonitorFromWindow(taskbar, MONITOR_DEFAULTTONEAREST);
    for (const auto& state : States()) if (state.monitor == monitor) return state.covered;
    return false;
}
}
