// Native against the web runtime (ooidget-web, the reference): a component's motions eased frame by frame as there -
// a child drawn once an item of its parent's array as much as the top one - with the same timing and easing.
#include <catch2/catch_test_macros.hpp>
#include "Kit.h"
#include "Blend.h"
#include "ComponentResolve.h"
#include "CanvasSkia.h"
#include "Dither.h"
#include "SvgSkia.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <map>
#include <fstream>
#include <thread>

using namespace ooidget_ui;
using json = nlohmann::json;

namespace {
Canvas& offscreen()
{
    static Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(320, 240, 96);
        REQUIRE(ready);
    }
    return c;
}
// a section as panel_section is: "open" following s.shut, 200 ms ease-out; its twistie turned by m.open
const json section = json::parse(R"({ "size": [320, 24], "state": { "heading": "", "shut": false },
  "motions": { "open": { "follow": "s.shut ? 0 : 1", "duration": 200, "easing": "ease-out" } },
  "layers": [ { "shape": "rect", "frame": { "l": 0, "t": 0, "r": 0, "b": 0 }, "effects": [ { "type": "fill", "color": "#808080" } ], "opacityExpr": "0.2 + 0.8 * m.open" } ] })");
const json panel = json::parse(R"({ "size": [320, 240], "state": { "sections": [] },
  "layout": { "direction": "column" },
  "layers": [ { "shape": "rect", "frame": { "l": 0, "t": 0, "r": 0, "b": 0 }, "effects": [ { "type": "fill", "color": "#101010" } ] } ],
  "children": [ { "use": "section", "each": "sections", "key": "heading", "basis": "24", "bindItem": { "heading": "heading", "shut": "shut" } } ] })");

// frames drawn until the host is at rest, or ms are up: how many
int frames(OoidgetHost& host, const json& def, double ms, const OoidgetHost::Resolve& resolve)
{
    Canvas& c = offscreen();
    int n = 0;
    const auto t0 = std::chrono::steady_clock::now();
    do {
        c.begin();
        host.draw(c, def, { 0, 0, 320, 240 }, resolve);
        c.end();
        ++n;
        if (!host.animating()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    } while (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() < ms);
    return n;
}
int frames(OoidgetHost& host, const json& def, double ms)   // (its children sections)
{
    const OoidgetHost::Resolve resolve = [](const std::string& n) -> const json* { return n == "section" ? &section : nullptr; };
    return frames(host, def, ms, resolve);
}
}

TEST_CASE("parity: a child drawn for each item eases its motion when its item changes", "[parity][motion]")
{
    for (const bool retain : { false, true }) {
        OoidgetHost host;
        host.retain = retain;
        json def = panel;
        host.state = { { "sections", json::array({ { { "heading", "Viewport" }, { "shut", false } }, { { "heading", "Size" }, { "shut", false } } }) } };
        frames(host, def, 50);
        REQUIRE_FALSE(host.animating());   // (at rest from the start: no motion before a change)
        host.state["sections"][0]["shut"] = true;
        const int n = frames(host, def, 400);
        INFO("retain " << retain << ": frames while folding " << n);
        // (200 ms in steps, not one: a frame asked for every 8 ms is one every 15.6 on Windows' timer, longer on a busy
        // machine - 12 or so at rest, 6 loaded; 4 is still a motion, 1 a jump)
        CHECK(n >= 4);
        CHECK_FALSE(host.animating());
    }
}

TEST_CASE("parity: laid out without drawing (headless), its motions step all the same", "[parity][motion]")
{
    const OoidgetHost::Resolve resolve = [](const std::string& n) -> const json* { return n == "section" ? &section : nullptr; };
    OoidgetHost host;
    host.state = { { "sections", json::array({ { { "heading", "Viewport" }, { "shut", false } } }) } };
    host.layout(panel, { 0, 0, 320, 240 }, resolve);
    REQUIRE_FALSE(host.animating());
    host.state["sections"][0]["shut"] = true;
    int n = 0;
    const auto t0 = std::chrono::steady_clock::now();
    do {
        host.layout(panel, { 0, 0, 320, 240 }, resolve);
        ++n;
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    } while (host.animating() && n < 200);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    INFO("frames " << n << " over " << ms << " ms");
    CHECK(n >= 4);   // (in steps, not one - however many the timer gives)
    CHECK(ms >= 190);
    CHECK(ms < 400);   // (its 200 ms, as on the web - and the timer's last step late on a busy machine)
}

namespace {
// a widget drawn alone offscreen at 100%: its pixel at (x, y), 0xRRGGBB
struct Drawn {
    std::vector<uint32_t> px;
    unsigned w = 0;
    uint32_t at(int x, int y) const { return px[(size_t)y * w + x] & 0xffffff; }
};
Drawn drawAlone(const json& def, unsigned W, unsigned H)
{
    Canvas& c = offscreen();
    c.resizeOffscreen(W, H);
    OoidgetHost host;
    host.retain = false;
    for (int pass = 0; pass < 2; ++pass) {
        c.captureNext = pass == 1;
        c.begin();
        c.fill({ 0, 0, (float)W, (float)H }, 0x000000, 1);
        host.draw(c, def, { 0, 0, (float)W, (float)H }, {});
        c.end();
    }
    c.resizeOffscreen(320, 240);
    return { c.captured, c.capturedW };
}
bool inkNear(uint32_t a, uint32_t b, int tol = 3)
{
    for (int s = 0; s < 24; s += 8)
        if (std::abs((int)((a >> s) & 255) - (int)((b >> s) & 255)) > tol) return false;
    return true;
}
}

