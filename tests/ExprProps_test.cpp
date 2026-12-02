// Any property computed (the spec's nameExpr), drawn natively: a fill's colour and a stroke's width from the state - by the
// compiled expressions and by the script alike (compiled off) - as tools/expr-props.test.mjs checks the web runtime.
#include <catch2/catch_test_macros.hpp>
#include "OoidgetHost.h"
#include "OoidgetExpr.h"
#include "Canvas.h"
#include "GlyphInk.h"
#include <filesystem>
#include "SvgSkia.h"
#include <cstdlib>

using namespace ooidget_ui;
using json = nlohmann::json;

TEST_CASE("2D occlusion proves opaque rectangular coverage and preserves compositing dependencies", "[ooidget][occlusion]")
{
    const auto rect = [](float x, float y, float w, float h, const char* colour) {
        ooidget::DrawNode n;
        n.rect = { x, y, w, h };
        ooidget::ShapeOp s;
        s.box = n.rect;
        s.outline = { x, y, x + w, y, x + w, y + h, x, y + h };
        s.effects = json::array({ { { "type", "fill" }, { "color", colour } } });
        ooidget::DrawOp op;
        op.layer = { { "shape", "rect" } };
        op.rect = n.rect;
        op.as = s;
        auto ops = std::make_shared<ooidget::DrawOps>();
        ops->push_back(op);
        n.body = std::make_shared<ooidget::DrawSegments>(ooidget::DrawSegments{ { false, false, 1, 0, 1, ops } });
        return n;
    };
    ooidget::Frame f;
    f.roots = { rect(20, 20, 40, 40, "#f00"), rect(10, 10, 80, 80, "#00f") };
    ooidget::OcclusionPlan plan;
    const auto before = ooidget::toJson(f);
    plan.build(f);
    CHECK(plan.hidden.count(&f.roots[0]) == 1);
    CHECK(ooidget::toJson(f) == before);
    f.roots[1].opacity = .5f;
    plan.build(f);
    CHECK(plan.hidden.empty());
    f.roots[1].opacity = 1;
    f.roots[1] = rect(10, 10, 80, 80, "#00f8");
    plan.build(f);
    CHECK(plan.hidden.empty());
    f.roots[1] = rect(10, 10, 80, 80, "#0000ffff");
    plan.build(f);
    CHECK(plan.hidden.count(&f.roots[0]) == 1);
    f.roots[1] = rect(10, 10, 30, 80, "#00f");
    f.roots.push_back(rect(34, 10, 56, 80, "#00f"));
    plan.build(f);
    CHECK(plan.hidden.count(&f.roots[0]) == 1);   // union of overlapping opaque interiors
    f.roots[2] = rect(44, 10, 46, 80, "#00f");
    plan.build(f);
    CHECK(plan.hidden.count(&f.roots[0]) == 0);   // gap, including antialiasing fringes
    f.roots = { rect(20, 20, 40, 40, "#f00"), rect(0, 0, 100, 100, "#0f0"), rect(10, 10, 80, 80, "#00f") };
    f.roots[1].blend = 1;
    plan.build(f);
    CHECK(plan.hidden.count(&f.roots[0]) == 0);
    f.roots.erase(f.roots.begin() + 1);
    auto ops = std::make_shared<ooidget::DrawOps>(*f.roots[1].body->front().ops);
    auto& shape = std::get<ooidget::ShapeOp>(ops->front().as);
    shape.outline = { 10, 10, 90, 90, 90, 10, 10, 90 };
    f.roots[1].body = std::make_shared<ooidget::DrawSegments>(ooidget::DrawSegments{ { false, false, 2, 0, 1, ops } });
    plan.build(f);
    CHECK(plan.hidden.empty());   // four corners alone do not prove a rectangle
    f.roots[1] = rect(10, 10, 80, 80, "#00f");
    f.roots[0].kids.push_back(rect(110, 20, 10, 10, "#fff"));
    plan.build(f);
    CHECK(plan.hidden.count(&f.roots[0]) == 0);   // overflow is part of the candidate's bounds
    auto hostOps = std::make_shared<ooidget::DrawOps>();
    ooidget::DrawOp host;
    host.as = ooidget::HostOp{};
    hostOps->push_back(host);
    f.roots[0].body = std::make_shared<ooidget::DrawSegments>(ooidget::DrawSegments{ { false, false, 3, 0, 1, hostOps } });
    f.roots[0].kids.clear();
    plan.build(f);
    CHECK(plan.hidden.empty());
}

