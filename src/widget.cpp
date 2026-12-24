#include "widget.h"
#include "style.h"
#include "music.h"
#include "tray_mirror.h"
#include "taskbar_effect.h"
#include "fullscreen.h"
#include <memory>
#include <cstdlib>

#include <commctrl.h>
#include "graphics_session.h"
#include <shlwapi.h>
#include <algorithm>

namespace {

HWND g_notify;
HINSTANCE g_inst;
UINT g_clickMsg;
bool g_light;
std::vector<WidgetItem> g_items;
std::wstring g_batteryTip;
music::State g_music;
bool g_showBatteries = true;
int g_musicTitleWidth = 145;
bool g_mirrorTray = true;
bool g_primaryAppsOnly = false;
bool g_translucent = true;

const wchar_t* kClass = L"ZXZChargeWidget";

int DeviceIconResource(DeviceKind kind) {
    switch (kind) {
        case DeviceKind::Mouse:    return 300;
        case DeviceKind::Gamepad:  return 301;
        case DeviceKind::Keyboard: return 302;
        case DeviceKind::Headset:  return 303;
        default:                   return 304;
    }
}
constexpr wchar_t kBolt = 0xE945;            // LightningBolt
constexpr wchar_t kBatteryUnknown = 0xE996;  // shown when there is nothing to display

// Creates a font, falling back when the preferred face is not installed (GDI would silently substitute).
HFONT MakeFont(int px, int weight, const wchar_t* face, const wchar_t* fallback) {
    for (const wchar_t* f : { face, fallback }) {
        HFONT h = CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              ANTIALIASED_QUALITY, DEFAULT_PITCH, f);
        HDC dc = CreateCompatibleDC(nullptr);
        HGDIOBJ o = SelectObject(dc, h);
        wchar_t got[LF_FACESIZE] = {};
        GetTextFaceW(dc, LF_FACESIZE, got);
        SelectObject(dc, o);
        DeleteDC(dc);
        if (!_wcsicmp(got, f) || f == fallback) return h;
        DeleteObject(h);
    }
    return nullptr;
}

// Grayscale coverage mask of a string, cropped to its ink bounds.
struct Mask {
    int w = 0, h = 0;
    std::vector<BYTE> a;
};

Mask RenderMask(const std::wstring& s, HFONT font) {
    Mask m;
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ of = SelectObject(dc, font);
    SIZE sz;
    GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &sz);
    int W = sz.cx + 8, H = sz.cy + 8;
    BITMAPINFO bi{};
    bi.bmiHeader = { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB };
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ ob = SelectObject(dc, bmp);
    memset(bits, 0, (size_t)W * H * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    TextOutW(dc, 4, 4, s.c_str(), (int)s.size());
    GdiFlush();
    auto* p = static_cast<DWORD*>(bits);
    int x0 = W, y0 = H, x1 = -1, y1 = -1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (p[y * W + x] & 0xFF) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 >= 0) {
        m.w = x1 - x0 + 1;
        m.h = y1 - y0 + 1;
        m.a.resize((size_t)m.w * m.h);
        for (int y = 0; y < m.h; y++)
            for (int x = 0; x < m.w; x++) m.a[y * m.w + x] = (BYTE)(p[(y0 + y) * W + x0 + x] & 0xFF);
    }
    SelectObject(dc, ob);
    SelectObject(dc, of);
    DeleteObject(bmp);
    DeleteDC(dc);
    return m;
}

Mask LoadDeviceIcon(DeviceKind kind, int size) {
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(DeviceIconResource(kind)), RT_RCDATA);
    if (!GraphicsReady() || !resource) return {};
    const auto* bytes = static_cast<const BYTE*>(LockResource(LoadResource(module, resource)));
    if (!bytes) return {};
    IStream* stream = SHCreateMemStream(bytes, SizeofResource(module, resource));
    if (!stream) return {};
    Mask mask;
    {
        Gdiplus::Bitmap png(stream);
        Gdiplus::Bitmap scaled(size, size, PixelFormat32bppARGB);
        Gdiplus::Graphics graphics(&scaled);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if (png.GetLastStatus() == Gdiplus::Ok &&
            graphics.DrawImage(&png, 0, 0, size, size) == Gdiplus::Ok) {
            mask = {size, size, std::vector<BYTE>(static_cast<size_t>(size) * size)};
            for (int y = 0; y < size; ++y) {
                for (int x = 0; x < size; ++x) {
                    Gdiplus::Color pixel;
                    if (scaled.GetPixel(x, y, &pixel) == Gdiplus::Ok)
                        mask.a[y * size + x] = pixel.GetAlpha();
                }
            }
        }
    }
    stream->Release();
    return mask;
}

