// ZXZ Charge - tray app showing the battery level of wireless mice, headsets and Bluetooth devices.
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <winver.h>
#include <shlwapi.h>
#include <dbt.h>
#include <initguid.h>
#include <hidclass.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "devices.h"
#include "widget.h"
#include "mouse_polling.h"
#include "delux_polling.h"
#include "panel.h"
#include "music.h"
#include "style.h"
#include "updates.h"

namespace {

constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_RESULTS = WM_APP + 2;
constexpr UINT WM_WIDGET_CLICK = WM_APP + 3;
constexpr UINT_PTR TIMER_DEBOUNCE = 1;
constexpr UINT_PTR TIMER_WIDGET = 2;
constexpr UINT_PTR TIMER_LAYOUT = 3;
constexpr UINT_PTR TIMER_MOUSE_RATE = 4;
MousePolling g_mousePolling;
std::atomic<bool> savePower{false}, lowCharge{false}, applyFailed{false};
bool receiverSeen=false;
void Diagnostic(bool click);
HANDLE g_rateEvent = nullptr;
HANDLE g_rateWorker = nullptr;
std::atomic<int> g_valorantHz{0};
std::atomic<int> g_appliedRate{0};
constexpr UINT WM_LAYOUT = WM_APP + 7;
constexpr UINT WM_OPEN_PANEL = WM_APP + 4;
constexpr UINT WM_REFRESH = WM_APP + 5;
constexpr UINT WM_MUSIC = WM_APP + 6;
bool g_musicEnabled = true;
bool g_musicReady = false;
bool g_mirrorTray = true;
bool g_primaryAppsOnly = false;
bool g_translucent = true;
bool g_showBatteries = true;
bool g_silenceAlerts = false;
bool g_silenceFullscreen = true;
int g_musicWidth = 145;
std::wstring g_pinnedDevice;
std::map<std::wstring, DWORD> g_deviceAlerts;
constexpr DWORD kNormalPollMs = 60 * 1000;
constexpr DWORD kEcoPollMs = 180 * 1000;
std::atomic<DWORD> g_pollMs{kNormalPollMs};
constexpr DWORD kThresholds[] = {10, 15, 20, 25, 30};
constexpr DWORD kDefaultThreshold = 15;
int g_lowBattery = kDefaultThreshold;
constexpr UINT PLACEHOLDER_ID = 1;

enum MenuId : UINT { ID_REFRESH = 100, ID_AUTOSTART, ID_HIDE_LAST_KNOWN, ID_EXIT, ID_MODE_WIDGET, ID_MODE_TRAY, ID_ECO, ID_PANEL, ID_MUSIC, ID_BATTERIES, ID_SILENCE, ID_FULLSCREEN, ID_WIDTH_COMPACT, ID_WIDTH_NORMAL, ID_WIDTH_WIDE, ID_MIRROR_TRAY, ID_PRIMARY_APPS, ID_TRANSLUCENT, ID_RATE_FIRST = 150, ID_THRESHOLD_FIRST = 200, ID_DEVICE_FIRST = 1000 };

const wchar_t* kAppName = L"ZXZ Charge";
const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* kRunValue = L"ZXZCharge";

const wchar_t* kSettingsKey = L"Software\\ZXZCharge";
constexpr wchar_t kRateSetting[] = L"DeluxValorantHz";

HINSTANCE g_inst;
HWND g_hwnd;
HANDLE g_refreshEvt, g_stopEvt, g_intervalEvt, g_worker;
std::vector<HWINEVENTHOOK> g_layoutHooks;
UINT g_taskbarCreatedMsg;
bool g_lightTaskbar;
bool g_wantWidget = true;      // user's choice: taskbar widget (default) or tray icons
bool g_useWidget = false;      // what is actually shown right now
bool g_hideLastKnown = false;  // hide (last known) / asleep devices from taskbar and tray

struct TrayEntry {
    UINT uid = 0;
    DeviceStatus st;
    int lastPct = -1;        // last known percentage, kept while the device sleeps
    ULONGLONG lastSeen = 0;
    bool added = false;
    bool lowWarned = false;
    std::wstring lastTip;
    std::wstring iconSig;    // what the current icon shows, to avoid needless redraws
    HICON icon = nullptr;
};
std::map<std::wstring, TrayEntry> g_entries;
bool g_placeholder = false;
HICON g_placeholderIcon = nullptr;

// ---- helpers ----------------------------------------------------------------------------------

UINT StableId(const std::wstring& key) {
    UINT h = 2166136261u;
    for (wchar_t c : key) { h ^= c; h *= 16777619u; }
    return (h & 0x7FFFFFFF) | 0x100;
}

bool ReadLightTaskbar() {
    DWORD v = 0, sz = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS)
        return v != 0;
    return false;
}

std::wstring ExePath() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}

// Devices the user chose to hide (by key), stored as a REG_MULTI_SZ.
std::set<std::wstring> g_hidden;

void LoadHidden() {
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"HiddenDevices", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || !size)
        return;
    std::vector<wchar_t> buf(size / sizeof(wchar_t) + 1, 0);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"HiddenDevices", RRF_RT_REG_MULTI_SZ, nullptr, buf.data(), &size) != ERROR_SUCCESS)
        return;
    for (const wchar_t* p = buf.data(); *p; p += wcslen(p) + 1) g_hidden.insert(p);
}

void SaveHidden() {
    std::wstring multi;
    for (const auto& k : g_hidden) { multi += k; multi.push_back(L'\0'); }
    multi.push_back(L'\0');
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, L"HiddenDevices", REG_MULTI_SZ, multi.data(), (DWORD)(multi.size() * sizeof(wchar_t)));
}

bool IsHidden(const std::wstring& key) { return g_hidden.count(key) != 0; }

bool IsEntryHidden(const TrayEntry& e) {
    return IsHidden(e.st.key) || (g_hideLastKnown && (e.st.asleep || (e.st.percent < 0 && e.lastPct >= 0)));
}

bool LoadBoolSetting(const wchar_t* name, bool defaultVal) {
    DWORD v = defaultVal ? 1 : 0, sz = sizeof(v);
    RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, name, RRF_RT_REG_DWORD, nullptr, &v, &sz);
    return v != 0;
}

void SaveBoolSetting(const wchar_t* name, bool on) {
    DWORD v = on ? 1 : 0;
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, name, REG_DWORD, &v, sizeof(v));
}

int LoadValorantRate() {
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, kRateSetting, RRF_RT_REG_DWORD,
                     nullptr, &value, &size) == ERROR_SUCCESS && delux_polling::FindOption(value))
        return static_cast<int>(value);
    return LoadBoolSetting(L"DeluxValorantAutoRate", false) ? delux_polling::kDefaultGameHz : 0;
}

void SetValorantRate(int hz) {
    if (!delux_polling::FindOption(hz)) return;
    const DWORD value = static_cast<DWORD>(hz);
    if (RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, kRateSetting, REG_DWORD,
                        &value, sizeof(value)) != ERROR_SUCCESS) {
        panel::SetRate(g_valorantHz.load());
        MessageBoxW(g_hwnd, L"Não foi possível salvar o polling rate do Valorant.", kAppName, MB_ICONERROR);
        return;
    }
    if (g_valorantHz.exchange(hz) != hz) SetEvent(g_rateEvent);
    panel::SetRate(hz);
}

