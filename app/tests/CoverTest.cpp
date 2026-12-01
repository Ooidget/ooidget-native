// A window's frames cover its client at any scale, its root one that takes its whole area (no scaling or aspect). At a
// fractional one (125%) the client's pixels are no whole number of design units, and a root laid out in whole units
// only, centred in the rest, would leave a pixel's line of the frame's clear along an edge. Drawn offscreen as paint
// draws an own frame's - over black -, at many sizes and scales: every edge pixel is the root's. Its size told and its
// resize edges follow. Headless windows: nothing shown.
#include "Headless.h"
#include <algorithm>
#include <cstdlib>
#include <string>

using namespace headless;

namespace {
// a white root that fills its window
constexpr const char* kBundle = R"({"components":{"page":{"widget":{"size":[400,300],"minSize":[200,150],
  "layers":[{"shape":"rect","effects":[{"type":"fill","color":"#ffffff"}]}]}}}})";
constexpr UINT kDpis[] = { 96, 110, 120, 144, 168, 192 };   // (100%, 115%, 125%, 150%, 175%, 200%)
constexpr int kWidths = 24, kHeights = 4;   // (sizes a scale: every remainder of its pixels over the units)

// the window's client made w x h pixels at dpi
void sizeTo(OoWindow* window, int w, int h, UINT dpi)
{
    window->dpi = [dpi] { return dpi; };
    SetWindowPos(window->hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER);
}

// how many of the frame's edge pixels are not the root's white
int unpainted(OoWindow* window, ooidget_ui::Canvas& canvas, int w, int h)
{
    if (!canvas.resizeOffscreen((unsigned)w, (unsigned)h)) return -1;
    for (int pass = 0; pass < 2; ++pass) {
        canvas.captureNext = pass == 1;
        canvas.begin();
        window->drawFrame(canvas);
        canvas.end();
    }
    if (canvas.captured.size() != (size_t)w * h) return -1;
    int bad = 0;
    const auto look = [&](int x, int y) { bad += (canvas.captured[(size_t)y * w + x] & 0xffffff) != 0xffffff; };
    for (int x = 0; x < w; ++x) look(x, 0), look(x, h - 1);
    for (int y = 1; y < h - 1; ++y) look(0, y), look(w - 1, y);
    return bad;
}

void everyEdgePainted(OoApp* app, OoWindow* window, UINT dpi)
{
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(400, 300, (float)dpi)) return check(false, "an offscreen canvas");
    const auto least = ooidget_app::clientPixels(200, 150, dpi);   // (the smallest its window is held to)
    int bad = 0;
    for (int i = 0; i < kWidths; ++i)
        for (int j = 0; j < kHeights; ++j) {
            // (the first size the smallest, the others past it a pixel at a time)
            const int w = least.w + i, h = least.h + j;
            sizeTo(window, w, h, dpi);
            const int found = unpainted(window, canvas, w, h);
            if (found && !bad++) std::fprintf(stderr, "dpi %u, %d x %d pixels: %d edge pixels unpainted\n", dpi, w, h, found);
        }
    check(bad == 0, "every edge pixel the root's, at every size");
}

// the size told: whole design units, the fewest that cover the client
void sizeCovers(OoWindow* window, UINT dpi)
{
    for (int i = 0; i < kWidths; ++i) {
        const int w = 500 + i, h = 400 + i;
        sizeTo(window, w, h, dpi);
        float width = 0, height = 0;
        oo_window_size(window, &width, &height);
        const float s = dpi / 96.f;
        const bool whole = width == std::floor(width) && height == std::floor(height);
        const bool covers = width * s >= w - 1e-3f && (width - 1) * s < w && height * s >= h - 1e-3f && (height - 1) * s < h;
        if (!whole || !covers) return check(false, "the size told: the fewest whole units covering the client");
    }
}

#if defined(__linux__)
// what of the window is at a client pixel, as the window system asks
LRESULT partAt(OoWindow* window, int x, int y)
{
    POINT p{ x, y };
    ClientToScreen(window->hwnd, &p);
    return SendMessageW(window->hwnd, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y));
}

// a bare frame's right and bottom edges are as wide as its left and top: measured from the client's own edges, not the
// area's, which may reach past them
void edgesFromTheClient(OoWindow* window, UINT dpi)
{
    constexpr float kBand = 5;   // (the kit's resize band, design units)
    const float s = dpi / 96.f;
    for (int i = 0; i < kWidths; ++i) {
        const int w = 500 + i, h = 400 + i;
        sizeTo(window, w, h, dpi);
        const int band = (int)std::ceil(kBand * s);   // (pixels from an edge: the first outside the band)
        const bool inside = partAt(window, w - band + 1, h / 2) == HTRIGHT && partAt(window, w / 2, h - band + 1) == HTBOTTOM;
        const bool outside = partAt(window, w - band - 1, h / 2) == HTCLIENT && partAt(window, w / 2, h - band - 1) == HTCLIENT;
        if (!inside || !outside) {
            std::fprintf(stderr, "dpi %u, %d x %d pixels\n", dpi, w, h);
            return check(false, "the right and bottom resize bands from the client's edges");
        }
    }
}
#endif
}

int main()
{
    OoApp* app = oo_app_new("cover", OOIDGET_APP_FONT);
    check(app && oo_app_use_own_frame(app, 40), "an app with its own frame");
    OoWindow* window = oo_window_new_headless(app, 400, 300, kBundle, "page");
    check(window != nullptr, "a headless page");
    if (!window) return 1;
    for (const UINT dpi : kDpis) {
        everyEdgePainted(app, window, dpi);
        sizeCovers(window, dpi);
#if defined(__linux__)
        edgesFromTheClient(window, dpi);
#endif
    }
    oo_window_close(window);
    oo_app_free(app);
    if (!failures) std::printf("cover: all passed\n");
    return failures ? 1 : 0;
}
