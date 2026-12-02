// The chrome kit (kit/Kit.h): its components drawn through OoidgetHost against Chrome.cpp's and Widgets.cpp's
// immediate-mode drawing of the same thing - every pixel compared, offscreen at 100% - and what the host is told: the
// caption buttons' window commands, the drag regions' hit codes, a button's cmd, a menu's pick.
// KIT_SHOTS=<dir>: each case's pair written there (name.kit.bgra / name.core.bgra: w, h as uint32, then BGRA rows).
#include <catch2/catch_test_macros.hpp>
#include "BenchPage.h"
#include "Kit.h"
#include "Chrome.h"
#include "Widgets.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

using namespace ooidget_ui;
using json = nlohmann::json;

namespace {
constexpr uint32_t kBody = 0x151418;
struct Shot {
    std::vector<uint32_t> px;
    unsigned w = 0, h = 0;
};

Canvas& canvas(unsigned w, unsigned h)
{
    static Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(w, h, 96);
        REQUIRE(ready);
    } else c.resizeOffscreen(w, h);
    return c;
}
Shot shoot(unsigned w, unsigned h, const std::function<void(Canvas&)>& draw)
{
    Canvas& c = canvas(w, h);
    for (int tries = 0; tries < 3; ++tries) {   // (a frame the device failed to finish, drawn again - said)
        c.captureNext = true;
        c.begin();
        c.fill({ 0, 0, (float)w, (float)h }, kBody, 1);
        draw(c);
        if (c.end()) break;
        std::printf("frame failed (0x%08lx), drawn again\n", (unsigned long)c.lastError);
    }
    return { c.captured, c.capturedW, c.capturedH };
}
json lastCase;   // (the last kit shot's case - written beside its pixels: kit/webparity.mjs draws the same on the web)
// a kit component drawn into w x h: its state patched, the pointer at (px, py) when given (drawn twice: laid out, then hovered)
Shot kitShot(const std::string& name, unsigned w, unsigned h, const json& state = json::object(), float px = -1, float py = -1)
{
    lastCase = { { "component", name }, { "w", w }, { "h", h }, { "state", state }, { "px", px }, { "py", py } };
    json def = *kit::widget(name);
    for (auto& [k, v] : state.items()) def["state"][k] = v;
    OoidgetHost host;
    host.fillArea = true;
    host.retain = false;
    host.clearText = false;   // (its text grey, as the immediate-mode drawing it is held to keeps it - the layout compared, not the antialiasing)
    const auto resolve = kit::resolver();
    shoot(w, h, [&](Canvas& c) { host.draw(c, def, { 0, 0, (float)w, (float)h }, resolve); });
    if (px >= 0) host.mouseMove(px, py);
    return shoot(w, h, [&](Canvas& c) { host.draw(c, def, { 0, 0, (float)w, (float)h }, resolve); });
}
// the share of pixels more than 24 apart in a channel; worst: the largest difference
// (text: tolerant - off by over 40 from every pixel within one, both ways - a glyph's edges a subpixel apart are not off)
struct Diff {
    double apart = 0, tolerant = 0;
    int worst = 0;
};
int channelDiff(uint32_t p, uint32_t q)
{
    int m = 0;
    for (int sh = 0; sh < 24; sh += 8) m = std::max(m, std::abs((int)((p >> sh) & 255) - (int)((q >> sh) & 255)));
    return m;
}
// p's pixel at (x, y) against the nearest of q's within one: the smallest channelDiff (the shots the same size)
int nearestDiff(const Shot& p, const Shot& q, int x, int y)
{
    const int W = (int)p.w, H = (int)p.h;
    int best = 1 << 20;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
            const int xx = x + dx, yy = y + dy;
            if (xx >= 0 && yy >= 0 && xx < W && yy < H) best = std::min(best, channelDiff(p.px[(size_t)y * W + x], q.px[(size_t)yy * W + xx]));
        }
    return best;
}
// KIT_SHOTS=<dir>: the pair written there (name.kit.bgra, name.core.bgra), and the kit shot's case (name.case.json)
void writePair(const Shot& a, const Shot& b, const char* name)
{
    if (const char* dir = std::getenv("KIT_SHOTS"))
        for (auto [s, tag] : { std::pair{ &a, "kit" }, std::pair{ &b, "core" } }) {
            char path[512];
            std::snprintf(path, sizeof path, "%s/%s.%s.bgra", dir, name, tag);
            if (FILE* f = std::fopen(path, "wb")) {
                std::fwrite(&s->w, 4, 1, f);
                std::fwrite(&s->h, 4, 1, f);
                std::fwrite(s->px.data(), 4, s->px.size(), f);
                std::fclose(f);
            }
        }
    if (const char* dir = std::getenv("KIT_SHOTS")) {
        char path[512];
        std::snprintf(path, sizeof path, "%s/%s.case.json", dir, name);
        if (FILE* f = std::fopen(path, "wb")) {
            const std::string t = lastCase.dump();
            std::fwrite(t.data(), 1, t.size(), f);
            std::fclose(f);
        }
    }
}
Diff compare(const Shot& a, const Shot& b, const char* name)
{
    REQUIRE(a.w == b.w);
    REQUIRE(a.h == b.h);
    Diff d;
    size_t off = 0, tol = 0;
    const int W = (int)a.w, H = (int)a.h;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const int m = channelDiff(a.px[(size_t)y * W + x], b.px[(size_t)y * W + x]);
            if (m > 24) ++off;
            d.worst = std::max(d.worst, m);
            if (m > 40 && nearestDiff(a, b, x, y) > 40 && nearestDiff(b, a, x, y) > 40) ++tol;
        }
    d.apart = (double)off / a.px.size();
    d.tolerant = (double)tol / a.px.size();
    writePair(a, b, name);
    std::printf("%-24s apart %.4f%%  tolerant %.4f%%  worst %d\n", name, d.apart * 100, d.tolerant * 100, d.worst);
    return d;
}
// pixel for pixel: shapes exact to within antialiasing; text within a pixel (a run drawn from a box against one from a baseline)
constexpr double kShapes = 0.002, kText = 0.002;   // (kText: of the tolerant measure)
struct Accent {
    uint32_t was = theme::accent;
    Accent() { theme::accent = 0xece8f4; }
    ~Accent() { theme::accent = was; }
};   // (no amber: the kit's ink)
}

