// platform::View on Linux: a window of win32ui's (compat/win32ui_wayland.cpp - a Wayland toplevel; one program cannot
// put its surface in another's, so a view is a window of its own), its messages passed on as ViewEvents. Its frames
// are the canvas's present()s, paced by the compositor; the program runs win32ui's message loop (GetMessageW).
#include "../View.h"
#include "win32ui_wayland.h"
#include <cmath>

namespace ooidget_ui::platform {
namespace {
class LinuxView final : public View {
public:
    explicit LinuxView(ViewEvents e) : events(std::move(e))
    {
        static const ATOM cls = [] {
            WNDCLASSEXW wc;
            wc.style = CS_DBLCLKS;
            wc.lpfnWndProc = proc;
            wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
            wc.lpszClassName = L"OoidgetView";
            return RegisterClassExW(&wc);
        }();
        (void)cls;
        if (CreateWindowExW(0, L"OoidgetView", L"", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 640, 480, nullptr, nullptr, nullptr, this)) ShowWindow(hwnd, SW_SHOW);
        else hwnd = nullptr;
    }
    ~LinuxView() override
    {
        if (!hwnd) return;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        DestroyWindow(hwnd);
    }
    HWND window() override { return hwnd; }
    void* native() override { return win32ui::waylandSurface(hwnd); }
    void invalidate() override { InvalidateRect(hwnd, nullptr, FALSE); }
    void animate(bool on) override   // (a paint each frame the compositor shows: each WM_PAINT invalidates the next)
    {
        animating = on;
        if (on) invalidate();
    }
    unsigned pixelWidth() const override { return hwnd ? hwnd->pixelWidth() : 0; }
    unsigned pixelHeight() const override { return hwnd ? hwnd->pixelHeight() : 0; }
    float dpi() const override { return hwnd ? hwnd->dpi() : 96; }
    void lockPointer(bool on) override
    {
        if (on == locked) return;
        locked = on && win32ui::lockPointer(hwnd, true);
        if (!on) win32ui::lockPointer(hwnd, false);
    }
    bool pointerOver() const override { return over; }

private:
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
    {
        if (m == WM_NCCREATE) {   // (its window known from its first message on: those of its making too)
            auto* made = (LinuxView*)((CREATESTRUCTW*)lp)->lpCreateParams;
            made->hwnd = h;
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)made);
        }
        auto* v = (LinuxView*)GetWindowLongPtrW(h, GWLP_USERDATA);
        return v ? v->handle(m, wp, lp) : DefWindowProcW(h, m, wp, lp);
    }
    LRESULT handle(UINT m, WPARAM wp, LPARAM lp)
    {
        if (frame(m) || button(m, lp) || motion(m, wp, lp) || keyboard(m, wp)) return 0;
        return DefWindowProcW(hwnd, m, wp, lp);
    }
    // each kind of message passed on (true: it was one of that kind)
    bool frame(UINT m)   // (painted, resized)
    {
        switch (m) {
        case WM_PAINT:
            ValidateRect(hwnd, nullptr);
            if (events.paint) events.paint();
            if (animating) invalidate();
            return true;
        case WM_SIZE:
        case WM_DPICHANGED:
            if (events.resized) events.resized();
            invalidate();
            return true;
        }
        return false;
    }
    bool button(UINT m, LPARAM lp)   // (the left button pressed, released, its capture lost)
    {
        const float x = (float)GET_X_LPARAM(lp), y = (float)GET_Y_LPARAM(lp);
        switch (m) {
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            SetCapture(hwnd);
            if (events.down) events.down(x, y, m == WM_LBUTTONDBLCLK);
            return true;
        case WM_LBUTTONUP:
            ReleaseCapture();
            if (events.up) events.up(x, y);
            lockPointer(false);
            return true;
        case WM_CAPTURECHANGED:
            if (locked && events.lost) events.lost();
            return true;
        }
        return false;
    }
    bool motion(UINT m, WPARAM wp, LPARAM lp)   // (the pointer moved, gone, its wheel turned)
    {
        switch (m) {
        case WM_MOUSEMOVE:
            if (!over) {
                TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&t);
                over = true;
            }
            if (events.move) events.move((float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp), (wp & MK_LBUTTON) != 0);
            return true;
        case WM_MOUSELEAVE:
            over = false;
            if (events.leave) events.leave();
            return true;
        case WM_MOUSEWHEEL:   // (one of no delta - none of the compat layer's - moves nothing: dropped, as the Mac view drops it)
            if (events.wheel && GET_WHEEL_DELTA_WPARAM(wp) != 0) {
                POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };   // (the screen's: to the view's)
                ScreenToClient(hwnd, &p);
                events.wheel((float)p.x, (float)p.y, GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA);
            }
            return true;
        }
        return false;
    }
    bool keyboard(UINT m, WPARAM wp)   // (keys, and the text they type)
    {
        switch (m) {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (events.key) events.key((int)wp, m == WM_KEYDOWN || m == WM_SYSKEYDOWN);
            return true;
        case WM_CHAR:
            if (events.text && wp >= 0x20 && wp != 0x7f) events.text(std::wstring(1, (wchar_t)wp));   // (no controls)
            return true;
        }
        return false;
    }
    ViewEvents events;
    HWND hwnd = nullptr;
    bool animating = false, locked = false, over = false;
};
}

std::unique_ptr<View> View::create(ViewEvents events) { return std::make_unique<LinuxView>(std::move(events)); }
}
