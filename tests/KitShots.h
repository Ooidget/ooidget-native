#pragma once
// A kit's control drawn through OoidgetHost offscreen at 100%, over its window's colour (as on the web page: kit.html's
// stage takes the case's "page" colour), its pixels read back - shared by the WinUI and macOS kits' tests. KIT_SHOTS=<dir>:
// each case written (name.case.json, name.kit.bgra) for the parity tools. In an unnamed namespace on purpose: each test
// file keeps its own offscreen canvas, as it did before this was shared.
#include <catch2/catch_test_macros.hpp>
#include "Kit.h"
#include "Trace.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
struct Shot {
    std::vector<uint32_t> px;
    unsigned w = 0, h = 0;
    long long parts = 0;
    bool ended = true;
    uint32_t at(unsigned x, unsigned y) const { return px[(size_t)y * w + x] & 0xffffff; }
};

// Per-process test DPI, without touching the user's display settings.
float shotScale()
{
    static const float scale = [] {
        const char* value = std::getenv("KIT_SCALE");
        if (!value) return 1.f;
        char* end = nullptr;
        const float parsed = std::strtof(value, &end);
        REQUIRE(end != value);
        REQUIRE(*end == 0);
        REQUIRE((parsed == 1.f || parsed == 1.5f || parsed == 2.f));
        return parsed;
    }();
    return scale;
}

ooidget_ui::Canvas& canvas(unsigned w, unsigned h)
{
    w = (unsigned)std::lround(w * shotScale());
    h = (unsigned)std::lround(h * shotScale());
    static ooidget_ui::Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(w, h, 96 * shotScale());
        REQUIRE(ready);
    } else c.resizeOffscreen(w, h);
    return c;
}

// the window's colour a kit's controls sit on, light and dark
struct Page { uint32_t light, dark; };

// a case being drawn: its component's definition in the case's state, the host drawing it, the page's colour under it
struct ShotCase {
    const std::string& name;
    unsigned w, h;
    const nlohmann::json& state;
    uint32_t colour;
    nlohmann::json def;
    ooidget_ui::OoidgetHost host;
    ooidget_ui::OoidgetHost::Resolve resolve;
};

// one frame of the case, its pixels and its canvas calls read back
Shot drawFrame(ShotCase& k)
{
    using namespace ooidget_ui;
    Canvas& c = canvas(k.w, k.h);
    // (a frame the device failed to finish - a GPU busy elsewhere - drawn again, as a window draws its next; said, so a
    // device that keeps failing still shows)
    for (int tries = 0; tries < 3; ++tries) {
        c.captureNext = true;
        c.begin();
        c.fill({ 0, 0, (float)k.w, (float)k.h }, k.colour, 1);
        c.profiling = true;
        for (auto& n : c.profCalls) n = 0;   // (its canvas calls counted: a blank's drawing issued, or not)
        k.host.draw(c, k.def, { 0, 0, (float)k.w, (float)k.h }, k.resolve);
        if (c.end()) break;
        std::printf("%s: frame failed (0x%08lx), drawn again\n", k.name.c_str(), (unsigned long)c.lastError);
    }
    long long calls = 0;
    for (const long long n : c.profCalls) calls += n;
    return { c.captured, c.capturedW, c.capturedH, calls, c.lastError == 0 };
}
// a text field clicked, all of it selected - as a person selects it
void selectAll(ShotCase& k)
{
    k.host.mouseMove(k.w / 2.f, k.h / 2.f);
    k.host.mouseDown(k.w / 2.f, k.h / 2.f);
    k.host.mouseUp(k.w / 2.f, k.h / 2.f);
    k.host.caretBlinkMs = 100000;
    k.host.key('A', false, true);
}
// KIT_SHOTS=<dir>: the case written to it (tag.case.json) and its pixels (tag.kit.bgra)
void writeShot(ShotCase& k, const Shot& s, const std::string& tag, float px, float py)
{
    const char* dir = std::getenv("KIT_SHOTS");
    if (!dir) return;
    char css[8];
    std::snprintf(css, sizeof css, "#%06x", (unsigned)k.colour);
    nlohmann::json kase = { { "component", k.name }, { "w", k.w }, { "h", k.h }, { "state", k.state }, { "px", px }, { "py", py }, { "page", css } };
    if (shotScale() != 1.f) kase["scale"] = shotScale();
    if (k.state.contains("_fidelityCoordinate")) {
        kase["fidelityCoordinate"] = k.state["_fidelityCoordinate"];
        kase["state"].erase("_fidelityCoordinate");
    }
    char path[512];
    std::snprintf(path, sizeof path, "%s/%s.case.json", dir, tag.c_str());
    if (FILE* f = std::fopen(path, "wb")) {
        const std::string t = kase.dump();
        std::fwrite(t.data(), 1, t.size(), f);
        std::fclose(f);
    }
    if (k.state.contains("_fidelityCoordinate")) {
        std::snprintf(path, sizeof path, "%s/%s.kit-frame.json", dir, tag.c_str());
        FILE* file = std::fopen(path, "wb");
        REQUIRE(file);
        const std::string frame = ooidget::toJson(k.host.evaluate()).dump();
        REQUIRE(std::fwrite(frame.data(), 1, frame.size(), file) == frame.size());
        REQUIRE(std::fclose(file) == 0);
    }
    std::snprintf(path, sizeof path, "%s/%s.kit.bgra", dir, tag.c_str());
    if (FILE* f = std::fopen(path, "wb")) {
        std::fwrite(&s.w, 4, 1, f);
        std::fwrite(&s.h, 4, 1, f);
        std::fwrite(s.px.data(), 4, s.px.size(), f);
        std::fclose(f);
    }
}

// a case: the component in a state (and hovered at px, py when given), drawn over the page's colour; "selectAll" clicks
// into a text field and selects all of it first
Shot drawOn(Page page, const std::string& name, unsigned w, unsigned h, const nlohmann::json& state, const std::string& tag, float px = -1, float py = -1)
{
    using namespace ooidget_ui;
    const auto d = state.find("dark");
    const bool dark = d != state.end() && (*d == true || *d == "Dark");
    ShotCase k{ name, w, h, state, dark ? page.dark : page.light, *kit::widget(name), {}, {} };
    for (auto& [key, v] : state.items()) k.def["state"][key] = v;
    k.host.fillArea = true;
    k.host.retain = false;
    k.resolve = kit::resolver();
    Shot s;
    for (int pass = 0; pass < 2; ++pass) {
        s = drawFrame(k);
        if (pass == 0 && state.value("selectAll", false)) {
            selectAll(k);
            continue;
        }
        if (px < 0) break;
        k.host.mouseMove(px, py);
    }
    writeShot(k, s, tag, px, py);
    return s;
}
bool rgbNear(uint32_t p, uint32_t q, int tol = 3)
{
    for (int sh = 0; sh < 24; sh += 8)
        if (std::abs((int)((p >> sh) & 255) - (int)((q >> sh) & 255)) > tol) return false;
    return true;
}
size_t changed(const Shot& a, const Shot& b)
{
    size_t n = 0;
    for (size_t i = 0; i < a.px.size(); ++i) n += (a.px[i] & 0xffffff) != (b.px[i] & 0xffffff);
    return n;
}
}
