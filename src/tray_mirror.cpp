#include "tray_mirror.h"
#include "fullscreen.h"
#include <algorithm>
#include <oleacc.h>

namespace {
constexpr wchar_t kMirrorClass[] = L"ZXZChargeTrayMirror";


}

namespace traymirror {
Mirror::~Mirror() { Reset(); }

void Mirror::Reset() {
    if (thumbnail) { DwmUnregisterThumbnail(thumbnail); thumbnail = nullptr; }
    if (window) { DestroyWindow(window); window = nullptr; }
    source = sourceTray = nullptr;
    sourceRect = lastPosition = lastSource = {};
    destination = {};
    visible = false;
}

void Mirror::Hide() {
    if (!window || !visible) return;
    DWM_THUMBNAIL_PROPERTIES properties{};
    properties.dwFlags = DWM_TNP_VISIBLE;
    properties.fVisible = FALSE;
    if (thumbnail) DwmUpdateThumbnailProperties(thumbnail, &properties);
    ShowWindow(window, SW_HIDE);
    visible = false;
}

int Mirror::Update(HINSTANCE instance, HWND taskbar, bool enabled) {
    HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr);
    HWND tray = primary ? FindWindowExW(primary, nullptr, L"TrayNotifyWnd", nullptr) : nullptr;
    if (!enabled || !primary || !tray || primary == taskbar) { Reset(); return 0; }
    if (source != primary || sourceTray != tray || (window && !IsWindow(window))) Reset();
    RECT bar{}, sourceBar{}, trayRect{};
    if (!GetWindowRect(taskbar, &bar) || !GetWindowRect(primary, &sourceBar) || !GetWindowRect(tray, &trayRect)) { Reset(); return 0; }
    if (bar.bottom - bar.top > bar.right - bar.left || sourceBar.bottom - sourceBar.top > sourceBar.right - sourceBar.left) { Reset(); return 0; }
    source = primary;
    sourceTray = tray;
    sourceRect = trayRect;
    MapWindowPoints(nullptr, primary, reinterpret_cast<POINT*>(&sourceRect), 2);
    const int sourceDpi = std::max(96u, GetDpiForWindow(primary));
    const int targetDpi = std::max(96u, GetDpiForWindow(taskbar));
    const int width = MulDiv(trayRect.right - trayRect.left, targetDpi, sourceDpi);
    if (width <= 0 || width > (bar.right - bar.left) / 2) { Reset(); return 0; }
    destination = {width, bar.bottom - bar.top};
    if (!EnsureWindow(instance, taskbar, kMirrorClass)) return 0;
    MONITORINFO monitor{sizeof(monitor)};
    const bool onScreen = GetMonitorInfoW(MonitorFromWindow(taskbar, MONITOR_DEFAULTTONEAREST), &monitor) &&
                          bar.top < monitor.rcMonitor.bottom && bar.bottom > monitor.rcMonitor.top;
    const bool show = onScreen && IsWindowVisible(taskbar) && !fullscreen::CoversTaskbar(taskbar);
    RECT position{bar.right - width, bar.top, bar.right, bar.bottom};
    if (!Commit(position, show)) return 0;
    return width;
}

bool Mirror::EnsureWindow(HINSTANCE instance, HWND taskbar, const wchar_t* className) {
    if (window) return true;
    WNDCLASSW wc{};
    if (!GetClassInfoW(instance, className, &wc)) {
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = Proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = className;
        if (!RegisterClassW(&wc)) return false;
    }
    window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, className, L"ZXZ Charge · Barra",
                             WS_POPUP, 0, 0, 1, 1, taskbar, nullptr, instance, this);
    if (!window) return false;
    MARGINS glass{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(window, &glass);
    if (FAILED(DwmRegisterThumbnail(window, source, &thumbnail))) { Reset(); return false; }
    return true;
}

