#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "devices.h"

namespace panel {
inline constexpr UINT kRateChanged = WM_APP + 8;
inline constexpr UINT kOptionsMenu = WM_APP + 9;
struct Row {
    std::wstring name;
    std::wstring charge;
    std::wstring status;
    int percent;
    bool low;
    DeviceKind kind = DeviceKind::Other;
    bool charging = false;
    bool online = true;
};
bool IsOpen();
bool Open(HINSTANCE instance, HWND owner, UINT refreshMessage);
void SetRate(int hz);
bool HandleKey(MSG& message);
void SetRows(const std::vector<Row>& rows);
}