namespace {
// a page test's case: wasm/tests/<file>
json caseOf(const char* file)
{
    std::ifstream f(std::filesystem::path(OOIDGET_SPEC_CORE) / "wasm" / "tests" / file);
    return json::parse(f);
}
// a component drawn in the window at zoom 1 (its units the page's CSS pixels) at a device pixel ratio of percent / 100
struct Window {
    std::vector<uint32_t> px;
    unsigned w = 0, h = 0;
    double k = 1;
    std::string error;   // (error: what the scripts threw, the host's)
    uint32_t at(int x, int y) const { return px[(size_t)y * w + x] & 0xffffff; }   // (a device pixel: 0xRRGGBB)
    uint32_t atUnits(double x, double y) const { return at((int)std::lround(x * k), (int)std::lround(y * k)); }
};
// (skia: the frame drawn by Skia, as the editor's window is, not by Direct2D)
Window drawWindow(const json& def, const OoidgetHost::Resolve& resolve, int percent, const json& styles = json::object(), bool retain = false, bool skia = false)
{
    const int W = def["size"][0], H = def["size"][1];
    Canvas cv;
    cv.skiaFrame = skia;
    REQUIRE(cv.initialiseOffscreen(W, H, 96.f * percent / 100));
    Window out;
    out.k = percent / 100.0;
    out.w = (unsigned)std::lround(W * out.k);
    out.h = (unsigned)std::lround(H * out.k);
    cv.resizeOffscreen(out.w, out.h);
    OoidgetHost host;
    host.retain = retain;
    host.styles = styles;
    const int passes = retain ? 6 : 2;   // (retained: frames enough for its pictures to be kept, then laid down)
    for (int pass = 0; pass < passes; ++pass) {
        cv.captureNext = pass == passes - 1;
        cv.begin();
        cv.fill({ 0, 0, (float)W, (float)H }, 0x000000, 1);
        host.draw(cv, def, { 0, 0, (float)W, (float)H }, resolve, 1);
        cv.end();
    }
    REQUIRE(cv.capturedW == out.w);
    out.px = cv.captured;
    out.error = host.error;
    return out;
}
// with the folder env names set: the window's pixels written there as <name>-<percent>.png, for the page's test to hold it to
void keepFor(const char* env, const std::string& name, int percent, const Window& w)
{
    const char* out = std::getenv(env);
    if (!out) return;
    std::vector<uint8_t> rgba(w.px.size() * 4);
    for (size_t i = 0; i < w.px.size(); ++i) {
        rgba[i * 4] = (w.px[i] >> 16) & 255;
        rgba[i * 4 + 1] = (w.px[i] >> 8) & 255;
        rgba[i * 4 + 2] = w.px[i] & 255;
        rgba[i * 4 + 3] = 255;
    }
    std::ofstream(std::filesystem::path(out) / (name + "-" + std::to_string(percent) + ".png"), std::ios::binary) << dither::png(rgba, (int)w.w, (int)w.h);
}
int channel(uint32_t v, int k) { return (int)((v >> (16 - 8 * k)) & 255); }
// effects.md's banding metric over a region (units) of a gradient from one colour to another, left to right across frame (the
// region, if none): the mean over the columns wholly inside the region of each column's mean error against the exact ramp, the
// worst channel's
double columnError(const Window& w, const json& region, uint32_t from, uint32_t to, const json& frame = json())
{
    const double rx = region[0].get<double>() * w.k, ry = region[1].get<double>() * w.k, rw = region[2].get<double>() * w.k, rh = region[3].get<double>() * w.k;
    const json& fr = frame.is_array() ? frame : region;
    const double fx = fr[0].get<double>() * w.k, fw = fr[2].get<double>() * w.k;
    const int x0 = (int)std::ceil(rx), x1 = (int)std::floor(rx + rw), y0 = (int)std::ceil(ry), y1 = (int)std::floor(ry + rh);
    double worst = 0;
    for (int ch = 0; ch < 3; ++ch) {
        const int a = channel(from, ch), b = channel(to, ch);
        double sum = 0;
        for (int x = x0; x < x1; ++x) {
            double m = 0;
            for (int y = y0; y < y1; ++y) m += channel(w.at(x, y), ch);
            sum += std::abs(m / (y1 - y0) - (a + (b - a) * (x + .5 - fx) / fw));
        }
        worst = std::max(worst, sum / (x1 - x0));
    }
    return worst;
}
OoidgetHost::Resolve resolverOf(const json& comps)
{
    return [&comps](const std::string& n) -> const json* { return comps.contains(n) ? &comps[n] : nullptr; };
}
}

// effects.md's Dither: A panel (wasm/tests/dither.json) in the window at 100 % and 125 %: no bands by the column metric;
// with OOIDGET_DITHER_OUT (a folder) its pixels kept, dither-<percent>.png, for wasm/tests/dither.test.mjs to hold the page to
TEST_CASE("parity: a dithered gradient in the window - a panel, no bands, its pixels for the page's", "[parity][dither]")
{
    const json c = caseOf("dither.json");
    float ca = 1;
    for (const int percent : { 100, 125 }) {
        const Window w = drawWindow(c["component"], {}, percent);
        const double err = columnError(w, c["region"], dither::hexRgb(c["under"], ca), dither::hexRgb(c["over"], ca));
        INFO(percent << " %: mean column error " << err);
        CHECK(err <= 0.12);
        keepFor("OOIDGET_DITHER_OUT", "dither", percent, w);
    }
}

// An arranged page of real components in the window, each frame of its bundle (OOIDGET_ARRANGE_BUNDLE: { root, frames,
// components }, their tokens applied) drawn at that size and kept as <out>/<name>-<w>x<h>-100.png (OOIDGET_ARRANGE_OUT)
// for the page's run to be held to
TEST_CASE("parity: an arranged page in the window, frame by frame, its pixels for the page's", "[parity][arrange-page]")
{
    const char* at = std::getenv("OOIDGET_ARRANGE_BUNDLE");
    if (!at) SKIP("no bundle: OOIDGET_ARRANGE_BUNDLE");
    std::ifstream f(at);
    const json bundle = json::parse(f);
    json widgets = json::object();
    for (const auto& [n, c] : bundle["components"].items()) widgets[n] = c.contains("widget") ? c["widget"] : c;
    const std::string root = bundle["root"];
    for (const auto& fr : bundle["frames"]) {
        json def = widgets[root];
        def["size"] = fr;
        const Window w = drawWindow(def, resolverOf(widgets), 100);
        CHECK(w.w == fr[0].get<unsigned>());
        keepFor("OOIDGET_ARRANGE_OUT", "page-" + std::to_string(fr[0].get<int>()) + "x" + std::to_string(fr[1].get<int>()), 100, w);
    }
}

// (the Skia frame as the editor's window draws: the Direct2D window's pixels, but for a level here and there)
static void checkSkiaAsDirect2D(const Window& w, const json& def, const json& comps, int percent)
{
    const Window d = drawWindow(def, resolverOf(comps), percent);
    size_t off = 0;
    int worst = 0;
    for (size_t i = 0; i < w.px.size(); ++i) {
        int m = 0;
        for (int k = 0; k < 3; ++k) m = std::max(m, std::abs(channel(w.px[i] & 0xffffff, k) - channel(d.px[i] & 0xffffff, k)));
        worst = std::max(worst, m);
        off += m > 2;
    }
    INFO(percent << " %: " << off << " pixels more than 2 levels off the Direct2D window's, at worst " << worst);
    CHECK(off * 200 <= w.px.size());   // (edges anti-aliased by each its own way: under half a percent)
}
// the last layer before l that covers (x, by + bh / 2) and does not blend: a stripe or the panel (none: nullptr)
static const json* layerUnder(const json& layers, const json& l, float x, float by, float bh)
{
    const json* under = nullptr;
    for (const auto& u : layers) {
        if (&u == &l) break;
        const float ux = u["box"][0], uy = u["box"][1], uw = u["box"][2], uh = u["box"][3];
        if (!u.contains("blend") && !u.contains("blendExpr") && x >= ux && x < ux + uw && by + bh / 2 >= uy && by + bh / 2 < uy + uh) under = &u;
    }
    return under;
}
// a blended cell over the layer under it: the W3C formula's value, its source premultiplied as the canvas stores it
static void checkBlendedCell(const json& l, blend::Mode mode, const uint8_t src[4], const json& under, const Window& w, float x, float by, float bh, bool skia)
{
    float ua = 1;
    const uint32_t uc = dither::hexRgb(under["effects"][0]["color"], ua);
    const uint8_t back[4] = { (uint8_t)channel(uc, 0), (uint8_t)channel(uc, 1), (uint8_t)channel(uc, 2), 255 };
    uint8_t want[4];
    blend::pixel(mode, src, back, want);
    const uint32_t got = w.atUnits(x, by + bh / 2);
    // (the spec's tolerance: 1 level, 2 for a translucent difference or exclusion - rounded twice by Skia as by the page)
    const int tol = skia && (mode == blend::Mode::Difference || mode == blend::Mode::Exclusion) ? 2 : 1;
    for (int k = 0; k < 3; ++k) {
        INFO(l.value("blend", std::string("plus-lighter")) << " at " << x << ": " << channel(got, k) << " against " << (int)want[k]);
        CHECK(std::abs(channel(got, k) - want[k]) <= tol);
    }
}
// each cell of a blended layer l across its box, over each stripe under it, checked: how many
static int checkBlendedLayer(const json& layers, const json& l, const Window& w, bool skia)
{
    const auto mode = l.contains("blend") ? blend::modeOf(l["blend"].get<std::string>()) : blend::Mode::PlusLighter;
    const json& e = l["effects"][0];
    float sa = 1;
    const uint32_t sc = dither::hexRgb(e["color"], sa);
    sa *= e.value("opacity", 1.f);
    const auto premul = [&](int k) { return (uint8_t)std::lround(channel(sc, k) * sa); };
    const uint8_t src[4] = { premul(0), premul(1), premul(2), (uint8_t)std::lround(sa * 255) };
    const float bx = l["box"][0], by = l["box"][1], bw = l["box"][2], bh = l["box"][3];
    int cells = 0;
    for (float x = bx + 2; x < bx + bw - 2; x += 1) {
        if (std::fmod(x, 20.f) < 2 || std::fmod(x, 20.f) > 18) continue;   // (away from a stripe's edge)
        const json* under = layerUnder(layers, l, x, by, bh);
        if (!under) continue;
        checkBlendedCell(l, mode, src, *under, w, x, by, bh, skia);
        ++cells;
    }
    return cells;
}

