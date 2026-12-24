#pragma once
#include "hid.h"
#include <tlhelp32.h>

namespace delux_polling {
inline constexpr unsigned kVendor = 0x1D57, kReceiver = 0xFA65;
inline constexpr int kDesktopHz = 1000, kDefaultGameHz = 8000;

struct RateOption {
    int hz;
    BYTE mode;
    const wchar_t* label;
};

// DELUX MS_4 encodes 8 kHz separately from the lower rates.
inline constexpr RateOption kOptions[] = {
    {1000, 0x04, L"1.000 Hz"},
    {2000, 0x02, L"2.000 Hz"},
    {4000, 0x01, L"4.000 Hz"},
    {8000, 0x40, L"8.000 Hz"},
    {0,    0x00, L"Desativado"},
};

inline const RateOption* FindOption(int hz) {
    for (const auto& option : kOptions)
        if (option.hz == hz) return &option;
    return nullptr;
}

inline int TargetRate(int gameHz, bool focused) {
    if (!gameHz) return 0;
    return focused ? gameHz : kDesktopHz;
}

inline std::wstring ForegroundGame() {
    const HWND window = GetForegroundWindow();
    if (!window || IsIconic(window)) return {};

    static HWND lastWindow = nullptr;
    static DWORD lastPid = 0;
    static std::wstring exe;
    DWORD pid = 0;
    if (!GetWindowThreadProcessId(window, &pid)) return {};
    if (pid == lastPid && window == lastWindow) return exe;
    HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (processes == INVALID_HANDLE_VALUE) return {};
    exe.clear();
    PROCESSENTRY32W process{sizeof(process)};
    for (BOOL present = Process32FirstW(processes, &process); present;
         present = Process32NextW(processes, &process)) {
        if (process.th32ProcessID != pid) continue;
        exe = process.szExeFile;
        break;
    }
    CloseHandle(processes);
    lastPid = pid;
    lastWindow = window;
    return window == GetForegroundWindow() ? exe : L"";
}

inline bool Apply(int hz) {
    const auto* option = FindOption(hz);
    if (!option || !option->mode) return false;
    HidColl receiver;
    for (const auto& coll : EnumHid()) {
        if (coll.vid != kVendor || coll.pid != kReceiver || coll.iface != 2 ||
            coll.page() != 0xFF00 || coll.usage() != 1 || coll.outLen() != 64 ||
            HidProduct(coll) != L"2.4G 8K HS Receiver") continue;
        if (!receiver.path.empty()) return false;
        receiver = coll;
    }
    if (receiver.path.empty()) return false;
    // The DELUX MS_4 driver uses 65 bytes including the report ID and emits
    // the profile prefix before the isolated rate update.
    receiver.caps.OutputReportByteLength = 65;
    HidDev control;
    if (!control.Open(receiver)) return false;
    const BYTE mode = option->mode;
    return control.Write({0x04, 0x0F, 0, 0x0C, 0x0A, 1, 0xFE, 1, 0xFE, 0, 0, 0, 0, 2, 0x27}, 120) &&
           control.Write({0x04, 0x0E, 0, 0x06, 0x09, 1, mode, static_cast<BYTE>(~mode), 0, 0, 0, 0, 1, 0x21}, 120);
}
}

