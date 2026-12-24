#include "../src/widget.cpp"
#include <cassert>
#include <fstream>
#include <iostream>
namespace music { void Command(const char*) {} }
namespace {
LRESULT CALLBACK Probe(HWND h,UINT m,WPARAM w,LPARAM l) { return DefWindowProcW(h,m,w,l); }
void RegisterProbe(HINSTANCE instance,const wchar_t* name) {
    WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=Probe;wc.lpszClassName=name;
    assert(RegisterClassW(&wc));
}
HWND Window(HINSTANCE instance,const wchar_t* name,const RECT& r,DWORD style=WS_POPUP|WS_VISIBLE,HWND parent=nullptr) {
    return CreateWindowExW(0,name,L"",style,r.left,r.top,r.right-r.left,r.bottom-r.top,parent,nullptr,instance,nullptr);
}
size_t Animated(const TaskbarWidget& item) {
    return std::count_if(item.cachedPieces.begin(),item.cachedPieces.end(),[](const Piece& piece){return piece.pulse;});
}
void Save(const char* path,const Canvas& canvas) {
    BITMAPFILEHEADER file{};
    file.bfType=0x4D42;
    file.bfOffBits=sizeof(BITMAPFILEHEADER)+sizeof(BITMAPINFOHEADER);
    file.bfSize=file.bfOffBits+static_cast<DWORD>(canvas.px.size()*sizeof(DWORD));
    BITMAPINFOHEADER info{sizeof(BITMAPINFOHEADER),canvas.w,-canvas.h,1,32,BI_RGB};
    std::ofstream stream(path,std::ios::binary);
    stream.write(reinterpret_cast<const char*>(&file),sizeof(file));
    stream.write(reinterpret_cast<const char*>(&info),sizeof(info));
    stream.write(reinterpret_cast<const char*>(canvas.px.data()),canvas.px.size()*sizeof(DWORD));
}
}
int main() {
    style::opened=true;
    HDESK desktop=CreateDesktopW(L"ZXZChargingTest",nullptr,nullptr,0,GENERIC_ALL,nullptr);
    assert(desktop && SetThreadDesktop(desktop));
    HINSTANCE instance=GetModuleHandleW(nullptr);
    for(const auto* name:{L"Shell_TrayWnd",L"TrayNotifyWnd",L"ChargeOwner",L"ChargeFullscreen"}) RegisterProbe(instance,name);
    fullscreen::Refresh();
    const RECT monitor=fullscreen::States().front().bounds;
    HWND bar=Window(instance,L"Shell_TrayWnd",RECT{monitor.left,monitor.bottom-40,monitor.right,monitor.bottom});
    const int width=monitor.right-monitor.left;
    assert(Window(instance,L"TrayNotifyWnd",RECT{width-180,0,width,40},WS_CHILD|WS_VISIBLE,bar));
    HWND owner=Window(instance,L"ChargeOwner",RECT{0,0,1,1},WS_POPUP);
    std::vector<WidgetItem> items{
        {DeviceKind::Gamepad,35,L"",true},
        {DeviceKind::Mouse,62,L"",true},
        {DeviceKind::Keyboard,90}
    };
    widget::SetItems(items,L"Controle 35%, carregando\nMouse 62%, carregando");
    widget::SetTranslucent(false);
    widget::ConfigureMonitors(false,true);
    assert(widget::Create(instance,owner,WM_APP+3,false));
    assert(g_widgets.size()==1);
    auto& item=*g_widgets.front();
    assert(item.animationRunning && Animated(item)==2);
    item.PaintFrame(0);
    auto pixels=item.frame->px;
    Save("work/charging-phase0.bmp",*item.frame);
    const HDC dc=item.renderDC;
    const HBITMAP bitmap=item.renderBitmap;
    const void* bits=item.renderBits;
    const DWORD gdi=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    const int lastWidth=item.g_lastW;
    item.PaintFrame(6);
    Save("work/charging-phase6.bmp",*item.frame);
    assert(pixels!=item.frame->px);
    for(unsigned i=0;i<120;++i) item.PaintFrame(i%kChargingFrames);
    assert(item.renderDC==dc && item.renderBitmap==bitmap && item.renderBits==bits);
    assert(item.g_lastW==lastWidth);
    assert(GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS)==gdi);
    items[0].charging=false;
    widget::SetItems(items,L"Mouse carregando");
    assert(item.animationRunning && Animated(item)==1);
    items[1].charging=false;
    widget::SetItems(items,L"Nenhum carregando");
    assert(!item.animationRunning && Animated(item)==0);
    items[0].charging=true;items[1].charging=true;
    widget::SetItems(items,L"Ambos carregando");
    assert(item.animationRunning);
    widget::Configure(false,145);
    assert(!item.animationRunning);
    widget::Configure(true,145);
    assert(item.animationRunning);
    HWND movie=Window(instance,L"ChargeFullscreen",monitor);
    assert(movie);
    widget::Reposition();
    assert(!item.animationRunning && !IsWindowVisible(item.g_wnd));
    items[0].percent=45;
    widget::SetItems(items,L"Carregando em tela cheia");
    DestroyWindow(movie);
    widget::Reposition();
    assert(item.animationRunning && IsWindowVisible(item.g_wnd));
    assert(item.renderSize.cx==item.g_size.cx && item.renderSize.cy==item.g_size.cy);
    assert(!memcmp(item.renderBits,item.frame->px.data(),item.frame->px.size()*sizeof(DWORD)));
    widget::Destroy();
    DestroyWindow(owner);DestroyWindow(bar);CloseDesktop(desktop);
    std::cout<<"PASS simultaneous charging, independent stop, native surface reuse, stable GDI handles and fullscreen suspension\n";
}