struct Rgb { int r, g, b; };

struct Canvas {
    int w, h;
    std::vector<DWORD> px;  // premultiplied BGRA
    Canvas(int w_, int h_) : w(w_), h(h_), px((size_t)w_ * h_, 0) {}
    void Blend(int x, int y, Rgb c, int a) {  // source-over, a = 0..255
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        DWORD d = px[y * w + x];
        int inv = 255 - a;
        int da = d >> 24, dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
        int oa = a + da * inv / 255;
        int orr = c.r * a / 255 + dr * inv / 255;
        int og = c.g * a / 255 + dg * inv / 255;
        int ob = c.b * a / 255 + db * inv / 255;
        px[y * w + x] = ((DWORD)oa << 24) | ((DWORD)orr << 16) | ((DWORD)og << 8) | (DWORD)ob;
    }
    void Draw(const Mask& m, int x, int y, Rgb c, int alpha) {
        for (int j = 0; j < m.h; j++)
            for (int i = 0; i < m.w; i++) Blend(x + i, y + j, c, m.a[j * m.w + i] * alpha / 255);
    }
};

struct Piece {
    Mask m;
    Rgb color;
    int alpha;
    int gapAfter;
    bool pulse = false;
    bool rateBadge = false;
};
constexpr UINT_PTR kChargingTimer = 1;
constexpr UINT kChargingFrameMs = 250;
constexpr unsigned kChargingFrames = 12;
int ChargingAlpha(unsigned phase) {
    constexpr int levels[kChargingFrames] = {110,120,145,175,210,240,255,240,210,175,145,120};
    return levels[phase % kChargingFrames];
}

struct TaskbarWidget {
    HWND g_wnd = nullptr, g_taskbar = nullptr, g_tip = nullptr, g_rebar = nullptr;
    bool g_hover = false;
    bool secondary = false;
    bool hidApps = false;
    HWND g_clock = nullptr;
    bool hidClock = false;
    bool appliedTranslucency = false;
    bool loweredFullscreenBar = false;
    bool wasTopmost = false;
    bool animationRunning = false;
    std::vector<Piece> cachedPieces;
    std::unique_ptr<Canvas> baseFrame, frame;
    HDC renderDC = nullptr;
    HBITMAP renderBitmap = nullptr;
    HGDIOBJ previousBitmap = nullptr;
    void* renderBits = nullptr;
    SIZE renderSize{};
    std::wstring g_tipText;
    RECT g_lastTray{}, g_lastBar{};
    int g_lastW = -1, g_lastDpi = 0;
    SIZE g_size{};
    RECT g_previous{}, g_toggle{}, g_next{};
    int g_musicStart = -1;
    traymirror::Mirror mirror;

    ~TaskbarWidget() { Destroy(); }
    int Dpi() const {
        const UINT dpi = g_taskbar ? GetDpiForWindow(g_taskbar) : 0;
        return dpi ? static_cast<int>(dpi) : 96;
    }
    int Px(int value) const { return MulDiv(value, Dpi(), 96); }
    std::vector<Piece> Layout(int& width);
    void Paint();
    void PaintFrame(unsigned phase);
    void UpdateAnimation();
    void StopAnimation();
    void ReleaseSurface();
    bool EnsureSurface(int width, int height);
    void UpdateTooltip();
    bool Create(HWND taskbar);
    void Destroy();
    bool Alive() const;
    bool Reposition();
    LRESULT Handle(HWND h, UINT msg, WPARAM wp, LPARAM lp);
};
std::vector<std::unique_ptr<TaskbarWidget>> g_widgets;