// layers.md's Blending (wasm/tests/blend.json) in the window at 100 % and 125 %: an isolated knob's disc drawn as it is, a
// pass-through one's in the panel's hue, each blended cell the W3C formula's value; its pixels kept (OOIDGET_BLEND_OUT) for
// wasm/tests/blend.test.mjs
TEST_CASE("parity: blend modes and isolation in the window - each mode, a knob over its panel", "[parity][blend]")
{
    const json c = caseOf("blend.json");
    const json& comps = c["components"];
    const json& def = comps[c["root"].get<std::string>()];
    for (const bool skia : { false, true })
        for (const int percent : { 100, 125 }) {
            if (skia && !skf::available()) continue;
            INFO((skia ? "the Skia frame" : "Direct2D"));
            const Window w = drawWindow(def, resolverOf(comps), percent, json::object(), false, skia);
            if (skia) checkSkiaAsDirect2D(w, def, comps, percent);
            const auto probe = [&](const char* name) {
                const json& p = c["probes"][name];
                return w.atUnits(p[0].get<double>(), p[1].get<double>());
            };
            const uint32_t iso = probe("isolated knob: the disc as drawn, no blending"), pass = probe("pass-through knob: the disc's luminosity in the panel's hue");
            INFO(percent << " %: isolated " << std::hex << iso << ", pass-through " << pass);
            CHECK(std::abs(channel(iso, 0) - channel(iso, 1)) <= 2);
            CHECK(std::abs(channel(iso, 1) - channel(iso, 2)) <= 2);   // (grey: the disc as it is)
            CHECK(channel(pass, 0) > channel(pass, 1) + 40);
            CHECK(channel(pass, 2) > channel(pass, 1));   // (the panel's hue, #ff2a6d's: red over blue over green)
            // (each blended cell, over each stripe under it: the W3C formula's value - the source premultiplied as the canvas stores it)
            const json& layers = def["layers"];
            int cells = 0;
            for (const auto& l : layers)
                if (l.contains("blend") || l.contains("blendExpr")) cells += checkBlendedLayer(layers, l, w, skia);
            CHECK(cells > 500);
            keepFor("OOIDGET_BLEND_OUT", skia ? "blend-skia" : "blend", percent, w);
        }
}

// effects.md's glows, repeated gradients, gradients on strokes and a turned layer's light (wasm/tests/effects.json) in the
// window - Direct2D and the Skia frame - at 100 % and 125 %: each probe where the effect puts it, the repeated gradient's
// periods; its pixels kept (OOIDGET_EFFECTS_OUT) for wasm/tests/effects.test.mjs
TEST_CASE("parity: glows, repeats, stroke gradients and a turned layer's light in the window", "[parity][effects]")
{
    const json c = caseOf("effects.json");
    const json& comps = c["components"];
    const json& def = comps[c["root"].get<std::string>()];
    for (const bool skia : { false, true })
        for (const int percent : { 100, 125 }) {
            if (skia && !skf::available()) continue;
            const Window w = drawWindow(def, resolverOf(comps), percent, json::object(), false, skia);
            INFO((skia ? "the Skia frame" : "Direct2D") << ", " << percent << " %");
            const auto probe = [&](const char* name) {
                const json& p = c["probes"][name];
                return w.atUnits(p[0].get<double>(), p[1].get<double>());
            };
            const uint32_t glow = probe("outer glow: the panel lit red beside the plate");
            CHECK(channel(glow, 0) > 0x12 + 30);
            CHECK(channel(glow, 0) > channel(glow, 1) + 20);
            const uint32_t rim = probe("inner glow: blue just inside the plate's edge"), mid = probe("inner glow: the plate's own colour at its middle");
            CHECK(channel(rim, 2) > channel(mid, 2) + 30);
            CHECK(std::abs(channel(mid, 0) - 0x2a) <= 6);
            const uint32_t below = probe("turned plate: its shadow below it on the screen"), top = probe("turned plate: lit at the top on the screen");
            CHECK(channel(below, 1) < 0x12);
            CHECK(channel(top, 1) > 0x90);   // (thrown down the screen; lit from the screen's top, not the turned box's)
            // (bevels: a turned knob lit towards its light on the screen; an outer bevel lighting the ground on the light's side,
            // shading the far side, nothing under the plate; an inner border's highlight a unit inside its dark rim)
            const int knob = 0x3a;
            CHECK(channel(probe("turned bevelled knob: lit at its top-left on the screen"), 1) > knob + 12);
            CHECK(channel(probe("turned bevelled knob: shaded at its bottom-right"), 1) < knob - 8);
            CHECK(channel(probe("outer bevel: the ground above it lit"), 1) > 0x12 + 8);
            CHECK(channel(probe("outer bevel: the ground below it shaded, not under it"), 1) < 0x12);
            CHECK(channel(probe("inner border: the inset highlight a pixel inside the rim"), 1) > 0x20 + 20);
            CHECK(channel(probe("inner border: the dark rim"), 1) < 0x12);
            // (corners: cut where the outline says, kept where its radius is 0; a conic red at its top, blue at its bottom)
            for (const char* cut : { "smooth corner: the corner cut away", "chamfer: the top left cut", "notch: the corner cut in" }) {
                INFO(cut);
                CHECK(channel(probe(cut), 1) <= 0x14);
            }
            CHECK(channel(probe("chamfer: the top right corner kept"), 1) >= 0xc8);
            const uint32_t red = probe("conic: red at its top"), blue = probe("conic: blue at its bottom");
            CHECK(channel(red, 0) > 0xe0);
            CHECK(channel(red, 2) < 0x80);
            CHECK(channel(blue, 2) > 0xb0);
            CHECK(channel(blue, 0) < 0x60);
            // (glass: the stripes under it blurred together, sharp beside it; a saturate 0 glass grey)
            const uint32_t sharp = probe("stripes: sharp outside the glass"), glass = probe("glass: the stripes blurred into one another"), grey = probe("grey glass: no hue");
            CHECK(channel(sharp, 0) > 0xf0);
            CHECK(channel(glass, 0) > 0x70);
            CHECK(channel(glass, 0) < 0xf0);
            CHECK(channel(glass, 2) > 0x60);   // (red and blue both, neither whole)
            CHECK(std::abs(channel(grey, 0) - channel(grey, 2)) <= 4);
            // (a clamped blur stays inside its shape; a loose one spreads past it)
            CHECK(channel(probe("clamped blur: its edge kept, the panel beside it untouched"), 2) <= 0x18);
            CHECK(channel(probe("loose blur: the panel beside it lit"), 2) > 0x16 + 12);
            // (repeated 4 times: the ramp falls back to black 3 times across the box)
            // (a reset: from near white to near black, over the pixel or two a seam that falls inside one takes)
            const json& rb = c["repeat"]["box"];
            int resets = 0;
            bool high = false;
            const double ry = rb[1].get<double>() + rb[3].get<double>() / 2;
            for (double x = rb[0].get<double>() + 1; x < rb[0].get<double>() + rb[2].get<double>() - 1; x += 1 / w.k) {
                const int v = channel(w.atUnits(x, ry), 1);
                if (v > 200) high = true;
                else if (high && v < 60) {
                    ++resets;
                    high = false;
                }
            }
            CHECK(resets == c["repeat"]["periods"].get<int>() - 1);
            keepFor("OOIDGET_EFFECTS_OUT", skia ? "effects-skia" : "effects", percent, w);
        }
}