// The occlusion scene: a focusable widget at back (its ticks counted by ArrowUp), a cover over it while s.covered
struct OcclusionScene {
    json back = { { "size", { 40, 40 } },
                  { "state", { { "ticks", 0 } } },
                  { "focusable", true },
                  { "interaction", "({key(s,k){if(k.key==='ArrowUp')return {ticks:s.ticks+1}}})" },
                  { "layers", json::array({ { { "shape", "rect" }, { "effects", json::array({ { { "type", "fill" }, { "color", "#ef5544" } } }) } } }) } };
    json cover = { { "size", { 80, 80 } }, { "layers", json::array({ { { "shape", "rect" }, { "effects", json::array({ { { "type", "fill" }, { "color", "#4466cc" } } }) } } }) } };
    json scene = { { "size", { 160, 100 } },
                   { "state", { { "covered", true }, { "ticks", 0 } } },
                   { "children", json::array({ { { "use", "back" }, { "frame", { { "l", 20.25 }, { "t", 20.25 }, { "w", 40 }, { "h", 40 } } }, { "bind", { { "ticks", "ticks" } } } },
                                               { { "use", "cover" }, { "when", "s.covered" }, { "frame", { { "l", 10 }, { "t", 10 }, { "w", 80 }, { "h", 80 } } } } }) } };
};

// twenty frames of the scene (front as its cover), uncovered for frames 14 to 16, with occlusion on or off
static std::vector<std::vector<uint32_t>> occlusionFrames(const OcclusionScene& s, bool enabled, bool retained, bool flattened, float dpi, const json& front)
{
    Canvas c;
    const float scale = dpi / 96;
    REQUIRE(c.initialiseOffscreen((unsigned)(160 * scale), (unsigned)(100 * scale), dpi));
    OoidgetHost host;
    host.fillArea = true;
    host.retain = retained;
    host.flatten = flattened;
    host.occlusion = enabled;
    const auto resolve = [&](const std::string& name) -> const json* { return name == "back" ? &s.back : name == "cover" ? &front : nullptr; };
    std::vector<std::vector<uint32_t>> frames;
    size_t skipped = 0;
    for (int frame = 0; frame < 20; ++frame) {
        if (frame) host.state["covered"] = frame < 14 || frame >= 17;
        c.captureNext = true;
        c.begin();
        c.fill({ 0, 0, 160, 100 }, 0x191919, 1);
        host.draw(c, s.scene, { 0, 0, 160, 100 }, resolve);
        REQUIRE(c.end());
        frames.push_back(c.captured);
        skipped += host.occludedNodes;
    }
    if (enabled && !flattened && front == s.cover) CHECK(skipped >= 10);
    return frames;
}
// The core's keyboard tree is unchanged even while a paint node is culled.
static void checkKeysWhileCulled(const OcclusionScene& s, Canvas& c)
{
    OoidgetHost input;
    input.fillArea = true;
    input.flatten = false;
    const auto resolve = [&](const std::string& name) -> const json* { return name == "back" ? &s.back : name == "cover" ? &s.cover : nullptr; };
    c.begin();
    input.draw(c, s.scene, { 0, 0, 160, 100 }, resolve);
    REQUIRE(c.end());
    CHECK(input.occludedNodes > 0);
    input.key(9, false, false);
    input.key(38, false, false);
    CHECK(input.state["ticks"] == 1);
}
// a slot's callback, behind the cover, still called each frame: nothing culled
static void checkSlotsNotCulled(const OcclusionScene& s, Canvas& c)
{
    const json slot = { { "size", { 40, 40 } }, { "layers", json::array({ { { "slot", "probe" } } }) } };
    OoidgetHost callbacks;
    callbacks.fillArea = true;
    callbacks.retain = false;
    callbacks.flatten = false;
    int called = 0;
    callbacks.drawSlot = [&](Canvas&, const std::string&, Rect) { return ++called > 0; };
    const auto slots = [&](const std::string& name) -> const json* { return name == "back" ? &slot : name == "cover" ? &s.cover : nullptr; };
    for (int i = 0; i < 3; ++i) {
        c.begin();
        callbacks.draw(c, s.scene, { 0, 0, 160, 100 }, slots);
        REQUIRE(c.end());
    }
    CHECK(called == 3);
    CHECK(callbacks.occludedNodes == 0);
}

