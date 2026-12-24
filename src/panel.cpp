#include "panel.h"
#include "style.h"
#include "delux_polling.h"
#include <windowsx.h>
#include <commctrl.h>
#include "graphics_session.h"
#include <algorithm>

namespace {
using namespace Gdiplus;
constexpr wchar_t kClass[] = L"ZXZChargePanel";
constexpr int kRefresh = 100, kSettings = 101, kClose = 102, kToggle = 103;
constexpr int kPrevious = 104, kNext = 105, kFirstRate = 110;
constexpr int kRates = ARRAYSIZE(delux_polling::kOptions) - 1;
constexpr int kWidth = 452, kRow = 76, kBaseHeight = 332, kTest = 106, kMaxRows = 4;
ARGB kBg = 0xff101117, kSurface = 0xff1c1d26, kEdge = 0xff30313d;
ARGB kText = 0xfff5f5fc, kSub = 0xffacafc2, kAccent = 0xffb9a3ff;
ARGB kMint = 0xff60dcb1, kAlert = 0xffff968a;
HWND window, owner;
UINT refreshMessage;
HICON mark;
std::vector<panel::Row> rows;
int firstRow = 0, selectedHz = 0, lastHz = delux_polling::kDefaultGameHz;
int rowCount = 1;
bool refreshing = false;
float scale = 1.f;
int Px(int n) { return static_cast<int>(n * scale + .5f); }
int pulse = 0;
void Palette() {
    bool light = style::theme == 2;
    kBg = light ? 0xfff2f4fb : style::theme == 1 ? 0xff050506 : 0xff101117;
    kSurface = light ? 0xffffffff : style::theme == 1 ? 0xff171719 : 0xff1c1d26;
    kEdge = light ? 0xffd5d9e5 : 0xff343641;
    kText = light ? 0xff1b1d2a : 0xfff5f5fc;
    kSub = light ? 0xff535871 : 0xffacafc2;
    kMint = light ? 0xff00755c : 0xff60dcb1;
    kAlert = light ? 0xffaf283c : 0xffff968a;
    kAccent = light ? 0xff593cc9 : style::theme == 3 ? 0xffff8291 : style::theme == 1 ? 0xffeeeeee : 0xffb9a3ff;
}
int Height() { return kBaseHeight + rowCount * kRow; }
int ProfileY() { return 126 + rowCount * kRow; }

void RoundBox(Graphics& g, RectF box, float radius, ARGB fill, ARGB stroke = 0) {
    GraphicsPath path;
    const float d = radius * 2;
    path.AddArc(box.X, box.Y, d, d, 180, 90);
    path.AddArc(box.GetRight() - d, box.Y, d, d, 270, 90);
    path.AddArc(box.GetRight() - d, box.GetBottom() - d, d, d, 0, 90);
    path.AddArc(box.X, box.GetBottom() - d, d, d, 90, 90);
    path.CloseFigure();
    SolidBrush brush(fill);
    g.FillPath(&brush, &path);
    if (stroke) {
        Pen edge(stroke, 1.f);
        g.DrawPath(&edge, &path);
    }
}

void Text(Graphics& g, const std::wstring& value, RectF box, float size, ARGB color,
          bool strong = false, StringAlignment align = StringAlignmentNear, bool glyph = false) {
    const auto px = [](float logical) { return static_cast<LONG>(logical * scale + .5f); };
    RECT bounds{px(box.X), px(box.Y), px(box.GetRight()), px(box.GetBottom())};
    const UINT alignment = align == StringAlignmentCenter ? DT_CENTER : align == StringAlignmentFar ? DT_RIGHT : DT_LEFT;
    HFONT font = CreateFontW(-px(size), 0, 0, 0, strong ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH,
        glyph ? L"Segoe MDL2 Assets" : strong ? L"Segoe UI Semibold" : L"Segoe UI");
    HDC dc = g.GetHDC();
    HGDIOBJ previous = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(color >> 16, color >> 8, color));
    DrawTextW(dc, value.c_str(), -1, &bounds, alignment | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, previous);
    g.ReleaseHDC(dc);
    DeleteObject(font);
}

