// A test window sized by its client area. SetWindowPos sizes a window with its frame on Windows, while the Wayland and
// macOS stand-ins size the client: a test that asks for a client of w x h pixels goes through here, so it gets that
// client on all three.
#pragma once
#include "App.h"

namespace headless {

struct WindowPixels { int w, h; };

// the window's size, in the system's pixels, whose client is w x h: as OoWindow::minimumSize takes the frame
inline WindowPixels windowFor(const OoWindow* window, int w, int h)
{
#if defined(_WIN32)
    RECT r{ 0, 0, w, h };
    AdjustWindowRectExForDpi(&r, (DWORD)GetWindowLongPtrW(window->hwnd, GWL_STYLE), FALSE, 0,
                             GetDpiForWindow(window->hwnd));   // (the frame the system really draws: a test may make window->dpi() another scale)
    if (window->app->ownTitleBar > 0) r.top = 0;   // (no title bar above the client)
    return { (int)(r.right - r.left), (int)(r.bottom - r.top) };
#else
    (void)window;
    return { w, h };
#endif
}

inline void sizeClient(OoWindow* window, int w, int h)
{
    const WindowPixels size = windowFor(window, w, h);
    SetWindowPos(window->hwnd, nullptr, 0, 0, size.w, size.h, SWP_NOMOVE | SWP_NOZORDER);
}

}