TEST_CASE("kit: the bundle's components are there, each a widget", "[kit]")
{
    for (const char* n : { "chrome_window", "chrome_header", "chrome_separator", "chrome_hatch", "kit_button", "kit_stepper", "kit_menu", "chrome_status" }) {
        INFO(n);
        REQUIRE(kit::widget(n));
        CHECK(kit::widget(n)->contains("layers"));
    }
    CHECK(kit::widget("chess_board") == nullptr);
}

TEST_CASE("kit: the header as Chrome.cpp draws it", "[kit][pixels]")
{
    Accent accent;
    struct Case {
        const char* name;
        bool zoomed, canMax;
        float px, py;
    };
    for (const Case k : { Case{ "header", false, true, -1, -1 }, Case{ "header_close", false, true, 620, 20 }, Case{ "header_min", false, true, 520, 30 }, Case{ "header_zoomed", true, true, -1, -1 },
                          Case{ "header_fixed", false, false, 600, 10 } }) {
        const Shot a = kitShot("chrome_header", 640, 48, { { "zoomed", k.zoomed }, { "canMaximise", k.canMax }, { "edge", false } }, k.px, k.py);
        const Shot b = shoot(640, 48, [&](Canvas& c) {
            chrome::header(c, 640);
            chrome::captionButtons(c, 640, 1, k.zoomed, k.px, k.py, theme::text, k.canMax);
        });
        CHECK(compare(a, b, k.name).apart <= kShapes);
    }
}

TEST_CASE("chrome: caption buttons as tall as the app's header - a height, the chrome's by default", "[kit]")
{
    const auto at = [](float height, float px, float py) {
        chrome::Caption cap;
        const Shot s =
            shoot(640, 64, [&](Canvas& c) { cap = height > 0 ? chrome::captionButtons(c, 640, 1, false, px, py, theme::text, true, height) : chrome::captionButtons(c, 640, 1, false, px, py); });
        return std::make_pair(cap, s);
    };
    CHECK(at(0, -1, -1).first.close.h == chrome::kHeader);
    const auto [cap, s] = at(36, 620, 20);   // (an app's 36-high header, close hovered)
    CHECK(cap.minimise.h == 36);
    CHECK(cap.maximise.h == 36);
    CHECK(cap.close.h == 36);
    CHECK(cap.close.y == 0);
    CHECK(cap.close.x + cap.close.w == 640);
    CHECK((s.px[35 * 640 + 620] & 0xffffff) != kBody);   // (its hover face to the header's foot, not past it)
    CHECK((s.px[37 * 640 + 620] & 0xffffff) == kBody);
}

