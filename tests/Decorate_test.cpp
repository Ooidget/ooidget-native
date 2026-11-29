// A decorated multi-line input (ooidget-core's docs/multiline-input.md, "Decorated input") drawn by the window and
// written as the page's SVG: one frame's lines of other heights, panels, backgrounds, faces and italics - the same places
// in both, and in the window's pixels.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "Kit.h"
#include "SvgWrite.h"
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

using namespace ooidget_ui;
using json = nlohmann::json;

namespace {
constexpr int kW = 240, kH = 160;

// a heading, a line with a code chip and an italic, a fenced block in a panel
const char* const kText = "Title\\nsome code and slant\\nfenced\\nHHHH";
const char* const kDecorate = "text === 'Title' ? [{ from: 0, to: 5, style: { size: 28, weight: 700, block: { after: 6 } } }]"
                              " : text === 'fenced' ? [{ from: 0, to: 6, style: { font: 'Mono', size: 12, block: { panel: { color: '#203040', radius: 4, pad: 8 } } } }]"
                              " : text === 'HHHH' ? [{ from: 0, to: 4, style: { font: 'Mono', size: 20, italic: true } }]"
                              " : [{ from: 5, to: 9, style: { font: 'Mono', background: '#604020', radius: 3 } }, { from: 14, to: 19, style: { italic: true, color: '#80ff80' } }]";

json component()
{
    const json input = { { "text", true }, { "multiline", true }, { "value", std::string("'") + kText + "'" }, { "decorate", kDecorate } };
    const json layer = {
        { "runs", json::array({ { { "text", input["value"] } } }) }, { "box", { 10, 10, kW - 20, kH - 20 } }, { "size", 14 }, { "color", "#ffffff" }, { "align", "left" }, { "input", input }
    };
    return { { "size", { kW, kH } }, { "layers", json::array({ layer }) } };
}

// a canvas with the two faces of "Mono"
Canvas& offscreen()
{
    static Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(kW, kH, 96);
        REQUIRE(ready);
        const std::wstring fonts = std::filesystem::path(OOIDGET_CORE_SOURCE "/tests/fonts/").wstring();
        REQUIRE(c.addFontFile(fonts + L"JetBrainsMono-Regular.ttf", L"Mono"));
        REQUIRE(c.addFontFile(fonts + L"JetBrainsMono-Italic.ttf", L"Mono"));
    }
    return c;
}

struct Drawn {
    std::vector<uint32_t> px;
    unsigned w = 0;
    uint32_t at(float x, float y) const { return px[(size_t)y * w + (size_t)x] & 0xffffff; }
};
Drawn draw(OoidgetHost& host, const json& def)
{
    Canvas& c = offscreen();
    host.retain = false;
    for (int pass = 0; pass < 2; ++pass) {
        c.captureNext = pass == 1;
        c.begin();
        c.fill({ 0, 0, kW, kH }, 0x000000, 1);
        host.draw(c, def, { 0, 0, kW, kH }, {}, 1);
        c.end();
    }
    return { c.captured, c.capturedW };
}
// (the frame's one runs op, and its node's SVG)
struct Written {
    ooidget::RunsOp runs;
    std::string svg;
};
Written written(OoidgetHost& host, const json& def)
{
    Written out;
    const ooidget::Frame frame = host.frame(def, { 0, 0, kW, kH }, {}, 1, 1, 1000);
    ooidget::SvgWriter writer;
    std::vector<ooidget::SvgWriter::Host> hosts;
    for (const auto& node : frame.roots) {
        out.svg += writer.nodeMarkup(node, "n", hosts);
        const auto scan = [&](const ooidget::DrawSegments& segments) {
            for (const auto& segment : segments)
                if (segment.ops)
                    for (const auto& op : *segment.ops)
                        if (const auto* r = std::get_if<ooidget::RunsOp>(&op.as)) out.runs = *r;
        };
        if (node.body) scan(*node.body);
        scan(node.text);
    }
    return out;
}
// (a number as the SVG writer writes one: within a hundredth)
std::vector<double> numbersAfter(const std::string& svg, size_t at, std::initializer_list<const char*> attributes)
{
    std::vector<double> out;
    for (const char* name : attributes) {
        const size_t k = svg.find(std::string(" ") + name + "=\"", at);
        REQUIRE(k != std::string::npos);
        out.push_back(std::stod(svg.substr(k + std::string(name).size() + 3)));
    }
    return out;
}
size_t count(const std::string& s, const std::string& of)
{
    size_t n = 0;
    for (size_t at = s.find(of); at != std::string::npos; at = s.find(of, at + of.size())) ++n;
    return n;
}
}

