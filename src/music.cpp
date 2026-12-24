#include <winsock2.h>
#include <ws2tcpip.h>
#include "music.h"
#include "music_token.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

namespace {
std::mutex lock;
music::State state;
std::string activeTab, pending;
unsigned long long nextId = 0, pendingId = 0;
ULONGLONG lastSeen = 0, commandTime = 0;
HANDLE worker = nullptr;
HANDLE stopEvent = nullptr;
WSAEVENT acceptEvent = WSA_INVALID_EVENT;
SOCKET listener = INVALID_SOCKET;
std::atomic<bool> stopping{false};
HWND owner;
UINT message;

std::wstring Decode(const std::string& value) {
    std::string bytes;
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            auto hex = [](char c) {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                return -1;
            };
            int a = hex(value[i+1]), b = hex(value[i+2]);
            if (a < 0 || b < 0) return {};
            bytes.push_back(static_cast<char>(a * 16 + b));
            i += 2;
        } else bytes.push_back(value[i]);
    }
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (size <= 0 || size > 512) return {};
    std::wstring text(size, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), text.data(), size);
    for (auto& c : text) if (c < 32) c = L' ';
    return text;
}

void Expire() {
    bool changed = false;
    {
        std::lock_guard<std::mutex> guard(lock);
        if (state.available && GetTickCount64() - lastSeen > 12000) {
            state = {};
            activeTab.clear();
            pending.clear();
            changed = true;
        }
    }
    if (changed) PostMessageW(owner, message, 0, 0);
}

std::string Sync(const std::string& body) {
    std::vector<std::string> parts;
    size_t start = 0;
    for (;;) {
        auto end = body.find('\n', start);
        parts.push_back(body.substr(start, end == std::string::npos ? end : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (parts.size() != 6 || parts[0].empty() || parts[0].size() > 80 ||
        (parts[1] != "0" && parts[1] != "1")) return {};
    music::State next;
    next.title = Decode(parts[2]);
    next.artist = Decode(parts[3]);
    next.playing = parts[1] == "1";
    next.available = !next.title.empty();
    bool changed = false;
    std::string response;
    {
        std::lock_guard<std::mutex> guard(lock);
        // A playing tab owns the controls. Another paused tab cannot steal it.
        if (activeTab != parts[0] && state.available && state.playing &&
            GetTickCount64() - lastSeen <= 12000) return {};
        if (activeTab != parts[0]) { pending.clear(); activeTab = parts[0]; }
        changed = next.title != state.title || next.artist != state.artist ||
                  next.playing != state.playing || next.available != state.available;
        state = std::move(next);
        lastSeen = GetTickCount64();
        if (parts[4] == std::to_string(pendingId) || GetTickCount64() - commandTime > 5000)
            pending.clear();
        if (!pending.empty() && state.available)
            response = std::to_string(pendingId) + "\t" + pending;
    }
    if (changed) PostMessageW(owner, message, 0, 0);
    return response;
}

void Serve(SOCKET client) {
    DWORD timeout = 500;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&timeout), sizeof(timeout));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char*>(&timeout), sizeof(timeout));
    std::string request;
    char buffer[2048];
    size_t headerEnd = std::string::npos, length = 0;
    const ULONGLONG deadline = GetTickCount64() + 1500;
    while (!stopping && request.size() < 8192 && GetTickCount64() < deadline) {
        int count = recv(client, buffer, sizeof(buffer), 0);
        if (count <= 0) return;
        request.append(buffer, count);
        if (headerEnd == std::string::npos) {
            headerEnd = request.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                std::string headers = request.substr(0, headerEnd);
                std::transform(headers.begin(), headers.end(), headers.begin(),
                               [](unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; });
                // A browser page cannot use the extension bridge directly.
                const std::string prefix = "\r\norigin: chrome-extension://";
                const auto origin = headers.find(prefix);
                if (origin == std::string::npos) return;
                const auto start = origin + prefix.size();
                if (headers.find_first_not_of("abcdefghijklmnop", start) != start + 32 ||
                    (start+32 != headers.size() && headers.compare(start+32, 2, "\r\n") != 0)) return;
                const auto at = headers.find("\r\ncontent-length: ");
                if (at == std::string::npos) return;
                const auto end = headers.find("\r\n", at + 18);
                const auto value = headers.substr(at + 18, end - at - 18);
                if (value.empty() || value.size() > 4 || value.find_first_not_of("0123456789") != std::string::npos) return;
                length = static_cast<size_t>(strtoul(value.c_str(), nullptr, 10));
                if (length > 4096) return;
            }
        }
        if (headerEnd != std::string::npos && request.size() >= headerEnd + 4 + length) break;
    }
    if (headerEnd == std::string::npos || request.size() != headerEnd + 4 + length) return;
    const std::string route = "POST /" ZXZ_MUSIC_TOKEN "/sync HTTP/1.1\r\n";
    if (request.compare(0, route.size(), route) != 0) return;
    const auto responseBody = Sync(request.substr(headerEnd + 4, length));
    const auto response = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " +
                          std::to_string(responseBody.size()) + "\r\n\r\n" + responseBody;
    size_t sent = 0;
    while (sent < response.size()) {
        int count = send(client, response.data() + sent, static_cast<int>(response.size() - sent), 0);
        if (count <= 0) break;
        sent += count;
    }
}