bool ValidThreshold(DWORD value) {
    return std::find(std::begin(kThresholds), std::end(kThresholds), value) != std::end(kThresholds);
}

void LoadDeviceSettings() {
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"PinnedDevice", RRF_RT_REG_SZ, nullptr, nullptr, &bytes) == ERROR_SUCCESS &&
        bytes >= sizeof(wchar_t) && bytes <= 32768) {
        std::vector<wchar_t> name(bytes / sizeof(wchar_t) + 1, 0);
        if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"PinnedDevice", RRF_RT_REG_SZ, nullptr,
                         name.data(), &bytes) == ERROR_SUCCESS) g_pinnedDevice = name.data();
    }
    HKEY key;
    const std::wstring path = std::wstring(kSettingsKey) + L"\\DeviceAlerts";
    if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return;
    DWORD maxName = 0;
    if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &maxName, nullptr, nullptr, nullptr) == ERROR_SUCCESS &&
        maxName <= 16383) {
        std::vector<wchar_t> name(maxName + 1);
        for (DWORD index = 0;; ++index) {
            DWORD count = static_cast<DWORD>(name.size()), type = 0, value = 0, size = sizeof(value);
            const auto result = RegEnumValueW(key, index, name.data(), &count, nullptr, &type,
                                              reinterpret_cast<BYTE*>(&value), &size);
            if (result == ERROR_NO_MORE_ITEMS) break;
            if (result == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(value) &&
                (value == 0 || ValidThreshold(value))) g_deviceAlerts.emplace(std::wstring(name.data(), count), value);
        }
    }
    RegCloseKey(key);
}

int ThresholdFor(const std::wstring& device) {
    const auto found = g_deviceAlerts.find(device);
    return found != g_deviceAlerts.end() && found->second > 0 ? static_cast<int>(found->second) : g_lowBattery;
}

bool AlertsEnabledFor(const std::wstring& device) {
    const auto found = g_deviceAlerts.find(device);
    return found == g_deviceAlerts.end() || found->second != 0;
}

bool AlertsAllowedNow() {
    if (g_silenceAlerts) return false;
    if (!g_silenceFullscreen) return true;
    QUERY_USER_NOTIFICATION_STATE state{};
    return SUCCEEDED(SHQueryUserNotificationState(&state)) && state == QUNS_ACCEPTS_NOTIFICATIONS;
}

bool LoadWidgetMode() { return LoadBoolSetting(L"TaskbarWidget", true); }
void SaveWidgetMode(bool on) { SaveBoolSetting(L"TaskbarWidget", on); }
bool LoadHideLastKnown() { return LoadBoolSetting(L"HideLastKnownDevices", false); }
void SaveHideLastKnown(bool on) { SaveBoolSetting(L"HideLastKnownDevices", on); }

bool AutostartEnabled() {
    wchar_t buf[MAX_PATH * 2];
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, buf, &sz) != ERROR_SUCCESS) return false;
    return _wcsicmp(buf, (L"\"" + ExePath() + L"\"").c_str()) == 0;
}

void SetAutostart(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    if (on) {
        std::wstring v = L"\"" + ExePath() + L"\"";
        RegSetValueExW(k, kRunValue, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, kRunValue);
    }
    RegCloseKey(k);
}

// ---- icon rendering ---------------------------------------------------------------------------
// Draws the percentage as large digits with a small level bar underneath. GDI text is rendered
// white-on-black into a scratch bitmap and its brightness is used as the alpha channel, which
// gives smooth edges on the transparent icon.

struct Rgb { BYTE r, g, b; };

HICON RenderIcon(const std::wstring& text, int barPct, Rgb textColor, Rgb barColor, bool dim) {
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    UINT dpi = taskbar ? GetDpiForWindow(taskbar) : 0;
    const int S = GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : GetDpiForSystem());
    const int barH = std::max(2, S / 8);
    const int textH = S - barH - 1;

    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    // scratch bitmap for the glyphs
    const int W = S * 3, H = S * 2;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    void* sbits = nullptr;
    HBITMAP scratch = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &sbits, nullptr, 0);
    HGDIOBJ oldBmp = SelectObject(dc, scratch);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    auto* sp = static_cast<DWORD*>(sbits);

    int bx0 = 0, by0 = 0, bx1 = -1, by1 = -1;
    for (int fh = textH * 2; fh >= 6; fh--) {
        HFONT f = CreateFontW(-fh, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ oldF = SelectObject(dc, f);
        SetTextCharacterExtra(dc, text.size() >= 3 ? -1 : 0);
        memset(sbits, 0, (size_t)W * H * 4);
        TextOutW(dc, 2, 0, text.c_str(), (int)text.size());
        GdiFlush();
        SelectObject(dc, oldF);
        DeleteObject(f);
        bx0 = W; by0 = H; bx1 = -1; by1 = -1;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                if (sp[y * W + x] & 0xFF) { bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y); }
        if (bx1 < 0) break;
        if (bx1 - bx0 + 1 <= S && by1 - by0 + 1 <= textH) break;
    }

    // final icon bitmap
    bi.bmiHeader.biWidth = S;
    bi.bmiHeader.biHeight = -S;
    void* ibits = nullptr;
    HBITMAP color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &ibits, nullptr, 0);
    auto* ip = static_cast<DWORD*>(ibits);
    memset(ip, 0, (size_t)S * S * 4);
    const int alphaScale = dim ? 140 : 255;
    auto put = [&](int x, int y, Rgb c, int a) {
        if (x < 0 || y < 0 || x >= S || y >= S || a <= 0) return;
        a = a * alphaScale / 255;
        ip[y * S + x] = ((DWORD)a << 24) | ((DWORD)c.r << 16) | ((DWORD)c.g << 8) | c.b;  // straight alpha
    };
    if (bx1 >= 0) {
        int gw = bx1 - bx0 + 1, gh = by1 - by0 + 1;
        int ox = (S - gw) / 2, oy = (textH - gh) / 2;
        for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++)
                put(ox + x, oy + y, textColor, sp[(by0 + y) * W + (bx0 + x)] & 0xFF);
    }
    // level bar: faint track + filled part
    int fill = barPct < 0 ? 0 : std::max(barPct > 0 ? 1 : 0, (barPct * S + 50) / 100);
    for (int y = S - barH; y < S; y++)
        for (int x = 0; x < S; x++) {
            if (x < fill) put(x, y, barColor, 255);
            else put(x, y, g_lightTaskbar ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 }, 70);
        }

    SelectObject(dc, oldBmp);
    DeleteObject(scratch);
    DeleteDC(dc);

    HBITMAP mask = CreateBitmap(S, S, 1, 1, nullptr);
    {
        HDC mdc = CreateCompatibleDC(nullptr);
        HGDIOBJ o = SelectObject(mdc, mask);
        PatBlt(mdc, 0, 0, S, S, BLACKNESS);
        SelectObject(mdc, o);
        DeleteDC(mdc);
    }
    ICONINFO ii{ TRUE, 0, 0, mask, color };
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

Rgb Foreground() { return g_lightTaskbar ? Rgb{ 0, 0, 0 } : Rgb{ 255, 255, 255 }; }