TEST_CASE("native 2D occlusion keeps exact pixels through reveal, retained pictures and scaling", "[ooidget][occlusion]")
{
    const OcclusionScene s{};
    for (const bool retained : { false, true })
        for (const bool flattened : { false, true })
            for (const float dpi : { 96.f, 144.f }) CHECK(occlusionFrames(s, true, retained, flattened, dpi, s.cover) == occlusionFrames(s, false, retained, flattened, dpi, s.cover));
    auto translucent = s.cover;
    translucent["layers"][0]["opacity"] = .5;
    CHECK(occlusionFrames(s, true, true, true, 96, translucent) == occlusionFrames(s, false, true, true, 96, translucent));
    Canvas c;
    REQUIRE(c.initialiseOffscreen(160, 100, 96));
    checkKeysWhileCulled(s, c);
    checkSlotsNotCulled(s, c);
}

namespace {
std::vector<uint32_t> draw(const json& def, bool compiled, unsigned w, unsigned h, const json& tokens = json::object())
{
    static Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(w, h, 96);
        REQUIRE(ready);
    } else c.resizeOffscreen(w, h);
    OoidgetHost host;
    host.fillArea = true;
    host.retain = false;
    host.compiled = compiled;
    host.tokens = tokens;
    const OoidgetHost::Resolve none = [](const std::string&) -> const json* { return nullptr; };
    c.captureNext = true;
    c.begin();
    c.fill({ 0, 0, (float)w, (float)h }, 0x000000, 1);
    host.draw(c, def, { 0, 0, (float)w, (float)h }, none);
    c.end();
    return c.captured;
}
int apart(uint32_t p, uint32_t rgb)
{
    int m = 0;
    for (int sh = 0; sh < 24; sh += 8) m = std::max(m, std::abs((int)((p >> sh) & 255) - (int)((rgb >> sh) & 255)));
    return m;
}
}

TEST_CASE("a glyph's ink is size-independent, as the browser lays SVG text out: at 34 what it is at 17, twice over", "[ooidget][text]")
{
    Canvas c;
    REQUIRE(c.initialiseOffscreen(40, 40, 96));
    for (const wchar_t* g : { L"1", L"3", L"0", L".", L"V", L"%" }) {
        const auto a = c.ink(g, 17, false), b = c.ink(g, 34, false);
        CHECK(std::abs(a.left * 2 - b.left) < 1e-3f);
        CHECK(std::abs(a.right * 2 - b.right) < 1e-3f);
        CHECK(std::abs(a.advance * 2 - b.advance) < 1e-3f);
    }
}

TEST_CASE("a font file's glyph ink natively: its outlines' numbers, as the page reads them", "[ooidget][text]")
{
    Canvas c;
    REQUIRE(c.initialiseOffscreen(40, 40, 96));
    REQUIRE(c.addFontFile(std::filesystem::path(OOIDGET_KIT_FONT).wstring()));
    c.face(L"Inter Variable");
    REQUIRE(ooidget::FontOutlines::files().has("Inter Variable"));
    const auto one = c.ink(L"1", 17, false);
    c.face({});
    CHECK(std::abs(one.left - .7969f) < 1e-3f);
    CHECK(std::abs(one.right - 5.4204f) < 1e-3f);
    CHECK(std::abs(one.advance - 6.9146f) < 1e-3f);   // (fontTools' bounds)
}

