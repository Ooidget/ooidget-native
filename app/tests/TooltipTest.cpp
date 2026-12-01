// A part's tooltip through a window's input: shown once the pointer has rested on it, never over the pointer and within
// the window, gone as the pointer leaves, a button or key is pressed or the wheel turns, in the menu's look; and a face
// added after a window is open measured in it. A headless window: nothing shown.
#include "Headless.h"
#include "TooltipRest.h"
#include <string>

using headless::check;
using headless::send;

namespace {
// (a 400 x 300 root: a button at the top left, one at the bottom right, and a wide part with a tooltip of its own)
constexpr const char* kBundle = R"JSON({
  "components": {
    "tip": { "widget": { "size": [400, 300], "minSize": [200, 150], "state": {},
      "children": [
        { "use": "tip_button", "frame": { "l": 10, "t": 10, "w": 32, "h": 28 }, "props": { "tip": "Find (Ctrl+F)" } },
        { "use": "tip_button", "frame": { "r": 2, "b": 2, "w": 32, "h": 28 }, "props": { "tip": "A long name that has to be kept inside the window" } },
        { "use": "wide", "frame": { "l": 0, "t": 100, "w": 400, "h": 120 } }
      ] } },
    "tip_button": { "widget": { "size": [32, 28], "state": { "tip": "" }, "tooltip": "s.tip", "interaction": "({ click() { return {} } })",
      "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#888888" }] }] } },
    "wide": { "widget": { "size": [400, 120], "state": {}, "tooltip": "'Page'",
      "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#cccccc" }] }] } }
  },
  "tokens": {}
})JSON";

struct Shown {
    bool shown = false;
    std::string text;
    ooidget::Rect box;
};
Shown tooltipOf(OoApp* app, OoWindow* window)
{
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    Shown s;
    if (!canvas.initialiseText()) return s;
    s.shown = window->tooltip.shown() && window->host.tooltipLayout(canvas, window->area(), s.text, s.box);
    return s;
}
void rest(OoWindow* window) { SendMessageW(window->hwnd, WM_TIMER, ooidget_app::kTooltipTimer, 0); }
bool covers(const ooidget::Rect& r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }
bool within(const ooidget::Rect& r) { return r.x >= 0 && r.y >= 0 && r.x + r.w <= 400 && r.y + r.h <= 300; }
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    OoWindow* window = oo_window_new_headless(app, 400, 300, kBundle, "tip");
    check(window != nullptr, "a headless window");
    headless::layOut(app, window);

    send(window, WM_MOUSEMOVE, 20, 20);
    check(!tooltipOf(app, window).shown, "not before the pointer has rested");
    rest(window);
    Shown s = tooltipOf(app, window);
    check(s.shown && s.text == "Find (Ctrl+F)", "shown once it has");
    check(s.box.y >= 38 && within(s.box) && !covers(s.box, 20, 20), "below the part, in the window, clear of the pointer");
    send(window, WM_MOUSEMOVE, 24, 22);
    check(tooltipOf(app, window).shown, "kept while the pointer moves on the part");
    send(window, WM_LBUTTONDOWN, 24, 22);
    check(!tooltipOf(app, window).shown, "gone on a press");
    send(window, WM_LBUTTONUP, 24, 22);
    rest(window);
    check(!tooltipOf(app, window).shown, "not back while the pointer stays");
    send(window, WM_MOUSEMOVE, 380, 285);
    rest(window);
    s = tooltipOf(app, window);
    check(s.shown && within(s.box) && s.box.y + s.box.h <= 272 && !covers(s.box, 380, 285), "above a part at the foot, in the window");
    SendMessageW(window->hwnd, WM_KEYDOWN, VK_DOWN, 0);
    check(!tooltipOf(app, window).shown, "gone on a key");
    send(window, WM_MOUSEMOVE, 20, 20);
    rest(window);
    check(tooltipOf(app, window).shown, "another part, shown again");
    send(window, WM_MOUSELEAVE, 0, 0);
    check(!tooltipOf(app, window).shown, "gone as the pointer leaves the window");
    send(window, WM_MOUSEMOVE, 200, 160);
    rest(window);
    s = tooltipOf(app, window);
    check(s.shown && !covers(s.box, 200, 160) && s.box.y >= 160 && s.box.y < 200 && s.box.x > 150 && s.box.x < 220, "a wide part's by the pointer");
    check(oo_window_set_state(window, "{}") != 0, "state still set");

    const float before = oo_window_text_width(window, "Later", 20, "iiiiiiii");
    check(oo_app_add_font_face(app, "Later", OOIDGET_APP_TEST_FONTS "/SourceSans3.ttf") != 0, "a face added with a window open");
    const float after = oo_window_text_width(window, "Later", 20, "iiiiiiii");
    check(after > 0 && after != before, "measured in it by that window");
    check(after == oo_app_text_width(app, "Later", 20, "iiiiiiii"), "as the app measures it");

    oo_window_close(window);
    oo_app_free(app);
    return headless::failures ? 1 : 0;
}