HICON IconFor(int pct, bool charging, bool dim, int threshold) {
    Rgb fg = Foreground();
    Rgb purple = g_lightTaskbar ? Rgb{ 101, 48, 190 } : Rgb{ 196, 155, 255 };
    Rgb bar = (!charging && pct >= 0 && pct <= threshold) ? Rgb{ 232, 32, 48 } : purple;
    Rgb text = (!charging && pct >= 0 && pct <= threshold) ? Rgb{ 240, 50, 60 } : fg;
    std::wstring t = pct < 0 ? L"?" : std::to_wstring(pct);
    if (charging) t += L"⚡";
    return RenderIcon(t, pct, text, bar, dim);
}

// ---- tray management --------------------------------------------------------------------------

void CopyTip(wchar_t* dst, size_t cap, const std::wstring& s) {
    wcsncpy(dst, s.c_str(), cap - 1);
    dst[cap - 1] = 0;
}

std::wstring StatusText(const TrayEntry& e) {
    const auto& s = e.st;
    if (!s.connected) return L"desligado ou desconectado";
    if (s.detectedOnly) return L"detectado pelo Windows, sem leitura de bateria";
    std::wstring t;
    if (s.charging && s.percent < 0) t = L"carregando";
    else if (!s.levelText.empty() && s.percent >= 0) t = s.levelText;
    else if (s.percent >= 0) t = std::to_wstring(s.percent) + L"%";
    else if (e.lastPct >= 0) t = std::to_wstring(e.lastPct) + L"% (última leitura)";
    else t = L"desconhecida";
    if (s.charging && s.percent >= 0) t += L", carregando";
    if (s.asleep) t += L", em repouso";
    return t;
}

bool TrayCall(DWORD msg, UINT uid, HICON icon, const std::wstring& tip, const wchar_t* infoTitle = nullptr,
              const std::wstring& info = L"") {
    NOTIFYICONDATAW nid{ sizeof(nid) };
    nid.hWnd = g_hwnd;
    nid.uID = uid;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_TRAY;
    nid.hIcon = icon;
    CopyTip(nid.szTip, ARRAYSIZE(nid.szTip), tip);
    if (infoTitle) {
        nid.uFlags |= NIF_INFO;
        CopyTip(nid.szInfoTitle, ARRAYSIZE(nid.szInfoTitle), infoTitle);
        CopyTip(nid.szInfo, ARRAYSIZE(nid.szInfo), info);
        nid.dwInfoFlags = NIIF_WARNING | NIIF_RESPECT_QUIET_TIME;
    }
    if (!Shell_NotifyIconW(msg, &nid)) return false;
    if (msg == NIM_ADD) {
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
    }
    return true;
}