TEST_CASE("kit: separator and hatched spacer", "[kit][pixels]")
{
    CHECK(compare(kitShot("chrome_separator", 8, 48), shoot(8, 48, [](Canvas& c) { chrome::separator(c, 4, 24); }), "separator").apart <= kShapes);
    CHECK(compare(kitShot("chrome_hatch", 160, 48), shoot(160, 48, [](Canvas& c) { chrome::hatchSpacer(c, { 0, 0, 160, 48 }); }), "hatch").apart <= kShapes);
}

TEST_CASE("kit: buttons - flat, raised under the pointer, a dialog's, a primary one", "[kit][pixels]")
{
    Accent accent;
    const char* x = "M18 6 6 18M6 6l12 12";
    auto core = [&](ButtonLook look, const wchar_t* icon, const wchar_t* label) {
        return shoot(36, 32, [&](Canvas& c) {
            const Rect r{ 0, 0, 36, 32 };
            buttonFace(c, r, look);
            if (icon) c.icon(chrome::iconBox(r, chrome::iconSize(r), 1), icon, buttonInk(look));
            if (label) c.text(r, label, 12, buttonInk(look), false, true);
        });
    };
    ButtonLook flat;
    CHECK(compare(kitShot("kit_button", 36, 32, { { "icon", x } }), core(flat, L"x", nullptr), "button_flat").apart <= kShapes);
    ButtonLook hot;
    hot.hover = true;
    CHECK(compare(kitShot("kit_button", 36, 32, { { "icon", x } }, 18, 16), core(hot, L"x", nullptr), "button_hover").apart <= kShapes);
    ButtonLook on;
    on.hover = true;
    on.active = true;
    CHECK(compare(kitShot("kit_button", 36, 32, { { "icon", x }, { "active", true }, { "accent", "#ece8f4" } }, 18, 16), core(on, L"x", nullptr), "button_on").apart <= kShapes);
    ButtonLook off;
    off.enabled = false;
    CHECK(compare(kitShot("kit_button", 36, 32, { { "icon", x }, { "enabled", false } }), core(off, L"x", nullptr), "button_disabled").apart <= kShapes);
    ButtonLook dlg;
    dlg.dialog = true;
    CHECK(compare(kitShot("kit_button", 36, 32, { { "label", "No" }, { "dialog", true } }), core(dlg, nullptr, L"No"), "button_dialog").tolerant <= kText);
    ButtonLook pri;
    pri.primary = true;
    CHECK(compare(kitShot("kit_button", 36, 32, { { "label", "OK" }, { "primary", true } }), core(pri, nullptr, L"OK"), "button_primary").tolerant <= kText);
}

TEST_CASE("kit: the stepper", "[kit][pixels]")
{
    CHECK(compare(kitShot("kit_stepper", 160, 24, { { "name", "Init" } }), shoot(160, 24, [](Canvas& c) { stepper(c, { 0, 0, 160, 24 }, L"Init", StepperPart::None); }), "stepper").tolerant <= kText);
    CHECK(compare(kitShot("kit_stepper", 160, 24, { { "name", "Init" } }, 10, 12), shoot(160, 24, [](Canvas& c) { stepper(c, { 0, 0, 160, 24 }, L"Init", StepperPart::Prev); }), "stepper_prev")
              .tolerant <= kText);
    CHECK(compare(kitShot("kit_stepper", 160, 24, { { "name", "Init" } }, 80, 12), shoot(160, 24, [](Canvas& c) { stepper(c, { 0, 0, 160, 24 }, L"Init", StepperPart::Name); }), "stepper_name")
              .tolerant <= kText);
}

TEST_CASE("kit: a menu's column", "[kit][pixels]")
{
    Accent accent;
    const json items = json::array({ { { "label", "Cut" }, { "id", 1 } },
                                     { { "label", "Copy" }, { "id", 2 } },
                                     { { "separator", true } },
                                     { { "label", "Paste" }, { "id", 3 }, { "enabled", false } },
                                     { { "label", "Recent" }, { "items", json::array() } } });
    const Rect box = kit::menuBox(16, 16, 150, items);
    MenuItem root;
    for (const auto& m : items) {
        MenuItem k;
        const std::string label = m.value("label", std::string());
        k.label = std::wstring(label.begin(), label.end());
        k.id = m.value("id", -1);
        k.separator = m.value("separator", false);
        k.enabled = m.value("enabled", true);
        if (m.contains("items")) k.children.push_back(MenuItem{ L"x", 9 });
        root.children.push_back(k);
    }
    auto core = [&](float px, float py) {
        return shoot((unsigned)box.w, (unsigned)box.h, [&](Canvas& c) {
            Menu menu;
            menu.searchable = false;
            menu.open(root, { 16, 0, 40, 14 }, { 0, 0, 2000, 2000 }, 2);
            if (px >= 0) menu.move(px, py);
            menu.draw(c);
        });
    };
    CHECK(compare(kitShot("kit_menu", (unsigned)box.w, (unsigned)box.h, { { "items", items }, { "current", 2 }, { "accent", "#ece8f4" } }), core(-1, -1), "menu").tolerant <= kText);
    CHECK(compare(kitShot("kit_menu", (unsigned)box.w, (unsigned)box.h, { { "items", items }, { "current", 2 }, { "accent", "#ece8f4" } }, 60, 34), core(60, 34), "menu_hot").tolerant <= kText);
}