std::vector<Piece> TaskbarWidget::Layout(int& width) {
    Rgb fg = g_light ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 };
    Rgb charge = g_light ? Rgb{ 78, 40, 158 } : Rgb{ 219, 207, 255 };
    if (style::theme == 3) charge = g_light ? Rgb{162,25,50} : Rgb{255,189,196};
    else if (style::theme) charge = fg;
    const int delta = (style::size-1)*2;
    HFONT icons = MakeFont(Px(16 + delta), FW_NORMAL, L"Segoe Fluent Icons", L"Segoe MDL2 Assets");
    HFONT bolt = MakeFont(Px(11), FW_NORMAL, L"Segoe Fluent Icons", L"Segoe MDL2 Assets");
    HFONT hzFont = MakeFont(Px(12 + delta), FW_SEMIBOLD, L"Segoe UI Semibold", L"Segoe UI");
    HFONT batteryFont = MakeFont(Px(13 + delta), FW_SEMIBOLD, L"Segoe UI Semibold", L"Segoe UI");
    HFONT text = MakeFont(Px(13), FW_NORMAL, L"Segoe UI Variable Text", L"Segoe UI");

    std::vector<Piece> out;
    if (g_showBatteries && g_items.empty()) out.push_back({ RenderMask(std::wstring(1, kBatteryUnknown), icons), fg, 110, 0 });
    for (size_t i = 0; g_showBatteries && i < g_items.size(); i++) {
        const auto& it = g_items[i];
        const int a = it.dim && !it.pollingHz ? 155 : 255;
        const Rgb value = it.low ? (g_light ? Rgb{177, 30, 41} : Rgb{255, 144, 133}) :
            it.percent < 0 ? fg : it.percent <= 35 ? (g_light ? Rgb{136,79,0} : Rgb{255,202,103}) :
            (g_light ? Rgb{0,105,75} : Rgb{115,232,185});
        out.push_back({LoadDeviceIcon(it.kind, Px(18 + delta)), fg, a, Px(5)});
        if ((style::fields != 2 || !it.pollingHz) && (!it.text.empty() || it.percent >= 0)) {
            const auto label = it.text.empty() ? std::to_wstring(it.percent) + L"%" : it.text;
            out.push_back({RenderMask(label, batteryFont), value, a, Px(3)});
        }
        if (it.charging) out.push_back({RenderMask(std::wstring(1, kBolt), bolt), charge, 255, 0, true});
        if (style::fields != 1 && it.kind == DeviceKind::Mouse && it.pollingHz > 0) {
            std::wstring rate;
            if (it.pollingHz >= 950) {
                const int tenths = (it.pollingHz + 50) / 100;
                rate = std::to_wstring(tenths / 10);
                if (tenths % 10) rate += L"," + std::to_wstring(tenths % 10);
                rate += L" kHz";
            } else {
                rate = std::to_wstring(it.pollingHz) + L" Hz";
            }
            out.back().gapAfter = Px(12);
            out.push_back({RenderMask(rate, hzFont), charge, 255, 0, false, true});
        }
        out.back().gapAfter = (out.back().rateBadge ? Px(6) : 0) + (i + 1 < g_items.size() ? Px(14) : 0);
    }
    g_musicStart = -1;
    if (g_music.available) {
        if (!out.empty()) out.back().gapAfter += Px(14);
        int start = Px(8);
        for (const auto& piece : out) start += piece.m.w + piece.gapAfter;
        g_musicStart = start;
        if (g_musicTitleWidth > 0) {
            std::wstring label = g_music.title;
            HDC measure = CreateCompatibleDC(nullptr);
            HGDIOBJ oldFont = SelectObject(measure, text);
            SIZE size{};
            while (label.size() > 1) {
                std::wstring candidate = label == g_music.title ? label : label + L"…";
                GetTextExtentPoint32W(measure, candidate.c_str(), static_cast<int>(candidate.size()), &size);
                if (size.cx <= Px(g_musicTitleWidth)) { label = std::move(candidate); break; }
                label.pop_back();
                if (!label.empty() && label.back() >= 0xD800 && label.back() <= 0xDBFF) label.pop_back();
            }
            SelectObject(measure, oldFont);
            DeleteDC(measure);
            out.push_back({RenderMask(label, text), charge, 255, Px(10)});
            start += out.back().m.w + out.back().gapAfter;
        }
        const wchar_t glyphs[] = {0xE892, g_music.playing ? wchar_t(0xE769) : wchar_t(0xE768), 0xE893};
        RECT* targets[] = {&g_previous, &g_toggle, &g_next};
        for (int i = 0; i < 3; ++i) {
            auto mask = RenderMask(std::wstring(1, glyphs[i]), icons);
            const int gap = std::max(Px(6), Px(24) - mask.w);
            *targets[i] = {start - Px(3), 0, start + mask.w + gap - Px(3), 0};
            start += mask.w + gap;
            out.push_back({std::move(mask), charge, 255, gap});
        }
    }
    DeleteObject(icons);
    DeleteObject(bolt);
    DeleteObject(hzFont);
    DeleteObject(batteryFont);
    DeleteObject(text);

    width = out.empty() ? 0 : Px(8) * 2;
    for (auto& p : out) width += p.m.w + p.gapAfter;
    return out;
}