TEST_CASE("right-aligned text ends at its box's edge, not a pixel short: the same pixels as that text placed there by hand", "[ooidget][text]")
{
    Canvas c;
    REQUIRE(c.initialiseOffscreen(200, 40, 96));
    const auto shot = [&](const json& layer) {
        OoidgetHost host;
        host.fillArea = true;
        host.retain = false;
        const json def = { { "size", { 200, 40 } }, { "layers", json::array({ layer }) } };
        c.captureNext = true;
        c.begin();
        c.fill({ 0, 0, 200, 40 }, 0x000000, 1);
        host.draw(c, def, { 0, 0, 200, 40 }, [](const std::string&) -> const json* { return nullptr; });
        c.end();
        return c.captured;
    };
    const float right = 150, tw = c.textWidth(L"130.5", 13, false);
    const json text = { { "text", "'130.5'" }, { "size", 13 }, { "color", "#ffffff" } };
    json aligned = text;
    aligned["box"] = { 20, 10, right - 20, 20 };
    aligned["align"] = "right";
    json byHand = text;
    byHand["box"] = { right - tw, 10, tw + 2, 20 };
    CHECK(shot(aligned) == shot(byHand));
    json oneOver = text;
    oneOver["box"] = { right - tw - 1, 10, tw + 2, 20 };
    CHECK(shot(aligned) != shot(oneOver));   // (the check can tell a pixel)
    json longLabel = text;
    longLabel["text"] = "'Box 1 corner radius'";
    longLabel["box"] = { 60, 10, 70, 20 };
    longLabel["align"] = "right";
    json trimmed = longLabel;
    trimmed["align"] = "left";
    CHECK(shot(longLabel) == shot(trimmed));   // same bounded prefix and ellipsis, never the clipped suffix
    json suffix = longLabel;
    suffix["clip"] = true;
    CHECK(shot(longLabel) != shot(suffix));   // explicitly clipped editable text keeps its full run
}

TEST_CASE("an edge formula from the component's module: called as an edge is - (t, a, x, y, s, m)", "[ooidget][expr]")
{
    // (a 20 circle at the middle, its edge pushed out by the state's d - 6: a 32 circle; a knob's knurls are such a function)
    const json component = json::parse(R"({ "module": "export function bump(t, a, x, y, s, m) { return s.d }",
      "widget": { "size": [40, 40], "state": { "d": 6 }, "layers": [
        { "shape": "ellipse", "box": [10, 10, 20, 20], "edge": { "fn": "bump" }, "edgeSamples": 64,
          "effects": [ { "type": "fill", "color": "#ff0000" } ] } ] } })");
    const json def = OoidgetHost::runtimeWidget(component, "bump_test", [](const std::string&) { return std::string(); });
    const auto px = draw(def, true, 40, 40);
    INFO(std::hex << "at 6,20 " << px[20 * 40 + 6] << "  at 20,20 " << px[20 * 40 + 20]);
    CHECK(apart(px[20 * 40 + 20], 0xff0000) < 8);   // (the middle: filled)
    CHECK(apart(px[20 * 40 + 6], 0xff0000) < 8);   // (6 out past the circle's own edge at 10: the formula moved it)
}

TEST_CASE("ooidget host: an svg fragment's feDropShadow - a shadow under the shape, offset", "[ooidget][svg]")
{
    if (!svgSkiaAvailable()) SKIP("built without Skia's SVG module");
    // (a white square on white, its shadow 6 right and down, red: red seen past its right edge, none past its left)
    const json def = json::parse(
        R"({ "size": [60, 60], "layers": [ { "svgExpr": "'<defs><filter id=\"d\" x=\"-50%\" y=\"-50%\" width=\"200%\" height=\"200%\"><feDropShadow dx=\"6\" dy=\"6\" stdDeviation=\"0.5\" flood-color=\"#ff0000\" flood-opacity=\"1\"/></filter></defs><rect x=\"20\" y=\"20\" width=\"16\" height=\"16\" fill=\"#ffffff\" filter=\"url(#d)\"/>'" } ] })");
    const auto px = draw(def, true, 60, 60);
    CHECK(apart(px[28 * 60 + 28], 0xffffff) < 8);   // (the square itself)
    CHECK(apart(px[38 * 60 + 39], 0xff0000) < 40);   // (its shadow, past its bottom right)
    CHECK(apart(px[18 * 60 + 17], 0x000000) < 8);   // (nothing above left)
}