void Glyph(Graphics& g, wchar_t code, RectF box, float size, ARGB ink) {
    Text(g, std::wstring(1, code), box, size, ink, false, StringAlignmentCenter, true);
}

void Line(Graphics& g, float x, float y, float end, ARGB color) {
    Pen pen(color);
    g.DrawLine(&pen, x, y, end, y);
}

void DrawDevice(Graphics& g, const panel::Row& row, float y) {
    RoundBox(g, {37, y + 17, 42, 42}, 12, kEdge);
    const wchar_t icon = row.kind == DeviceKind::Mouse ? 0xe962 :
                         row.kind == DeviceKind::Keyboard ? 0xe765 :
                         row.kind == DeviceKind::Headset ? 0xe7f6 :
                         row.kind == DeviceKind::Gamepad ? 0xe7fc : 0xe772;
    Glyph(g, icon, {37, y + 17, 42, 42}, 21, kAccent);
    const bool level = row.percent >= 0;
    Text(g, row.name, {92, y + 14, level ? 211.f : 316.f, 24}, 15, kText, true);
    const ARGB status = row.low ? kAlert : row.online ? kMint : kSub;
    SolidBrush dot(status);
    g.FillEllipse(&dot, 93.f, y + 46, 6.f, 6.f);
    Text(g, row.status, {105, y + 38, level ? 195.f : 298.f, 21}, 12.5f, kSub);
    if (!level) return;
    const ARGB energy = row.low ? kAlert : row.percent <= 35 && !row.charging ? 0xffe69b24 : kMint;
    Text(g, row.charge, {299, y + 12, 114, 29}, 19, row.low ? kAlert : kText, true, StringAlignmentFar);
    if (row.charging) Glyph(g, 0xe945, {309, y + 12, 20, 29}, 15, kMint);
    RoundBox(g, {319, y + 48, 94, 5}, 2.5f, kEdge);
    if (row.percent > 0) {
        const float width = std::clamp(.94f * row.percent, 5.f, 94.f);
        RoundBox(g, {319, y + 48, width, 5}, 2.5f, energy);
    }
}

void DrawPanel(Graphics& g) {
    Palette();
    g.Clear(kBg);
    RoundBox(g, {.5f, .5f, kWidth - 1.f, Height() - 1.f}, 16, kBg, kEdge);
    Glyph(g, 0xe9d9, {20, Height()-59.f, 25, 32}, 16, kAccent);
    Text(g, style::status, {51, Height()-59.f, 265, 32}, 13, kSub, true);
    Text(g, L"ZXZ Charge", {64, 15, 230, 34}, 21, kText, true);
    Line(g, 20, 64, kWidth - 20, kEdge);
    Text(g, L"Dispositivos", {22, 75, 176, 26}, 15, kText, true);
    RoundBox(g, {20, 110, kWidth - 40, float(kRow * rowCount)}, 15, kSurface, kEdge);
    if (rows.empty())
        Text(g, refreshing ? L"Procurando dispositivos…" : L"Nenhum dispositivo detectado",
             {30, 110, kWidth - 60, kRow}, 14, kSub, false, StringAlignmentCenter);
    for (int index = 0; index < rowCount && firstRow + index < static_cast<int>(rows.size()); ++index) {
        const float y = 110.f + kRow * index;
        if (index) Line(g, 38, y, kWidth - 38, kEdge);
        DrawDevice(g, rows[firstRow + index], y);
    }
    const float top = float(ProfileY());
    RoundBox(g, {20, top, kWidth - 40, 134}, 15, kSurface, kEdge);
    Pen target(kAccent, 1.5f);
    const float center = top + 24;
    g.DrawEllipse(&target, 40.5f, center - 6.5f, 13.f, 13.f);
    g.DrawLine(&target, 47.f, center - 9, 47.f, center - 4);
    g.DrawLine(&target, 47.f, center + 4, 47.f, center + 9);
    g.DrawLine(&target, 38.f, center, 43.f, center);
    g.DrawLine(&target, 51.f, center, 56.f, center);
    Text(g, L"Polling rate no Valorant", {66, top + 10, 275, 28}, 16, kText, true);
    Glyph(g, 0xe7f4, {37, top + 96, 19, 23}, 14, kSub);
    Text(g, selectedHz ? L"Fora do jogo" : L"Troca automática desativada",
         {64, top + 95, 277, 25}, 13, kSub);
    if (selectedHz) Text(g, L"1.000 Hz", {306, top + 95, 107, 25}, 13, kSub, true, StringAlignmentFar);
}

