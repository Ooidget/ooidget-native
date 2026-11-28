#if OOIDGET_UI_GL
#include "OffscreenWindow.h"
#endif
// Pixel identity across a refactor: every layer kind and the kits, drawn through OoidgetHost, each frame's hash held byte for
// byte in tests/golden.hashes.json; the gate runs it: ooidget_ui_kit_tests [golden]. A frame not in the list fails.
// OOIDGET_GOLDEN_RECORD=1 writes the list anew, for a change meant to change pixels.
// The images stay out of the repository. OOIDGET_GOLDEN=<dir>: a frame with no file there is written; one with a file is compared, and the first differences said.
#include <catch2/catch_test_macros.hpp>
#include "Kit.h"
#include "Core.h"
#include "ComponentResolve.h"
#include "TokenResolve.h"
#include "WinuiCases.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

using namespace ooidget_ui;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {
const char* kKinds = R"J({ "size": [420, 300], "state": { "v": 0.3, "label": "Tempo", "open": true, "items": [ { "n": "one" }, { "n": "two" } ], "ink": "#3050a0", "typed": "hello", "num": "130.000" },
  "defs": "<linearGradient id=\"g\"><stop offset=\"0\" stop-color=\"#ff0000\"/><stop offset=\"1\" stop-color=\"#0000ff\"/></linearGradient>",
  "painters": { "bars": "(ctx, box, s) => { ctx.fillStyle = '#20a060'; ctx.fillRect(0, 0, box.w * s.v, box.h); }" },
  "regions": { "up": [400, 0, 20, 20] },
  "interaction": "({ drag(s0, dx, dy) { return { v: Math.min(1, Math.max(0, s0.v + dx / 100)) } }, click(s) { return { open: !s.open } } })",
  "layers": [
    { "shape": "rect", "effects": [ { "type": "fill", "color": "#202028" } ] },
    { "shape": "rect", "box": [10, 10, 60, 40], "radius": 6, "effects": [ { "type": "dropShadow", "blur": 8, "y": 2, "color": "#000000", "opacity": 0.5 }, { "type": "fill", "linear": { "angle": 135, "stops": [ [0, "#ff8080"], [1, "#8080ff"] ] } }, { "type": "innerShadow", "blur": 4, "distance": 2, "color": "#ffffff", "opacity": 0.4 }, { "type": "stroke", "width": 2, "color": "#ffffffaa", "position": "outside" } ] },
    { "shape": "ellipse", "box": [80, 10, 40, 40], "effects": [ { "type": "outerGlow", "blur": 6, "color": "$ink" }, { "type": "fill", "radial": { "cx": 0.4, "cy": 0.4, "offset": 0.1, "relative": true, "stops": [ [0, "#ffffff"], [1, "#404040"] ] } }, { "type": "innerGlow", "blur": 3, "color": "#ffcc00" } ] },
    { "shape": "ellipse", "box": [130, 10, 40, 40], "rotate": "s.v * 360", "effects": [ { "type": "fill", "conic": { "from": 20, "fn": "(u) => Math.abs(Math.sin(u * 6.28318))", "colors": [ "#102040", ["#c0d0ff", 0.9] ] } } ] },
    { "shape": "rect", "box": [180, 10, 40, 40], "effects": [ { "type": "fill", "linear": { "angle": 90, "repeat": 4, "fn": "(u) => u", "colors": [ "#000000", "#ffffff" ] } } ] },
    { "shape": "ellipse", "box": [230, 10, 40, 40], "edge": "(t, a) => 2 * Math.sin(a * 8)", "effects": [ { "type": "fill", "color": "#60a0a0" } ] },
    { "shape": "rect", "box": [280, 10, 40, 40], "ops": [ { "op": "chamfer", "d": 5 }, { "op": "offset", "d": -1 } ], "clip": [280, 10, 30, 30], "effects": [ { "type": "fill", "color": "#a06060" } ] },
    { "shape": "path", "d": "M 2 2 L 20 2 L 20 20 Z M 24 24 L 38 24 L 38 38 L 24 38 Z", "box": [330, 10, 40, 40], "effects": [ { "type": "fill", "color": "#a0a060" } ] },
    { "shape": "triangle", "point": "down", "box": [375, 10, 20, 20], "opacityExpr": "0.25 + s.v", "effects": [ { "type": "fill", "color": "#ffffff" } ] },
    { "pathExpr": "'M 0 0 L ' + (20 + s.v * 20) + ' 0 L 10 20 Z'", "box": [10, 60, 40, 20], "effects": [ { "type": "fill", "color": "#60c060" } ] },
    { "shape": "rect", "boxExpr": "[60, 60, 20 + s.v * 50, 20]", "effects": [ { "type": "fill", "colorExpr": "s.open ? '#c060c0' : '#303030'" } ] },
    { "shape": "rect", "frame": { "r": 10, "t": 60, "w": 40, "h": 20 }, "effects": [ { "type": "stroke", "width": 3, "color": "#80c0ff", "linear": { "stops": [ [0, "#ff0000"], [1, "#00ff00"] ] } } ] },
    { "text": "s.label", "box": [10, 90, 90, 20], "size": 13, "color": "#ffffff" },
    { "text": "s.v.toFixed(2)", "box": [100, 90, 60, 20], "size": 13, "bold": true, "color": "#ffd080", "align": "right" },
    { "text": "'centred'", "box": [170, 90, 80, 20], "size": 12, "color": "#80ffd0", "align": "center", "weight": 300 },
    { "text": "'clipped far past its box and more'", "box": [260, 90, 70, 20], "size": 12, "color": "#ffffff", "clip": true },
    { "text": "'wrapped over a couple of lines of text'", "box": [10, 112, 110, 40], "size": 11, "color": "#c0c0c0", "wrap": true },
    { "runs": [ { "text": "s.num.slice(0, 3)", "size": 18, "bold": true }, { "text": "s.num.slice(3)", "size": 12 } ], "box": [130, 112, 90, 26], "color": "#a0ffa0", "padding": [2, 4], "kern": "optical" },
    { "runs": [ { "text": "s.typed" } ], "box": [230, 112, 110, 24], "size": 13, "color": "#ffffff", "align": "left", "alignBy": "advance", "input": { "text": true, "value": "s.typed", "commit": "({ typed: v })", "selectionBox": "line", "selection": "#3050a0", "selectionText": "#ffffff", "caret": "#ffffff" } },
    { "svg": "<rect x=\"10\" y=\"160\" width=\"40\" height=\"30\" fill=\"url(#g)\"/><circle cx=\"70\" cy=\"175\" r=\"12\" fill=\"currentColor\"/>", "opacity": 0.8 },
    { "svgExpr": "'<defs><clipPath id=\"c\"><rect x=\"90\" y=\"160\" width=\"' + (10 + s.v * 40) + '\" height=\"30\"/></clipPath></defs><rect x=\"90\" y=\"160\" width=\"60\" height=\"30\" fill=\"#508050\" clip-path=\"url(#c)\"/><text x=\"120\" y=\"180\" font-size=\"12\" fill=\"#ffffff\" text-anchor=\"middle\">svg ' + s.label + '</text><text x=\"200\" y=\"175\" font-size=\"11\" font-weight=\"700\" fill=\"#ffff00\" fill-opacity=\"0.7\" dominant-baseline=\"central\" text-anchor=\"end\">central</text>'" },
    { "paint": "bars", "box": [210, 160, 60, 30] },
    { "primitive": "lcd", "box": [280, 160, 60, 30] },
    { "use": "app_drawing", "box": [350, 160, 40, 30] },
    { "use": "badge", "box": [10, 200, 50, 30], "props": { "t": "$label", "c": "#c04040" } },
    { "slot": "stage", "box": [70, 200, 60, 30] },
    { "image": "dot.png", "box": [140, 200, 30, 30], "opacity": 0.75 },
    { "shape": "rect", "style": "flat", "box": [180, 200, 40, 30] },
    { "shape": "rect", "box": [230, 200, 30, 30], "when": "s.open", "effects": [ { "type": "fill", "color": "#40a0c0" } ] }
  ],
  "children": [
    { "use": "badge", "x": 280, "y": 200, "props": { "t": "kid" } },
    { "use": "row", "x": 10, "y": 240, "bind": { "list": "items" } },
    { "use": "badge", "x": 330, "y": 250, "overlay": true, "when": "s.open", "props": { "t": "over" } }
  ] })J";
