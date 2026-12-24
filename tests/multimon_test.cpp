#include "../src/widget.cpp"
#include <cassert>
#include <iostream>
namespace music { void Command(const char*) {} }
namespace {
int forwardedClicks = 0;
HWND clickedWindow = nullptr;
LRESULT CALLBACK TestProc(HWND h, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_LBUTTONUP) { ++forwardedClicks; clickedWindow = h; }
    return DefWindowProcW(h,message,wp,lp);
}
void RegisterTestClass(HINSTANCE instance, const wchar_t* name) {
    WNDCLASSW wc{};
    wc.lpfnWndProc=TestProc;wc.hInstance=instance;wc.lpszClassName=name;
    assert(RegisterClassW(&wc));
}
HWND Bar(HINSTANCE instance, const wchar_t* name, int x) {
    return CreateWindowExW(WS_EX_NOACTIVATE,name,L"",WS_POPUP|WS_VISIBLE,
                          x,700,600,40,nullptr,nullptr,instance,nullptr);
}
HWND Child(HINSTANCE instance, HWND parent, const wchar_t* name, int x, int width) {
    return CreateWindowExW(WS_EX_NOACTIVATE,name,L"",WS_CHILD|WS_VISIBLE,
                          x,0,width,40,parent,nullptr,instance,nullptr);
}
}
int main() {
    // Associate only this test thread with an isolated desktop. Never switch the input desktop.
    HDESK desktop=CreateDesktopW(L"ZXZChargeMultiMonitorTest",nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desktop && SetThreadDesktop(desktop));
    HINSTANCE instance=GetModuleHandleW(nullptr);
    for (const wchar_t* name : {L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",L"TrayNotifyWnd",L"WorkerW",L"ClockButton",L"ZXZTestOwner"})
        RegisterTestClass(instance,name);
    HWND primary=Bar(instance,L"Shell_TrayWnd",0);
    HWND secondary=Bar(instance,L"Shell_SecondaryTrayWnd",650);
    HWND third=Bar(instance,L"Shell_SecondaryTrayWnd",1300);
    assert(primary && secondary && third);
    HWND sourceTray=Child(instance,primary,L"TrayNotifyWnd",450,150);
    assert(sourceTray);
    HWND apps2=Child(instance,secondary,L"WorkerW",50,480);
    HWND apps3=Child(instance,third,L"WorkerW",50,480);
    HWND clock2=Child(instance,secondary,L"ClockButton",530,70);
    HWND clock3=Child(instance,third,L"ClockButton",530,70);
    HWND owner=CreateWindowExW(0,L"ZXZTestOwner",L"",WS_POPUP,0,0,0,0,nullptr,nullptr,instance,nullptr);
    const auto mouse = LoadDeviceIcon(DeviceKind::Mouse, 16);
    const auto gamepad = LoadDeviceIcon(DeviceKind::Gamepad, 16);
    assert(mouse.w == 16 && gamepad.w == 16 && mouse.a != gamepad.a);
    for (const auto* icon : {&mouse, &gamepad}) {
        assert(*std::min_element(icon->a.begin(), icon->a.end()) == 0);
        const auto alpha = *std::max_element(icon->a.begin(), icon->a.end());
        assert(alpha > 100 && alpha < 255);
    }
    widget::SetItems({{DeviceKind::Mouse,45}},L"Mouse 45%");
    widget::ConfigureMonitors(true,true);
    assert(widget::Create(instance,owner,WM_APP+3,false));
    assert(g_widgets.size()==3);
    assert(!IsWindowVisible(apps2) && !IsWindowVisible(apps3));
    assert(!IsWindowVisible(clock2) && !IsWindowVisible(clock3));
    HWND mirrorWindow=FindWindowW(L"ZXZChargeTrayMirror",nullptr);
    assert(mirrorWindow);
    SendMessageW(mirrorWindow,WM_LBUTTONUP,0,MAKELPARAM(12,10));
    MSG message;
    while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
    assert(forwardedClicks==1 && clickedWindow==sourceTray);
    traymirror::Mirror appButton;
    assert(appButton.UpdateRegion(instance,secondary,RECT{450,0,500,40},RECT{650,700,700,740}));
    HWND appWindow=FindWindowW(L"ZXZChargeAppMirror",nullptr);
    assert(appWindow);
    SendMessageW(appWindow,WM_LBUTTONUP,0,MAKELPARAM(12,10));
    while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
    assert(forwardedClicks==2 && clickedWindow==sourceTray);
    appButton.Reset();
    widget::ConfigureMonitors(false,false);
    assert(IsWindowVisible(apps2) && IsWindowVisible(apps3));
    assert(!FindWindowW(L"ZXZChargeAppMirror", nullptr));
    assert(IsWindowVisible(clock2) && IsWindowVisible(clock3));
    widget::ConfigureMonitors(true,true);
    DestroyWindow(third);
    widget::Reposition();
    assert(g_widgets.size()==2);
    HWND replacement=Bar(instance,L"Shell_SecondaryTrayWnd",1300);
    assert(Child(instance,replacement,L"ClockButton",530,70));
    assert(Child(instance,replacement,L"WorkerW",50,480));
    widget::Reposition();
    assert(g_widgets.size()==3);
    widget::Destroy();
    assert(IsWindowVisible(apps2) && IsWindowVisible(clock2));
    DestroyWindow(owner);DestroyWindow(primary);DestroyWindow(secondary);DestroyWindow(replacement);
    CloseDesktop(desktop);
    std::cout<<"PASS three taskbars, notification mirrors, primary-only apps, restoration and hot-plug lifecycle\n";
}