bool Mirror::Commit(const RECT& position, bool show) {
    if (EqualRect(&position, &lastPosition) && EqualRect(&sourceRect, &lastSource) && show == visible) return true;
    DWM_THUMBNAIL_PROPERTIES properties{};
    properties.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_VISIBLE |
                         DWM_TNP_OPACITY | DWM_TNP_SOURCECLIENTAREAONLY;
    properties.rcDestination = {0, 0, destination.cx, destination.cy};
    properties.rcSource = sourceRect;
    properties.opacity = 255;
    properties.fVisible = show;
    properties.fSourceClientAreaOnly = TRUE;
    if (FAILED(DwmUpdateThumbnailProperties(thumbnail, &properties))) { Reset(); return false; }
    SetWindowPos(window, HWND_TOP, position.left, position.top, destination.cx, destination.cy,
                 SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    lastPosition = position;
    lastSource = sourceRect;
    visible = show;
    return true;
}

bool Mirror::UpdateRegion(HINSTANCE instance, HWND taskbar, const RECT& sourceArea, const RECT& screenArea) {
    HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!primary || primary == taskbar) { Reset(); return false; }
    if (source != primary || (window && !IsWindow(window))) Reset();
    source = primary;
    sourceRect = sourceArea;
    destination = {screenArea.right - screenArea.left, screenArea.bottom - screenArea.top};
    if (!EnsureWindow(instance, taskbar, L"ZXZChargeAppMirror")) return false;
    return Commit(screenArea, IsWindowVisible(taskbar) && !fullscreen::CoversTaskbar(taskbar));
}

std::vector<RECT> RunningButtons() {
    std::vector<RECT> buttons;
    HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!primary) return buttons;
    HWND taskList = nullptr;
    EnumChildWindows(primary, [](HWND child, LPARAM data) -> BOOL {
        wchar_t name[128]{};
        GetClassNameW(child, name, ARRAYSIZE(name));
        if (!lstrcmpW(name, L"MSTaskListWClass")) {
            *reinterpret_cast<HWND*>(data) = child;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&taskList));
    if (!taskList) return buttons;
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IAccessible* accessible = nullptr;
    if (SUCCEEDED(AccessibleObjectFromWindow(taskList, OBJID_CLIENT, IID_IAccessible,
                                            reinterpret_cast<void**>(&accessible)))) {
        long count = 0;
        accessible->get_accChildCount(&count);
        for (long index = 1; index <= std::min(count, 1024L); ++index) {
            VARIANT child{}, state{};
            child.vt = VT_I4;
            child.lVal = index;
            const HRESULT read = accessible->get_accState(child, &state);
            // Classic taskbar running groups expose HASPOPUP; closed pinned shortcuts do not.
            const bool running = SUCCEEDED(read) && state.vt == VT_I4 &&
                                 (state.lVal & STATE_SYSTEM_HASPOPUP) && !(state.lVal & STATE_SYSTEM_INVISIBLE);
            VariantClear(&state);
            if (!running) continue;
            long left = 0, top = 0, width = 0, height = 0;
            if (FAILED(accessible->accLocation(&left, &top, &width, &height, child)) || width <= 0 || height <= 0)
                continue;
            RECT rect{left, top, left + width, top + height};
            MapWindowPoints(nullptr, primary, reinterpret_cast<POINT*>(&rect), 2);
            buttons.push_back(rect);
        }
        accessible->Release();
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
    return buttons;
}

void Mirror::Forward(UINT message, WPARAM keys, LPARAM point) {
    if (!IsWindow(source) || destination.cx <= 0 || destination.cy <= 0) return;
    POINT local{static_cast<short>(LOWORD(point)), static_cast<short>(HIWORD(point))};
    if (message == WM_MOUSEWHEEL) ScreenToClient(window, &local);
    POINT mapped{sourceRect.left + MulDiv(local.x, sourceRect.right - sourceRect.left, destination.cx),
                 sourceRect.top + MulDiv(local.y, sourceRect.bottom - sourceRect.top, destination.cy)};
    HWND target = source;
    for (int depth = 0; depth < 12; ++depth) {
        HWND child = ChildWindowFromPointEx(target, mapped, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
        if (!child || child == target) break;
        MapWindowPoints(target, child, &mapped, 1);
        target = child;
    }
    if (message == WM_MOUSEWHEEL) ClientToScreen(target, &mapped);
    if (message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP) {
        DWORD process = 0;
        GetWindowThreadProcessId(target, &process);
        if (process) AllowSetForegroundWindow(process);
    }
    PostMessageW(target, message, keys, MAKELPARAM(mapped.x, mapped.y));
}

LRESULT CALLBACK Mirror::Proc(HWND h, UINT message, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<Mirror*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<Mirror*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (self) {
        switch (message) {
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
            case WM_RBUTTONDOWN: case WM_RBUTTONUP:
            case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MOUSEWHEEL:
                self->Forward(message, wp, lp);
                return 0;
        }
    }
    return DefWindowProcW(h, message, wp, lp);
}
}