const char* kBadge = R"({ "size": [50, 30], "state": { "t": "x", "c": "#4040c0" }, "clip": true, "light": "300",
  "layers": [ { "shape": "rect", "radius": 4, "effects": [ { "type": "dropShadow", "distance": 3, "blur": 2, "color": "#000000" }, { "type": "fill", "color": "$c" } ] }, { "text": "s.t", "box": [0, 6, 50, 18], "size": 12, "align": "center", "color": "#ffffff" } ] })";
const char* kRow = R"({ "size": [260, 40], "state": { "list": [] }, "layout": { "dir": "row", "gap": 6, "pad": [2, 2, 2, 2] },
  "layers": [ { "shape": "rect", "effects": [ { "type": "fill", "color": "#303038" } ] } ],
  "children": [ { "use": "badge", "each": "list", "basis": "60", "bindItem": { "t": "n" } }, { "use": "badge", "flex": 1 } ] })";
const std::vector<unsigned char> kDot{ 137, 80, 78, 71, 13, 10, 26,  10,  0,  0,   0,   13,  73,  72, 68, 82, 0, 0, 0, 1,  0,   0,   0,   1, 8, 6, 0, 0,  0,  31, 21, 196, 137, 0,  0,
                                       0,   13, 73, 68, 65, 84, 120, 218, 99, 252, 207, 192, 240, 31, 0,  5,  5, 2, 0, 95, 200, 241, 210, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66,  96, 130 };