void TaskbarWidget::Paint() {
    if (!g_wnd) return;
    RECT bar;
    GetClientRect(g_taskbar, &bar);
    int H = bar.bottom - bar.top;
    int W = 0;
    cachedPieces = Layout(W);
    if (W <= 0 || H <= 0) {
        g_size = {0, H};
        StopAnimation();
        ShowWindow(g_wnd, SW_HIDE);
        return;
    }
    if (!baseFrame || baseFrame->w != W || baseFrame->h != H) {
        baseFrame = std::make_unique<Canvas>(W,H);
        frame = std::make_unique<Canvas>(W,H);
    }
    Canvas& cv = *baseFrame;

    // Nearly transparent background so the whole strip receives mouse input,
    // plus a rounded hover highlight like the system tray icons have.
    for (auto& p : cv.px) p = 0x01000000;
    if (g_hover) {
        int inset = Px(4), r = Px(4);
        Rgb hc = g_light ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 };
        int ha = g_light ? 20 : 26;
        for (int y = inset; y < H - inset; y++)
            for (int x = 0; x < W; x++) {
                int dx = x < r ? r - x : (x >= W - r ? x - (W - r - 1) : 0);
                int dy = y < inset + r ? inset + r - y : (y >= H - inset - r ? y - (H - inset - r - 1) : 0);
                if (dx * dx + dy * dy <= r * r) cv.Blend(x, y, hc, ha);
            }
    }

    int x = Px(8);
    for (const auto& piece : cachedPieces) {
        if (piece.rateBadge) {
            const int pad = Px(6), height = std::min(H - 2, Px(20)), radius = Px(6);
            const int width = piece.m.w + 2 * pad;
            const Rgb tint = style::theme == 3 ? Rgb{246,54,81} : style::theme ? (g_light ? Rgb{0,0,0}:Rgb{255,255,255}) : g_light ? Rgb{102, 60, 200} : Rgb{157, 123, 255};
            for (int y = 0; y < height; ++y) {
                for (int col = 0; col < width; ++col) {
                    const int dx = std::max({radius - col, col - width + 1 + radius, 0});
                    const int dy = std::max({radius - y, y - height + 1 + radius, 0});
                    const int coverage = std::clamp(radius * radius + radius - dx * dx - dy * dy, 0, 2 * radius);
                    cv.Blend(x - pad + col, (H - height) / 2 + y, tint, coverage * (g_light ? 35 : 58) / (2 * radius));
                }
            }
        }
        if (!piece.pulse) cv.Draw(piece.m, x, (H - piece.m.h) / 2, piece.color, piece.alpha);
        x += piece.m.w + piece.gapAfter;
    }
    g_size = {W,H};
    PaintFrame(static_cast<unsigned>((GetTickCount64() / kChargingFrameMs) % kChargingFrames));
    g_lastW = -1;
    UpdateAnimation();
}