TEST_CASE("parity: a decorated input - the SVG's rects and texts where the window's fills and glyphs are", "[parity][decorate]")
{
    OoidgetHost host;
    const json def = component();
    draw(host, def);   // (its text measured on this canvas from now on)
    const Written w = written(host, def);
    REQUIRE(host.error == "");
    const auto& r = w.runs;
    REQUIRE(r.fills.size() == 2);   // (the panel, the chip)
    size_t at = w.svg.find("<clipPath");
    at = at == std::string::npos ? 0 : w.svg.find("</clipPath>", at);
    for (const auto& f : r.fills) {
        char colour[16];
        std::snprintf(colour, sizeof colour, "fill=\"#%06x\"", f.rgb);
        at = w.svg.find("<rect", at);
        REQUIRE(at != std::string::npos);
        const std::string element = w.svg.substr(at, w.svg.find('>', at) - at);
        INFO(element);
        CHECK(element.find(colour) != std::string::npos);
        const auto n = numbersAfter(w.svg, at, { "x", "y", "width", "height", "rx" });
        CHECK(n[0] == Catch::Approx(f.r.x).margin(.01));
        CHECK(n[1] == Catch::Approx(f.r.y).margin(.01));
        CHECK(n[2] == Catch::Approx(f.r.w).margin(.01));
        CHECK(n[3] == Catch::Approx(f.r.h).margin(.01));
        CHECK(n[4] == Catch::Approx(f.radius).margin(.01));
        ++at;
    }
    at = 0;
    for (const auto& g : r.glyphs) {
        at = w.svg.find("<text", at);
        REQUIRE(at != std::string::npos);
        const std::string element = w.svg.substr(at, w.svg.find('>', at) - at);
        INFO(element);
        const auto n = numbersAfter(w.svg, at, { "x", "y", "font-size" });
        CHECK(n[0] == Catch::Approx(g.at.x).margin(.01));
        CHECK(n[1] == Catch::Approx(g.baseline).margin(.01));
        CHECK(n[2] == Catch::Approx(g.size).margin(.01));
        const json& st = r.styles[g.run];
        CHECK((element.find("font-style=\"italic\"") != std::string::npos) == st.value("italic", false));
        CHECK((element.find("Mono") != std::string::npos) == (st.value("font", std::string()) == "Mono"));
        CHECK(element.find("font-weight=\"" + std::to_string(st.value("weight", 400)) + "\"") != std::string::npos);
        ++at;
    }
    CHECK(count(w.svg, "<text") == r.glyphs.size());
}

TEST_CASE("parity: a decorated input in the window - lines of other heights, the panel and the chip where the frame has them", "[parity][decorate]")
{
    OoidgetHost host;
    const json def = component();
    const Drawn d = draw(host, def);
    const ooidget::RunsOp r = written(host, def).runs;
    const auto& panel = r.fills[0];
    const auto& chip = r.fills[1];
    CHECK(d.at(panel.r.x + panel.r.w - 3, panel.r.y + panel.r.h / 2) == 0x203040);
    CHECK(d.at(panel.r.x + panel.r.w - 3, panel.r.y - 2) == 0);
    CHECK(d.at(chip.r.x + chip.r.w / 2, chip.r.y + 1) == 0x604020);
    // the heading's line is its size's: the next line's baseline clear of it by more than a plain line
    std::set<float> baselines;
    for (const auto& g : r.glyphs) baselines.insert(g.baseline);
    REQUIRE(baselines.size() == 4);
    auto b = baselines.begin();
    const float title = *b++, second = *b++;
    CHECK(second - title > 6 + 14 * 1.35f);
    // every line has ink near its baseline, none of it past its glyphs' box
    for (const float base : baselines) {
        size_t ink = 0;
        for (int x = 10; x < kW - 10; ++x)
            for (int y = (int)base - 7; y < (int)base; ++y) ink += d.at((float)x, (float)y) != 0 && d.at((float)x, (float)y) != 0x203040;
        CHECK(ink > 20);
    }
}

TEST_CASE("parity: italic in the window is the family's italic face - other pixels, and measured in it", "[parity][decorate]")
{
    OoidgetHost host;
    const json def = component();
    const Drawn slant = draw(host, def);
    json upright = def;
    std::string d = kDecorate;
    d.replace(d.find("size: 20, italic: true"), 22, "size: 20, italic: false");
    upright["layers"][0]["input"]["decorate"] = d;
    OoidgetHost other;
    const Drawn plain = draw(other, upright);
    const ooidget::RunsOp r = written(host, def).runs;
    const auto& h = r.glyphs.back();
    size_t differ = 0;
    for (int y = (int)h.at.y; y < (int)(h.at.y + h.at.h) && y < kH; ++y)
        for (int x = 10; x < 70; ++x) differ += slant.at((float)x, (float)y) != plain.at((float)x, (float)y);
    CHECK(differ > 30);
}