class Golden {
public:
    Golden(fs::path d, fs::path list)
        : dir(std::move(d)), listFile(std::move(list)), record(std::getenv("OOIDGET_GOLDEN_RECORD") != nullptr), captureOnly(std::getenv("OOIDGET_GOLDEN_CAPTURE_ONLY") != nullptr)
    {
        if (!dir.empty()) fs::create_directories(dir);
        if (std::ifstream i(listFile); i && !record && !captureOnly) listed = json::parse(i);
    }
    void hold(const std::string& name, const Canvas& c)
    {
        if (seen.contains(name)) {
            report += name + ": the name is used twice\n";
            ++differ;
        }
        const std::string sum = hashOf(c);
        seen[name] = sum;
        ++hashed;
        if (!record && !captureOnly) {
            if (!listed.contains(name)) {
                ++unlisted;
                report += name + ": not in the list\n";
            } else if (listed[name] != sum) {
                ++differ;
                report += name + ": its hash differs\n";
            }
        }
        if (dir.empty()) return;
        const fs::path f = dir / (name + ".bgra");
        if (!fs::exists(f)) {
            std::ofstream o(f, std::ios::binary);
            const uint32_t w = c.capturedW, h = c.capturedH;
            o.write((const char*)&w, 4);
            o.write((const char*)&h, 4);
            o.write((const char*)c.captured.data(), (std::streamsize)c.captured.size() * 4);
            ++written;
            return;
        }
        std::ifstream i(f, std::ios::binary);
        uint32_t w = 0, h = 0;
        i.read((char*)&w, 4);
        i.read((char*)&h, 4);
        std::vector<uint32_t> px((size_t)w * h);
        i.read((char*)px.data(), (std::streamsize)px.size() * 4);
        ++compared;
        size_t off = 0;
        int worst = 0;
        if (w != c.capturedW || h != c.capturedH || px.size() != c.captured.size()) off = px.size() + 1;
        else
            for (size_t k = 0; k < px.size(); ++k)
                if (px[k] != c.captured[k]) {
                    ++off;
                    for (int s = 0; s < 32; s += 8) worst = std::max(worst, std::abs((int)((px[k] >> s) & 255) - (int)((c.captured[k] >> s) & 255)));
                }
        if (off) {
            ++differ;
            std::ostringstream m;
            m << name << ": " << off << " pixels off, worst " << worst << "\n";
            report += m.str();
        }
    }
    // (what the list has that was not drawn; recording, the list written)
    size_t finish()
    {
        if (captureOnly) return 0;
        if (record) {
            std::ofstream o(listFile, std::ios::binary);
            o << seen.dump(0) << "\n";
            return 0;
        }
        size_t gone = 0;
        for (const auto& [k, v] : listed.items())
            if (!seen.contains(k)) {
                ++gone;
                report += k + ": listed, not drawn\n";
            }
        return gone;
    }
    size_t written = 0, compared = 0, differ = 0, hashed = 0, unlisted = 0;
    std::string report;

private:
    static std::string hashOf(const Canvas& c)   // (FNV-1a over its size and pixels)
    {
        uint64_t h = 14695981039346656037ull;
        const auto add = [&](uint32_t v) {
            for (int s = 0; s < 32; s += 8) {
                h ^= (v >> s) & 255;
                h *= 1099511628211ull;
            }
        };
        add(c.capturedW);
        add(c.capturedH);
        for (const uint32_t p : c.captured) add(p);
        char b[20];
        std::snprintf(b, sizeof b, "%016llx", (unsigned long long)h);
        return b;
    }
    fs::path dir, listFile;
    bool record, captureOnly;
    json listed = json::object(), seen = json::object();
};

