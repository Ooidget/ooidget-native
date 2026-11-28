// A native view the canvas draws into, off Windows (on Windows an app makes its own HWND): the platform's (an NSView on
// macOS; an X11 / Wayland surface on Linux later). Its window() is what Canvas::initialise takes. Its events come as the
// Win32 code had them: positions in the view's device pixels (top-left origin), keys as Windows' virtual-key codes.
#pragma once
#include <functional>
#include <memory>
#include <string>
#ifndef _WIN32
#include "d2dshim.h"   // (HWND, VK_*)
#endif

namespace ooidget_ui::platform {
struct ViewEvents {
    std::function<void()> paint;   // draw now (the view asked for it: shown, resized, invalidated)
    std::function<void(float x, float y, bool twice)> down;   // the main button (twice: a double click)
    std::function<void(float x, float y, bool held)> move;   // over it, or dragging (held) - also outside it while held
    std::function<void(float x, float y)> up;
    std::function<void()> leave;   // the pointer left it (not held)
    std::function<void()> lost;   // a drag taken away (the window lost the mouse)
    std::function<void(float x, float y, float notches)> wheel;   // up > 0, a notch of a wheel = 1
    std::function<void(int vk, bool down)> key;   // keys (VK_*), the view focused
    std::function<void(const std::wstring&)> text;   // typed text
    std::function<void()> resized;   // its size or scale changed (pixels, dpi)
};
class View {
public:
    static std::unique_ptr<View> create(ViewEvents events);
    virtual ~View() = default;
    virtual HWND window() = 0;   // for Canvas::initialise
    virtual void* native() = 0;   // the platform's view (NSView*), to put in a window or a host's view
    virtual void invalidate() = 0;   // paint again soon (once, on the next display refresh)
    virtual void animate(bool /*on*/) {}   // paint on every display refresh while on (the display's own clock, not a timer's)
    virtual unsigned pixelWidth() const = 0;
    virtual unsigned pixelHeight() const = 0;
    virtual float dpi() const = 0;   // 96 = 1x
    // an endless drag: the pointer hidden and held where it is; moves come as if it never moved, by how far it was pushed
    virtual void lockPointer(bool locked) = 0;
    virtual bool pointerOver() const = 0;   // the real pointer is over it (a test's synthetic press is not)
};
}