void DrawButton(Graphics& g, int id, float width, float height, bool hover, bool pressed, bool focus) {
    const bool rate = id >= kFirstRate && id < kFirstRate + kRates;
    const RectF bounds{0, 0, width, height};
    const RectF inset{1, 1, width - 2, height - 2};
    Palette();
    g.Clear(rate || id == kToggle ? kSurface : kBg);
    if (id == kTest) {
        RoundBox(g, inset, 10, hover ? kEdge : kSurface, kEdge);
        Text(g, style::running ? L"Cancelar" : L"Testar Hz", bounds, 13, kAccent, true, StringAlignmentCenter);
    } else if (rate) {
        const auto& option = delux_polling::kOptions[id - kFirstRate];
        const bool active = selectedHz == option.hz;
        ARGB fill = active ? kAccent : hover ? kEdge : kBg;
        float p = active ? pulse * 0.35f : 0;
        RectF pad(inset.X+p,inset.Y+p,inset.Width-2*p,inset.Height-2*p);
        RoundBox(g, pad, 9, fill, active ? 0 : kEdge);
        Text(g, option.label, bounds, 13.5f, active ? kBg : selectedHz ? kText : kSub,
             true, StringAlignmentCenter);
    } else if (id == kToggle) {
        RoundBox(g, {3, 5, 38, 22}, 11, selectedHz ? kAccent : 0xff515362);
        SolidBrush thumb(selectedHz ? kBg : 0xffffffff);
        g.FillEllipse(&thumb, selectedHz ? 22.f : 6.f, 8.f, 16.f, 16.f);
    } else {
        if (hover || pressed) RoundBox(g, inset, 8, pressed ? kEdge : kEdge);
        if (id == kRefresh) {
            const ARGB ink = refreshing ? kSub : kAccent;
            Glyph(g, 0xe72c, {1, 0, 25, height}, 13, ink);
            Text(g, refreshing ? L"Atualizando" : L"Atualizar", {26, 0, width - 27, height}, 13, ink, true);
        } else {
            const wchar_t glyph = id == kSettings ? 0xe713 : id == kClose ? 0xe711 :
                                  id == kPrevious ? 0xe76b : 0xe76c;
            Glyph(g, glyph, bounds, id == kSettings ? 17.f : 13.f, hover ? kText : kSub);
        }
    }
    if (focus) {
        Pen ring(kAccent, 1.f);
        ring.SetDashStyle(DashStyleDot);
        g.DrawRectangle(&ring, 2.f, 2.f, width - 4, height - 4);
    }
}