TEST_CASE("ooidget host: svg markup's token references and tspans drawn in their colours, letter-spacing wider", "[ooidget][svg]")
{
    static Canvas c;
    static bool ready = false;
    const unsigned W = 120, H = 30;
    if (!ready) {
        ready = c.initialiseOffscreen(W, H, 96);
        REQUIRE(ready);
    } else c.resizeOffscreen(W, H);
    const auto shot = [&](const std::string& spacing) {
        const json def = json{ { "size", { W, H } },
                               { "layers", json::array({ { { "svgExpr", "'<circle cx=\"6\" cy=\"6\" r=\"5\" fill=\"{color.mark}\"/><text x=\"16\" y=\"22\" font-size=\"18\" font-weight=\"800\"" +
                                                                            spacing + "><tspan fill=\"{color.dim}\">HH</tspan><tspan fill=\"{color.lit}\">HH</tspan></text>'" } } }) } };
        OoidgetHost host;
        host.fillArea = true;
        host.tokens = { { "color.mark", "#00ff00" }, { "color.dim", "#ff0000" }, { "color.lit", "#0000ff" } };
        const OoidgetHost::Resolve none = [](const std::string&) -> const json* { return nullptr; };
        for (int pass = 0; pass < 3; ++pass) {
            c.captureNext = pass == 2;
            c.begin();
            c.fill({ 0, 0, (float)W, (float)H }, 0xffffff, 1);
            host.draw(c, def, { 0, 0, (float)W, (float)H }, none);
            c.end();
        }   // (a fragment that writes text: its drawing from the next frame)
        return c.captured;
    };
    // (the rightmost column holding a colour, -1 if none: red's left of blue's, spaced further right than not)
    const auto rightOf = [&](const std::vector<uint32_t>& px, uint32_t rgb) {
        int r = -1;
        for (unsigned y = 0; y < H; ++y)
            for (unsigned x = 0; x < W; ++x)
                if (apart(px[y * W + x], rgb) < 40) r = std::max(r, (int)x);
        return r;
    };
    const auto plain = shot(""), wide = shot(" letter-spacing=\"4\"");
    CHECK(rightOf(plain, 0x00ff00) >= 0);   // (the circle in its token's colour, not black)
    const int red = rightOf(plain, 0xff0000), blue = rightOf(plain, 0x0000ff);
    REQUIRE(red > 0);
    REQUIRE(blue > red);
    CHECK(blue < 16 + 60);   // (each span its fill, one after the other; nothing like raw markup's run of text)
    CHECK(rightOf(plain, 0x000000) < 0);   // (no black: neither ink nor markup)
    CHECK(rightOf(wide, 0x0000ff) - blue >= 3 * 4 - 2);   // (three gaps, 4 each, before the last glyph; glyphs on whole pixels)
}

// A given fragment's text, which no SVG renderer here draws: the canvas's, as a computed fragment's
TEST_CASE("ooidget host: a given svg fragment's text drawn, at its layer's opacity; a definition's not", "[ooidget][svg]")
{
    const json def = json::parse(R"J({ "size": [120, 40], "layers": [
        { "svg": "<defs><text x='2' y='30' font-size='30' fill='#0000ff'>HHH</text></defs><g transform='translate(10 0)'><text x='0' y='30' font-size='30' font-weight='800' fill='#ff0000'>H</text></g>" },
        { "svg": "<text x='70' y='30' font-size='30' font-weight='800' fill='#00ff00'>H</text>", "opacity": 0.5 } ] })J");
    const auto px = draw(def, true, 120, 40);
    const auto has = [&](unsigned from, unsigned to, uint32_t rgb) {
        for (unsigned y = 0; y < 40; ++y)
            for (unsigned x = from; x < to; ++x)
                if (apart(px[y * 120 + x], rgb) < 40) return true;
        return false;
    };
    CHECK(has(10, 40, 0xff0000));
    CHECK_FALSE(has(0, 120, 0x0000ff));
    CHECK(has(70, 100, 0x008000));   // (half over black)
    CHECK_FALSE(has(70, 100, 0x00ff00));
}

TEST_CASE("ooidget host: a given svg fragment's text reached through a use drawn", "[ooidget][svg]")
{
    const json def = json::parse(R"J({ "size": [60, 40], "layers": [
        { "svg": "<defs><text id='t' font-size='30' font-weight='800' fill='#ff0000'>H</text></defs><use href='#t' x='10' y='30'/>" } ] })J");
    const auto px = draw(def, true, 60, 40);
    bool red = false;
    for (unsigned y = 0; y < 40; ++y)
        for (unsigned x = 10; x < 40; ++x) red = red || apart(px[y * 60 + x], 0xff0000) < 40;
    CHECK(red);
}