DWORD WINAPI Run(void*) {
    HANDLE events[] = {stopEvent, acceptEvent};
    for (;;) {
        DWORD timeout = INFINITE;
        {
            std::lock_guard<std::mutex> guard(lock);
            if (state.available) {
                const ULONGLONG age = GetTickCount64() - lastSeen;
                timeout = age >= 12000 ? 0 : static_cast<DWORD>(12001 - age);
            }
        }
        const DWORD ready = WaitForMultipleObjects(2, events, FALSE, timeout);
        if (ready == WAIT_OBJECT_0 || ready == WAIT_FAILED) break;
        if (ready == WAIT_OBJECT_0 + 1) {
            WSANETWORKEVENTS network{};
            if (WSAEnumNetworkEvents(listener, acceptEvent, &network)) break;
            SOCKET client = accept(listener, nullptr, nullptr);
            if (client != INVALID_SOCKET) {
                WSAEventSelect(client, nullptr, 0);
                u_long blocking = 0;
                ioctlsocket(client, FIONBIO, &blocking);
                Serve(client);
                closesocket(client);
            }
        }
        Expire();
    }
    return 0;
}
}

namespace music {
bool Start(HWND window, UINT changedMessage, unsigned short port) {
    if (worker) return true;
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2,2), &data)) return false;
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) { WSACleanup(); return false; }
    BOOL exclusive = TRUE;
    setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&exclusive), sizeof(exclusive));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) || listen(listener, 4)) {
        closesocket(listener); listener = INVALID_SOCKET; WSACleanup(); return false;
    }
    stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    acceptEvent = WSACreateEvent();
    if (!stopEvent || acceptEvent == WSA_INVALID_EVENT ||
        WSAEventSelect(listener, acceptEvent, FD_ACCEPT)) {
        if (stopEvent) CloseHandle(stopEvent);
        if (acceptEvent != WSA_INVALID_EVENT) WSACloseEvent(acceptEvent);
        closesocket(listener); listener = INVALID_SOCKET; WSACleanup(); return false;
    }
    owner = window;
    message = changedMessage;
    stopping = false;
    worker = CreateThread(nullptr, 0, Run, nullptr, 0, nullptr);
    if (!worker) {
        CloseHandle(stopEvent); WSACloseEvent(acceptEvent);
        closesocket(listener); listener = INVALID_SOCKET; WSACleanup(); return false;
    }
    return true;
}
void Stop() {
    if (!worker) return;
    stopping = true;
    SetEvent(stopEvent);
    WaitForSingleObject(worker, INFINITE);
    CloseHandle(worker); worker = nullptr;
    CloseHandle(stopEvent); stopEvent = nullptr;
    WSACloseEvent(acceptEvent); acceptEvent = WSA_INVALID_EVENT;
    closesocket(listener); listener = INVALID_SOCKET;
    WSACleanup();
    std::lock_guard<std::mutex> guard(lock);
    state = {}; activeTab.clear(); pending.clear();
}
State Snapshot() {
    std::lock_guard<std::mutex> guard(lock);
    return state;
}
void Command(const char* action) {
    std::lock_guard<std::mutex> guard(lock);
    if (!state.available || GetTickCount64() - lastSeen > 12000 || !pending.empty()) return;
    pending = action;
    pendingId = ++nextId;
    commandTime = GetTickCount64();
}
}
