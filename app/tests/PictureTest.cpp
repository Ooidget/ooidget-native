// An image layer's radius drawn as a window draws it, offscreen: headless windows, nothing shown. A raster and an SVG
// asset, each in a box whose corners are rounded - one by a number, one corner by corner - on the CPU, and on the graphics
// card where there is one (Linux).
#include "App.h"
#include "Headless.h"
#include "ooidget_app.h"
#if defined(__linux__)
#include "../compat/d2dshim_gl.h"
#include "OffscreenWindow.h"   // (the library's tests: a window with no display, its frames drawn on the card)
#endif
#include <nlohmann/json.hpp>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {
using headless::check;
using nlohmann::json;
constexpr int kW = 200, kH = 60;

// two pictures on black, each 80 x 40: the first's corners all cut by 16, the second's top right alone
const char* const kBundle = R"J({ "components": {
    "red": { "widget": { "size": [40, 20], "minSize": [40, 20], "layers": [
        { "shape": "rect", "effects": [{ "type": "fill", "color": "#ff0000" }] } ] } },
    "page": { "widget": { "size": [200, 60], "minSize": [200, 60], "state": { "raster": "", "vector": "" }, "layers": [
        { "shape": "rect", "effects": [{ "type": "fill", "color": "#000000" }] },
        { "image": "$raster", "box": [10, 10, 80, 40], "radius": 16 },
        { "image": "$vector", "box": [110, 10, 80, 40], "radius": [0, 16, 0, 0] } ] } } } })J";

// the page's frame on canvas, drawn twice (laid out, then settled, as a window's first frames are)
std::vector<uint32_t> drawn(OoWindow* window, ooidget_ui::Canvas& canvas)
{
    for (int pass = 0; pass < 2; ++pass) {
        canvas.captureNext = pass == 1;
        canvas.begin();
        window->host.draw(canvas, window->document.widget(), window->area(), window->document.resolver());
        canvas.end();
    }
    return canvas.captured;
}

// adds to a PNG an ancillary chunk that names <svg after its header, as image generators' provenance metadata does
// (its checksum left zero: the decoder skips it)
void nameSvgInMetadata(const std::string& png)
{
    constexpr size_t kAfterHeader = 33;   // (the signature's 8 bytes and the IHDR chunk's 25)
    std::ifstream in(png, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), {});
    const std::string data = "<svg xmlns=\"http://www.w3.org/2000/svg\"/>";
    const std::string chunk = std::string("\0\0\0", 3) + (char)data.size() + "caBX" + data + std::string(4, '\0');
    if (bytes.size() < kAfterHeader) return check(false, "a PNG to add metadata to");
    bytes.insert(kAfterHeader, chunk);
    std::ofstream(png, std::ios::binary) << bytes;
}

void checkCorners(const std::vector<uint32_t>& px, const char* where)
{
    if (px.size() != (size_t)kW * kH) return check(false, where);
    const auto red = [&](int x, int y) { return (int)((px[(size_t)y * kW + x] >> 16) & 255); };
    struct Spot {
        int x, y;
        bool picture;
        const char* what;
    };
    for (const Spot s : { Spot{ 50, 30, true, "the raster's middle" }, Spot{ 50, 10, true, "its top edge" }, Spot{ 10, 30, true, "its left edge" }, Spot{ 11, 11, false, "its top left corner" },
                          Spot{ 88, 11, false, "its top right corner" }, Spot{ 88, 48, false, "its bottom right corner" }, Spot{ 11, 48, false, "its bottom left corner" },
                          Spot{ 150, 30, true, "the vector's middle" }, Spot{ 111, 11, true, "its square top left" }, Spot{ 188, 11, false, "its round top right" },
                          Spot{ 188, 48, true, "its square bottom right" }, Spot{ 111, 48, true, "its square bottom left" } }) {
        const bool ok = s.picture ? red(s.x, s.y) > 240 : red(s.x, s.y) < 16;
        if (!ok) std::fprintf(stderr, "%s, %s at %d, %d: red %d\n", where, s.what, s.x, s.y, red(s.x, s.y));
        check(ok, s.what);
    }
}
}

// An SVG layer's #rrggbbaa fill, half red over black: Direct2D's SVG does not read the alpha pair and drew it black (the
// reader's listings and tables are such panels, #0000000a)
static void checkTranslucentSvg(OoApp* app)
{
    using headless::check;
    constexpr const char* bundle = R"J({ "components": { "veil": { "widget": { "size": [40, 20], "minSize": [40, 20], "layers": [
        { "shape": "rect", "effects": [{ "type": "fill", "color": "#000000" }] },
        { "svg": "<rect x='0' y='0' width='40' height='20' fill='#ff000080'/>" } ] } } } })J";
    OoWindow* window = oo_window_new_headless(app, 40, 20, bundle, "veil");
    check(window != nullptr, "a headless veil");
    if (!window) return;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(40, 20, 96)) check(false, "an offscreen canvas for the veil");
    else {
        const std::vector<uint32_t> px = drawn(window, canvas);
        const int red = px.size() == 40 * 20 ? (int)((px[10 * 40 + 20] >> 16) & 255) : -1;
        if (red < 110 || red > 146) std::fprintf(stderr, "the veil's middle: red %d, half of 255 asked\n", red);
        check(red >= 110 && red <= 146, "a half-transparent SVG fill over black is half its colour");
    }
    oo_window_close(window);
}

int main()
{
    namespace fs = std::filesystem;
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    if (!app) return 1;
    // (the pictures, under an image root of their own: a red raster the app draws itself, and the same as an SVG)
    const fs::path folder = fs::temp_directory_path() / ("oo_picture_" + std::to_string((uintptr_t)app));
    fs::create_directories(folder);
    const std::string raster = (fs::canonical(folder) / "red.png").string(), vector = (fs::canonical(folder) / "red.svg").string();
    std::ofstream(vector) << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"80\" height=\"40\"><rect width=\"80\" height=\"40\" fill=\"#ff0000\"/></svg>";
    check(oo_snapshot_png(app, kBundle, "red", nullptr, nullptr, 40, 20, 1, raster.c_str()), "the raster");
    nameSvgInMetadata(raster);
    check(oo_app_set_image_root(app, fs::canonical(folder).string().c_str()), "the pictures' root");
    OoWindow* window = oo_window_new_headless(app, kW, kH, kBundle, "page");
    check(window != nullptr, "a headless page");
    if (window) {
        check(oo_window_set_state(window, json{ { "raster", raster }, { "vector", vector } }.dump().c_str()), "its pictures");
        ooidget_ui::Canvas cpu;
        app->prepare(cpu);
        if (!cpu.initialiseOffscreen(kW, kH, 96)) check(false, "an offscreen canvas");
        else checkCorners(drawn(window, cpu), "on the CPU");
#if defined(__linux__)
        offscreen::OffscreenWindow surface(kW, kH);
        if (std::unique_ptr<d2dshim::gpu::Target>(d2dshim::gpu::create(&surface, kW, kH))) {
            ooidget_ui::Canvas card;
            app->prepare(card);
            card.forcedDpi = 96;
            if (!card.initialise(&surface)) check(false, "the card's canvas");
            else checkCorners(drawn(window, card), "on the card");
        } else std::printf("pictures on the card: skipped (no GPU)\n");
#endif
        oo_window_close(window);
    }
    checkTranslucentSvg(app);
    oo_app_free(app);
    fs::remove_all(folder);
    if (!headless::failures) std::printf("pictures: all passed\n");
    return headless::failures ? 1 : 0;
}
