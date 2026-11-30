// A root switched from inside the host: a button of the fixtures' list, pressed, writes the list's state and sends "new",
// and its handler shows another root (oo_window_set_root) while the host is still handling the press. The switch waits
// until the host returns: the press ends on the tree it began on, the new root is shown with exactly the state given, and
// nothing of the list's is told to the app as the new root's. Themes and the environment set from the same handler wait or
// are safe likewise. A headless window: nothing shown.
#include "App.h"
#include "Fixtures.h"
#include "ooidget_app.h"
#include <cmath>
#include <cstdio>
#include <cstring>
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

struct Heard {
    OoApp* app = nullptr;
    OoWindow* window = nullptr;
    size_t themesInside = 0;
    int news = 0;
    bool switched = false;
    std::string toldAfter;   // (what on_change told once the switch was asked, each with the root the window had then)
    std::string rootInside;   // (the window's root right after the switch was asked, still inside the press)
};

void command(void* ctx, const char* method, const char*)
{
    auto& heard = *static_cast<Heard*>(ctx);
    if (std::strcmp(method, "new") != 0) return;
    ++heard.news;
    // (both replace what the host is reading while it handles this press)
    check(oo_window_set_themes(heard.window, R"(["dark"])") != 0, "themes set from the command");
    heard.themesInside = heard.window->document.themes.size();
    check(oo_app_set_environment(heard.app, R"({"dark":true})") != 0, "the environment set from the command");
    heard.switched = oo_window_set_root(heard.window, "page", R"({"title":"Switched"})") != 0;
    heard.rootInside = heard.window->document.root;
}

void changed(void* ctx, const char* patch)
{
    auto& heard = *static_cast<Heard*>(ctx);
    if (heard.switched) heard.toldAfter += heard.window->document.root + " " + patch + "\n";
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
    const std::string bundle = fixtures::bundle(), sample = fixtures::state("list");
    constexpr int kW = 800, kH = 600;
    OoWindow* window = oo_window_new_headless(app, kW, kH, bundle.c_str(), "list");
    check(window != nullptr, "a headless list");
    if (!window) return 1;
    check(oo_window_set_state(window, sample.c_str()), "the list's state");
    Heard heard{ app, window };
    oo_window_on_command(window, command, &heard);
    oo_window_on_change(window, changed, &heard);
    const Rect a = window->area();
    check(a.w == kW && a.h == kH, "the window's area its size in design units");
    layOut(app, window);
    // (the button: 660 in, 104 wide, 12 down, 28 high - list.json)
    click(window, 660 + 52, 26);
    check(heard.news == 1, "the button pressed: \"new\" heard once");
    check(heard.switched, "the root switch asked from the command accepted");
    check(heard.rootInside == "list", "the switch waits: the list still the root inside the press");
    check(window->document.root == "page", "the page shown once the press was done");
    check(heard.themesInside == 0, "the themes wait: none on inside the press");
    check(window->document.themes == std::vector<std::string>{ "dark" }, "the themes on once the press was done");
    const std::string state = oo_window_state(window);
    check(state == R"({"blocks":[],"sideOpen":false,"title":"Switched"})", "the new root's state as given, its other initial members its own");
    check(heard.toldAfter.starts_with("list ") && heard.toldAfter.find("\"pressed\":true") != std::string::npos, "what the press wrote told as the list's");
    check(heard.toldAfter.find("page ") == std::string::npos, "nothing told once the page is shown");
    layOut(app, window);   // (the page draws: nothing of the list's tree held)
    oo_window_close(window);
    oo_app_free(app);
    if (!failures) std::printf("reentry: all passed (%s)\n", state.c_str());
    return failures ? 1 : 0;
}
