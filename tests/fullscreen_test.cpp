#include "../src/widget.cpp"
#include <cassert>
#include <iostream>
namespace music { void Command(const char*) {} }
namespace {
LRESULT CALLBACK ProbeProc(HWND h,UINT m,WPARAM w,LPARAM l) { return DefWindowProcW(h,m,w,l); }
void RegisterProbe(HINSTANCE instance,const wchar_t* name) {
    WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=ProbeProc;wc.lpszClassName=name;
    assert(RegisterClassW(&wc));
}
HWND Window(HINSTANCE instance,const wchar_t* name,const RECT& rect,DWORD style=WS_POPUP|WS_VISIBLE,HWND parent=nullptr) {
    return CreateWindowExW(0,name,L"",style,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,
                           parent,nullptr,instance,nullptr);
}
void CheckHiddenOn(HMONITOR monitor,bool expected) {
    bool found=false;
    for (const auto& item:g_widgets) {
        if (MonitorFromWindow(item->g_taskbar,MONITOR_DEFAULTTONEAREST)!=monitor) continue;
        found=true;
        assert(item->loweredFullscreenBar==expected);
        assert(bool(IsWindowVisible(item->g_wnd))!=expected);
        if (!expected && item->g_size.cx > 0) assert(item->renderDC && item->renderBitmap);
    }
    assert(found);
}
}
int main() {
    HDESK desktop=CreateDesktopW(L"ZXZFullscreenRegression",nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desktop && SetThreadDesktop(desktop));
    HINSTANCE instance=GetModuleHandleW(nullptr);
    for(const auto* name:{L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",L"TrayNotifyWnd",L"ClockButton",L"WorkerW",
                         L"FullscreenProbe",L"OtherMonitorProbe",L"ZXZProbeOwner"}) RegisterProbe(instance,name);
    fullscreen::Refresh();
    auto displays=fullscreen::States();
    assert(!displays.empty());
    assert(fullscreen::CoversBounds(RECT{0,0,1920,1080},RECT{0,0,1920,1080}));
    assert(!fullscreen::CoversBounds(RECT{0,0,1920,1040},RECT{0,0,1920,1080}));
    std::vector<HWND> bars;
    for(size_t i=0;i<displays.size();++i) {
        const RECT& m=displays[i].bounds;
        HWND bar=Window(instance,i==0?L"Shell_TrayWnd":L"Shell_SecondaryTrayWnd",RECT{m.left,m.bottom-40,m.right,m.bottom});
        assert(bar);bars.push_back(bar);
        const int width=m.right-m.left;
        if(i==0) assert(Window(instance,L"TrayNotifyWnd",RECT{width-180,0,width,40},WS_CHILD|WS_VISIBLE,bar));
        else {
            assert(Window(instance,L"ClockButton",RECT{width-80,0,width,40},WS_CHILD|WS_VISIBLE,bar));
            assert(Window(instance,L"WorkerW",RECT{50,0,width-80,40},WS_CHILD|WS_VISIBLE,bar));
        }
    }
    const size_t target=displays.size()>1?1:0;
    HWND movie=Window(instance,L"FullscreenProbe",displays[target].bounds);
    assert(movie);
    HWND owner=Window(instance,L"ZXZProbeOwner",RECT{0,0,1,1},WS_POPUP);
    widget::SetTranslucent(false);
    widget::ConfigureMonitors(true,true);
    widget::SetItems({{DeviceKind::Mouse,70}},L"Mouse");
    assert(widget::Create(instance,owner,WM_APP+3,false));
    CheckHiddenOn(displays[target].monitor,true); // Fullscreen already exists at app startup.
    if(displays.size()>1) {
        const RECT& other=displays[0].bounds;
        const int cx=(other.left+other.right)/2,cy=(other.top+other.bottom)/2;
        HWND foregroundElsewhere=Window(instance,L"OtherMonitorProbe",RECT{cx-100,cy-100,cx+100,cy+100});
        assert(foregroundElsewhere);
        widget::Reposition();
        CheckHiddenOn(displays[target].monitor,true);
        CheckHiddenOn(displays[0].monitor,false);
        DestroyWindow(foregroundElsewhere);
    }
    const RECT& m=displays[target].bounds;
    SetWindowPos(movie,HWND_TOP,m.left+60,m.top+60,600,400,SWP_NOACTIVATE);
    widget::Reposition();
    CheckHiddenOn(displays[target].monitor,false);
    SetWindowPos(movie,HWND_TOP,m.left,m.top,m.right-m.left,m.bottom-m.top,SWP_NOACTIVATE);
    widget::Reposition();
    CheckHiddenOn(displays[target].monitor,true);
    ShowWindow(movie,SW_SHOWMINNOACTIVE);
    widget::Reposition();
    CheckHiddenOn(displays[target].monitor,false);
    ShowWindow(movie,SW_SHOWNOACTIVATE);
    widget::Reposition();
    CheckHiddenOn(displays[target].monitor,true);
    DestroyWindow(movie);
    widget::Reposition();
    for(const auto& monitor:displays) CheckHiddenOn(monitor.monitor,false);
    widget::Destroy();
    for(HWND bar:bars) DestroyWindow(bar);
    DestroyWindow(owner);
    CloseDesktop(desktop);
    std::cout<<"PASS fullscreen at startup, per-monitor isolation, focus elsewhere, resize, minimize and exit restoration\n";
}