TEST_CASE("compiled expressions write numbers as JavaScript does", "[ooidget][expr]")
{
    // (String(n) and 'x' + n: plain digits from 1e-7 up to 1e21, an exponent only beyond - a sidebar's count 10, not 1e+01)
    const std::pair<const char*, const char*> cases[] = { { "String(10)", "10" },         { "String(20)", "20" },           { "String(100)", "100" },
                                                          { "String(120)", "120" },       { "String(1500)", "1500" },       { "String(1e20)", "100000000000000000000" },
                                                          { "String(1e21)", "1e+21" },    { "String(0.5)", "0.5" },         { "String(1200.5)", "1200.5" },
                                                          { "String(0.0001)", "0.0001" }, { "String(0.00001)", "0.00001" }, { "String(0.000001)", "0.000001" },
                                                          { "String(1e-7)", "1e-7" },     { "String(-30)", "-30" },         { "String(0.1 + 0.2)", "0.30000000000000004" },
                                                          { "'n=' + 70", "n=70" } };
    for (const auto& [src, want] : cases) {
        const auto fn = wexpr::compile(src);
        REQUIRE(fn);
        const json s = json::object(), ui = json::object();
        wexpr::Scope sc;
        sc.s = &s;
        sc.ui = &ui;
        INFO(src);
        CHECK((*fn)(sc).toString() == want);
    }
}

TEST_CASE("ooidget host: an svg fragment's <use> drawn - the element it refers to, moved by its x, y and transform", "[ooidget][svg]")
{
    // (a red square only in <defs>, drawn by a use at the widget's middle: the renderer itself has no <use>)
    const json def = json::parse(
        R"({ "size": [96, 32], "layers": [ { "svgExpr": "'<defs><g id=\"sq\"><rect width=\"20\" height=\"20\" fill=\"#ff0000\"/></g></defs><use href=\"#sq\" x=\"38\" y=\"6\"/><use href=\"#sq\" transform=\"translate(70 6)\" opacity=\"0.5\"/>'" } ] })");
    for (const bool compiled : { true, false }) {
        INFO((compiled ? "compiled" : "the script"));
        const auto px = draw(def, compiled, 96, 32);
        CHECK(apart(px[16 * 96 + 48], 0xff0000) < 8);   // (the first: whole)
        CHECK(apart(px[16 * 96 + 20], 0x000000) < 8);   // (nothing where no use put it)
        const uint32_t half = px[16 * 96 + 82];
        CHECK(((half >> 16) & 255) > 100);
        CHECK(((half >> 16) & 255) < 160);   // (the second: half seen)
    }
}

TEST_CASE("ooidget host: any property may be an expression - a fill's colour, a stroke's width", "[ooidget][expr]")
{
    json def = json::parse(R"({ "size": [96, 32], "state": { "on": false }, "layers": [
        { "shape": "rect", "effects": [ { "type": "fill", "colorExpr": "s.on ? '#4a78c0' : '#2a2b31'" },
                                         { "type": "stroke", "color": "#ffffff", "widthExpr": "s.on ? 6 : 0", "position": "inside" } ] } ] })");
    for (const bool compiled : { true, false }) {
        INFO((compiled ? "compiled" : "the script"));
        def["state"]["on"] = false;
        auto px = draw(def, compiled, 96, 32);
        CHECK(apart(px[16 * 96 + 48], 0x2a2b31) < 6);   // (off: its fill's colour as computed - BGRA, so 0x2a2b31 reads as is)
        CHECK(apart(px[16 * 96 + 6], 0x2a2b31) < 6);   // (no stroke: width 0 - the widget drawn 4 in from the canvas's edge, its fill there)
        def["state"]["on"] = true;
        px = draw(def, compiled, 96, 32);
        CHECK(apart(px[16 * 96 + 48], 0x4a78c0) < 6);   // (on: the other)
        CHECK(apart(px[16 * 96 + 6], 0xffffff) < 6);   // (and the stroke drawn there, 6 wide inside)
    }
}