Canvas& canvas(unsigned w, unsigned h)
{
#if OOIDGET_UI_GL
    if (std::getenv("OOIDGET_GOLDEN_GPU")) {
        static offscreen::OffscreenWindow window(w, h);
        static Canvas windowCanvas;
        static bool ready = windowCanvas.initialise(&window);
        REQUIRE(ready);
        if (window.w != w || window.h != h) {
            window.w = w;
            window.h = h;
            windowCanvas.resize(w, h);
        }
        return windowCanvas;
    }
#endif
    static Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(w, h, 96);
        REQUIRE(ready);
    } else c.resizeOffscreen(w, h);
    return c;
}

// one frame drawn, captured when asked
void frame(Canvas& c, OoidgetHost& h, const json& def, Rect area, const OoidgetHost::Resolve& r, float zoom, bool capture)
{
    for (int tries = 0; tries < 3; ++tries) {
        c.captureNext = capture;
        c.begin();
        c.fill({ 0, 0, area.w + area.x * 2, area.h + area.y * 2 }, 0x151418, 1);
        h.draw(c, def, area, r, zoom);
        if (c.end()) return;
    }
    FAIL("frame failed");
}
// drawn until its motions rest (a caret's blink never does: as far as the bound), then its last frames held - the first
// made anew, then kept, then kept again
void settled(Golden& g, const std::string& name, Canvas& c, OoidgetHost& h, const json& def, Rect area, const OoidgetHost::Resolve& r, float zoom)
{
    for (int k = 0; k < 40; ++k) {
        frame(c, h, def, area, r, zoom, false);
        if (!h.animating()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
    for (int k = 0; k < 3; ++k) {
        frame(c, h, def, area, r, zoom, true);
        g.hold(name + "." + std::to_string(k), c);
    }
}
void walk(Golden& g, const std::string& name, const json& def, unsigned W, unsigned H, const OoidgetHost::Resolve& r, const json& tokens, bool fill)
{
    Canvas& c = canvas(W, H);
    OoidgetHost h;
    h.caretBlinkMs = 1000000;
    h.fillArea = fill;
    h.tokens = tokens;
    const Rect area{ 0, 0, (float)W, (float)H };
    const float mx = W * .5f, my = H * .5f;
    settled(g, name + ".rest", c, h, def, area, r, 0);
    h.mouseMove(mx, my);
    settled(g, name + ".hover", c, h, def, area, r, 0);
    h.mouseDown(mx, my);
    settled(g, name + ".down", c, h, def, area, r, 0);
    h.mouseUp(mx, my);
    settled(g, name + ".up", c, h, def, area, r, 0);
}
// a WinUI component at rest in a state, as a look draws it: light and dark, at 1x and 2x (its box w x h, 8 round it)
void themed(Golden& g, const std::string& name, const json& def, const json& state, unsigned w, unsigned h)
{
    for (const bool dark : { false, true })
        for (const float zoom : { 1.f, 2.f }) {
            json d = def;
            for (const auto& [k, v] : state.items()) d["state"][k] = v;
            d["state"]["dark"] = dark;
            d["size"] = { w, h };
            const unsigned W = (unsigned)((w + 16) * zoom), H = (unsigned)((h + 16) * zoom);
            Canvas& c = canvas(W, H);
            OoidgetHost host;
            host.caretBlinkMs = 1000000;
            settled(g, name + (dark ? ".dark" : ".light") + (zoom > 1 ? ".2x" : ".1x"), c, host, d, { 0, 0, (float)W, (float)H }, kit::resolver(), zoom);
        }
}
json loadDir(const fs::path& d, json into = json::object())
{
    for (const auto& e : fs::directory_iterator(d))
        if (e.path().extension() == ".json") {
            std::ifstream i(e.path());
            into[e.path().stem().string()] = json::parse(i);
        }
    return into;
}
}

// frame times on a busy component, Release: OOIDGET_BENCH_UI=<a components folder, the editor's ui> ooidget_ui_kit_tests [.bench]
// median ms of draw() alone, not the GPU's work. Timings are noisy: compare medians of several runs.
TEST_CASE("bench: frame times", "[.bench]")
{
    const auto median = [](std::vector<double> v) {
        std::sort(v.begin(), v.end());
        return v[v.size() / 2];
    };
    json benchStyles = json::object();
    const auto run = [&](const char* name, const json& def, unsigned W, unsigned H, const OoidgetHost::Resolve& r, const json& tokens, const std::function<void(OoidgetHost&, int)>& step) {
        Canvas& c = canvas(W, H);
        OoidgetHost h;
        h.fillArea = true;
        h.tokens = tokens;
        h.styles = benchStyles;
        h.caretBlinkMs = 1000000;
        const Rect area{ 0, 0, (float)W, (float)H };
        for (int k = 0; k < 20; ++k) {
            c.begin();
            h.draw(c, def, area, r);
            c.end();
        }
        std::vector<double> ms;
        for (int k = 0; k < 200; ++k) {
            step(h, k);
            c.begin();
            const auto t0 = std::chrono::steady_clock::now();
            h.draw(c, def, area, r);
            ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            c.end();
        }
        std::printf("bench %-16s median %.3f ms\n", name, median(ms));
    };
    // (a knob turning: a few layers change, its bezel and scale do not)
    const json knob = json::parse(R"J({ "size": [120, 120], "state": { "v": 0 }, "layers": [
      { "shape": "ellipse", "effects": [ { "type": "dropShadow", "blur": 12, "y": 4, "color": "#000000", "opacity": 0.5 }, { "type": "fill", "linear": { "angle": 160, "stops": [ [0, "#505058"], [1, "#202024"] ] } }, { "type": "stroke", "width": 1, "color": "#000000" } ] },
      { "shape": "ellipse", "box": [14, 14, 92, 92], "edge": "(t, a) => 1.5 * Math.sin(a * 24)", "effects": [ { "type": "fill", "conic": { "from": 0, "fn": "(u) => Math.abs(Math.sin(u * 12.566))", "colors": [ "#303034", "#a0a0a8" ] } } ] },
      { "svgExpr": "'<path d=\"M 60 60 L ' + (60 + 50 * Math.cos(s.v * 6.283)) + ' ' + (60 + 50 * Math.sin(s.v * 6.283)) + '\" stroke=\"#fff\" stroke-width=\"3\"/>'" },
      { "shape": "rect", "box": [56, 16, 8, 28], "radius": 3, "rotate": "s.v * 360", "effects": [ { "type": "fill", "color": "#e0e0e0" } ] },
      { "text": "(s.v * 100).toFixed(1)", "box": [0, 50, 120, 20], "size": 14, "align": "center", "color": "#ffffff" } ] })J");
    run("knob", knob, 200, 200, {}, json::object(), [](OoidgetHost& h, int k) { h.state["v"] = k * .005; });
    // (the big panel: the whole tonal gallery, the pointer moving over it)
    const fs::path tonal = fs::path(OOIDGET_KIT_FONT).parent_path().parent_path() / "tonal";
    const auto comps = resolveComponents(loadDir(tonal / "gallery", loadDir(tonal / "components")));
    std::ifstream tf(tonal / "tonal.tokens.json");
    const json tfile = json::parse(tf);
    std::vector<std::string> sets;
    for (const auto& [k, v] : tfile.items())
        if (k[0] != '$') sets.push_back(k);
    const json tokens = resolveTokens(tfile, sets).values;
    const OoidgetHost::Resolve tr = [&](const std::string& n) -> const json* {
        const auto it = comps.components.find(n);
        return it == comps.components.end() ? nullptr : &(*it)["widget"];
    };
    run("big_panel", comps.components["tonal_gallery"]["widget"], 1200, 900, tr, tokens, [](OoidgetHost& h, int k) { h.mouseMove((float)(k * 5 % 1200), (float)(k * 3 % 900)); });
    // (layout alone: the tree built headless, nothing drawn, the area changing every pass so no subtree is kept)
    const auto layoutPass = [&](const char* name, const json& def, const OoidgetHost::Resolve& r, const json& toks) {
        ooidget::Core core;
        core.fillArea = true;
        core.tokens = toks;
        std::vector<double> ms;
        for (int k = 0; k < 200; ++k) {
            const auto t0 = std::chrono::steady_clock::now();
            core.layoutAt(def, { 0, 0, 1200.f - (k % 40), 900.f - (k % 30) }, r, 0, 1, k * 16.0);
            ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        std::printf("bench layout %-16s median %.3f ms\n", name, median(ms));
    };
    layoutPass("tonal_gallery", comps.components["tonal_gallery"]["widget"], tr, tokens);
    // (a big panel: 40 rows of 12 parts, some growing, some held)
    json cell = { { "size", json::array({ 40, 20 }) }, { "layers", json::array() } };
    json rowDef = { { "size", json::array({ 800, 20 }) }, { "layout", { { "dir", "row" }, { "gap", 2 }, { "pad", json::array({ 1, 2, 1, 2 }) } } }, { "children", json::array() } };
    for (int k = 0; k < 12; ++k) {
        json e = { { "use", "cell" } };
        if (k % 3 == 0) e["flex"] = 1;
        if (k % 4 == 0) e["max"] = 90;
        rowDef["children"].push_back(e);
    }
    json panel = { { "size", json::array({ 1200, 900 }) }, { "layout", { { "dir", "column" }, { "gap", 1 } } }, { "children", json::array() } };
    for (int k = 0; k < 40; ++k) panel["children"].push_back({ { "use", "row" }, { "flex", 1 } });
    const OoidgetHost::Resolve pr = [&](const std::string& n) -> const json* { return n == "cell" ? &cell : n == "row" ? &rowDef : nullptr; };
    layoutPass("panel_40x12", panel, pr, json::object());
    // (the editor's header, from its own components)
    if (const char* ui = std::getenv("OOIDGET_BENCH_UI")) {
        json all = json::object();
        for (const auto& e : fs::recursive_directory_iterator(ui))
            if (e.path().extension() == ".json") {
                std::ifstream i(e.path());
                const json j = json::parse(i, nullptr, false);
                if (j.is_object() && j.contains("widget")) all[e.path().stem().string()] = j;
            }
        const auto editor = resolveComponents(all);
        const OoidgetHost::Resolve sr = [&](const std::string& n) -> const json* {
            const auto it = editor.components.find(n);
            return it == editor.components.end() ? nullptr : &(*it)["widget"];
        };
        std::ifstream st(fs::path(ui) / "styles.json"), to(fs::path(ui) / "tokens.json");
        benchStyles = json::parse(st);
        const json tok = json::parse(to);
        std::vector<std::string> tsets;
        for (const auto& [k, v] : tok.items())
            if (k[0] != '$') tsets.push_back(k);
        if (editor.components.contains("editor_header"))
            run("editor_header", editor.components["editor_header"]["widget"], 1400, 60, sr, resolveTokens(tok, tsets).values, [](OoidgetHost& h, int k) { h.mouseMove((float)(k * 7 % 1400), 20); });
    }
    canvas(320, 240);
}