void TaskbarWidget::ReleaseSurface() {
    if (renderDC && previousBitmap) SelectObject(renderDC, previousBitmap);
    if (renderBitmap) DeleteObject(renderBitmap);
    if (renderDC) DeleteDC(renderDC);
    renderDC = nullptr;
    renderBitmap = nullptr;
    previousBitmap = nullptr;
    renderBits = nullptr;
    renderSize = {};
}

bool TaskbarWidget::EnsureSurface(int width, int height) {
    if (renderDC && renderSize.cx == width && renderSize.cy == height) return true;
    ReleaseSurface();
    renderDC = CreateCompatibleDC(nullptr);
    if (!renderDC) return false;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
    renderBitmap = CreateDIBSection(renderDC, &info, DIB_RGB_COLORS, &renderBits, nullptr, 0);
    if (!renderBitmap || !renderBits) { ReleaseSurface(); return false; }
    previousBitmap = SelectObject(renderDC, renderBitmap);
    renderSize = {width,height};
    return true;
}

void TaskbarWidget::PaintFrame(unsigned phase) {
    if (!g_wnd || g_size.cx <= 0 || !baseFrame || !frame || fullscreen::CoversTaskbar(g_taskbar)) return;
    frame->px = baseFrame->px; // Capacity and native bitmap are reused across animation frames.
    int x = Px(8);
    const int H = frame->h;
    for (const auto& piece : cachedPieces) {
        if (piece.pulse)
            frame->Draw(piece.m, x, (H - piece.m.h) / 2, piece.color, ChargingAlpha(phase));
        x += piece.m.w + piece.gapAfter;
    }
    if (!EnsureSurface(frame->w,frame->h)) return;
    memcpy(renderBits, frame->px.data(), frame->px.size() * sizeof(DWORD));
    SIZE size{frame->w,frame->h};
    POINT origin{};
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    UpdateLayeredWindow(g_wnd,nullptr,nullptr,&size,renderDC,&origin,0,&blend,ULW_ALPHA);
}

void TaskbarWidget::StopAnimation() {
    if (g_wnd && animationRunning) KillTimer(g_wnd,kChargingTimer);
    animationRunning = false;
}

void TaskbarWidget::UpdateAnimation() {
    const bool charging = g_showBatteries &&
        std::any_of(g_items.begin(),g_items.end(),[](const WidgetItem& item) { return item.charging; });
    if (!style::opened || !charging || !g_wnd || !IsWindowVisible(g_wnd) || fullscreen::CoversTaskbar(g_taskbar)) {
        StopAnimation();
        return;
    }
    if (!animationRunning) animationRunning = SetTimer(g_wnd,kChargingTimer,kChargingFrameMs,nullptr) != 0;
}

void TaskbarWidget::UpdateTooltip() {
    if (!g_tip) return;
    std::wstring tip = g_showBatteries ? g_batteryTip : L"ZXZ Charge";
    if (g_music.available) {
        tip += L"\nYouTube Music · " + g_music.title;
        if (!g_music.artist.empty()) tip += L" — " + g_music.artist;
        tip += g_music.playing ? L" (tocando)" : L" (pausado)";
    }
    if (tip == g_tipText) return;
    g_tipText = std::move(tip);
    TTTOOLINFOW info{sizeof(info)};
    info.hwnd = g_notify;
    info.uId = reinterpret_cast<UINT_PTR>(g_wnd);
    info.lpszText = g_tipText.data();
    SendMessageW(g_tip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&info));
}

