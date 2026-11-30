// A headless window in a test: its checks, its frames drawn offscreen, and the input sent to it as the window system
// sends it.
#pragma once
#include "App.h"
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
    SendMessageW(window->hwnd, m, keys, MAKELPARAM((int)std::lround(x * s), (int)std::lround(y * s)));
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
