// The desktop's reduced motion reaches a window's core: told by the system's settings as they change and by the app's
// override, its motions are at their targets at once. Headless windows: nothing shown, and no desktop setting is
// touched.
#include "Headless.h"
#include <string>

using namespace headless;

namespace {
// (a bar whose width follows "on" over a minute)
constexpr const char* kBundle = R"({"components":{"bar":{"widget":{"size":[40,20],"state":{"on":false},
  "motions":{"m":{"follow":"s.on ? 1 : 0","duration":60000,"easing":"linear"}},
  "layers":[{"shape":"rect","boxExpr":"[0, 0, 40 * m.m, 20]","effects":[{"type":"fill","color":"#ffffff"}]}]}}}})";

// whether the bar's motion is under way after it is turned over
bool movesWhenTurned(OoApp* app, OoWindow* window)
{
    const bool on = window->host.state.value("on", false);
    check(oo_window_set_state(window, on ? R"({"on":false})" : R"({"on":true})"), "the bar turned over");
    layOut(app, window);
    return window->host.animating();
}

void followed()
{
    OoApp* app = oo_app_new("motion", OOIDGET_APP_FONT);
    // (whatever this machine's desktop says: the test's own word for it, as a change of the desktop's settings)
    app->systemChanged({ { "reducedMotion", false } });
    OoWindow* window = oo_window_new_headless(app, 40, 20, kBundle, "bar");
    check(window != nullptr, "a headless bar");
    if (!window) std::exit(1);
    layOut(app, window);
    check(!window->host.reducedMotion && movesWhenTurned(app, window), "full motion: the bar on its way");
    app->systemChanged({ { "reducedMotion", true } });
    check(window->host.reducedMotion && window->host.hostEnv.value("reducedMotion", false), "the desktop turned to reduced motion: the window's core and env told");
    check(!movesWhenTurned(app, window), "the bar at its target at once");
    app->systemChanged({ { "reducedMotion", nullptr } });
    check(!window->host.reducedMotion && movesWhenTurned(app, window), "nothing said any more: motion again");
    oo_window_close(window);

    check(oo_app_set_environment(app, R"({"reducedMotion":true})"), "the app's override");
    app->systemChanged({ { "reducedMotion", false } });
    window = oo_window_new_headless(app, 40, 20, kBundle, "bar");
    layOut(app, window);
    check(window->host.reducedMotion && !movesWhenTurned(app, window), "the override over the desktop's word, in a window opened after it");
    oo_window_close(window);
    oo_app_free(app);
}
}

int main()
{
    followed();
    if (!failures) std::printf("ooidget_app motion: all passed\n");
    return failures ? 1 : 0;
}
