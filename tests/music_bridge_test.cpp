#include "../src/music.cpp"
#include <cassert>
#include <iostream>

int main() {
    assert(Decode("M%C3%BAsica") == L"Música");
    assert(Decode("%ZZ").empty());
    assert(Sync("invalid").empty());
    Sync("tab1\n1\nSong\nArtist\n0\n1");
    assert(music::Snapshot().available);
    music::Command("toggle");
    const auto first = Sync("tab1\n1\nSong\nArtist\n0\n1");
    assert(first.find("\ttoggle") != std::string::npos);
    assert(Sync("tab1\n1\nSong\nArtist\n0\n1") == first);
    Sync("tab2\n1\nOther\nArtist\n0\n1");
    assert(music::Snapshot().title == L"Song");
    const auto id = first.substr(0, first.find('\t'));
    assert(Sync("tab1\n0\nSong\nArtist\n" + id + "\n1").empty());
    Sync("tab2\n1\nOther\nArtist\n0\n1");
    assert(music::Snapshot().title == L"Other");
    lastSeen = GetTickCount64() - 12001;
    Expire();
    assert(!music::Snapshot().available);
    if (!music::Start(nullptr, 0, 47864)) return 2;
    std::cout << "ready" << std::endl;
    std::string input;
    while (std::getline(std::cin, input) && input != "stop") {
        if (input == "toggle" || input == "next" || input == "previous") music::Command(input.c_str());
        auto snapshot = music::Snapshot();
        std::cout << snapshot.available << " " << snapshot.playing << std::endl;
    }
    music::Stop();
    assert(music::Start(nullptr, 0, 47864));
    music::Stop();
    std::cout << "passed" << std::endl;
}