TEST_CASE("golden: every layer kind and the kits, byte for byte", "[.golden]")
{
    const char* at = std::getenv("OOIDGET_GOLDEN");
    Golden g{ at ? fs::path(at) : fs::path(), fs::path(OOIDGET_KIT_FONT).parent_path().parent_path().parent_path() / "tests" / "golden.hashes.json" };
    const json kinds = json::parse(kKinds), badge = json::parse(kBadge), row = json::parse(kRow);
    const OoidgetHost::Resolve resolve = [&](const std::string& n) -> const json* { return n == "badge" ? &badge : n == "row" ? &row : nullptr; };
    const json styles = { { "flat", { { "radius", 5 }, { "effects", json::array({ { { "type", "fill" }, { "color", "#708090" } } }) } } } };
    for (const bool retain : { true, false })
        for (const float zoom : { 0.f, 1.5f }) {
            const std::string name = std::string("kinds.") + (retain ? "kept" : "live") + (zoom > 0 ? ".z" : ".fit");
            Canvas& c = canvas(760, 520);
            OoidgetHost h;
            h.retain = retain;
            h.caretBlinkMs = 1000000;
            h.styles = styles;
            h.asset = [](const std::string& n) -> const std::vector<unsigned char>* { return n == "dot.png" ? &kDot : nullptr; };
            h.drawPrimitive = [](Canvas& cv, const json&, Rect r, const json& s) {
                cv.fill(r, 0x304030, 1);
                cv.fill({ r.x, r.y, r.w * s.value("v", 0.f), r.h }, 0x90e090, 1);
            };
            h.drawUse = [](Canvas& cv, const std::string&, Rect r, const json&) { cv.outline(r, 0xe09090, 2); };
            const Rect area{ 0, 0, 760, 520 };
            const float z = zoom > 0 ? zoom : std::min(760.f / 420, 520.f / 300) * .9f;
            const float x0 = zoom > 0 ? std::round((760 - 420 * z) / 2) : (760 - 420 * z) / 2, y0 = zoom > 0 ? std::round((520 - 300 * z) / 2) : (520 - 300 * z) / 2;
            const auto P = [&](float x, float y) { return std::pair{ x0 + x * z, y0 + y * z }; };
            settled(g, name + ".rest", c, h, kinds, area, resolve, zoom);
            auto [mx, my] = P(40, 30);
            h.mouseMove(mx, my);
            settled(g, name + ".hover", c, h, kinds, area, resolve, zoom);
            // (dragged: each step a changing frame, what its unchanged layers keep and what they do not)
            h.mouseDown(mx, my);
            for (int k = 1; k <= 3; ++k) {
                h.mouseMove(mx + k * 12, my);
                frame(c, h, kinds, area, resolve, zoom, true);
                g.hold(name + ".drag" + std::to_string(k), c);
            }
            h.mouseUp(mx + 36, my);
            settled(g, name + ".dropped", c, h, kinds, area, resolve, zoom);
            // (a text being edited, its caret placed, then a selection)
            auto [ex, ey] = P(250, 124);
            h.mouseDown(ex, ey);
            h.mouseUp(ex, ey);
            settled(g, name + ".editing", c, h, kinds, area, resolve, zoom);
            h.key('A', false, true);
            settled(g, name + ".selected", c, h, kinds, area, resolve, zoom);
            h.character(L'x');
            settled(g, name + ".typed", c, h, kinds, area, resolve, zoom);
            h.key(0x0D, false, false);
            settled(g, name + ".committed", c, h, kinds, area, resolve, zoom);
            // (a click off the rest: the state's "open" flipped, its overlay gone)
            auto [cx, cy] = P(200, 280);
            h.mouseDown(cx, cy);
            h.mouseUp(cx, cy);
            settled(g, name + ".closed", c, h, kinds, area, resolve, zoom);
        }
    for (const auto& [kitName, kit] : { std::pair{ "kit.", &kit::bundle() }, std::pair{ "winui.", &kit::winui() }, std::pair{ "macos.", &kit::macos() } })
        for (const auto& [n, comp] : (*kit)["components"].items()) {
            const json& w = comp["widget"];
            const auto sz = w.value("size", json::array({ 100, 40 }));
            walk(g, kitName + n, w, std::clamp(sz[0].get<unsigned>() + 40, 80u, 900u), std::clamp(sz[1].get<unsigned>() + 40, 60u, 600u), kit::resolver(), json::object(), true);
        }
    // (the WinUI kit as a look draws it: each component at rest in its default state, then what a host drives - its
    // states, a look's accent - and the keyboard's focus on the field, the title bar and the column header)
    for (const auto& [n, comp] : kit::winui()["components"].items()) {
        const auto sz = comp["widget"].value("size", json::array({ 100, 40 }));
        themed(g, "winui." + n, comp["widget"], json::object(), std::min(sz[0].get<unsigned>(), 884u), std::min(sz[1].get<unsigned>(), 584u));
    }
    for (size_t i = 0; i < hostCases().size(); ++i) {
        const Case& k = hostCases()[i];
        const std::string name = "winui.case." + std::to_string(i) + "." + k.name;
        themed(g, name, *kit::widget(k.name), k.state, k.w, k.h);
        if (std::string(k.name) == "winui_field" || std::string(k.name) == "winui_titlebar" || std::string(k.name) == "winui_list_header") {
            json focused = k.state;
            focused["focused"] = true;
            themed(g, name + ".focus", *kit::widget(k.name), focused, k.w, k.h);
        }
    }
    // (the tonal gallery, its components as JSON, its tokens resolved)
    const fs::path tonal = fs::path(OOIDGET_KIT_FONT).parent_path().parent_path() / "tonal";
    const auto comps = resolveComponents(loadDir(tonal / "gallery", loadDir(tonal / "components")));
    std::ifstream tf(tonal / "tonal.tokens.json");
    const json tfile = json::parse(tf);
    std::vector<std::string> sets;
    for (const auto& [k, v] : tfile.items())
        if (k[0] != '$') sets.push_back(k);
    const json tokens = resolveTokens(tfile, sets).values;
    const OoidgetHost::Resolve tr = [&](const std::string& n) -> const json* {
        const auto it = comps.components.find(n);
        return it == comps.components.end() ? nullptr : &(*it)["widget"];
    };
    for (const auto& [n, comp] : comps.components.items())
        if (n.rfind("tonal_gallery", 0) == 0 && comp.contains("widget")) {
            const auto sz = comp["widget"].value("size", json::array({ 800, 600 }));
            walk(g, n, comp["widget"], std::min(sz[0].get<unsigned>(), 1200u), std::min(sz[1].get<unsigned>(), 900u), tr, tokens, true);
        }
    canvas(320, 240);
    INFO(g.report);
    const size_t gone = g.finish();
    std::printf("golden: %zu hashed, %zu not listed, %zu listed and not drawn; images: %zu written, %zu compared; %zu differ\n%s", g.hashed, g.unlisted, gone, g.written, g.compared, g.differ,
                g.report.c_str());
    INFO(g.report);
    CHECK(g.differ == 0);
    CHECK(g.unlisted == 0);
    CHECK(gone == 0);
    CHECK(g.hashed > 0);
}