// layers.md's Pixel snap (wasm/tests/snap.json) in the window at 100 % and 125 %: each probe's hairline one device pixel of ink,
// the pixels either side of it the background's; a turned layer's dithered gradient without bands; its pixels kept
// (OOIDGET_SNAP_OUT) for wasm/tests/snap.test.mjs
TEST_CASE("parity: hairlines snapped in the window - one device pixel wide at any ratio; a turned dithered gradient", "[parity][snap]")
{
    const json c = caseOf("snap.json");
    const json& comps = c["components"];
    const json& def = comps[c["root"].get<std::string>()];
    float ca = 1;
    const uint32_t bg = dither::hexRgb(c["background"], ca);
    for (const int percent : { 100, 125 }) {
        const Window w = drawWindow(def, resolverOf(comps), percent);
        for (const auto& [name, p] : c["hairlines"].items()) {   // ([x, y, "h" or "v"]: across the line at that point)
            const bool across = p[2] == "h";
            const int x = (int)std::floor(p[0].get<double>() * w.k), y = (int)std::floor(p[1].get<double>() * w.k);
            int inked = 0, at = -1;
            for (int d = -3; d <= 3; ++d) {
                const uint32_t v = across ? w.at(x, y + d) : w.at(x + d, y);
                if (v != bg) {
                    ++inked;
                    at = d;
                }
            }
            INFO(percent << " %, " << name << ": " << inked << " device pixels inked across it");
            CHECK(inked == p[3].get<int>());
            if (inked == 1) CHECK(channel(across ? w.at(x, y + at) : w.at(x + at, y), 1) >= 0xf0);   // (its whole ink: no half-covered pixel)
        }
        const double err = columnError(w, c["turned"]["region"], dither::hexRgb(c["turned"]["under"], ca), dither::hexRgb(c["turned"]["over"], ca), c["turned"]["frame"]);
        INFO(percent << " %: the turned gradient's mean column error " << err);
        CHECK(err <= 0.12);
        keepFor("OOIDGET_SNAP_OUT", "snap", percent, w);
    }
}

// A kept picture holds all its node draws: a layer past the node's box (a pill a button shares with the next, as the editor's FL
// transport draws it) kept whole, the same pixels retained as drawn live - at 100 % and at 125 %, where the box lands off the grid
TEST_CASE("parity: a layer past its node's box, kept whole in a retained picture", "[parity][kept]")
{
    const json wide = { { "size", { 20, 30 } },
                        { "layers",
                          json::array({ { { "shape", "rect" }, { "box", { 0, 0, 70, 30 } }, { "radius", 6 }, { "effects", json::array({ { { "type", "fill" }, { "color", "#3050a0" } } }) } } }) } };
    // (and a text in a child off the device's grid at 125 % - the FL transport's tempo, at y 17.5: kept, where live draws it)
    const json label = { { "size", { 60, 20 } },
                         { "layers", json::array({ { { "shape", "rect" }, { "radius", 4 }, { "effects", json::array({ { { "type", "fill" }, { "color", "#e8eef4" } } }) } },
                                                   { { "text", "'130.000'" }, { "box", { 4, 2, 52, 16 } }, { "size", 13 }, { "color", "#202830" } } }) } };
    const json def = { { "size", { 100, 60 } }, { "children", json::array({ { { "use", "wide" }, { "x", 9 }, { "y", 5 } }, { { "use", "label" }, { "x", 30.3 }, { "y", 37.5 } } }) } };
    const OoidgetHost::Resolve resolve = [&](const std::string& n) -> const json* { return n == "wide" ? &wide : n == "label" ? &label : nullptr; };
    for (const int percent : { 100, 125 }) {
        const Window live = drawWindow(def, resolve, percent), kept = drawWindow(def, resolve, percent, json::object(), true);
        int off = 0;
        for (size_t i = 0; i < live.px.size(); ++i) off += live.px[i] != kept.px[i];
        INFO(percent << " %: " << off << " pixels differ, retained against live");
        CHECK(off == 0);
        CHECK(channel(live.atUnits(70, 20), 2) > 128);   // (the pill drawn 50 units past its box, live)
    }
}

