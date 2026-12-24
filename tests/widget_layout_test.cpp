#include "../src/widget.cpp"
#include <cassert>
#include <iostream>
namespace music { void Command(const char*) {} }
int main() {
    TaskbarWidget item;
    g_items.push_back({DeviceKind::Mouse, 50});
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