LRESULT TaskbarWidget::Handle(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_TIMER:
            if (wp == kChargingTimer) {
                if (!style::opened || !IsWindowVisible(h) || fullscreen::CoversTaskbar(g_taskbar)) StopAnimation();
                else PaintFrame(static_cast<unsigned>((GetTickCount64() / kChargingFrameMs) % kChargingFrames));
            }
            return 0;
        case WM_MOUSEMOVE:
            if (!g_hover) {
                g_hover = true;
                TRACKMOUSEEVENT t{ sizeof(t), TME_LEAVE, h, 0 };
                TrackMouseEvent(&t);
                Paint();
                Reposition();
            }
            return 0;
        case WM_MOUSELEAVE:
            g_hover = false;
            Paint();
            Reposition();
            return 0;
        case WM_LBUTTONUP:
            if (g_music.available) {
                POINT point{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                const RECT* targets[] = {&g_previous, &g_toggle, &g_next};
                const char* actions[] = {"previous", "toggle", "next"};
                for (int i = 0; i < 3; ++i) {
                    RECT target = *targets[i];
                    target.bottom = g_size.cy;
                    if (PtInRect(&target, point)) { music::Command(actions[i]); return 0; }
                }
                if (point.x >= g_musicStart) return 0;
            }
            PostMessageW(g_notify, g_clickMsg, msg, 0);
            return 0;
        case WM_RBUTTONUP:
            PostMessageW(g_notify, g_clickMsg, msg, 0);
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

LRESULT CALLBACK WidgetProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    auto* item = reinterpret_cast<TaskbarWidget*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        item = static_cast<TaskbarWidget*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(item));
    }
    return item ? item->Handle(h, msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

bool TaskbarWidget::Create(HWND taskbar) {
    g_taskbar = taskbar;
    secondary = taskbar != FindWindowW(L"Shell_TrayWnd", nullptr);
    g_rebar = FindWindowExW(g_taskbar, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr)
                  ? nullptr
                  : FindWindowExW(g_taskbar, nullptr, L"ReBarWindow32", nullptr);
    if (!g_rebar && secondary) g_rebar = FindWindowExW(g_taskbar, nullptr, L"WorkerW", nullptr);
    if (secondary) g_clock = FindWindowExW(g_taskbar, nullptr, L"ClockButton", nullptr);

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = WidgetProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        registered = RegisterClassExW(&wc) != 0;
    }
    g_wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE, kClass, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                            g_taskbar, nullptr, g_inst, this);
    if (!g_wnd) { g_taskbar = nullptr; return false; }

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);
    g_tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0,
                            g_notify, nullptr, g_inst, nullptr);
    if (g_tip) {
        TTTOOLINFOW ti{ sizeof(ti) };
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = g_notify;
        ti.uId = (UINT_PTR)g_wnd;
        ti.lpszText = const_cast<wchar_t*>(L"ZXZ Charge");
        SendMessageW(g_tip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
        SendMessageW(g_tip, TTM_SETMAXTIPWIDTH, 0, 600);
    }
    g_lastDpi = Dpi();
    UpdateTooltip();
    Paint();
    g_lastW = -1;
    Reposition();

    return true;
}

