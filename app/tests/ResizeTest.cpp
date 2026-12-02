// A drag's sizes told once a frame: the window resized several times between two paints (a Wayland compositor's
// configures, a sizing loop's) reaches the app as one on_resize, with the size it has at the paint - the latest, not
// the first - just before the paint that shows it, so an app lays its pages out once a frame, never for a size no frame
// shows. A headless window: nothing shown, nothing drawn (its paint tells the size all the same).
#include "App.h"
#include "ClientSize.h"
#include "Fixtures.h"
#include "ooidget_app.h"
#include <cmath>
#include <cstdio>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

struct Told {
    int times = 0;
    float width = 0, height = 0;
};

void resized(void* ctx, float width, float height)
{
    auto& told = *static_cast<Told*>(ctx);
    ++told.times;
    told.width = width;
    told.height = height;
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    const std::string bundle = fixtures::bundle();
    OoWindow* window = oo_window_new_headless(app, 1000, 900, bundle.c_str(), "page");
    check(window != nullptr, "a headless page");
    if (!window) return 1;
    Told told;
    oo_window_on_resize(window, resized, &told);
    const float scale = GetDpiForWindow(window->hwnd) / 96.f;
    MINMAXINFO limits{};   // (no smaller than the page's minSize, 640 x 480: smaller would shrink the whole page)
    SendMessageW(window->hwnd, WM_GETMINMAXINFO, 0, (LPARAM)&limits);
    // (its client, 640 x 480 DIPs: a window's frame is on top of that on Windows)
    const headless::WindowPixels least = headless::windowFor(window, (int)std::lround(640 * scale), (int)std::lround(480 * scale));
    check(limits.ptMinTrackSize.x == least.w && limits.ptMinTrackSize.y == least.h, "the window held to the root's minSize");
    for (const int w : { 1010, 1100, 1240 })   // (pixels, at the window's scale)
        headless::sizeClient(window, (int)(w * scale), (int)(950 * scale));
    check(told.times == 0, "no size told as the window is resized: only at the paint");
    float width = 0, height = 0;
    oo_window_size(window, &width, &height);
    check(width == 1240 && height == 950, "the window's size the last one given");
    SendMessageW(window->hwnd, WM_PAINT, 0, 0);
    check(told.times == 1, "the sizes between two paints told once, at the paint");
    check(told.width == width && told.height == height, "the size told the window's at the paint: the latest");
    SendMessageW(window->hwnd, WM_PAINT, 0, 0);
    check(told.times == 1, "a paint with no new size tells none");
    oo_window_close(window);
    oo_app_free(app);
    if (!failures) std::printf("resize: all passed (%gx%g told once)\n", told.width, told.height);
    return failures ? 1 : 0;
}