TEST_CASE("kit: the status bar, its chip, the window's foot edge and grip", "[kit][pixels]")
{
    Accent accent;
    CHECK(compare(kitShot("chrome_status", 640, 30, { { "message", "Ready" }, { "load", 0.5 } }),
                  shoot(640, 30,
                        [](Canvas& c) {
                            const Rect s = chrome::statusBar(c, 640, 30, L"Ready");
                            chrome::cpuMeter(c, 640 - 12, s, .5f, 1);
                            chrome::windowEdge(c, 640, 30);
                        }),
                  "status")
              .tolerant <= kText);
    CHECK(compare(kitShot("chrome_status", 640, 30, { { "message", "Saved" }, { "hint", true }, { "edge", false } }), shoot(640, 30, [](Canvas& c) { chrome::statusBar(c, 640, 30, L"Saved", true); }),
                  "status_hint")
              .tolerant <= kText);
    CHECK(compare(kitShot("chrome_status", 640, 30, { { "inset", true }, { "edge", false } }), shoot(640, 30, [](Canvas& c) { chrome::statusStrip(c, 640, 30, true); }), "status_inset").apart <=
          kShapes);
}

TEST_CASE("kit: what the host is told - window commands, drag regions, a button's cmd, a menu's pick", "[kit]")
{
    // a window: the header and a hatched spacer over it, a button, the status bar
    const json app = { { "app",
                         { { "widget",
                             { { "size", { 640, 400 } },
                               { "fit", true },
                               { "layers", json::array() },
                               { "children", json::array({ { { "use", "chrome_window" }, { "frame", { { "l", 0 }, { "t", 0 }, { "r", 0 }, { "b", 0 } } } },
                                                           { { "use", "chrome_header" }, { "frame", { { "l", 0 }, { "t", 0 }, { "r", 0 }, { "h", 48 } } } },
                                                           { { "use", "kit_button" }, { "x", 8 }, { "y", 8 }, { "props", { { "icon", "M5 12h14" }, { "cmd", "undo" } } } },
                                                           { { "use", "chrome_hatch" }, { "frame", { { "l", 60 }, { "t", 0 }, { "w", 200 }, { "h", 48 } } } },
                                                           { { "use", "chrome_status" }, { "frame", { { "l", 0 }, { "b", 0 }, { "r", 0 }, { "h", 30 } } } } }) } } } } } };
    OoidgetHost host;
    host.fillArea = true;
    std::vector<json> cmds;
    host.onCommand = [&](const json& c) { cmds.push_back(c); };
    host.layout(app["app"]["widget"], { 0, 0, 640, 400 }, kit::resolver(&app));
    if (const char* dir = std::getenv("KIT_SHOTS")) {   // (the window as composed: a picture to look at, nothing compared)
        const Shot s = shoot(640, 400, [&](Canvas& c) { host.draw(c, app["app"]["widget"], { 0, 0, 640, 400 }, kit::resolver(&app)); });
        char path[512];
        std::snprintf(path, sizeof path, "%s/window.kit.bgra", dir);
        if (FILE* f = std::fopen(path, "wb")) {
            std::fwrite(&s.w, 4, 1, f);
            std::fwrite(&s.h, 4, 1, f);
            std::fwrite(s.px.data(), 4, s.px.size(), f);
            std::fclose(f);
        }
    }
    CHECK(kit::hitTest(host, 120, 20, 640, 400, false) == HTCAPTION);   // (the hatched spacer)
    CHECK(kit::hitTest(host, 400, 20, 640, 400, false) == HTCAPTION);   // (the header's own room)
    CHECK(kit::hitTest(host, 18, 24, 640, 400, false) == HTCLIENT);   // (the button)
    CHECK(kit::hitTest(host, 620, 20, 640, 400, false) == HTCLIENT);   // (close)
#if defined(_WIN32) || defined(__linux__)   // (macOS: the system resizes a window from its edges - none of them the app's to report)
    CHECK(kit::hitTest(host, 635, 395, 640, 400, false) == HTBOTTOMRIGHT);
    CHECK(kit::hitTest(host, 2, 200, 640, 400, false) == HTLEFT);
#else
    CHECK(kit::hitTest(host, 635, 395, 640, 400, false) == HTCLIENT);
    CHECK(kit::hitTest(host, 2, 200, 640, 400, false) == HTCLIENT);
#endif
    CHECK(kit::hitTest(host, 2, 200, 640, 400, true) == HTCLIENT);   // (maximised: no edges)
    auto click = [&](float x, float y) {
        cmds.clear();
        host.mouseMove(x, y);
        host.mouseDown(x, y);
        host.mouseUp(x, y);
        return cmds.empty() ? json() : cmds.back();
    };
    CHECK(kit::windowCommand(click(620, 20)) == kit::WindowCommand::Close);
    CHECK(kit::windowCommand(click(574, 20)) == kit::WindowCommand::Maximise);
    CHECK(kit::windowCommand(click(528, 20)) == kit::WindowCommand::Minimise);
    CHECK_FALSE(kit::fullScreenAsked(click(574, 20)));   // (Windows' maximise: zoomed)
    CHECK(kit::fullScreenAsked({ { "method", "window.maximise" }, { "params", { { "fullScreen", true } } } }));   // (the green button's)
    CHECK_FALSE(kit::fullScreenAsked({ { "method", "window.close" }, { "params", { { "fullScreen", true } } } }));
    const json b = click(20, 24);
    CHECK(b.value("method", "") == "button");
    CHECK(b["params"].value("cmd", "") == "undo");
    CHECK(kit::windowCommand(b) == kit::WindowCommand::None);

    const json items = json::array({ { { "label", "Cut" }, { "id", 1 } }, { { "separator", true } }, { { "label", "Paste" }, { "id", 3 } } });
    json menu = *kit::widget("kit_menu");
    menu["state"]["items"] = items;
    const Rect box = kit::menuBox(16, 16, 150, items);
    OoidgetHost mh;
    mh.fillArea = true;
    json picked;
    mh.onCommand = [&](const json& c) { picked = c; };
    mh.layout(menu, { 0, 0, box.w, box.h }, kit::resolver());
    mh.mouseMove(60, 16 + 7 + 22 + 11 + 5);
    mh.mouseDown(60, 16 + 7 + 22 + 11 + 5);
    mh.mouseUp(60, 16 + 7 + 22 + 11 + 5);
    CHECK(picked.value("method", "") == "menu.pick");
    CHECK(picked["params"].value("id", 0) == 3);
}

