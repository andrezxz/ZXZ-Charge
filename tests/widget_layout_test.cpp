#include "../src/widget.cpp"
#include <cassert>
#include <iostream>
namespace music { void Command(const char*) {} }
int main() {
    TaskbarWidget item;
    for(auto kind : {DeviceKind::Mouse, DeviceKind::Gamepad}) {
        int w=0;
        g_items={{kind,69}};
        for(bool light : {false,true}) {
            g_light=light;
            auto pieces=item.Layout(w);
            assert(pieces.size()>=2);
            auto c=pieces[1].color;
            int expected=light?0:255;
            assert(c.r==expected && c.g==expected && c.b==expected);
        }
        g_light=false;
        g_items[0].percent=35;
        assert(item.Layout(w)[1].color.g==202);
        g_items[0].low=true;
        assert(item.Layout(w)[1].color.g==144);
    }
    g_items={{DeviceKind::Mouse, 50}};
    int bothWidth = 0, compactWidth = 0, musicWidth = 0, emptyWidth = 1;
    g_music.available = true;
    g_music.title = L"Uma música com um título grande para testar a largura";
    auto both = item.Layout(bothWidth);
    assert(!both.empty() && item.g_musicStart > 8);
    g_musicTitleWidth = 0;
    auto compact = item.Layout(compactWidth);
    assert(compactWidth < bothWidth);
    assert(item.g_previous.right <= item.g_toggle.left && item.g_toggle.right <= item.g_next.left);
    g_showBatteries = false;
    auto onlyMusic = item.Layout(musicWidth);
    assert(onlyMusic.size() == 3 && musicWidth < compactWidth);
    g_musicTitleWidth = 240;
    int wide = 0;
    item.Layout(wide);
    assert(wide > musicWidth);
    g_music.available = false;
    auto empty = item.Layout(emptyWidth);
    assert(empty.empty() && emptyWidth == 0);
    g_showBatteries = true;
    item.Layout(emptyWidth);
    assert(emptyWidth > 0);
    std::cout << "PASS batteries-only, music-only, compact/wide layouts and control hit regions\n";
}
