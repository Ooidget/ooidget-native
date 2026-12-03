// A headless window in a test: its checks, its frames drawn offscreen, and the input sent to it as the window system
// sends it.
#pragma once
#include "App.h"
#include "ClientSize.h"
#include "Fixtures.h"
#include "ooidget_app.h"
#include <cmath>
#include <cstdio>

namespace headless {

inline int failures = 0;
inline void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s - %s\n", what, oo_app_last_error());
        ++failures;
    }
}

// for a test of what moves: motions run in full, whatever the desktop of the machine it runs on says of them
inline void fullMotion(OoApp* app) { check(oo_app_set_environment(app, R"({"reducedMotion":false})") != 0, "full motion"); }

// a frame of the window's root, offscreen: laid out, so the pointer finds what is under it (twice, as a window's first
// frames)
inline void layOut(OoApp* app, OoWindow* window)
{
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    const Rect a = window->area();
    if (!canvas.initialiseOffscreen((unsigned)a.w, (unsigned)a.h, 96)) return check(false, "an offscreen canvas");
    for (int pass = 0; pass < 2; ++pass) {
        canvas.begin();
        window->host.draw(canvas, window->document.widget(), a, window->document.resolver());
        canvas.end();
    }
}

// message m with keys (MK_ bits) held, the pointer at x, y design units (pixels at the window's scale)
inline void send(OoWindow* window, UINT m, float x, float y, WPARAM keys = 0)
{
    const float s = GetDpiForWindow(window->hwnd) / 96.f;
    POINT at{ (LONG)std::lround(x * s), (LONG)std::lround(y * s) };
#if defined(_WIN32)
    // (Windows gives a wheel notch's pointer in screen pixels, every other pointer message in the client's)
    if (m == WM_MOUSEWHEEL) ClientToScreen(window->hwnd, &at);
#endif
    SendMessageW(window->hwnd, m, keys, MAKELPARAM(at.x, at.y));
}
inline void click(OoWindow* window, float x, float y, WPARAM keys = 0)
{
    for (const UINT m : { (UINT)WM_MOUSEMOVE, (UINT)WM_LBUTTONDOWN, (UINT)WM_LBUTTONUP }) send(window, m, x, y, keys);
}
inline void type(OoWindow* window, const char* text)
{
    for (const char* c = text; *c; ++c) SendMessageW(window->hwnd, WM_CHAR, (WPARAM)*c, 0);
}

}
