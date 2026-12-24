#include "../src/panel.cpp"
#include <cassert>
#include <iostream>

namespace {
int saved = -1;
LRESULT CALLBACK OnChange(HWND h, UINT message, WPARAM value, LPARAM data) {
    if (message == panel::kRateChanged) {
        saved = static_cast<int>(value);
        panel::SetRate(saved);
        return 0;
    }
    return DefWindowProcW(h, message, value, data);
}
}

int main() {
    HDESK desktop = CreateDesktopW(L"ZXZPanelRegression", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    assert(desktop && SetThreadDesktop(desktop));
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = L"ZXZPanelOwnerTest";
    cls.lpfnWndProc = OnChange;
    assert(RegisterClassW(&cls));
    HWND parent = CreateWindowW(cls.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
    assert(parent);
    const panel::Row mouse{L"DELUX M900 Pro 8K", L"79%", L"Conectado", 79, false, DeviceKind::Mouse};
    DWORD initialGdi = 0, initialUser = 0;
    auto click = [](int id) { SendMessageW(GetDlgItem(window, id), BM_CLICK, 0, 0); };
    for (int cycle = 0; cycle < 22; ++cycle) {
        assert(panel::Open(instance, parent, WM_APP + 5));
        panel::SetRate(8000);
        panel::SetRows({mouse});
        UpdateWindow(window);
        assert(rowCount == 1);
        panel::SetRows(std::vector<panel::Row>(6, mouse));
        click(kNext);
        assert(firstRow == 1);
        panel::SetRows({});
        assert(firstRow == 0);
        for (int i = 0; i < kRates; ++i) {
            click(kFirstRate + i);
            assert(saved == delux_polling::kOptions[i].hz);
        }
        click(kToggle);
        assert(saved == 0);
        click(kToggle);
        assert(saved == 8000);
        click(kClose);
        assert(!panel::IsOpen());
        if (cycle == 1) {
            initialGdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
            initialUser = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        }
    }
    assert(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= initialGdi + 1);
    assert(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) <= initialUser + 1);
    DestroyWindow(parent);
    std::cout << "PASS rate buttons, toggle, device paging and resource cleanup across 22 openings\n";
}
