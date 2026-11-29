// A root switched from inside the host: the app's library's New Book, pressed, sends "new", and its handler shows another
// root (oo_window_set_root) while the host is still handling the press. The switch waits until the host returns: the
// press ends on the tree it began on, the new root is shown with exactly the state given, and nothing of the library's
// is told to the app as the new root's. A headless window: nothing shown.
#include "App.h"
#include "ooidget_app.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s - %s\n", what, oo_app_last_error());
        ++failures;
    }
}

std::string readText(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

struct Heard {
    OoWindow* window = nullptr;
    int news = 0;
    bool switched = false;
    std::string toldAfter;   // (what on_change told once the switch was asked)
    std::string rootInside;  // (the window's root right after the switch was asked, still inside the press)
};

void command(void* ctx, const char* method, const char*)
{
    auto& heard = *static_cast<Heard*>(ctx);
    if (std::strcmp(method, "new") != 0) return;
    ++heard.news;
    heard.switched = oo_window_set_root(heard.window, "reader", R"({"title":"Switched"})") != 0;
    heard.rootInside = heard.window->document.root;
}

void changed(void* ctx, const char* patch)
{
    auto& heard = *static_cast<Heard*>(ctx);
    if (heard.switched) heard.toldAfter += patch;
}

// a frame of the window's root, offscreen: laid out, so a press finds what is under it
void layOut(OoApp* app, OoWindow* window)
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

// a press and release at x, y design units, as the window system sends them (pixels at the window's scale)
void click(OoWindow* window, float x, float y)
{
    const float s = GetDpiForWindow(window->hwnd) / 96.f;
    const LPARAM at = MAKELPARAM((int)std::lround(x * s), (int)std::lround(y * s));
    for (const UINT m : { (UINT)WM_MOUSEMOVE, (UINT)WM_LBUTTONDOWN, (UINT)WM_LBUTTONUP }) SendMessageW(window->hwnd, m, 0, at);
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    const std::string bundle = readText(OOIDGET_APP_BUNDLE), sample = readText(OOIDGET_APP_SAMPLE);
    constexpr int kW = 1180, kH = 780;
    OoWindow* window = oo_window_new_headless(app, kW, kH, bundle.c_str(), "library");
    check(window != nullptr, "a headless library");
    if (!window) return 1;
    check(oo_window_set_state(window, sample.c_str()), "the library's sample state");
    Heard heard{ window };
    oo_window_on_command(window, command, &heard);
    oo_window_on_change(window, changed, &heard);
    const Rect a = window->area();
    check(a.w == kW && a.h == kH, "the window's area its size in design units");
    layOut(app, window);
    // (New Book: the toolbar's push, 232 in from the right edge, 104 wide, 12 down, 28 high - toolbar.json)
    click(window, kW - 232 - 52, 26);
    check(heard.news == 1, "New Book pressed: \"new\" heard once");
    check(heard.switched, "the root switch asked from the command accepted");
    check(heard.rootInside == "library", "the switch waits: the library still the root inside the press");
    check(window->document.root == "reader", "the reader shown once the press was done");
    const std::string state = oo_window_state(window);
    check(state == R"({"title":"Switched"})", "the new root's state exactly as given");
    check(heard.toldAfter.find("books") == std::string::npos && heard.toldAfter.find("selected") == std::string::npos, "nothing of the library's told as the reader's");
    layOut(app, window);   // (the reader draws: nothing of the library's tree held)
    oo_window_close(window);
    oo_app_free(app);
    if (!failures) std::printf("reentry: all passed (%s)\n", state.c_str());
    return failures ? 1 : 0;
}