void TrayDelete(UINT uid) {
    NOTIFYICONDATAW nid{ sizeof(nid) };
    nid.hWnd = g_hwnd;
    nid.uID = uid;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

void UpdatePlaceholder() {
    bool any = false;
    for (auto& [k, e] : g_entries) any |= e.added;
    if ((g_useWidget || !any) && !g_placeholder) {
        if (!g_placeholderIcon)
            g_placeholderIcon = static_cast<HICON>(LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
        g_placeholder = TrayCall(NIM_ADD, PLACEHOLDER_ID, g_placeholderIcon, L"ZXZ Charge — clique para abrir; botão direito para opções");
    } else if (!g_useWidget && any && g_placeholder) {
        TrayDelete(PLACEHOLDER_ID);
        g_placeholder = false;
    }
}

void ApplyEntry(TrayEntry& e) {
    const auto& s = e.st;
    bool visible = g_showBatteries && s.connected && !s.detectedOnly && !g_useWidget && !IsEntryHidden(e);
    if (!visible) {
        if (e.added) { TrayDelete(e.uid); e.added = false; }
        return;
    }
    int shown = s.percent >= 0 ? s.percent : e.lastPct;
    bool dim = s.percent < 0;
    std::wstring sig = std::to_wstring(shown) + L"/" + std::to_wstring(ThresholdFor(s.key)) + (s.charging ? L"c" : L"") + (dim ? L"d" : L"") + (g_lightTaskbar ? L"l" : L"k");
    const bool iconChanged = sig != e.iconSig || !e.icon;
    if (iconChanged) {
        if (e.icon) DestroyIcon(e.icon);
        e.icon = IconFor(shown, s.charging, dim, ThresholdFor(s.key));
        e.iconSig = sig;
    }
    std::wstring tip = s.name + L"\n" + StatusText(e);

    if (e.added && !iconChanged && tip == e.lastTip) return;
    e.added = TrayCall(e.added ? NIM_MODIFY : NIM_ADD, e.uid, e.icon, tip);
    if (e.added) e.lastTip = std::move(tip);
}

void CheckLowAlerts() {
    for (auto& [key, e] : g_entries) {
        const int threshold = ThresholdFor(key);
        if (e.st.charging || e.st.percent > threshold + 10) e.lowWarned = false;
        if (e.lowWarned || !AlertsEnabledFor(key) || IsEntryHidden(e) || !e.st.connected ||
            e.st.charging || e.st.asleep || e.st.percent < 0 || e.st.percent > threshold) continue;
        if (!AlertsAllowedNow()) return;
        const std::wstring text = e.st.name + L" está em " + std::to_wstring(e.st.percent) + L"%";
        const UINT uid = g_placeholder ? PLACEHOLDER_ID : e.uid;
        const HICON icon = g_placeholder ? g_placeholderIcon : e.icon;
        if (TrayCall(NIM_MODIFY, uid, icon, e.st.name + L"\n" + StatusText(e), L"Bateria baixa", text))
            e.lowWarned = true;
    }
}

int KindOrder(DeviceKind k) {  // headset first, then mouse, ... (matches the left-to-right layout)
    switch (k) {
        case DeviceKind::Headset:  return 0;
        case DeviceKind::Mouse:    return 1;
        case DeviceKind::Keyboard: return 2;
        case DeviceKind::Gamepad:  return 3;
        default:                   return 4;
    }
}

void UpdateWidget() {
    if (!g_useWidget) return;
    std::vector<const TrayEntry*> list;
    for (auto& [k, e] : g_entries)
        if (e.st.connected && !IsEntryHidden(e)) list.push_back(&e);
    std::sort(list.begin(), list.end(), [](const TrayEntry* a, const TrayEntry* b) {
        const bool pinnedA = a->st.key == g_pinnedDevice, pinnedB = b->st.key == g_pinnedDevice;
        if (pinnedA != pinnedB) return pinnedA;
        int ka = KindOrder(a->st.kind), kb = KindOrder(b->st.kind);
        return ka != kb ? ka < kb : a->st.name < b->st.name;
    });
    std::vector<WidgetItem> items;
    std::wstring tip;
    for (auto* e : list) {
        WidgetItem it;
        it.kind = e->st.kind;
        it.percent = e->st.percent >= 0 ? e->st.percent : e->lastPct;
        if (e->st.charging && e->st.percent < 0) it.text = L"Carregando";
        else if (e->st.percent >= 0) it.text = e->st.levelText;
        it.charging = e->st.charging;
        it.dim = e->st.percent < 0 && !e->st.charging;
        it.low = !it.charging && it.percent >= 0 && it.percent <= ThresholdFor(e->st.key);
        std::wstring detail;
        if (it.kind == DeviceKind::Mouse) {
            const int measuredHz = g_mousePolling.Rate(e->st.vendorId, e->st.productId);
            const bool delux = e->st.vendorId == delux_polling::kVendor &&
                               e->st.productId == delux_polling::kReceiver;
            const int appliedHz = delux ? g_appliedRate.load() : 0;
            it.pollingHz = appliedHz ? appliedHz : measuredHz;
            if (it.pollingHz) detail = L" · " + std::to_wstring(it.pollingHz) + L" Hz";
            if (appliedHz && measuredHz) detail += L"\nMovimento medido · " + std::to_wstring(measuredHz) + L" Hz";
        }
        // A spare HID receiver can enumerate as a mouse without reporting any data.
        if (it.percent < 0 && it.text.empty() && !it.pollingHz && !it.charging) continue;
        it.bluetooth = e->st.via == L"Bluetooth";
        items.push_back(it);
        if (!tip.empty()) tip += L"\n";
        tip += e->st.name + L" · " + StatusText(*e) + detail;
    }
    if (tip.empty()) tip = L"ZXZ Charge: nenhum dispositivo com leitura de bateria";
    widget::SetItems(items, tip);
}

void UpdatePanel() {
    if (!panel::IsOpen()) return;
    std::vector<panel::Row> rows;
    rows.reserve(g_entries.size());
    const bool knownMouse = std::any_of(g_entries.begin(), g_entries.end(), [](const auto& item) {
        const auto& device = item.second.st;
        return device.kind == DeviceKind::Mouse && device.connected && !device.detectedOnly;
    });
    size_t pinnedIndex = 0;
    for (const auto& [key, entry] : g_entries) {
        const auto& status = entry.st;
        if (knownMouse && status.detectedOnly && key != g_pinnedDevice) continue;
        if (key == g_pinnedDevice) pinnedIndex = rows.size();
        const int pct = status.connected ? (status.percent >= 0 ? status.percent : entry.lastPct) : -1;
        std::wstring charge = pct < 0 ? L"—" : std::to_wstring(pct) + L"%";
        if (status.percent >= 0 && status.connected && !status.levelText.empty()) charge = status.levelText;
        const wchar_t* state = !status.connected ? L"Desconectado" : status.charging ? L"Carregando" :
            status.asleep ? L"Em repouso" : status.percent < 0 && pct >= 0 ? L"Última leitura" :
            status.detectedOnly ? L"Detectado, sem leitura de bateria" :
            pct < 0 ? L"Sem leitura" : L"Conectado";
        rows.push_back({status.name, std::move(charge), state, pct,
                        !status.charging && pct >= 0 && pct <= ThresholdFor(key),
                        status.kind, status.charging, status.connected && !status.asleep});
    }
    // Keep the pinned row first even if two peripherals have the same name.
    const auto pinned = g_entries.find(g_pinnedDevice);
    if (pinned != g_entries.end()) {
        std::rotate(rows.begin(), rows.begin() + pinnedIndex, rows.begin() + pinnedIndex + 1);
        std::stable_sort(rows.begin() + 1, rows.end(), [](const panel::Row& a, const panel::Row& b) { return a.name < b.name; });
    } else {
        std::stable_sort(rows.begin(), rows.end(), [](const panel::Row& a, const panel::Row& b) { return a.name < b.name; });
    }
    panel::SetRows(rows);
}

void OpenPanel() {
    if (panel::Open(g_inst, g_hwnd, WM_REFRESH)) {
        panel::SetRate(g_valorantHz.load());
        UpdatePanel();
        Diagnostic(false);
    }
}

void OnResults(std::vector<DeviceStatus>& results) {
    receiverSeen=false;
    bool low=false;
    for(auto& s:results) if(s.vendorId==delux_polling::kVendor && s.productId==delux_polling::kReceiver && s.connected){
        receiverSeen=true;
        low=!s.charging && s.percent>=0 && s.percent<=20;
    }
    if(lowCharge.exchange(low)!=low && savePower) SetEvent(g_rateEvent);
    std::map<std::wstring, bool> seen;
    for (auto& s : results) {
        auto& e = g_entries[s.key];
        if (!e.uid) e.uid = StableId(s.key);
        e.st = s;
        if (s.percent >= 0) e.lastPct = s.percent;
        e.lastSeen = GetTickCount64();
        seen[s.key] = true;
        ApplyEntry(e);
    }
    for (auto it = g_entries.begin(); it != g_entries.end();) {
        auto& e = it->second;
        // Some receivers drop sleeping devices from the link; keep showing the last value for a while.
        bool inGrace = !seen.count(it->first) && e.st.graceSec > 0 && e.st.connected &&
                       GetTickCount64() - e.lastSeen < (ULONGLONG)e.st.graceSec * 1000;
        if (inGrace) {
            e.st.percent = -1;
            e.st.asleep = true;
            ApplyEntry(e);
        }
        if (!seen.count(it->first) && !inGrace) {
            if (it->second.added) TrayDelete(it->second.uid);
            if (it->second.icon) DestroyIcon(it->second.icon);
            it = g_entries.erase(it);
        } else {
            ++it;
        }
    }
    UpdatePlaceholder();
    UpdateWidget();
    UpdatePanel();
    CheckLowAlerts();
}

// Makes the actual display match the chosen mode; falls back to tray icons if the taskbar
// widget cannot be created (e.g. Explorer not ready yet).
void Reconcile() {
    bool alive = g_wantWidget && widget::Alive();
    if (g_wantWidget && !alive) alive = widget::Create(g_inst, g_hwnd, WM_WIDGET_CLICK, g_lightTaskbar);
    if (!g_wantWidget) widget::Destroy();
    bool changed = alive != g_useWidget;
    g_useWidget = alive;
    if (changed) {
        for (auto& [k, e] : g_entries) ApplyEntry(e);
        UpdatePlaceholder();
        UpdateWidget();
    } else if (g_useWidget) {
        widget::Reposition();
    }
}

void ScheduleWidgetCheck() {
    if (g_wantWidget) SetTimer(g_hwnd, TIMER_WIDGET, g_useWidget ? 2000 : 15000, nullptr);
    else KillTimer(g_hwnd, TIMER_WIDGET);
}

void SetMode(bool useWidget) {
    g_wantWidget = useWidget;
    SaveWidgetMode(useWidget);
    Reconcile();
    ScheduleWidgetCheck();
}

void SetHideLastKnown(bool on) {
    g_hideLastKnown = on;
    SaveHideLastKnown(on);
    for (auto& [k, e] : g_entries) ApplyEntry(e);
    UpdatePlaceholder();
    UpdateWidget();
}

void ReAddAll() {
    g_placeholder = false;
    for (auto& [k, e] : g_entries) { e.added = false; ApplyEntry(e); }
    UpdatePlaceholder();
}

void RedrawAll() {
    if (g_placeholderIcon) {
        DestroyIcon(g_placeholderIcon);
        g_placeholderIcon = nullptr;
        if (g_placeholder) { TrayDelete(PLACEHOLDER_ID); g_placeholder = false; }
    }
    for (auto& [k, e] : g_entries) { e.iconSig.clear(); ApplyEntry(e); }
    UpdatePlaceholder();
}

void LoadThreshold() {
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"LowBatteryThreshold", RRF_RT_REG_DWORD,
                     nullptr, &value, &size) != ERROR_SUCCESS) return;
    for (DWORD allowed : kThresholds) if (allowed == value) g_lowBattery = value;
}