void Paint(HDC target, HWND control, int id, UINT state) {
    RECT rect{};
    GetClientRect(control, &rect);
    if (rect.right <= 0 || rect.bottom <= 0) return;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, rect.right, rect.bottom);
    if (!dc || !bitmap) {
        if (dc) DeleteDC(dc);
        if (bitmap) DeleteObject(bitmap);
        return;
    }
    auto previous = SelectObject(dc, bitmap);
    {
        Graphics g(dc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.ScaleTransform(scale, scale);
        if (!id) DrawPanel(g);
        else DrawButton(g, id, rect.right / scale, rect.bottom / scale,
                        (SendMessageW(control, BM_GETSTATE, 0, 0) & BST_HOT) != 0,
                        state & ODS_SELECTED, (state & ODS_FOCUS) && !(state & ODS_NOFOCUSRECT));
    }
    if (!id && mark) DrawIconEx(dc, Px(20), Px(15), mark, Px(34), Px(34), 0, nullptr, DI_NORMAL);
    BitBlt(target, 0, 0, rect.right, rect.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

void ScrollDevices(int delta) {
    const int limit = std::max(0, static_cast<int>(rows.size()) - rowCount);
    firstRow = std::clamp(firstRow + delta, 0, limit);
    ShowWindow(GetDlgItem(window, kPrevious), limit ? SW_SHOWNA : SW_HIDE);
    ShowWindow(GetDlgItem(window, kNext), limit ? SW_SHOWNA : SW_HIDE);
    EnableWindow(GetDlgItem(window, kPrevious), firstRow > 0);
    EnableWindow(GetDlgItem(window, kNext), firstRow < limit);
    InvalidateRect(window, nullptr, FALSE);
}

void Layout(bool anchor) {
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    const auto& area = monitor.rcWork;
    const int space = int((area.bottom - area.top) / scale);
    const int capacity = std::clamp((space - kBaseHeight - 20) / kRow, 1, kMaxRows);
    rowCount = std::clamp(static_cast<int>(rows.size()), 1, capacity);
    const int width = Px(kWidth), height = Px(Height());
    RECT old{};
    GetWindowRect(window, &old);
    const int x = anchor ? area.right - width - Px(12) : old.left;
    const int y = anchor ? area.bottom - height - Px(12) : old.bottom - height;
    SetWindowPos(window, nullptr,
        std::max(int(area.left), std::min(x, int(area.right) - width)),
        std::max(int(area.top), std::min(y, int(area.bottom) - height)),
        width, height, SWP_NOACTIVATE | SWP_NOZORDER);
    HRGN shape = CreateRoundRectRgn(0, 0, width + 1, height + 1, Px(32), Px(32));
    if (shape && !SetWindowRgn(window, shape, TRUE)) DeleteObject(shape);
    auto move = [](int id, int x, int y, int w, int h) {
        MoveWindow(GetDlgItem(window, id), Px(x), Px(y), Px(x + w) - Px(x), Px(y + h) - Px(y), TRUE);
    };
    move(kTest, 322, Height()-61, 110, 36);
    move(kSettings, 358, 14, 36, 36);
    move(kClose, 398, 14, 36, 36);
    move(kPrevious, 268, 73, 28, 30);
    move(kNext, 297, 73, 28, 30);
    move(kRefresh, 332, 73, 101, 30);
    move(kToggle, 372, ProfileY() + 8, 44, 32);
    for (int i = 0; i < kRates; ++i) move(kFirstRate + i, 36 + i * 96, ProfileY() + 46, 92, 39);
    ScrollDevices(0);
}

void Activate(int id) {
    if (id == kClose || id == IDCANCEL) { DestroyWindow(window); return; }
    if (id == kTest) SendMessageW(owner, style::test, 0, 0);
    if (id == kSettings) PostMessageW(owner, panel::kOptionsMenu, 0, 0);
    if (id == kPrevious || id == kNext) ScrollDevices(id == kPrevious ? -1 : 1);
    if (id == kRefresh && !refreshing) {
        refreshing = true;
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        PostMessageW(owner, refreshMessage, 0, 0);
    }
    if (id == kToggle) SendMessageW(owner, panel::kRateChanged, selectedHz ? 0 : lastHz, 0);
    if (id >= kFirstRate && id < kFirstRate + kRates)
        SendMessageW(owner, panel::kRateChanged, delux_polling::kOptions[id - kFirstRate].hz, 0);
}

LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_TIMER:
            if (wp == 71) {
                if (--pulse <= 0) { pulse = 0; KillTimer(window,71); }
                for (int i=0;i<kRates;++i) InvalidateRect(GetDlgItem(window,kFirstRate+i),nullptr,FALSE);
            }
            return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(h, &paint);
            Paint(dc, h, 0, 0);
            EndPaint(h, &paint);
            return 0;
        }
        case WM_DRAWITEM: {
            const auto& d = *reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            Paint(d.hDC, d.hwndItem, d.CtlID, d.itemState);
            return TRUE;
        }
        case WM_NCHITTEST: {
            POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(h, &pt);
            if (pt.y < Px(64) && pt.x < Px(350)) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_CONTEXTMENU: PostMessageW(owner, panel::kOptionsMenu, 0, 0); return 0;
        case WM_DPICHANGED: {
            if (!window) break;
            const auto& r = *reinterpret_cast<const RECT*>(lp);
            scale = HIWORD(wp) / 96.f;
            SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            Layout(false);
            return 0;
        }
        case WM_MOUSEWHEEL: ScrollDevices(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1); return 0;
        case WM_COMMAND:
            if (HIWORD(wp) == BN_CLICKED) Activate(LOWORD(wp));
            return 0;
        case WM_DESTROY:
            style::opened=false;
            pulse = 0;
            window = nullptr;
            if (mark) DestroyIcon(mark);
            mark = nullptr;
            std::vector<panel::Row>().swap(rows);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
}

namespace panel {
bool IsOpen() { return window != nullptr; }

bool HandleKey(MSG& message) {
    if (!window || message.message < WM_KEYFIRST || message.message > WM_KEYLAST) return false;
    if (message.message == WM_KEYDOWN && (message.hwnd == window || IsChild(window, message.hwnd))) {
        if (message.wParam == VK_ESCAPE) { DestroyWindow(window); return true; }
        if (message.wParam == VK_RETURN && IsChild(window, message.hwnd)) {
            SendMessageW(message.hwnd, BM_CLICK, 0, 0);
            return true;
        }
        if (message.wParam == VK_PRIOR || message.wParam == VK_NEXT) {
            ScrollDevices(message.wParam == VK_PRIOR ? -1 : 1);
            return true;
        }
    }
    return IsDialogMessageW(window, &message);
}

void SetRate(int hz) {
    if (!delux_polling::FindOption(hz)) return;
    if (window && selectedHz != hz && IsWindowVisible(window)) {
        pulse = 8;
        SetTimer(window,71,16,nullptr);
    }
    selectedHz = hz;
    if (hz) lastHz = hz;
    if (!window) return;
    SetWindowTextW(GetDlgItem(window, kToggle), hz ? L"Desativar troca automática" : L"Ativar troca automática");
    for (int i = 0; i < kRates; ++i) {
        const auto& option = delux_polling::kOptions[i];
        const std::wstring label = std::wstring(option.label) + (option.hz == hz ? L", selecionado" : L"");
        SetWindowTextW(GetDlgItem(window, kFirstRate + i), label.c_str());
    }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

bool Open(HINSTANCE instance, HWND parent, UINT message) {
    if (window) {
        ShowWindow(window, SW_RESTORE);
        SetForegroundWindow(window);
        return true;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = Proc;
        wc.hInstance = instance;
        wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        registered = RegisterClassW(&wc) != 0;
        if (!registered) return false;
    }
    if (!GraphicsReady()) return false;
    owner = parent;
    refreshMessage = message;
    firstRow = 0;
    refreshing = false;
    POINT cursor{};
    GetCursorPos(&cursor);
    window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"ZXZ Charge",
                             WS_POPUP | WS_CLIPCHILDREN | WS_SYSMENU,
                             cursor.x, cursor.y, 1, 1, parent, nullptr, instance, nullptr);
    if (!window) return false;
    scale = GetDpiForWindow(window) / 96.f;
    mark = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, Px(34), Px(34), LR_DEFAULTCOLOR));
    auto button = [instance](int id, const wchar_t* name) {
        return CreateWindowExW(0, L"BUTTON", name, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            0, 0, 1, 1, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    };
    if (!button(kTest, L"Testar frequência do DELUX") || !button(kRefresh, L"Atualizar dispositivos") || !button(kSettings, L"Configurações") ||
        !button(kClose, L"Fechar painel") || !button(kPrevious, L"Dispositivo anterior") ||
        !button(kNext, L"Próximo dispositivo") || !button(kToggle, L"Troca automática")) {
        DestroyWindow(window);
        return false;
    }
    for (int i = 0; i < kRates; ++i) {
        if (!button(kFirstRate + i, delux_polling::kOptions[i].label)) {
            DestroyWindow(window);
            return false;
        }
    }
    Layout(true);
    style::opened=true;
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    SendMessageW(window, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
    SetFocus(GetDlgItem(window, kRefresh));
    return true;
}

void SetRows(const std::vector<Row>& next) {
    if (!window) return;
    const bool resize = next.size() != rows.size();
    rows = next;
    refreshing = false;
    if (resize) Layout(false);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
}

