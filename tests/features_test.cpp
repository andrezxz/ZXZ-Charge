#include "../src/main.cpp"
#include <cassert>
#include <iostream>

namespace {
std::vector<WidgetItem> observedItems;
std::vector<panel::Row> observedRows;
int panelHz = -1;
std::vector<std::vector<BYTE>> reports;
}
namespace widget {
bool Create(HINSTANCE, HWND, UINT, bool) { return false; }
void Destroy() {}
bool Alive() { return false; }
bool Reposition() { return true; }
void SetItems(const std::vector<WidgetItem>& items, const std::wstring&) { observedItems = items; }
void SetMusic(const music::State&) {}
void SetLightTheme(bool) {}
void Configure(bool, int) {}
void ConfigureMonitors(bool, bool) {}
void SetTranslucent(bool) {}
}
namespace panel {
bool IsOpen() { return true; }
bool Open(HINSTANCE, HWND, UINT) { return true; }
void SetRate(int hz) { panelHz = hz; }
bool HandleKey(MSG&) { return false; }
void SetRows(const std::vector<Row>& rows) { observedRows = rows; }
}
std::vector<DeviceStatus> PollAllDevices() { return {}; }
std::wstring DumpHidCollections() { return {}; }

// Capture output in memory, even on a workstation with a real receiver.
std::vector<HidColl> EnumHid() {
    HidColl receiver;
    receiver.path = L"test";
    receiver.vid = 0x1D57;
    receiver.pid = 0xFA65;
    receiver.iface = 2;
    receiver.caps.UsagePage = 0xFF00;
    receiver.caps.Usage = 1;
    receiver.caps.OutputReportByteLength = 64;
    return {receiver};
}
std::wstring HidProduct(const HidColl&) { return L"2.4G 8K HS Receiver"; }
bool HidDev::Open(const HidColl&) { return true; }
void HidDev::Close() {}
bool HidDev::Write(const std::vector<BYTE>& data, int) {
    reports.push_back(data);
    return true;
}

void TestValorantRate() {
    assert(!ResolveGame(L"cs2.exe",0,false));
    Profile(L"cs2.exe",4000);
    Profile(L"other.exe",2000);
    assert(ResolveGame(L"CS2.EXE",8000,false)==4000);
    assert(ResolveGame(L"Other.exe",8000,false)==2000);
    assert(ResolveGame(L"VALORANT-Win64-Shipping.exe",8000,false)==8000);
    assert(ResolveGame(L"cs2.exe",8000,true)==1000);
    assert(ResolveGame(L"",0,false)==1000);
    Profile(L"other.exe",0);
    Profile(L"cs2.exe",0);
    assert(LoadValorantRate() == 0);
    SaveBoolSetting(L"DeluxValorantAutoRate", true);
    assert(LoadValorantRate() == 8000);
    const DWORD invalid = 3000;
    RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, kRateSetting, REG_DWORD, &invalid, sizeof(invalid));
    assert(LoadValorantRate() == 8000);
    g_rateEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    assert(g_rateEvent);
    const int rates[] = {1000, 2000, 4000, 8000, 0};
    const BYTE modes[] = {4, 2, 1, 64, 0};
    for (UINT i = 0; i < ARRAYSIZE(rates); ++i) {
        const int hz = rates[i];
        SetValorantRate(hz);
        assert(LoadValorantRate() == hz && panelHz == hz && g_valorantHz.load() == hz);
        assert(WaitForSingleObject(g_rateEvent, 0) == WAIT_OBJECT_0);
        assert(delux_polling::TargetRate(hz, true) == hz);
        assert(delux_polling::TargetRate(hz, false) == (hz ? 1000 : 0));
        std::vector<DeviceAction> actions;
        HMENU menu = BuildMenu(actions);
        HMENU choices = GetSubMenu(menu, 1);
        assert(choices);
        for (UINT j = 0; j < ARRAYSIZE(rates); ++j) {
            const UINT state = GetMenuState(choices, ID_RATE_FIRST + j, MF_BYCOMMAND);
            assert(state != UINT(-1) && bool(state & MF_CHECKED) == (i == j));
        }
        DestroyMenu(menu);
        reports.clear();
        assert(delux_polling::Apply(hz) == (hz != 0));
        if (hz) {
            assert(reports.size() == 2 && reports[0][1] == 15);
            assert(reports[1][1] == 14 && reports[1][6] == modes[i]);
            assert(reports[1][7] == 255 - modes[i]);
        } else assert(reports.empty());
    }
    SetValorantRate(3000);
    assert(LoadValorantRate() == 0 && !delux_polling::Apply(3000) && reports.empty());
    CloseHandle(g_rateEvent);
    g_rateEvent = nullptr;
    std::cout << "PASS Valorant rate migration, persistence, panel, menu, focus and DELUX reports\n";
}