void SetThreshold(DWORD value) {
    if (g_lowBattery == static_cast<int>(value)) return;
    g_lowBattery = value;
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, L"LowBatteryThreshold", REG_DWORD, &value, sizeof(value));
    for (auto& [key, entry] : g_entries) entry.lowWarned = false;
    RedrawAll();
    UpdateWidget();
    UpdatePanel();
    CheckLowAlerts();
}

enum class DeviceActionKind { Visibility, Pin, Alert };
struct DeviceAction {
    std::wstring key;
    DeviceActionKind kind;
    int value = -1;
};

void RefreshDisplay() {
    widget::Configure(g_showBatteries, g_musicWidth);
    RedrawAll();
    UpdateWidget();
    UpdatePanel();
}

void SetDeviceAlert(const std::wstring& device, int value) {
    if (value < -1 || (value > 0 && !ValidThreshold(value))) return;
    if (value == -1) g_deviceAlerts.erase(device);
    else g_deviceAlerts[device] = static_cast<DWORD>(value);
    const std::wstring path = std::wstring(kSettingsKey) + L"\\DeviceAlerts";
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS) {
        if (value == -1) RegDeleteValueW(key, device.c_str());
        else {
            const DWORD stored = static_cast<DWORD>(value);
            RegSetValueExW(key, device.c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&stored), sizeof(stored));
        }
        RegCloseKey(key);
    }
    const auto entry = g_entries.find(device);
    if (entry != g_entries.end()) entry->second.lowWarned = false;
    RefreshDisplay();
    CheckLowAlerts();
}

void ApplyDeviceAction(const DeviceAction& action) {
    switch (action.kind) {
        case DeviceActionKind::Visibility:
            if (!g_hidden.erase(action.key)) g_hidden.insert(action.key);
            SaveHidden();
            break;
        case DeviceActionKind::Pin:
            g_pinnedDevice = g_pinnedDevice == action.key ? L"" : action.key;
            RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, L"PinnedDevice", REG_SZ,
                           g_pinnedDevice.c_str(), static_cast<DWORD>((g_pinnedDevice.size() + 1) * sizeof(wchar_t)));
            if (!g_pinnedDevice.empty() && g_hidden.erase(g_pinnedDevice)) SaveHidden();
            break;
        case DeviceActionKind::Alert:
            SetDeviceAlert(action.key, action.value);
            return;
    }
    RefreshDisplay();
}

std::wstring MenuText(const std::wstring& input) {
    std::wstring result;
    for (const wchar_t c : input) {
        result += c;
        if (c == L'&') result += L'&';
    }
    return result;
}

#include "update_ui.inl"
#include "extras.inl"

