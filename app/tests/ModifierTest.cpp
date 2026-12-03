// The modifiers held during pointer input reach the components and the runtime: ui.shift, ui.ctrl and ui.alt in the
// handlers of the fixtures' pad, as the window system's messages carry them (MK_SHIFT, MK_CONTROL) and as the system has
// Alt (the test's own keys: a headless window can hold none), nothing of them left held once the window is left, Shift
// with a press on a page's text extending its selection, and Shift with a wheel notch turning it across. Headless windows: nothing shown.
#include "Headless.h"
#include <string>

using namespace headless;

namespace {
// (the middle of the form's pad, and a point of its page - form.json)
constexpr float kPadX = 500, kPadY = 300;

std::string held(OoWindow* window) { return window->state().value("held", std::string()); }

void pad(OoApp* app, const std::string& bundle)
{
    OoWindow* window = oo_window_new_headless(app, 800, 600, bundle.c_str(), "form");
    check(window != nullptr, "a headless form");
    if (!window) return;
    layOut(app, window);
    send(window, WM_MOUSEMOVE, kPadX, kPadY, MK_SHIFT);
    send(window, WM_LBUTTONDOWN, kPadX, kPadY, MK_SHIFT);
    check(held(window) == "press shift", "Shift held at a press");
    send(window, WM_MOUSEMOVE, kPadX + 20, kPadY, MK_CONTROL);
    check(held(window) == "drag ctrl", "Ctrl held, Shift let go, in a drag");
    send(window, WM_LBUTTONUP, kPadX + 20, kPadY, MK_SHIFT | MK_CONTROL);
    check(held(window) == "release shift ctrl", "both held at the release");
    send(window, WM_MOUSEWHEEL, kPadX, kPadY, MAKEWPARAM(MK_SHIFT, WHEEL_DELTA));
    check(held(window) == "wheel shift", "Shift held at a wheel notch");
    send(window, WM_RBUTTONUP, kPadX, kPadY, MK_CONTROL);
    check(held(window) == "context ctrl", "Ctrl held at a secondary press");
    send(window, WM_LBUTTONDOWN, kPadX, kPadY);
    check(held(window) == "press", "nothing held");
    send(window, WM_LBUTTONUP, kPadX, kPadY);
    // (the pointer leaving carries no key state: what was held stands until a message says otherwise; the keyboard's focus
    //  lost, nothing is held that the window could know of)
    send(window, WM_MOUSEMOVE, kPadX, kPadY, MK_SHIFT);
    send(window, WM_MOUSELEAVE, 0, 0);
    check(window->host.shiftHeld, "a leave says nothing of the modifiers");
    SendMessageW(window->hwnd, WM_KILLFOCUS, 0, 0);
    check(!window->host.shiftHeld && !window->host.ctrlHeld && !window->host.altHeld, "the focus lost: nothing held");
    oo_window_close(window);
}

// Alt, which no pointer message carries: asked of the system with each
void alt(OoApp* app, const std::string& bundle)
{
    OoWindow* window = oo_window_new_headless(app, 800, 600, bundle.c_str(), "form");
    check(window != nullptr, "a headless form");
    if (!window) return;
    layOut(app, window);
    bool held = true;
    window->keyDown = [&](int vk) { return held && vk == VK_MENU; };
    send(window, WM_LBUTTONDOWN, kPadX, kPadY, MK_SHIFT);
    check(::held(window) == "press shift alt", "Alt held at a press");
    send(window, WM_LBUTTONUP, kPadX, kPadY);
    check(::held(window) == "release alt", "Alt held at the release");
    SendMessageW(window->hwnd, WM_KEYUP, VK_MENU, 0);
    held = false;
    SendMessageW(window->hwnd, WM_KEYUP, VK_MENU, 0);
    check(!window->host.altHeld, "Alt let go: its key message");
    // (the window left - Alt+Tab - with no message of the key's release)
    held = true;
    SendMessageW(window->hwnd, WM_KEYDOWN, VK_MENU, 0);
    check(window->host.altHeld, "Alt held: its key message");
#if !defined(_WIN32)
    // (not on Windows: a WM_ACTIVATE sent to a window that is not really being activated goes on to DefWindowProc, which
    //  sets the focus again - a WM_KILLFOCUS to this window first, which rightly lets everything go)
    SendMessageW(window->hwnd, WM_ACTIVATE, WA_ACTIVE, 0);
    check(window->host.altHeld, "activated: what is held stands");
#endif
    SendMessageW(window->hwnd, WM_ACTIVATE, WA_INACTIVE, 0);
    check(!window->host.altHeld, "the window left: nothing held");
    oo_window_close(window);
}

// a wheel message's keys are that notch's: a pinch comes as a notch with Control, which is not held (macOS, and Windows'
// precision touchpads)
void pinch(OoApp* app, const std::string& bundle)
{
    OoWindow* window = oo_window_new_headless(app, 800, 600, bundle.c_str(), "form");
    check(window != nullptr, "a headless form");
    if (!window) return;
    layOut(app, window);
    send(window, WM_MOUSEMOVE, kPadX, kPadY, MK_SHIFT);
    send(window, WM_MOUSEWHEEL, kPadX, kPadY, MAKEWPARAM(MK_CONTROL, WHEEL_DELTA));
    check(held(window) == "wheel ctrl", "the notch's own keys while it is given");
    check(!window->host.ctrlHeld && window->host.shiftHeld, "after it, what was held before");
    oo_window_close(window);
}

// a block's box in the window: its child's (the page's first child entry: "0.<block>")
Rect blockBox(OoWindow* window, int block)
{
    const auto boxes = window->host.boxes();
    const auto it = boxes.find("0." + std::to_string(block));
    if (it == boxes.end()) return {};
    return { (*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>(), (*it)[3].get<float>() };
}

std::string selected(OoWindow* window)
{
    const auto selection = nlohmann::json::parse(oo_window_selection(window));
    return selection.is_object() ? selection.value("text", std::string()) : std::string();
}

void shiftClick(OoApp* app, const std::string& bundle)
{
    OoWindow* window = oo_window_new_headless(app, 1000, 900, bundle.c_str(), "page");
    check(window != nullptr, "a headless page");
    if (!window) return;
    check(oo_window_set_state(window, fixtures::state("page").c_str()), "the page's state");
    layOut(app, window);
    const Rect first = blockBox(window, 0), third = blockBox(window, 2);
    const float y = first.y + first.h / 2;
    for (const UINT m : { (UINT)WM_MOUSEMOVE, (UINT)WM_LBUTTONDOWN }) send(window, m, first.x + 20, y);
    send(window, WM_MOUSEMOVE, first.x + 150, y);
    send(window, WM_LBUTTONUP, first.x + 150, y);
    layOut(app, window);
    const std::string dragged = selected(window);
    check(!dragged.empty(), "a drag selects");
    click(window, third.x + 150, third.y + third.h / 4, MK_SHIFT);
    layOut(app, window);
    const std::string extended = selected(window);
    check(extended.rfind(dragged, 0) == 0 && extended.size() > dragged.size() && extended.find("What the carts carried") != std::string::npos,
          "Shift with a click extends the selection from its anchor");
    click(window, third.x + 150, third.y + third.h / 4);
    layOut(app, window);
    check(selected(window).empty(), "a click without Shift clears it");
    oo_window_close(window);
}
}

namespace {
// a mouse's wheel with Shift, as the window system sends it: across, over a part that takes it across
void shiftWheel(OoApp* app)
{
    constexpr const char* kWide = R"({"components":{"wide":{
      "widget":{"size":[800,600],"state":{"across":0,"down":0},"layers":[{"shape":"rect","effects":[{"type":"fill","color":"#ffffff"}]}]},
      "module":"export const interaction = { wheel: (s, n) => ({ down: s.down + n }), wheelAcross: (s, n) => ({ across: s.across + n }) };"}}})";
    OoWindow* window = oo_window_new_headless(app, 800, 600, kWide, "wide");
    check(window != nullptr, "a headless wide part");
    if (!window) return;
    layOut(app, window);
    send(window, WM_MOUSEWHEEL, kPadX, kPadY, MAKEWPARAM(MK_SHIFT, -WHEEL_DELTA));
    check(window->state().value("across", 0.0) == 1 && window->state().value("down", 1.0) == 0, "Shift and a notch down: one to the right");
    send(window, WM_MOUSEWHEEL, kPadX, kPadY, MAKEWPARAM(0, -WHEEL_DELTA));
    check(window->state().value("across", 0.0) == 1 && window->state().value("down", 0.0) == -1, "without Shift: down, as ever");
    oo_window_close(window);
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    const std::string bundle = fixtures::bundle();
    pad(app, bundle);
    alt(app, bundle);
    pinch(app, bundle);
    shiftClick(app, bundle);
    shiftWheel(app);
    oo_app_free(app);
    if (!failures) std::printf("modifiers: all passed\n");
    return failures ? 1 : 0;
}
