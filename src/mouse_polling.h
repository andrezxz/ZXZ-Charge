#pragma once
#include <windows.h>
#include <algorithm>
#include <cwchar>
#include <map>
#include <string>

class MousePolling {
public:
    bool Register(HWND window) {
        RAWINPUTDEVICE device{1, 2, RIDEV_INPUTSINK | RIDEV_DEVNOTIFY, window};
        return RegisterRawInputDevices(&device, 1, sizeof(device)) != FALSE;
    }

    void Remove(HANDLE device) { samples.erase(device); }

    void Input(HRAWINPUT handle) {
        RAWINPUT input{};
        UINT size = sizeof(input);
        if (GetRawInputData(handle, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) == UINT(-1) ||
            input.header.dwType != RIM_TYPEMOUSE || !input.header.hDevice ||
            (input.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) ||
            (!input.data.mouse.lLastX && !input.data.mouse.lLastY)) return;

        auto& sample = samples.try_emplace(input.header.hDevice).first->second;
        if (!sample.identified) Identify(input.header.hDevice, sample);
        const auto now = GetTickCount64();
        if (!sample.count || now - sample.last > 60) {
            sample.start = now;
            sample.count = 0;
        }
        sample.last = now;
        ++sample.count;
        if (testing && sample.vendor == testVid && sample.product == testPid) ++movements;
        const auto elapsed = now - sample.start;
        if (elapsed < 250) return;

        const int rate = static_cast<int>((sample.count - 1) * 1000ULL / elapsed);
        if (now - sample.measured >= 6000 || rate >= sample.rate) {
            sample.rate = rate;
            sample.measured = now;
        }
        sample.start = now;
        sample.count = 1;
    }

    int Rate(unsigned vendor, unsigned product) const {
        if (!vendor || !product) return 0;
        const auto now = GetTickCount64();
        int rate = 0;
        for (const auto& entry : samples) {
            const auto& sample = entry.second;
            if (sample.vendor == vendor && sample.product == product && now - sample.measured < 15000)
                rate = (std::max)(rate, sample.rate);
        }
        return rate;
    }

    bool testing = false;
    unsigned testVid = 0, testPid = 0, movements = 0;
private:
    struct Sample {
        unsigned vendor = 0, product = 0, count = 0;
        ULONGLONG start = 0, last = 0, measured = 0;
        int rate = 0;
        bool identified = false;
    };

    static void Identify(HANDLE device, Sample& sample) {
        sample.identified = true;
        wchar_t name[512]{};
        UINT length = ARRAYSIZE(name);
        if (GetRawInputDeviceInfoW(device, RIDI_DEVICENAME, name, &length) == UINT(-1)) return;
        for (wchar_t& ch : name)
            if (ch >= L'a' && ch <= L'z') ch -= L'a' - L'A';
        const wchar_t* vid = wcsstr(name, L"VID_");
        const wchar_t* pid = wcsstr(name, L"PID_");
        if (vid && pid) {
            sample.vendor = wcstoul(std::wstring(vid + 4, 4).c_str(), nullptr, 16);
            sample.product = wcstoul(std::wstring(pid + 4, 4).c_str(), nullptr, 16);
        }
    }

    std::map<HANDLE, Sample> samples;
};

