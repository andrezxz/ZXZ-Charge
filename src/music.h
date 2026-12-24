#pragma once
#include <windows.h>
#include <string>
namespace music {
struct State {
    std::wstring title, artist;
    bool playing = false;
    bool available = false;
};
bool Start(HWND window, UINT changedMessage, unsigned short port = 47863);
void Stop();
State Snapshot();
void Command(const char* action);
}