// The spec's Acid test (spec/acid; OOIDGET_SPEC the spec's folder, else spec beside the dev folder) in the window at
// 100 % and 125 %: its folder packed as the site packs it, no red in a picture check, a tile or the line naming failed tests -
// red there is a runtime that is wrong. Its pixels kept (OOIDGET_ACID_OUT) as acid-<percent>.png; wasm/tests/acid.test.mjs the page's.
TEST_CASE("parity: the spec's Acid test in the window - every language test passes, no red in a picture check", "[parity][acid]")
{
    const char* spec = std::getenv("OOIDGET_SPEC");
    const std::filesystem::path dir = (spec ? std::filesystem::path(spec) : std::filesystem::path(OOIDGET_CORE_SOURCE) / ".." / "ooidget-spec") / "acid";
    INFO("the Acid test at " << dir.string() << " (OOIDGET_SPEC: the spec's folder)");
    REQUIRE(std::filesystem::exists(dir / "acid.json"));
    const auto read = [](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    json comps = json::object(), styles = json::object();
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string name = e.path().stem().string(), ext = e.path().extension().string();
        if (e.path().filename() == "styles.json") styles = json::parse(read(e.path()));
        else if (ext == ".json") comps[name].update(json::parse(read(e.path())));
        else if (ext == ".js") comps[name]["module"] = read(e.path());
    }
    comps = resolveComponents(comps).components;
    json runtime = json::object();
    for (const auto& [n, c] : comps.items())
        if (c.contains("widget")) runtime[n] = OoidgetHost::runtimeWidget(c, n, [](const std::string&) { return std::string(); });
    for (const int percent : { 100, 125 }) {
        const Window w = drawWindow(runtime["acid"], resolverOf(runtime), percent, styles);
        INFO(percent << " %: " << w.error);
        CHECK(w.error.empty());
        // (red, or red mixed in by antialiasing - a seam: where it is asked, nothing else drawn has a red channel over the green's 47)
        const auto red = [&](double x, double y) { return channel(w.atUnits(x, y), 0) > 64; };
        const auto reds = [&](double x0, double y0, double ww, double hh) {   // (each device pixel of a box in units)
            int n = 0;
            for (int y = (int)std::ceil(y0 * w.k); y < (int)std::floor((y0 + hh) * w.k); ++y)
                for (int x = (int)std::ceil(x0 * w.k); x < (int)std::floor((x0 + ww) * w.k); ++x) n += channel(w.at(x, y), 0) > 64;
            return n;
        };
        for (int i = 0; i < 24; ++i) {   // (make.mjs's cells, each inset 2 units from its edges: antialiasing may mix in the red under it)
            const int n = reds(292 + (i % 4) * 56 + 2, 76 + (i / 4) * 64 + 2, 40, 40);
            INFO(percent << " %, check " << i + 1 << ": " << n << " red pixels");
            CHECK(n == 0);
        }
        for (int i = 0; i < 80; ++i) {
            INFO(percent << " %, language test " << i + 1);
            CHECK(!red(24 + (i % 10) * 22 + 9, 76 + (i / 10) * 22 + 9));
        }   // (acid.js's grid: a tile red at its centre)
        const int failingLine = reds(24, 480, 512, 20);
        INFO(percent << " %: the failed tests' names, " << failingLine << " red pixels");
        CHECK(failingLine == 0);
        keepFor("OOIDGET_ACID_OUT", "acid", percent, w);
    }
}

TEST_CASE("parity: an SVG layer drawn as the browser draws it - a mask, a pattern, defs shared between layers", "[parity][svg]")
{
    if (!svgSkiaAvailable()) SKIP("built without Skia's SVG module");   // (masks, patterns and HTML in SVG are its to draw)
    // (a luminance mask - white the left half - over a red square: red at the left, nothing at the right)
    const json masked = json::parse(
        R"({ "size": [40, 40], "layers": [ { "svgExpr": "'<defs><mask id=\"m\" maskUnits=\"userSpaceOnUse\" x=\"0\" y=\"0\" width=\"40\" height=\"40\"><rect width=\"20\" height=\"40\" fill=\"#fff\"/></mask></defs><rect width=\"40\" height=\"40\" fill=\"#ff0000\" mask=\"url(#m)\"/>'" } ] })");
    const Drawn a = drawAlone(masked, 40, 40);
    INFO(std::hex << "left " << a.at(5, 20) << " right " << a.at(35, 20));
    CHECK(inkNear(a.at(5, 20), 0xff0000));
    CHECK(inkNear(a.at(35, 20), 0x000000));
    // (a pattern defined by one layer, filled by the next - one document on the web, its ids shared)
    const json shared = json::parse(R"({ "size": [40, 40], "layers": [
      { "svgExpr": "'<defs><pattern id=\"p\" patternUnits=\"userSpaceOnUse\" width=\"40\" height=\"40\"><rect width=\"40\" height=\"40\" fill=\"#00ff00\"/></pattern></defs>'" },
      { "svgExpr": "'<rect width=\"40\" height=\"40\" fill=\"url(#p)\"/>'" } ] })");
    const Drawn b = drawAlone(shared, 40, 40);
    INFO(std::hex << "pattern " << b.at(20, 20));
    CHECK(inkNear(b.at(20, 20), 0x00ff00));
    // (HTML in it - a div's CSS conic-gradient, as the browser draws a foreignObject: red from the top clockwise half
    // way round, blue the other half - the right half red, the left blue)
    const json conic = json::parse(
        R"({ "size": [40, 40], "layers": [ { "svgExpr": "'<foreignObject x=\"0\" y=\"0\" width=\"40\" height=\"40\"><div xmlns=\"http://www.w3.org/1999/xhtml\" style=\"width:100%;height:100%;background:conic-gradient(from 0deg at 50% 50%, #ff0000 0deg, #ff0000 180deg, #0000ff 180deg, #0000ff 360deg)\"></div></foreignObject>'" } ] })");
    const Drawn d = drawAlone(conic, 40, 40);
    INFO(std::hex << "right " << d.at(30, 10) << " " << d.at(30, 30) << " left " << d.at(10, 10) << " " << d.at(10, 30));
    CHECK(inkNear(d.at(30, 10), 0xff0000));
    CHECK(inkNear(d.at(30, 30), 0xff0000));
    CHECK(inkNear(d.at(10, 10), 0x0000ff));
    CHECK(inkNear(d.at(10, 30), 0x0000ff));
    // (turned: from 90deg - red from the right round to the left by the bottom: the bottom half red)
    std::string turned = conic.dump();
    turned.replace(turned.find("from 0deg"), 9, "from 90deg");
    const Drawn e = drawAlone(json::parse(turned), 40, 40);
    INFO(std::hex << "bottom " << e.at(20, 32) << " top " << e.at(20, 8));
    CHECK(inkNear(e.at(20, 32), 0xff0000));
    CHECK(inkNear(e.at(20, 8), 0x0000ff));
}

TEST_CASE("parity: a turned layer turns its shape, not its light - its gradients and shadows as unturned, as the web draws it", "[parity][turn]")
{
    // (white at the top to black at the bottom, turned half round: still white at the top)
    const json def = json::parse(R"({ "size": [40, 40], "state": { "t": 180 }, "layers": [ { "shape": "rect", "box": [0, 0, 40, 40], "rotate": "s.t",
      "effects": [ { "type": "fill", "linear": { "angle": 180, "stops": [[0, "#ffffff", 1], [1, "#000000", 1]] } } ] } ] })");
    const Drawn d = drawAlone(def, 40, 40);
    INFO(std::hex << "top " << d.at(20, 3) << " bottom " << d.at(20, 36));
    CHECK(((d.at(20, 3) >> 16) & 255) > 200);
    CHECK(((d.at(20, 36) >> 16) & 255) < 55);
}

TEST_CASE("parity: a layer's edge formula reading the state redraws as it changes - not kept as it was", "[parity][edge]")
{
    // (a circle of radius 10 pushed out by s.d: kept pictures on, drawn a few times still, then s.d grown)
    const json def = json::parse(R"({ "size": [40, 40], "state": { "d": 0 }, "layers": [ { "shape": "circle", "box": [10, 10, 20, 20], "edge": "s.d", "edgeSamples": 64,
      "effects": [ { "type": "fill", "color": "#ffffff" } ] } ] })");
    Canvas& c = offscreen();
    c.resizeOffscreen(40, 40);
    for (const bool retain : { false, true }) {
        OoidgetHost host;
        host.retain = retain;
        auto frame = [&](bool cap) {
            c.captureNext = cap;
            c.begin();
            c.fill({ 0, 0, 40, 40 }, 0x000000, 1);
            host.draw(c, def, { 0, 0, 40, 40 }, {});
            c.end();
        };
        for (int k = 0; k < 4; ++k) frame(false);
        for (int d = 1; d <= 8; ++d) {
            host.state["d"] = d;
            frame(d == 8);
        }   // (changing every frame, as a motion does: its layers then drawn by runs)
        const unsigned cw = c.capturedW;
        const uint32_t top = c.captured[8 * cw + 20] & 0xffffff, mid = c.captured[20 * cw + 20] & 0xffffff;
        INFO("retain " << retain << std::hex << " at the grown edge " << top << " centre " << mid);
        CHECK(((top >> 16) & 255) > 200);
    }
    c.resizeOffscreen(320, 240);
}