HMENU BuildMenu(std::vector<DeviceAction>& actions) {
    HMENU m = CreatePopupMenu();
    if (!m) return nullptr;
    AppendMenuW(m, MF_STRING, ID_PANEL, L"Abrir painel");
    if (HMENU rates = CreatePopupMenu()) {
        const auto* selected = delux_polling::FindOption(g_valorantHz.load());
        UINT id = ID_RATE_FIRST;
        for (const auto& option : delux_polling::kOptions) {
            if (!option.hz) AppendMenuW(rates, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(rates, MF_STRING, id++, option.label);
        }
        CheckMenuRadioItem(rates, ID_RATE_FIRST, id - 1,
                           ID_RATE_FIRST + (selected - delux_polling::kOptions), MF_BYCOMMAND);
        const std::wstring label = std::wstring(L"Polling rate no Valorant · ") + selected->label;
        if (!AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(rates), label.c_str()))
            DestroyMenu(rates);
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    ExtraMenu(m);
    if (HMENU devices = CreatePopupMenu()) {
        if (g_entries.empty()) AppendMenuW(devices, MF_STRING | MF_GRAYED, 0, L"Nenhum dispositivo com leitura de bateria");
        for (const auto& item : g_entries) {
            const auto& key = item.first;
            const auto& entry = item.second;
            HMENU device = CreatePopupMenu();
            HMENU alerts = CreatePopupMenu();
            if (!device || !alerts) {
                if (device) DestroyMenu(device);
                if (alerts) DestroyMenu(alerts);
                continue;
            }
            auto addAction = [&](HMENU menu, const std::wstring& label, DeviceActionKind kind, int value, bool checked) {
                const UINT id = ID_DEVICE_FIRST + static_cast<UINT>(actions.size());
                actions.push_back({key, kind, value});
                AppendMenuW(menu, MF_STRING | (checked ? MF_CHECKED : 0), id, label.c_str());
            };
            addAction(device, L"Exibir este dispositivo", DeviceActionKind::Visibility, -1, !IsHidden(key));
            addAction(device, L"Fixar na primeira posição", DeviceActionKind::Pin, -1, key == g_pinnedDevice);
            const auto setting = g_deviceAlerts.find(key);
            const int value = setting == g_deviceAlerts.end() ? -1 : static_cast<int>(setting->second);
            addAction(alerts, L"Usar limite geral", DeviceActionKind::Alert, -1, value == -1);
            addAction(alerts, L"Desativar alertas", DeviceActionKind::Alert, 0, value == 0);
            for (DWORD threshold : kThresholds)
                addAction(alerts, std::to_wstring(threshold) + L"%", DeviceActionKind::Alert, threshold,
                          value == static_cast<int>(threshold));
            if (!AppendMenuW(device, MF_POPUP, reinterpret_cast<UINT_PTR>(alerts), L"Alerta de bateria"))
                DestroyMenu(alerts);
            const std::wstring label = MenuText(entry.st.name + L" · " + StatusText(entry));
            if (!AppendMenuW(devices, MF_POPUP, reinterpret_cast<UINT_PTR>(device), label.c_str()))
                DestroyMenu(device);
        }
        if (!AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(devices), L"Dispositivos"))
            DestroyMenu(devices);
    }
    if (HMENU bar = CreatePopupMenu()) {
        AppendMenuW(bar, MF_STRING | (g_hideLastKnown ? MF_CHECKED : 0), ID_HIDE_LAST_KNOWN, L"Ocultar leituras antigas ou em repouso");
        AppendMenuW(bar, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(bar, MF_STRING | (g_showBatteries ? MF_CHECKED : 0), ID_BATTERIES, L"Exibir baterias");
        AppendMenuW(bar, MF_STRING | (g_wantWidget ? MF_CHECKED : 0), ID_MODE_WIDGET, L"Mostrar na barra de tarefas");
        AppendMenuW(bar, MF_STRING | (!g_wantWidget ? MF_CHECKED : 0), ID_MODE_TRAY, L"Mostrar na área de notificação");
        CheckMenuRadioItem(bar, ID_MODE_WIDGET, ID_MODE_TRAY, g_wantWidget ? ID_MODE_WIDGET : ID_MODE_TRAY, MF_BYCOMMAND);
        AppendMenuW(bar, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(bar, MF_STRING | (g_mirrorTray ? MF_CHECKED : 0), ID_MIRROR_TRAY, L"Espelhar relógio e notificações");
        AppendMenuW(bar, MF_STRING | (g_translucent ? MF_CHECKED : 0), ID_TRANSLUCENT, L"Barras de tarefas translúcidas");
        AppendMenuW(bar, MF_STRING | (g_primaryAppsOnly ? MF_CHECKED : 0), ID_PRIMARY_APPS, L"Aplicativos só na tela principal");
        if (!AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(bar), L"Exibição e monitores"))
            DestroyMenu(bar);
    }
    if (HMENU alertsMenu = CreatePopupMenu()) {
        HMENU thresholds = CreatePopupMenu();
        if (thresholds) {
            UINT i = 0;
            for (DWORD value : kThresholds) {
                auto label = std::to_wstring(value) + L"%";
                AppendMenuW(thresholds, MF_STRING | (static_cast<int>(value) == g_lowBattery ? MF_CHECKED : 0),
                            ID_THRESHOLD_FIRST + i++, label.c_str());
            }
            if (!AppendMenuW(alertsMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(thresholds), L"Limite de bateria baixa"))
                DestroyMenu(thresholds);
        }
        AppendMenuW(alertsMenu, MF_STRING | (g_silenceAlerts ? MF_CHECKED : 0), ID_SILENCE, L"Silenciar todos os alertas");
        AppendMenuW(alertsMenu, MF_STRING | (g_silenceFullscreen ? MF_CHECKED : 0), ID_FULLSCREEN, L"Silenciar em tela cheia e apresentações");
        if (!AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(alertsMenu), L"Alertas de bateria"))
            DestroyMenu(alertsMenu);
    }
    if (HMENU player = CreatePopupMenu()) {
        AppendMenuW(player, MF_STRING | (g_musicEnabled ? MF_CHECKED : 0), ID_MUSIC,
                    g_musicEnabled && !g_musicReady ? L"YouTube Music (conexão local indisponível)" : L"Miniplayer do YouTube Music");
        HMENU width = CreatePopupMenu();
        if (width) {
            AppendMenuW(width, MF_STRING | (g_musicWidth == 0 ? MF_CHECKED : 0), ID_WIDTH_COMPACT, L"Compacto · só botões");
            AppendMenuW(width, MF_STRING | (g_musicWidth == 145 ? MF_CHECKED : 0), ID_WIDTH_NORMAL, L"Normal · título curto");
            AppendMenuW(width, MF_STRING | (g_musicWidth == 240 ? MF_CHECKED : 0), ID_WIDTH_WIDE, L"Amplo · título maior");
            if (!AppendMenuW(player, MF_POPUP, reinterpret_cast<UINT_PTR>(width), L"Largura do miniplayer")) DestroyMenu(width);
        }
        if (!AppendMenuW(m, MF_POPUP, reinterpret_cast<UINT_PTR>(player), L"YouTube Music"))
            DestroyMenu(player);
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_REFRESH, L"Atualizar agora");
    AppendMenuW(m, MF_STRING | (g_pollMs.load(std::memory_order_relaxed) == kEcoPollMs ? MF_CHECKED : 0),
                ID_ECO, L"Modo econômico (a cada 3 minutos)");
    AppendMenuW(m, MF_STRING | (AutostartEnabled() ? MF_CHECKED : 0), ID_AUTOSTART, L"Iniciar com o Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EXIT, L"Sair");
    return m;
}

void ShowMenu() {
    std::vector<DeviceAction> actions;
    HMENU m = BuildMenu(actions);
    if (!m) return;
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (ExtraCommand(cmd)) return;
    if (cmd >= ID_RATE_FIRST && cmd < ID_RATE_FIRST + ARRAYSIZE(delux_polling::kOptions)) {
        SetValorantRate(delux_polling::kOptions[cmd - ID_RATE_FIRST].hz);
        return;
    }
    if (cmd >= ID_THRESHOLD_FIRST && cmd < ID_THRESHOLD_FIRST + ARRAYSIZE(kThresholds)) {
        SetThreshold(kThresholds[cmd - ID_THRESHOLD_FIRST]);
        return;
    }
    switch (cmd) {
        case ID_PANEL: OpenPanel(); break;
        case ID_MIRROR_TRAY:
            g_mirrorTray = !g_mirrorTray;
            SaveBoolSetting(L"MirrorTray", g_mirrorTray);
            widget::ConfigureMonitors(g_mirrorTray, g_primaryAppsOnly);
            break;
        case ID_TRANSLUCENT:
            g_translucent = !g_translucent;
            SaveBoolSetting(L"TranslucentTaskbars", g_translucent);
            widget::SetTranslucent(g_translucent);
            break;
        case ID_PRIMARY_APPS:
            g_primaryAppsOnly = !g_primaryAppsOnly;
            SaveBoolSetting(L"PrimaryAppsOnly", g_primaryAppsOnly);
            widget::ConfigureMonitors(g_mirrorTray, g_primaryAppsOnly);
            break;
        case ID_BATTERIES:
            g_showBatteries = !g_showBatteries;
            SaveBoolSetting(L"ShowBatteries", g_showBatteries);
            RefreshDisplay();
            break;
        case ID_SILENCE:
            g_silenceAlerts = !g_silenceAlerts;
            SaveBoolSetting(L"SilenceAlerts", g_silenceAlerts);
            CheckLowAlerts();
            break;
        case ID_FULLSCREEN:
            g_silenceFullscreen = !g_silenceFullscreen;
            SaveBoolSetting(L"SilenceFullscreen", g_silenceFullscreen);
            CheckLowAlerts();
            break;
        case ID_WIDTH_COMPACT:
        case ID_WIDTH_NORMAL:
        case ID_WIDTH_WIDE: {
            g_musicWidth = cmd == ID_WIDTH_COMPACT ? 0 : cmd == ID_WIDTH_NORMAL ? 145 : 240;
            const DWORD value = static_cast<DWORD>(g_musicWidth);
            RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, L"MusicTitleWidth", REG_DWORD, &value, sizeof(value));
            widget::Configure(g_showBatteries, g_musicWidth);
            break;
        }
        case ID_MUSIC:
            g_musicEnabled = !g_musicEnabled;
            SaveBoolSetting(L"YouTubeMusic", g_musicEnabled);
            if (g_musicEnabled) g_musicReady = music::Start(g_hwnd, WM_MUSIC);
            else { music::Stop(); g_musicReady = false; }
            widget::SetMusic(music::Snapshot());
            break;
        case ID_ECO: {
            const bool eco = g_pollMs.load(std::memory_order_relaxed) != kEcoPollMs;
            g_pollMs.store(eco ? kEcoPollMs : kNormalPollMs, std::memory_order_relaxed);
            SaveBoolSetting(L"EcoMode", eco);
            SetEvent(g_intervalEvt);
            break;
        }
        case ID_REFRESH: SetEvent(g_refreshEvt); break;
        case ID_AUTOSTART: SetAutostart(!AutostartEnabled()); break;
        case ID_HIDE_LAST_KNOWN: SetHideLastKnown(!g_hideLastKnown); break;
        case ID_MODE_WIDGET: SetMode(true); break;
        case ID_MODE_TRAY: SetMode(false); break;
        case ID_EXIT: DestroyWindow(g_hwnd); break;
        default:
            if (cmd >= ID_DEVICE_FIRST && cmd - ID_DEVICE_FIRST < actions.size())
                ApplyDeviceAction(actions[cmd - ID_DEVICE_FIRST]);
    }
}