void TaskbarWidget::Destroy() {
    StopAnimation();
    ReleaseSurface();
    if (loweredFullscreenBar && IsWindow(g_taskbar))
        SetWindowPos(g_taskbar, wasTopmost ? HWND_TOPMOST : HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (appliedTranslucency) taskbareffect::Set(g_taskbar, false);
    mirror.Reset();
    if (hidClock && IsWindow(g_clock)) ShowWindow(g_clock, SW_SHOWNOACTIVATE);
    if (hidApps && g_rebar && IsWindow(g_rebar)) ShowWindow(g_rebar, SW_SHOWNOACTIVATE);
    if (g_rebar && IsWindow(g_rebar) && g_taskbar && IsWindow(g_taskbar)) {
        // Let Explorer lay the task buttons out again over the full width.
        RECT r;
        GetClientRect(g_taskbar, &r);
        PostMessageW(g_taskbar, WM_SIZE, SIZE_RESTORED, MAKELPARAM(r.right, r.bottom));
    }
    g_rebar = nullptr;
    if (g_tip) { DestroyWindow(g_tip); g_tip = nullptr; }
    if (g_wnd) { DestroyWindow(g_wnd); g_wnd = nullptr; }
    g_taskbar = nullptr;
    g_tipText.clear();
    g_hover = false;
}

bool TaskbarWidget::Alive() const { return g_wnd && IsWindow(g_wnd) && g_taskbar && IsWindow(g_taskbar); }

bool TaskbarWidget::Reposition() {
    if (!Alive()) return false;
    if (fullscreen::CoversTaskbar(g_taskbar)) {
        StopAnimation();
        ShowWindow(g_wnd, SW_HIDE);
        if (g_tip) ShowWindow(g_tip, SW_HIDE);
        mirror.Hide();
        if (!loweredFullscreenBar) {
            wasTopmost = (GetWindowLongPtrW(g_taskbar, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
            loweredFullscreenBar = true;
        }
        // Keep the source surface alive for the clocks mirrored onto the other monitors.
        SetWindowPos(g_taskbar, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        g_lastW = -1;
        return true;
    }
    if (loweredFullscreenBar) {
        SetWindowPos(g_taskbar, wasTopmost ? HWND_TOPMOST : HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        loweredFullscreenBar = false;
        PaintFrame(static_cast<unsigned>((GetTickCount64() / kChargingFrameMs) % kChargingFrames));
        g_lastW = -1;
    }
    if (g_translucent) appliedTranslucency = taskbareffect::Set(g_taskbar, true);
    else if (appliedTranslucency) {
        taskbareffect::Set(g_taskbar, false);
        appliedTranslucency = false;
    }

    if (Dpi() != g_lastDpi) { g_lastDpi = Dpi(); Paint(); }
    const int mirrorWidth = mirror.Update(g_inst, g_taskbar, g_mirrorTray);
    if (secondary && g_clock && IsWindow(g_clock)) {
        if (mirrorWidth > 0) {
            if (IsWindowVisible(g_clock)) { ShowWindow(g_clock, SW_HIDE); hidClock = true; }
        } else if (hidClock) {
            ShowWindow(g_clock, SW_SHOWNOACTIVATE);
            hidClock = false;
        }
    }
    HWND tray = FindWindowExW(g_taskbar, nullptr, L"TrayNotifyWnd", nullptr);
    if (!tray) tray = FindWindowExW(g_taskbar, nullptr, L"ClockButton", nullptr);
    RECT tr{}, bar{};
    GetWindowRect(g_taskbar, &bar);
    if (mirrorWidth > 0) tr = {bar.right - mirrorWidth, bar.top, bar.right, bar.bottom};
    else if (!tray || !GetWindowRect(tray, &tr)) tr = {bar.right - Px(80), bar.top, bar.right, bar.bottom};
    POINT p{tr.left, bar.top};
    ScreenToClient(g_taskbar, &p);
    const int left = std::max<int>(Px(50), p.x - g_size.cx - Px(2));

    if (secondary && g_rebar && IsWindow(g_rebar)) {
        if (g_primaryAppsOnly && IsWindowVisible(g_rebar)) {
            ShowWindow(g_rebar, SW_HIDE);
            hidApps = true;
        } else if (!g_primaryAppsOnly && hidApps) {
            ShowWindow(g_rebar, SW_SHOWNOACTIVATE);
            hidApps = false;
        }
    }
    // Leave room for the indicator while keeping Explorer's buttons interactive.
    if (g_rebar && IsWindow(g_rebar) && !hidApps) {
        RECT rr;
        GetWindowRect(g_rebar, &rr);
        POINT tl{ rr.left, rr.top };
        ScreenToClient(g_taskbar, &tl);
        if (tl.x + (rr.right - rr.left) > left && left > tl.x)
            MoveWindow(g_rebar, tl.x, tl.y, left - tl.x, rr.bottom - rr.top, TRUE);
    }

    if (g_size.cx <= 0) { StopAnimation(); ShowWindow(g_wnd, SW_HIDE); return true; }

    // Keep us above the taskbar's own content (our sibling windows).
    bool covered = GetWindow(g_wnd, GW_HWNDPREV) != nullptr;
    if (!covered && EqualRect(&tr, &g_lastTray) && EqualRect(&bar, &g_lastBar) && g_lastW == g_size.cx) {
        UpdateAnimation();
        return true;
    }
    g_lastTray = tr;
    g_lastBar = bar;
    g_lastW = g_size.cx;
    SetWindowPos(g_wnd, HWND_TOP, left, 0, g_size.cx, g_size.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    UpdateAnimation();
    return true;
}

}  // namespace

namespace widget {
namespace {
BOOL CALLBACK CollectTaskbars(HWND h, LPARAM data) {
    wchar_t name[128]{};
    GetClassNameW(h, name, ARRAYSIZE(name));
    if (lstrcmpW(name, L"Shell_TrayWnd") && lstrcmpW(name, L"Shell_SecondaryTrayWnd")) return TRUE;
    RECT bar{};
    if (GetWindowRect(h, &bar) && bar.right - bar.left > bar.bottom - bar.top)
        reinterpret_cast<std::vector<HWND>*>(data)->push_back(h);
    return TRUE;
}
}

bool Create(HINSTANCE inst, HWND notifyWnd, UINT clickMsg, bool lightTheme) {
    g_inst = inst;
    g_notify = notifyWnd;
    g_clickMsg = clickMsg;
    g_light = lightTheme;
    return Reposition();
}

void Destroy() { g_widgets.clear(); }

bool Alive() {
    return std::any_of(g_widgets.begin(), g_widgets.end(), [](const auto& item) { return item->Alive(); });
}

bool Reposition() {
    fullscreen::Refresh();
    std::vector<HWND> taskbars;
    EnumDesktopWindows(GetThreadDesktop(GetCurrentThreadId()), CollectTaskbars, reinterpret_cast<LPARAM>(&taskbars));
    g_widgets.erase(std::remove_if(g_widgets.begin(), g_widgets.end(), [&](const auto& item) {
        return !item->Alive() || std::find(taskbars.begin(), taskbars.end(), item->g_taskbar) == taskbars.end();
    }), g_widgets.end());
    for (HWND bar : taskbars) {
        const auto found = std::find_if(g_widgets.begin(), g_widgets.end(), [bar](const auto& item) { return item->g_taskbar == bar; });
        if (found == g_widgets.end()) {
            auto item = std::make_unique<TaskbarWidget>();
            if (item->Create(bar)) g_widgets.push_back(std::move(item));
        }
    }
    for (auto& item : g_widgets) item->Reposition();
    return Alive();
}

void SetItems(const std::vector<WidgetItem>& items, const std::wstring& tooltip) {
    const bool changed = g_items.size() != items.size() ||
        !std::equal(g_items.begin(), g_items.end(), items.begin(), [](const WidgetItem& a, const WidgetItem& b) {
            return a.kind == b.kind && a.percent == b.percent && a.text == b.text &&
                   a.charging == b.charging && a.dim == b.dim && a.low == b.low && a.pollingHz == b.pollingHz && a.bluetooth == b.bluetooth;
        });
    if (changed) g_items = items;
    g_batteryTip = tooltip;
    for (auto& item : g_widgets) {
        item->UpdateTooltip();
        if (changed) { item->Paint(); item->Reposition(); }
    }
}

void SetMusic(const music::State& state) {
    if (g_music.title == state.title && g_music.artist == state.artist &&
        g_music.playing == state.playing && g_music.available == state.available) return;
    g_music = state;
    for (auto& item : g_widgets) { item->UpdateTooltip(); item->Paint(); item->Reposition(); }
}

void Configure(bool showBatteries, int musicTitleWidth) {
    if (g_showBatteries == showBatteries && g_musicTitleWidth == musicTitleWidth) return;
    g_showBatteries = showBatteries;
    g_musicTitleWidth = musicTitleWidth;
    for (auto& item : g_widgets) { item->UpdateTooltip(); item->Paint(); item->Reposition(); }
}

void ConfigureMonitors(bool mirrorTray, bool primaryAppsOnly) {
    g_mirrorTray = mirrorTray;
    g_primaryAppsOnly = primaryAppsOnly;
    if (g_inst && g_notify) Reposition();
}

void SetTranslucent(bool enabled) {
    g_translucent = enabled;
    if (g_inst && g_notify) Reposition();
}

void SetLightTheme(bool light) {
    g_light = light;
    for (auto& item : g_widgets) item->Paint();
}
}  // namespace widget