// (an editor component's tokens a stand-in each: a colour grey, a number 2 - what is drawn does not matter here, only when)
static void untoken(json& v, const std::string& key)
{
    if (v.is_object()) {
        for (auto& [k, x] : v.items()) untoken(x, k);
        return;
    }
    if (v.is_array()) {
        for (auto& x : v) untoken(x, key);
        return;
    }
    if (v.is_string()) {
        const std::string& s = v.get_ref<const std::string&>();
        if (s.size() > 2 && s.front() == '{' && s.back() == '}' && s.find(' ') == std::string::npos)
            v = s.find("color") != std::string::npos || key.find("olor") != std::string::npos ? json("#808080") : json(2);
    }
}
// each component of the folder (<name>.json: its widget, untokened) into comps, by name
static void loadEditorComponents(const char* dir, std::map<std::string, json>& comps)
{
    for (const auto& e : std::filesystem::directory_iterator(dir))
        if (e.path().extension() == ".json") {
            std::ifstream f(e.path());
            json w = json::parse(f, nullptr, false).value("widget", json::object());
            untoken(w, "");
            comps[e.path().stem().string()] = w;
        }
}

TEST_CASE("parity: the editor's own panel - its sections ease their fold", "[parity][motion][editor]")
{
    const char* dir = std::getenv("EDITOR_UI");
    if (!dir) SKIP("EDITOR_UI=<a folder of the editor's panel components>");
    static std::map<std::string, json> comps;
    loadEditorComponents(dir, comps);
    const OoidgetHost::Resolve resolve = [](const std::string& n) -> const json* {
        const auto it = comps.find(n);
        return it == comps.end() ? nullptr : &it->second;
    };
    const json fields =
        json::array({ { { "label", "Explode" }, { "ptr", "@bench/spread" }, { "value", 0 }, { "lo", 0 }, { "hi", 1.5 }, { "decimals", 2 }, { "kind", "number" }, { "text", "0.00" } } });
    OoidgetHost host;
    host.fillArea = true;
    host.tokens = { { "color.panel.body", "#202020" } };
    host.state = { { "sections", json::array({ { { "heading", "Viewport" }, { "note", "" }, { "nw", 0 }, { "shut", false }, { "fields", fields } } }) },
                   { "accent", "#ffffff" },
                   { "definition", json::array() } };
    offscreen();   // (the canvas readied before the panel is looked up)
    const json& def = comps.at("editor_panel");
    frames(host, def, 50, resolve);
    host.state["sections"][0]["shut"] = true;
    const int n = frames(host, def, 400, resolve);
    INFO("frames while folding " << n << " error " << host.error);
    CHECK(n >= 4);   // (in steps, not one - however many the timer gives)
}

TEST_CASE("async images of one family: the newest landed shown while the asked one is made, never an older one after it", "[parity][async]")
{
    // (a part turned by a drag: each frame asks for another view; the renders land later, out of order - the view must follow
    //  them, not stay on the picture from before the drag, nor go back to an older one landing late)
    Canvas& c = offscreen();
    const Rect r{ 0, 0, 64, 64 };
    using namespace std::chrono_literals;
    auto make = [](int ms) {
        return [ms](uint32_t* px, int W, int H) {
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
            std::fill(px, px + (size_t)W * H, 0xff808080u);
        };
    };
    auto frame = [&](const std::wstring& key, int ms) {
        REQUIRE(c.begin());
        const bool drew = c.rasterImageAsync(L"fam#" + key, r, make(ms), 1, 0, L"fam");
        c.end();
        return drew;
    };
    auto shown = [&] {
        const std::wstring s = c.rasterShown(L"fam");
        const size_t a = s.find(L"fam#");
        return a == std::wstring::npos ? std::wstring() : s.substr(a + 4, 1);
    };
    CHECK_FALSE(frame(L"A", 0));   // (nothing yet)
    std::this_thread::sleep_for(200ms);   // (A landed - but the next frame asks for B)
    CHECK(frame(L"B", 400));
    CHECK(shown() == L"A");   // (A shown while B is made: not nothing, not the picture before)
    std::this_thread::sleep_for(600ms);
    CHECK(frame(L"B", 400));
    CHECK(shown() == L"B");
    frame(L"C", 700);   // (C slow, D quick after it: D lands first)
    frame(L"D", 0);
    std::this_thread::sleep_for(200ms);
    CHECK(frame(L"E", 3000));
    CHECK(shown() == L"D");
    std::this_thread::sleep_for(800ms);   // (C lands now - older than D)
    CHECK(frame(L"E", 3000));
    CHECK(shown() == L"D");   // (never back to C)
}

TEST_CASE("parity: interactions composed - a list of them, each event through every one, then their constrains, as the web composes them", "[parity][interaction]")
{
    // (a wheel counts a; another sets b and, constraining, scales a by ten - the web's composed(): handlers in order,
    // patches merged, then each constrain)
    const json def = json::parse(R"J({ "size": [40, 40], "state": { "a": 0, "b": 0 }, "layers": [ { "shape": "rect", "box": [0, 0, 40, 40], "effects": [ { "type": "fill", "color": "#808080" } ] } ],
      "behaviour": [ "({ wheel(s, n) { return { a: (s.a || 0) + n } } })",
                     "({ wheel(s, n) { return { b: 2 } }, constrain(r) { return r.a !== undefined ? Object.assign({}, r, { a: r.a * 10 }) : r } })" ] })J");
    Canvas& c = offscreen();
    OoidgetHost host;
    host.retain = false;
    c.begin();
    host.draw(c, def, { 0, 0, 40, 40 }, {});
    c.end();
    host.wheel(20, 20, 1);
    INFO(host.state.dump() << " " << host.error);
    CHECK(host.state.value("a", 0) == 10);
    CHECK(host.state.value("b", 0) == 2);
}

TEST_CASE("parity: a drag's handler gets what the web gives it - the pointer as ui.x, ui.y, its state now as a fifth", "[parity][interaction]")
{
    const json def = json::parse(R"J({ "size": [40, 40], "state": { "v": 7 }, "layers": [ { "shape": "rect", "box": [0, 0, 40, 40], "effects": [ { "type": "fill", "color": "#808080" } ] } ],
      "behaviour": "({ drag(s0, dx, dy, ui, s) { return { gx: ui.x, gy: ui.y, px: ui.px, sv: s ? s.v : -1, cw: ui.contentW } } })" })J");
    Canvas& c = offscreen();
    OoidgetHost host;
    host.retain = false;
    c.begin();
    host.draw(c, def, { 0, 0, 40, 40 }, {});
    c.end();
    host.mouseMove(10, 10);
    host.mouseDown(10, 10);
    host.mouseMove(20, 15);
    host.mouseMove(30, 20);
    INFO(host.state.dump() << " " << host.error);
    CHECK(host.state.value("gx", -1.f) == host.state.value("px", -2.f));
    CHECK(host.state.value("gy", -1.f) > 0);   // (the pointer in its own units, as px)
    CHECK(host.state.value("sv", -1) == 7);
    CHECK(host.state.value("cw", -1.f) > 0);
    host.mouseUp(30, 20);
}