// ---- worker thread ----------------------------------------------------------------------------

// Battery reads may block for several seconds. Keep the focus check independent.
DWORD WINAPI RateWorker(LPVOID) {
    const HANDLE events[] = {g_stopEvt, g_rateEvent};
    bool restoreDesktop = false;
    bool refresh = false;
    for (;;) {
        const int desired = CurrentTarget();
        DWORD interval = desired ? 500 : INFINITE;
        int previous=g_appliedRate.load();
        if (!desired && !restoreDesktop) {
            applyFailed=false;
            g_appliedRate.store(0);
        } else if (refresh || desired != g_appliedRate.load() || !desired) {
            const int hz = desired ? desired : delux_polling::kDesktopHz;
            if (delux_polling::Apply(hz)) {
                applyFailed=false;
                if(previous && previous!=hz) PostMessageW(g_hwnd,kChange,hz,0);
                restoreDesktop = hz != delux_polling::kDesktopHz;
                g_appliedRate.store(desired);
            } else {
                g_appliedRate.store(0);
                applyFailed=true;
                interval = 3000;
            }
        }
        const DWORD reason = WaitForMultipleObjects(ARRAYSIZE(events), events, FALSE, interval);
        if (reason == WAIT_OBJECT_0 || reason == WAIT_FAILED) break;
        refresh = reason == WAIT_OBJECT_0 + 1;
    }
    if (restoreDesktop) delux_polling::Apply(delux_polling::kDesktopHz);
    return 0;
}

DWORD WINAPI Worker(LPVOID) {
    for (;;) {
        auto* v = new std::vector<DeviceStatus>(PollAllDevices());
        if (!PostMessageW(g_hwnd, WM_RESULTS, 0, (LPARAM)v)) delete v;
        HANDLE events[] = {g_stopEvt, g_refreshEvt, g_intervalEvt};
        DWORD reason;
        do {
            reason = WaitForMultipleObjects(ARRAYSIZE(events), events, FALSE, g_pollMs.load(std::memory_order_relaxed));
        } while (reason == WAIT_OBJECT_0 + 2);
        if (reason == WAIT_OBJECT_0 || reason == WAIT_FAILED) return 0;
    }
}

void RefreshSoon(UINT ms) { SetTimer(g_hwnd, TIMER_DEBOUNCE, ms, nullptr); }

