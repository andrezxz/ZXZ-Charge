#pragma once
#include <windows.h>
#include <gdiplus.h>

// The widget and panel share one GDI+ lifetime, including after the panel closes.
inline bool GraphicsReady() {
    struct Session {
        ULONG_PTR token = 0;
        Session() {
            Gdiplus::GdiplusStartupInput input;
            Gdiplus::GdiplusStartup(&token, &input, nullptr);
        }
        ~Session() { if (token) Gdiplus::GdiplusShutdown(token); }
    };
    static const Session session;
    return session.token != 0;
}