TEST_CASE("speed: the site's temperature knob eases its hover at a frame's pace - its SVG layers redrawn each frame", "[speed][svg]")
{
    // (hover eases m.k over 450 ms, the arc's SVG layers read it: each frame a new document, drawn at a stage's zoom)
    const char* file = std::getenv("TEMP_CONTROL");
    if (!file) SKIP("TEMP_CONTROL=<a project's components/temp_control.json>");
    const auto read = [](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    const std::filesystem::path dir = std::filesystem::path(file).parent_path();
    json comp = json::parse(read(file));
    comp["module"] = read(std::filesystem::path(file).replace_extension(".js"));
    const json def = OoidgetHost::runtimeWidget(comp, "temp_control", [&](const std::string& n) {   // (its modules beside it, as the site serves them)
        const std::string m = n.rfind("components/", 0) == 0 ? n.substr(11) : n;
        for (const char* ext : { ".js", "" })
            if (const auto p = dir / (m + ext); std::filesystem::exists(p)) return read(p);
        return std::string();
    });
    static Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(600, 600, 96);
        REQUIRE(ready);
    }
    OoidgetHost host;
    const auto frame = [&] {
        c.begin();
        host.draw(c, def, { 50, 50, 500, 500 }, {});
        c.end();
    };
    frame();
    frame();
    host.mouseMove(250, 250);
    c.profiling = std::getenv("SPEED_PROFILE") != nullptr;
    for (auto& v : c.profMs) v = 0;
    for (auto& v : c.profCalls) v = 0;
    int n = 0;
    double worst = 0, total = 0;
    const auto t0 = std::chrono::steady_clock::now();
    do {   // (a frame each 8 ms or so, as a window's: the motion's own time)
        frame();
        ++n;
        const double ms = host.lastDrawMs;
        total += ms;
        worst = std::max(worst, ms);   // (the widget's draw: not the offscreen's read back)
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    } while (host.animating() && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2));
    const double mean = total / n;
    if (std::getenv("SPEED_PROFILE"))
        for (int i = 0; i < Canvas::kProfCount; ++i)
            if (c.profMs[i] > 0.05) std::fprintf(stderr, "prof %s: %.2f ms/frame, %lld calls\n", Canvas::kProfNames[i], c.profMs[i] / n, c.profCalls[i] / n);
    INFO("frames " << n << ", mean " << mean << " ms, worst " << worst << " ms, " << host.error);
    CHECK(n >= 12);   // (450 ms: many frames, not a few steps)
    CHECK(mean < 24);   // (at a stage's zoom: it drew 34 ms when each frame's conic was encoded and decoded, about 10 now)
    // moved by whole pixels - a window resized, a stage panned - its pictures as they were, shown where it is now
    double moved = 0;
    host.jsMs = 0;
    host.jsCalls.clear();
    for (int i = 1; i <= 10; ++i) {
        c.begin();
        host.draw(c, def, { 50.f - i * 3, 50.f - i * 2, 500, 500 }, {});
        c.end();
        moved += host.lastDrawMs;
    }
    std::string calls;
    for (const auto& [k, v] : host.jsCalls) calls += k + "=" + std::to_string(v) + " ";
    INFO("moved: mean " << moved / 10 << " ms, scripts " << host.jsMs / 10 << " ms: " << calls);
    CHECK(moved / 10 < 10.5);   // (12.6 ms when each move drew its SVG layers again - their ids numbered afresh, their place in the key: about 4.5 now)
}

TEST_CASE("parity: a slot no host draws shows the web's placeholder - faint hatching, its name in grey", "[parity][slot]")
{
    // (the web runtime with no drawSlot: white hatching at 0.14, "slot: code" centred in #9a9da3 - SlotPlaceholder.h)
    const json def = json::parse(R"({ "size": [120, 40], "layers": [ { "slot": "code", "box": [0, 0, 120, 40] } ] })");
    Canvas& c = offscreen();
    c.resizeOffscreen(120, 40);
    OoidgetHost host;
    c.captureNext = true;
    c.begin();
    c.fill({ 0, 0, 120, 40 }, 0x000000, 1);
    host.draw(c, def, { 0, 0, 120, 40 }, {}, 1);
    c.end();
    const unsigned cw = c.capturedW;
    uint32_t box = 0;
    for (unsigned x = 0; x < 16; ++x) box = std::max(box, (c.captured[20 * cw + x] >> 8) & 255);   // (the hatching's brightest, beside the name)
    int ink = 0;
    for (unsigned x = 30; x < 90; ++x)
        for (unsigned y = 14; y < 26; ++y) {
            const uint32_t p = c.captured[y * cw + x];
            if (((p >> 8) & 255) > 110 && std::abs((int)((p >> 8) & 255) - (int)((p >> 16) & 255)) < 12) ++ink;
        }
    INFO("hatching " << box << ", ink pixels " << ink);
    CHECK(box > 20);
    CHECK(box < 60);   // (white at 0.14 over black: faint, there)
    CHECK(ink > 20);   // (its name written in it, grey)
    c.resizeOffscreen(320, 240);
}
TEST_CASE("parity: a gradient's function kept between draws, drawn anew when the state it reads changes", "[parity][gradient]")
{
    const json def = json::parse(R"({ "size": [40, 40], "state": { "k": 0 }, "layers": [ { "shape": "rect", "box": [0, 0, 40, 40],
        "effects": [ { "type": "fill", "linear": { "colors": ["#000000", "#ffffff"], "fn": "s.k", "angle": 180 } } ] } ] })");
    Canvas& c = offscreen();
    c.resizeOffscreen(40, 40);
    OoidgetHost host;
    const auto green = [&](double k) {
        host.state["k"] = k;
        for (int pass = 0; pass < 2; ++pass) {
            c.captureNext = pass == 1;
            c.begin();
            c.fill({ 0, 0, 40, 40 }, 0x808080, 1);
            host.draw(c, def, { 0, 0, 40, 40 }, {});
            c.end();
        }
        return (c.captured[20 * c.capturedW + 20] >> 8) & 255;
    };
    CHECK(green(0) < 8);
    CHECK(green(1) > 247);
    CHECK(green(0) < 8);   // (black, white, and back: never the samples kept from before)
    c.resizeOffscreen(320, 240);
}
TEST_CASE("parity: text measures as Chrome measures it - Inter one variable family, its optical size the face's default", "[parity][text]")
{
    // (Chrome's advances of the web runtime's SVG text, getComputedTextLength: its weight on Inter's axes, its optical size
    // the face's default - the runtime's font-optical-sizing: none)
    struct Case {
        const wchar_t* text;
        float size;
        int weight;
        float chrome;
    };
    const Case cases[] = {
        { L"Temperature control", 22, 600, 216.422f },
        { L"Temperature control", 11, 400, 105.531f },
        { L"Hamburgefonstiv 0123456789", 11, 600, 162.125f },
        { L"Properties  Layers  21 \u00b0C", 12, 400, 139.266f },
        { L"Ag Wy Tj fi fl", 14, 500, 85.906f },
        { L"tiny 9px label", 9, 400, 56.406f },
        { L"Display 32", 32, 700, 164.234f },
    };
    Canvas& c = offscreen();
    for (const auto& k : cases) {
        c.weight(k.weight);
        const float w = c.textWidth(k.text, k.size);
        c.weight(0);
        INFO(std::string(k.text, k.text + wcslen(k.text)) << " " << k.size << "px " << k.weight << ": native " << w << ", Chrome " << k.chrome);
        CHECK(std::abs(w - k.chrome) < 0.05f);
        // (zoomed 2x: twice the width - one optical size at every size)
        c.weight(k.weight);
        const float w2 = c.textWidth(k.text, 2 * k.size);
        c.weight(0);
        INFO("at 2x: native " << w2 << ", Chrome " << 2 * k.chrome);
        CHECK(std::abs(w2 - 2 * k.chrome) < 0.1f);
    }
}