void CALLBACK OnLayoutEvent(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (!g_hwnd || !g_wantWidget) return;
    if (event >= EVENT_OBJECT_DESTROY && (object != OBJID_WINDOW || child != CHILDID_SELF)) return;
    if (window && IsWindow(window)) {
        if (GetAncestor(window, GA_ROOT) != window) return;
        const auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (style & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return;
        wchar_t name[128]{};
        GetClassNameW(window, name, ARRAYSIZE(name));
        if (!lstrcmpW(name, L"Shell_TrayWnd") || !lstrcmpW(name, L"Shell_SecondaryTrayWnd") ||
            !lstrcmpW(name, L"Progman") || !lstrcmpW(name, L"WorkerW")) return;
    }
    PostMessageW(g_hwnd, WM_LAYOUT, 0, 0);
}

void WatchLayout() {
    const DWORD ranges[][2] = {
        {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
        {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
        {EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE},
        {EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE},
        {EVENT_OBJECT_DESTROY, EVENT_OBJECT_DESTROY}
    };
    for (const auto& range : ranges) {
        auto hook = SetWinEventHook(range[0], range[1], nullptr, OnLayoutEvent, 0, 0,
                                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (hook) g_layoutHooks.push_back(hook);
    }
}

LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_taskbarCreatedMsg && msg != 0) {  // Explorer restarted
        widget::Destroy();
        g_useWidget = false;
        ReAddAll();
        Reconcile();
        ScheduleWidgetCheck();
        return 0;
    }
    switch (msg) {
        case updates::done: FinishCheck(DWORD(wp));return 0;
        case kChange: NotifyRate(int(wp)); UpdateWidget(); return 0;
        case style::test: Diagnostic(true); return 0;
        case WM_LAYOUT:
            if (g_wantWidget) SetTimer(h, TIMER_LAYOUT, 120, nullptr);
            return 0;
        case WM_MUSIC: widget::SetMusic(music::Snapshot()); return 0;
        case WM_RESULTS: {
            auto* v = reinterpret_cast<std::vector<DeviceStatus>*>(lp);
            OnResults(*v);
            delete v;
            return 0;
        }
        case WM_TRAY:
            switch (LOWORD(lp)) {
                case WM_CONTEXTMENU: ShowMenu(); break;
                case NIN_SELECT:
                case NIN_KEYSELECT: OpenPanel(); break;
            }
            return 0;
        case WM_WIDGET_CLICK:
            if (wp == WM_RBUTTONUP) ShowMenu();
            else OpenPanel();
            return 0;
        case WM_OPEN_PANEL: OpenPanel(); return 0;
        case panel::kOptionsMenu: ShowMenu(); return 0;
        case panel::kRateChanged: SetValorantRate(static_cast<int>(wp)); return 0;
        case WM_REFRESH: SetEvent(g_refreshEvt); return 0;
        case WM_DISPLAYCHANGE:
            if (g_wantWidget) { Reconcile(); ScheduleWidgetCheck(); }
            return 0;
        case WM_ENDSESSION:  // sign-out / shutdown / installer restart manager
            if (wp) DestroyWindow(h);
            return 0;
        case WM_DEVICECHANGE:
            if (wp == DBT_DEVICEARRIVAL || wp == DBT_DEVICEREMOVECOMPLETE) {
                RefreshSoon(2500);
                const auto* device = reinterpret_cast<const DEV_BROADCAST_DEVICEINTERFACE_W*>(lp);
                if (device && device->dbcc_devicetype == DBT_DEVTYP_DEVICEINTERFACE &&
                    StrStrIW(device->dbcc_name, L"vid_1d57&pid_fa65&mi_02&col04"))
                    SetEvent(g_rateEvent);
            }
            return TRUE;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC) {
                RefreshSoon(5000);
                SetEvent(g_rateEvent);
            }
            return TRUE;
        case WM_INPUT:
            g_mousePolling.Input(reinterpret_cast<HRAWINPUT>(lp));
            break;
        case WM_INPUT_DEVICE_CHANGE:
            if (wp == GIDC_REMOVAL) g_mousePolling.Remove(reinterpret_cast<HANDLE>(lp));
            return 0;
        case WM_TIMER:
            if(wp==updates::timer){if(daily) StartCheck(false); return 0;}
            if (wp == TIMER_MOUSE_RATE) { UpdateWidget(); Diagnostic(); }
            if (wp == TIMER_LAYOUT) {
                KillTimer(h, TIMER_LAYOUT);
                if (g_wantWidget) widget::Reposition();
            }
            if (wp == TIMER_DEBOUNCE) { KillTimer(h, TIMER_DEBOUNCE); SetEvent(g_refreshEvt); }
            if (wp == TIMER_WIDGET) {
                const bool hadWidget = g_useWidget;
                Reconcile();
                if (hadWidget != g_useWidget) ScheduleWidgetCheck();
            }
            return 0;
        case WM_SETTINGCHANGE:
            if (lp && !lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet")) {
                bool light = ReadLightTaskbar();
                if (light != g_lightTaskbar) { g_lightTaskbar = light; RedrawAll(); widget::SetLightTheme(light); }
            }
            return 0;
        case WM_DESTROY:
            KillTimer(h,updates::timer);
            if(checking){CloseHandle(checking);checking=nullptr;}
            SetEvent(g_stopEvt);
            for (auto hook : g_layoutHooks) UnhookWinEvent(hook);
            g_layoutHooks.clear();
            KillTimer(h, TIMER_LAYOUT);
            music::Stop();
            KillTimer(h, TIMER_WIDGET);
            widget::Destroy();
            if (g_rateWorker) WaitForSingleObject(g_rateWorker, 5000);
            if (g_worker) WaitForSingleObject(g_worker, 5000);
            for (auto& [k, e] : g_entries) {
                if (e.added) TrayDelete(e.uid);
                if (e.icon) DestroyIcon(e.icon);
            }
            if (g_placeholder) TrayDelete(PLACEHOLDER_ID);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// `ZXZCharge.exe --list` prints what it finds, `--dump` every HID collection.
int ListToConsole(bool dump) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) out = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    auto write = [&](const std::wstring& s) {
        int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
        std::string u(n, 0);
        WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), u.data(), n, nullptr, nullptr);
        DWORD w;
        WriteFile(out, u.data(), (DWORD)u.size(), &w, nullptr);
    };
    if (dump) {
        write(DumpHidCollections());
        return 0;
    }
    auto list = PollAllDevices();
    if (list.empty()) write(L"Nenhum dispositivo com leitura de bateria.\n");
    for (auto& s : list) {
        std::wstring line = s.name + L"  [" + s.via + L"]  ";
        if (!s.connected) line += L"desligado ou desconectado";
        else if (s.asleep) line += L"em repouso";
        else if (!s.levelText.empty()) line += s.levelText;
        else if (s.percent >= 0) line += std::to_wstring(s.percent) + L"%";
        else line += L"desconhecida";
        if (s.charging) line += L", carregando";
        if (s.millivolts) line += L", " + std::to_wstring(s.millivolts) + L" mV";
        write(line + L"   (" + s.key + L")\n");
    }
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    if (cmdLine && wcsstr(cmdLine, L"--list")) return ListToConsole(false);
    if (cmdLine && wcsstr(cmdLine, L"--dump")) return ListToConsole(true);
    if (cmdLine && wcsstr(cmdLine, L"--quit")) {  // used by the installer before upgrading/uninstalling
        if (HWND w = FindWindowW(L"ZXZChargeWnd", nullptr)) {
            PostMessageW(w, WM_CLOSE, 0, 0);
            for (int i = 0; i < 50 && FindWindowW(L"ZXZChargeWnd", nullptr); i++) Sleep(100);
        }
        return 0;
    }
    const bool openPanel = cmdLine && wcsstr(cmdLine, L"--panel");
    g_inst = inst;

    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\ZXZChargeTray");
    if (!mutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (openPanel) {
            if (HWND running = FindWindowW(L"ZXZChargeWnd", nullptr))
                PostMessageW(running, WM_OPEN_PANEL, 0, 0);
        }
        CloseHandle(mutex);
        return 0;
    }

    g_lightTaskbar = ReadLightTaskbar();
    g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"ZXZChargeWnd";
    RegisterClassExW(&wc);
    // A hidden top-level window (not message-only) so it receives the TaskbarCreated broadcast.
    g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, kAppName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return 1;
    inputReady=g_mousePolling.Register(g_hwnd);
    LoadExtras();
    updates::Configure();
    daily=LoadBoolSetting(L"DailyGitHub",true);
    ScheduleCheck();

    DEV_BROADCAST_DEVICEINTERFACE_W filter{ sizeof(filter) };
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    filter.dbcc_classguid = GUID_DEVINTERFACE_HID;
    HDEVNOTIFY notify = RegisterDeviceNotificationW(g_hwnd, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);

    g_refreshEvt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_stopEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_intervalEvt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_rateEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_refreshEvt || !g_stopEvt || !g_intervalEvt || !g_rateEvent) return 1;
    g_valorantHz.store(LoadValorantRate());
    SetTimer(g_hwnd, TIMER_MOUSE_RATE, 1000, nullptr);
    if (LoadBoolSetting(L"EcoMode", false)) g_pollMs.store(kEcoPollMs, std::memory_order_relaxed);
    LoadThreshold();
    LoadDeviceSettings();
    g_showBatteries = LoadBoolSetting(L"ShowBatteries", true);
    g_silenceAlerts = LoadBoolSetting(L"SilenceAlerts", false);
    g_silenceFullscreen = LoadBoolSetting(L"SilenceFullscreen", true);
    DWORD titleWidth = 145, titleBytes = sizeof(titleWidth);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, L"MusicTitleWidth", RRF_RT_REG_DWORD,
                     nullptr, &titleWidth, &titleBytes) == ERROR_SUCCESS &&
        (titleWidth == 0 || titleWidth == 145 || titleWidth == 240)) g_musicWidth = static_cast<int>(titleWidth);
    widget::Configure(g_showBatteries, g_musicWidth);
    g_mirrorTray = LoadBoolSetting(L"MirrorTray", true);
    g_primaryAppsOnly = LoadBoolSetting(L"PrimaryAppsOnly", false);
    g_translucent = LoadBoolSetting(L"TranslucentTaskbars", true);
    widget::SetTranslucent(g_translucent);
    widget::ConfigureMonitors(g_mirrorTray, g_primaryAppsOnly);
    g_wantWidget = LoadWidgetMode();
    g_hideLastKnown = LoadHideLastKnown();
    LoadHidden();
    g_musicEnabled = LoadBoolSetting(L"YouTubeMusic", false);
    if (g_musicEnabled) g_musicReady = music::Start(g_hwnd, WM_MUSIC);
    Reconcile();
    UpdatePlaceholder();  // something to click on until the first poll finishes
    ScheduleWidgetCheck();
    WatchLayout();
    g_worker = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
    g_rateWorker = CreateThread(nullptr, 0, RateWorker, nullptr, 0, nullptr);
    if (!g_worker || !g_rateWorker) {
        DestroyWindow(g_hwnd);
        return 1;
    }
    if (openPanel) OpenPanel();

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (panel::HandleKey(m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    // drain results posted after shutdown started
    while (PeekMessageW(&m, nullptr, WM_RESULTS, WM_RESULTS, PM_REMOVE)) delete reinterpret_cast<std::vector<DeviceStatus>*>(m.lParam);
    if (notify) UnregisterDeviceNotification(notify);
    if (g_worker) CloseHandle(g_worker);
    if (g_rateWorker) CloseHandle(g_rateWorker);
    CloseHandle(g_rateEvent);
    ReleaseMutex(mutex);
    return 0;
}