int main() {
    // Use an isolated registry key and never create a window or show a menu.
    kSettingsKey = L"Software\\ZXZChargeFeatureTest";
    RegDeleteTreeW(HKEY_CURRENT_USER, kSettingsKey);
    profileKey=L"Software\\ZXZChargeFeatureTest\\Games";
    TestValorantRate();
    inputReady=true;
    Diagnostic(true);
    assert(style::running && g_mousePolling.testing);
    started-=5100;
    lastTick-=1000;
    g_mousePolling.movements=980;
    Diagnostic();
    assert(!style::running && peak>850 && peak<=980);
    assert(style::status.find(L"medido")!=std::wstring::npos);
    g_silenceAlerts = true;
    g_useWidget = true;
    DeviceStatus mouse;
    mouse.key = L"mouse"; mouse.name = L"Mouse & teclado"; mouse.percent = 20; mouse.kind = DeviceKind::Mouse;
    DeviceStatus headset;
    headset.key = L"headset"; headset.name = L"Fone"; headset.percent = 40; headset.kind = DeviceKind::Headset;
    g_entries[mouse.key].st = mouse;
    g_entries[headset.key].st = headset;
    UpdateWidget();
    assert(observedItems.size() == 2 && observedItems.front().percent == 40);
    DeviceStatus receiver;
    receiver.key = L"blank";
    receiver.name = L"2.4G Wireless Device";
    receiver.detectedOnly = true;
    receiver.kind = DeviceKind::Mouse;
    g_entries[receiver.key].st = receiver;
    ApplyDeviceAction({L"mouse", DeviceActionKind::Pin, -1});
    assert(g_pinnedDevice == L"mouse");
    assert(observedItems.size() == 2 && observedRows.size() == 2);
    g_entries.erase(receiver.key);
    assert(observedItems.front().percent == 20);
    assert(observedRows.front().name == mouse.name);
    ApplyDeviceAction({L"mouse", DeviceActionKind::Alert, 25});
    assert(ThresholdFor(L"mouse") == 25);
    assert(ThresholdFor(L"headset") == 15);
    assert(observedItems.front().low);
    SetDeviceAlert(L"mouse", 0);
    assert(!AlertsEnabledFor(L"mouse"));
    SetDeviceAlert(L"headset", 10);
    g_pinnedDevice.clear();
    g_deviceAlerts.clear();
    LoadDeviceSettings();
    assert(g_pinnedDevice == L"mouse");
    assert(!AlertsEnabledFor(L"mouse") && ThresholdFor(L"headset") == 10);
    SetDeviceAlert(L"mouse", -1);
    assert(AlertsEnabledFor(L"mouse") && ThresholdFor(L"mouse") == 15);
    assert(!AlertsAllowedNow());
    g_silenceAlerts = false;
    g_silenceFullscreen = false;
    assert(AlertsAllowedNow());
    inputReady=true;
    Diagnostic(true);
    assert(style::running && g_mousePolling.testing);
    started-=5100;
    lastTick-=1000;
    g_mousePolling.movements=980;
    Diagnostic();
    assert(!style::running && peak>850 && peak<=980);
    assert(style::status.find(L"medido")!=std::wstring::npos);
    g_silenceAlerts = true;
    std::vector<DeviceAction> actions;
    HMENU menu = BuildMenu(actions);
    assert(menu);
    assert(actions.size() == 18); // visibility + pin + 7 alert choices, for each device
    assert(GetMenuState(menu, ID_BATTERIES, MF_BYCOMMAND) & MF_CHECKED);
    assert(MenuText(L"Mouse & teclado") == L"Mouse && teclado");
    DestroyMenu(menu);
    ApplyDeviceAction({L"mouse", DeviceActionKind::Visibility, -1});
    assert(IsHidden(L"mouse"));
    ApplyDeviceAction({L"mouse", DeviceActionKind::Pin, -1});
    assert(g_pinnedDevice.empty());
    ApplyDeviceAction({L"mouse", DeviceActionKind::Pin, -1});
    assert(!IsHidden(L"mouse"));
    g_entries[L"mouse"].st.percent = -1;
    g_entries[L"mouse"].lastPct = 80;
    g_entries[L"mouse"].st.charging = true;
    UpdateWidget();
    assert(observedItems.front().charging && !observedItems.front().dim);
    assert(observedItems.front().text == L"Carregando");
    assert(StatusText(g_entries[L"mouse"]) == L"carregando");
    RegDeleteTreeW(HKEY_CURRENT_USER, kSettingsKey);
    std::cout << "PASS device persistence, pin order, alert thresholds, mute and menu actions\n";
}