// A whole page drawn natively (BenchPage.h), as a host draws its window: the core's frame and its painting on the Canvas,
// offscreen at 100%; its slots the host's, drawn as nothing. The median of the frames, in ms.
TEST_CASE("what a page's frame costs drawn: the core's draw on the Canvas and the frame's end", "[.bench]")
{
    const auto page = bench::loadPage();
    REQUIRE(page);
    const auto resolve = page->resolve();
    OoidgetHost host;
    host.tokens = page->tokens;
    host.fillArea = true;
    size_t slots = 0;
    host.drawSlot = [&](Canvas&, const std::string&, Rect) { return ++slots > 0; };
    const unsigned W = (unsigned)page->area.w, H = (unsigned)page->area.h;
    Canvas& c = canvas(W, H);
    const auto one = [&] {
        c.begin();
        c.fill(page->area, kBody, 1);
        host.draw(c, page->root, page->area, resolve, 1);
        return c.end();
    };
    for (int i = 0; i < 5; ++i) one();   // (warmed: scripts, pictures, glyphs)
    std::printf("frame / draw (core and painting) / end\n");
    bench::runStillAndMoving(*page, host, [&](bool last) {
        const size_t slotsBefore = slots;
        const auto t0 = bench::Clock::now();
        c.begin();
        c.fill(page->area, kBody, 1);
        host.draw(c, page->root, page->area, resolve, 1);
        const auto t1 = bench::Clock::now();
        c.end();
        const auto t2 = bench::Clock::now();
        if (last) std::printf("  %zu slots drawn a frame; %zu pictures reused, %zu drawn\n", slots - slotsBefore, host.retainedHits, host.retainedDrawn);
        host.retainedHits = host.retainedDrawn = 0;
        return std::vector<double>{ bench::ms(t0, t2), bench::ms(t0, t1), bench::ms(t1, t2) };
    });
}