TEST_CASE("ooidget host: a frame's edges may be expressions of the state - a fader's thumb moved by its value", "[ooidget][expr]")
{
    const json expr = json::parse(R"({ "size": [36, 150], "state": { "value": 0.5 }, "layers": [
        { "shape": "rect", "frame": { "l": 4, "t": "4 + (1 - s.value) * 112", "w": 28, "h": 12 }, "effects": [ { "type": "fill", "color": "#ffffff" } ] } ] })");
    json tokens = json::object();   // (none, then a project's: its tokens applied to the definition leave the frame's expressions as they are)
    const auto at = [&](json t, double value, bool compiled) {
        json d = expr;
        d["layers"][0]["frame"]["t"] = std::move(t);
        d["state"]["value"] = value;
        return draw(d, compiled, 36, 150, tokens);
    };
    for (const bool withTokens : { false, true })
        for (const bool compiled : { true, false }) {
            tokens = withTokens ? json{ { "space.base", 4 } } : json::object();
            INFO((compiled ? "compiled" : "the script") << (withTokens ? ", with tokens" : ""));
            CHECK(at(expr["layers"][0]["frame"]["t"], 1, compiled) == at(4, 1, compiled));   // (its value full: at the track's head)
            CHECK(at(expr["layers"][0]["frame"]["t"], 0, compiled) == at(116, 0, compiled));   // (empty: at its foot)
            CHECK(at(4, 1, compiled) != at(116, 0, compiled));   // (the check can tell them apart)
            CHECK(at("60", 0, compiled) == at(60, 0, compiled));   // (a number written as text: that number)
        }
}

TEST_CASE("ooidget host: a slot no host draws shows the placeholder - faint white hatching, its corners the slot's radius", "[ooidget][slot]")
{
    const auto shot = [](const json& radius) {
        const json def = { { "size", { 64, 64 } }, { "state", { { "radius", 12 } } }, { "layers", json::array({ { { "slot", "wave" }, { "radius", radius } } }) } };
        return draw(def, true, 64, 64);
    };
    // (where the hatching lands: its lit pixels' bounds - the slot's box - and how many are lit in its four corners' 8 x 8)
    struct Seen { int lit = 0, inCorners = 0; };
    const auto seen = [](const std::vector<uint32_t>& px) {
        int x0 = 64, y0 = 64, x1 = -1, y1 = -1;
        Seen s;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                if (apart(px[(size_t)y * 64 + x], 0) > 12) {
                    x0 = std::min(x0, x);
                    y0 = std::min(y0, y);
                    x1 = std::max(x1, x);
                    y1 = std::max(y1, y);
                    ++s.lit;
                }
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                if ((x < x0 + 8 || x > x1 - 8) && (y < y0 + 8 || y > y1 - 8) && apart(px[(size_t)y * 64 + x], 0) > 12) ++s.inCorners;
        return s;
    };
    const Seen square = seen(shot(0)), rounded = seen(shot("$radius"));
    CHECK(square.lit > 200);
    CHECK(rounded.lit > 200);   // (hatched all over)
    CHECK(rounded.inCorners * 4 < square.inCorners * 3);   // (its corners cut round: a quarter of them, at least, left bare)
    int green = 0;
    for (const uint32_t p : shot(0)) green += (int)((p >> 8) & 255) > (int)((p >> 16) & 255) + 20;
    CHECK(green == 0);   // (greys only: no green debug box)
}

TEST_CASE("forced states: \"*\" pins every node's hover - but not an unforced one's (a card round the forced thing)", "[ooidget][force]")
{
    // (a frame - left half red when hovered - round a child - right half green when hovered; :hover forced on "*")
    const json frame = json::parse(R"({ "size": [40, 20], "unforced": true, "layers": [
        { "shape": "rect", "box": [0, 0, 20, 20], "effects": [ { "type": "fill", "color": "#ff0000" } ], "when": "ui.hover" } ],
      "children": [ { "use": "inner", "frame": { "l": 20, "t": 0, "w": 20, "h": 20 } } ] })");
    const json inner = json::parse(R"({ "size": [20, 20], "layers": [
        { "shape": "rect", "box": [0, 0, 20, 20], "effects": [ { "type": "fill", "color": "#00ff00" } ], "when": "ui.hover" } ] })");
    static Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(40, 20, 96);
        REQUIRE(ready);
    } else c.resizeOffscreen(40, 20);
    OoidgetHost host;
    host.fillArea = true;
    host.retain = false;
    host.force = { { "*", { { "hover", true } } } };
    const OoidgetHost::Resolve res = [&](const std::string& n) -> const json* { return n == "inner" ? &inner : nullptr; };
    c.captureNext = true;
    c.begin();
    c.fill({ 0, 0, 40, 20 }, 0x000000, 1);
    host.draw(c, frame, { 0, 0, 40, 20 }, res);
    c.end();
    const auto& px = c.captured;
    CHECK(apart(px[10 * 40 + 30], 0x00ff00) < 8);   // (its contents: hovered)
    CHECK(apart(px[10 * 40 + 10], 0x000000) < 8);   // (the frame itself: as it was)
}