namespace {
// a widget drawn alone offscreen at zoom 1 over black, its assets from `assets`: its pixels, 0xRRGGBB
struct AtOne {
    std::vector<uint32_t> px;
    unsigned w = 0, h = 0;
    uint32_t at(unsigned x, unsigned y) const { return px[(size_t)y * w + x] & 0xffffff; }
    int brightest(int shift) const   // (the brightest of a channel anywhere)
    {
        int m = 0;
        for (uint32_t p : px) m = std::max(m, (int)((p >> shift) & 255));
        return m;
    }
    std::pair<int, int> inkRows() const   // (the first and last rows anything is drawn on)
    {
        int first = -1, last = -1;
        for (unsigned y = 0; y < h; ++y)
            for (unsigned x = 0; x < w; ++x)
                if (at(x, y) != 0) {
                    if (first < 0) first = (int)y;
                    last = (int)y;
                }
        return { first, last };
    }
};
AtOne drawnAtOne(const json& def, unsigned W, unsigned H, const std::map<std::string, std::vector<unsigned char>>& assets = {})
{
    Canvas& c = offscreen();
    c.resizeOffscreen(W, H);
    OoidgetHost host;
    host.retain = false;
    host.asset = [&](const std::string& n) -> const std::vector<unsigned char>* {
        const auto it = assets.find(n);
        return it == assets.end() ? nullptr : &it->second;
    };
    for (int pass = 0; pass < 2; ++pass) {
        c.captureNext = pass == 1;
        c.begin();
        c.fill({ 0, 0, (float)W, (float)H }, 0x000000, 1);
        host.draw(c, def, { 0, 0, (float)W, (float)H }, {}, 1);
        c.end();
    }
    c.resizeOffscreen(320, 240);
    return { c.captured, c.capturedW, c.capturedH };
}
// a 2 x 2 PNG, all #e02010
const std::vector<unsigned char> kRedPng = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08,
                                             0x06, 0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d, 0x24, 0x00, 0x00, 0x00, 0x11, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x78, 0xa0, 0x20, 0xf0, 0x1f, 0x84,
                                             0x19, 0x60, 0x0c, 0x00, 0x49, 0x94, 0x08, 0x3d, 0x18, 0x50, 0xe3, 0x39, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };
}

TEST_CASE("native: a text and a runs op drawn at their opacity", "[host][text][opacity]")
{
    for (const char* kind : { "text", "runs" }) {
        CAPTURE(kind);
        const auto at = [&](double opacity) {
            json l = { { "box", { 0, 0, 60, 40 } }, { "size", 30 }, { "color", "#ffffff" }, { "opacity", opacity } };
            if (std::string(kind) == "text") l["text"] = "'MW'";
            else l["runs"] = json::array({ { { "text", "'MW'" } } });
            return drawnAtOne({ { "size", { 60, 40 } }, { "layers", json::array({ l }) } }, 60, 40).brightest(16);
        };
        const int whole = at(1), half = at(.5);
        CHECK(whole > 200);
        CHECK(std::abs(half - whole / 2) <= 12);
    }
}

TEST_CASE("native: colours as the core reads them - a named colour, rgb(), hsl()", "[host][colour]")
{
    const json def = { { "size", { 30, 10 } },
                       { "layers", json::array({ { { "shape", "rect" }, { "box", { 0, 0, 10, 10 } }, { "effects", json::array({ { { "type", "fill" }, { "color", "red" } } }) } },
                                                 { { "shape", "rect" }, { "box", { 10, 0, 10, 10 } }, { "effects", json::array({ { { "type", "fill" }, { "color", "rgb(0 0 255)" } } }) } },
                                                 { { "shape", "rect" }, { "box", { 20, 0, 10, 10 } }, { "effects", json::array({ { { "type", "fill" }, { "color", "hsl(120 100% 50%)" } } }) } } }) } };
    const AtOne d = drawnAtOne(def, 30, 10);
    CHECK(d.at(5, 5) == 0xff0000);
    CHECK(d.at(15, 5) == 0x0000ff);
    CHECK(d.at(25, 5) == 0x00ff00);
}

TEST_CASE("native: a text's line at the top, in the middle or at the bottom of its box, as its valign says", "[host][text][valign]")
{
    const auto rows = [](const char* valign) {
        json l = { { "text", "'MMM'" }, { "box", { 0, 0, 60, 80 } }, { "size", 16 }, { "color", "#ffffff" } };
        if (valign) l["valign"] = valign;
        return drawnAtOne({ { "size", { 60, 80 } }, { "layers", json::array({ l }) } }, 60, 80).inkRows();
    };
    const auto top = rows("top"), middle = rows(nullptr), bottom = rows("bottom");
    INFO("top " << top.first << ".." << top.second << ", middle " << middle.first << ".." << middle.second << ", bottom " << bottom.first << ".." << bottom.second);
    CHECK(top.second < 24);
    CHECK(middle.first > 24);
    CHECK(middle.second < 56);
    CHECK(bottom.first > 56);
}

TEST_CASE("native: an image filling its box, inside it whole, or over all of it, as its fit says", "[host][image][fit]")
{
    const auto drawn = [](const char* fit) {
        json l = { { "image", "red.png" }, { "box", { 0, 10, 40, 20 } } };
        if (fit) l["fit"] = fit;
        return drawnAtOne({ { "size", { 40, 40 } }, { "layers", json::array({ l }) } }, 40, 40, { { "red.png", kRedPng } });
    };
    const AtOne fill = drawn(nullptr), contain = drawn("contain"), cover = drawn("cover");
    CHECK(fill.at(4, 20) == 0xe02010);
    CHECK(fill.at(20, 5) == 0);
    CHECK(contain.at(4, 20) == 0);   // (a square in a wide box: room either side of it)
    CHECK(contain.at(20, 20) == 0xe02010);
    CHECK(cover.at(4, 20) == 0xe02010);
    CHECK(cover.at(20, 5) == 0);   // (past its box: clipped)
    CHECK(cover.at(20, 35) == 0);
}
