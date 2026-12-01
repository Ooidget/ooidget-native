// The Canvas itself, offscreen: the interface's own zoom, icons on whole device pixels, the built-in faces by their own names.
#include <catch2/catch_test_macros.hpp>
#include "Assets.h"
#include "Canvas.h"
#include "OoidgetHost.h"
#include "GlyphInk.h"
#include "Widgets.h"
#include "../compat/d2dshim_emoji.h"
#include <fstream>
#include <iterator>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <utility>
#ifdef __linux__
#include <fontconfig/fontconfig.h>
#endif

using namespace ooidget_ui;

TEST_CASE("wrapped paragraph measurement includes explicit lines and narrow wrapping", "[canvas][tooltip]")
{
    Canvas c;
    REQUIRE(c.initialiseText());
    const float line = c.paragraphHeight(L"One line", 200, 11);
    CHECK(line > 0);
    CHECK(c.paragraphHeight(L"One line\nAnother line", 200, 11) >= line * 1.9f);
    const std::wstring text = L"One two three four five six seven eight nine ten";
    const float wide = c.paragraphHeight(text, 200, 11), narrow = c.paragraphHeight(text, 60, 11);
    CHECK(narrow > wide);
    CHECK(c.paragraphHeight(text, 60, 11) == narrow);
    CHECK(c.paragraphHeight(L"", 60, 11) == 0);
    CHECK(c.paragraphHeight(text, 0, 11) == 0);
}

TEST_CASE("native tooltip layout keeps multiline help inside window edges", "[canvas][tooltip]")
{
    Canvas c;
    REQUIRE(c.initialiseText());
    const std::string tip = "A value is bound to a token.\nDetach it to type a number or edit its expression.";
    for (const Rect bounds : std::vector<Rect>{ { 0, 0, 300, 180 }, { 50, 30, 240, 160 } })
        for (const bool beside : { false, true }) {
            OoidgetHost host;
            const Rect anchor{ bounds.x + bounds.w - 50, bounds.y + bounds.h - 24, 40, 20 };
            nlohmann::json widget = { { "size", { 40, 20 } }, { "tooltip", nlohmann::json(tip).dump() } };
            if (beside) widget["tooltipBeside"] = 8;
            host.layout(widget, anchor, {}, 1);
            host.mouseMove(anchor.x + 10, anchor.y + 10);
            std::string text;
            Rect box;
            REQUIRE(host.tooltipLayout(c, bounds, text, box));
            CHECK(text == tip);
            CHECK(box.x >= bounds.x + 6);
            CHECK(box.y >= bounds.y + 6);
            CHECK(box.x + box.w <= bounds.x + bounds.w - 6.001f + .01f);
            CHECK(box.y + box.h <= bounds.y + bounds.h - 6.001f + .01f);
            CHECK(box.h > 22);
            if (!beside) CHECK(box.y + box.h <= anchor.y - 5.9f);
            host.mouseMove(-100, -100);
            CHECK_FALSE(host.tooltipLayout(c, bounds, text, box));
        }
}

namespace {
constexpr uint32_t kGround = 0x151418;
struct Shot {
    std::vector<uint32_t> px;
    unsigned w = 0, h = 0;
    uint32_t at(unsigned x, unsigned y) const { return px[(size_t)y * w + x] & 0xffffff; }
};

Shot shoot(Canvas& c, unsigned w, unsigned h, const std::function<void(Canvas&)>& draw)
{
    c.captureNext = true;
    c.begin();
    c.fill({ 0, 0, 4000, 4000 }, kGround, 1);
    draw(c);
    REQUIRE(c.end());
    REQUIRE(c.capturedW == w);
    REQUIRE(c.capturedH == h);
    return { c.captured, c.capturedW, c.capturedH };
}
// a test font's bytes (tests/fonts)
std::vector<unsigned char> fontFile(const char* name)
{
    std::ifstream in(std::string(OOIDGET_CORE_SOURCE) + "/tests/fonts/" + name, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), {} };
}
// the pixels of a w x h device-pixel window at (x, y)
std::vector<uint32_t> crop(const Shot& s, unsigned x, unsigned y, unsigned w, unsigned h)
{
    std::vector<uint32_t> out;
    for (unsigned j = 0; j < h; ++j)
        for (unsigned i = 0; i < w; ++i) out.push_back(s.at(x + i, y + j));
    return out;
}
}

TEST_CASE("Canvas uiZoom: the interface drawn larger than the system's scale, its edges still on device pixels", "[canvas]")
{
    Canvas c;
    c.uiZoom = 1.5f;
    REQUIRE(c.initialiseOffscreen(60, 60, 96));
    CHECK(c.pixelScale() == 1.5f);
    const Shot s = shoot(c, 60, 60, [](Canvas& c) { c.fill({ 10, 10, 20, 20 }, 0xffffff, 1); });   // (DIPs: 15..45 device pixels)
    CHECK(s.at(15, 15) == 0xffffff);
    CHECK(s.at(44, 44) == 0xffffff);
    CHECK(s.at(14, 20) == kGround);
    CHECK(s.at(45, 20) == kGround);
}

TEST_CASE("Canvas icon: on whole device pixels - the same icon alike wherever it lands", "[canvas]")
{
    for (const float zoom : { 1.f, 1.25f, 1.5f }) {
        Canvas c;
        c.uiZoom = zoom;
        REQUIRE(c.initialiseOffscreen(120, 40, 96));
        const Shot s = shoot(c, 120, 40, [](Canvas& c) {
            c.icon({ 4, 4, 13, 13 }, L"check", 0xffffff);   // (whole DIPs)
            c.icon({ 44.6f, 4.4f, 13, 13 }, L"check", 0xffffff);   // (a fraction of a pixel off)
        });
        // the second's square snapped to the pixel nearest its own corner: its pixels those of the first, moved
        const unsigned dx = (unsigned)std::lround(44.6f * zoom) - (unsigned)std::lround(4 * zoom), dy = (unsigned)std::lround(4.4f * zoom) - (unsigned)std::lround(4 * zoom);
        const unsigned x0 = (unsigned)std::lround(2 * zoom), side = (unsigned)std::lround(17 * zoom);
        INFO("zoom " << zoom);
        CHECK(crop(s, x0, x0, side, side) == crop(s, x0 + dx, x0 + dy, side, side));
        CHECK(crop(s, x0, x0, side, side) != std::vector<uint32_t>((size_t)side * side, kGround));   // (an icon there at all)
    }
    // drawn straight into another cached drawing (no picture of its own there): its square snapped all the same - and
    // its size whole device pixels, 13 and 12.9 DIPs at 125% both 16 pixels
    struct Cached : Canvas { using Canvas::sprite; } c;
    c.uiZoom = 1.25f;
    REQUIRE(c.initialiseOffscreen(100, 30, 96));
    const Shot s = shoot(c, 100, 30, [&](Canvas&) {
        c.sprite(L"icons", { 0, 0, 80, 24 }, [&](Rect) {
            c.icon({ 4, 4, 13, 13 }, L"check", 0xffffff);
            c.icon({ 28.2f, 4.2f, 13, 13 }, L"check", 0xffffff);
            c.icon({ 52, 4, 12.9f, 12.9f }, L"check", 0xffffff);
        });
    });
    CHECK(crop(s, 2, 2, 22, 22) == crop(s, 32, 2, 22, 22));
    CHECK(crop(s, 2, 2, 22, 22) == crop(s, 62, 2, 22, 22));
}

TEST_CASE("FontOutlines::familyOf: a font file's family, as its name table gives it (typographic, else plain)", "[canvas][fonts]")
{
    CHECK(ooidget::FontOutlines::familyOf(fontFile("SourceSans3.ttf")) == "Source Sans 3");
    CHECK(ooidget::FontOutlines::familyOf(fontFile("Tektur.ttf")) == "Tektur");
    CHECK(ooidget::FontOutlines::familyOf({}).empty());
}

TEST_CASE("Canvas: the built-in faces by the names their files give - the interface's, uiFace, what text is drawn in by default", "[canvas][fonts]")
{
    const auto& inter = assets::font();
    REQUIRE(!inter.empty());   // (the kit's: Inter)
    const std::string family = ooidget::FontOutlines::familyOf(std::vector<unsigned char>(inter.begin(), inter.end()));
    REQUIRE(!family.empty());
    Canvas c;
    REQUIRE(c.initialiseOffscreen(200, 30, 96));
    CHECK(c.uiFace() == std::wstring(family.begin(), family.end()));
    CHECK(c.hasFace(c.uiFace()));
    CHECK(c.displayFace().empty());   // (no display face built in here)
    const float plain = c.textWidth(L"Hamburgefonstiv", 13);
    c.face(c.uiFace());
    CHECK(c.textWidth(L"Hamburgefonstiv", 13) == plain);
    c.face({});
    CHECK(ooidget::FontOutlines::files().has(family));   // (its outlines there to measure by: GlyphInk.h)
}

TEST_CASE("Canvas resolves an italic file under a caller's family name", "[canvas][fonts][font-alias]")
{
    const auto path = std::filesystem::path(OOIDGET_CORE_SOURCE) / "tests/fonts/JetBrainsMono-Italic.ttf";
    const std::wstring sample = L"Hamburgefonstiv";
    const std::wstring alias = L"Canvas Test Italic";
    const std::wstring embedded = L"JetBrains Mono";
    const auto families = L"No such face, " + embedded + L", " + alias;
    constexpr float size = 24;
    Canvas c;
    REQUIRE(c.addFontFile(path.wstring()));
    REQUIRE(c.initialiseOffscreen(320, 60, 96));
    const auto draw = [&] { return shoot(c, 320, 60, [&](Canvas& c) { c.text({ 0, 0, 320, 60 }, sample, size, 0xffffff); }).px; };
    const float fallbackWidth = c.textWidth(sample, size);
    const auto fallbackPixels = draw();
    REQUIRE(c.hasFace(embedded));
    REQUIRE(c.firstFace(families) == embedded);
    c.face(embedded);
    const float italicWidth = c.textWidth(sample, size);
    const auto italicInk = c.ink(L"H", size);
    const float italicCap = c.lineMetrics(size).cap;
    const auto italicPixels = draw();
    REQUIRE(std::abs(italicWidth - fallbackWidth) > 1);
    REQUIRE(italicPixels != fallbackPixels);

    c.face(alias);
    CHECK(c.textWidth(sample, size) == fallbackWidth);
    REQUIRE(c.addFontFile(path.wstring(), alias));
    CHECK(c.hasFace(alias));
    CHECK(c.textWidth(sample, size) == italicWidth);
    CHECK(c.ink(L"H", size).advance == italicInk.advance);
    CHECK(c.lineMetrics(size).cap == italicCap);
    CHECK((draw() == italicPixels));
    c.face(L"No such face, " + alias);
    CHECK(c.firstFace(L"No such face, " + alias) == alias);
    CHECK(c.textWidth(sample, size) == italicWidth);

    CHECK(c.hasFace(embedded));
    CHECK(c.firstFace(families) == embedded);
    c.face(embedded);
    CHECK(c.textWidth(sample, size) == italicWidth);
}

TEST_CASE("Canvas aliases keep upright, italic and bold files distinct", "[canvas][fonts][font-alias]")
{
    const auto fonts = std::filesystem::path(OOIDGET_CORE_SOURCE) / "tests/fonts";
    const std::wstring family = L"Canvas Test Mono";
    const std::wstring italic = L"Canvas Test Mono Italic";
    const std::wstring bold = L"Canvas Test Mono Bold";
    Canvas c;
    REQUIRE(c.addFontFile((fonts / "JetBrainsMono-Italic.ttf").wstring(), family));
    REQUIRE(c.initialiseOffscreen(320, 60, 96));
    c.face(family);
    const auto draw = [&] { return shoot(c, 320, 60, [&](Canvas& c) { c.text({ 0, 0, 320, 60 }, L"Hamburgefonstiv", 24, 0xffffff); }).px; };
    const auto slanted = draw();
    c.weight(700);
    CHECK((draw() == slanted));   // Only the static italic face is registered, so don't synthesize bold.
    c.weight(0);
    REQUIRE(c.addFontFile((fonts / "JetBrainsMono-Regular.ttf").wstring(), family));
    REQUIRE(c.addFontFile((fonts / "JetBrainsMono-Bold.ttf").wstring(), family));
    REQUIRE(c.addFontFile((fonts / "JetBrainsMono-Italic.ttf").wstring(), italic));
    REQUIRE(c.addFontFile((fonts / "JetBrainsMono-Bold.ttf").wstring(), bold));
    const auto upright = draw();
    CHECK((upright != slanted));
    c.weight(700);
    const auto heavy = draw();
    CHECK((heavy != upright));
    c.face(bold);
    CHECK((draw() == heavy));
    c.weight(0);
    c.face(italic);
    CHECK((draw() == slanted));
    c.face(family);
    CHECK((draw() == upright));
}

namespace {
// where a band's ink sits: the centre of its coverage, rows weighted by how far each pixel is from the ground (device px)
double inkCentre(const Shot& s, Rect band, uint32_t ground)
{
    double sum = 0, at = 0;
    for (unsigned y = (unsigned)band.y; y < (unsigned)(band.y + band.h); ++y)
        for (unsigned x = (unsigned)band.x; x < (unsigned)(band.x + band.w); ++x) {
            const uint32_t p = s.at(x, y);
            const int g = std::max(
                { std::abs((int)(p & 255) - (int)(ground & 255)), std::abs((int)((p >> 8) & 255) - (int)((ground >> 8) & 255)), std::abs((int)((p >> 16) & 255) - (int)((ground >> 16) & 255)) });
            if (g > 8) {
                sum += g;
                at += g * (y + .5);
            }
        }
    return sum > 0 ? at / sum : -1;
}
}

TEST_CASE("Menu: labels, the search row and No match centred optically - the face's caps in the middle of the row, any face, size and row height", "[canvas][fonts][menu]")
{
    struct Face {
        const char* file;
        std::wstring family;
        float size, rowH;
    };
    for (const Face& f : { Face{ "SourceSans3.ttf", L"Source Sans 3", 13, 24 }, Face{ "Tektur.ttf", L"Tektur", 15, 28 }, Face{ nullptr, L"", 12, 22 } }) {   // (the last: the built-in face, Inter)
        Canvas c;
        REQUIRE(c.initialiseOffscreen(400, 300, 96));
        if (f.file) REQUIRE(c.addFontFile(std::filesystem::path(std::string(OOIDGET_CORE_SOURCE) + "/tests/fonts/" + f.file).wstring()));
        INFO("face " << (f.file ? f.file : "built in") << " " << f.size << " px, rows " << f.rowH);
        MenuItem root;
        for (const wchar_t* l : { L"HIH", L"IHHI" }) {
            MenuItem k;
            k.label = l;
            k.id = (int)root.children.size();
            root.children.push_back(k);
        }
        const auto draw = [&](const std::wstring& query) {
            Menu m;
            m.style.rowH = f.rowH;
            m.style.textSize = f.size;
            m.open(root, { 20, 0, 40, 14 }, { 0, 0, 400, 300 });
            if (!query.empty()) m.setSearch(query);
            const Shot s = shoot(c, 400, 300, [&](Canvas& c) {
                c.face(f.family);
                m.draw(c);
                c.face({});
            });
            return std::make_pair(m, s);
        };
        {   // (labels in capitals only: their ink is their caps, its middle the row's)
            const auto [m, s] = draw({});
            const auto& col = m.columns()[0];
            for (int i = 0; i < 2; ++i) {
                const Rect row{ col.r.x + m.style.pad + 1 + 18, col.r.y + m.style.pad + i * f.rowH, 60, f.rowH };
                CHECK(std::abs(inkCentre(s, row, palette::menu) - (row.y + row.h / 2)) <= .5);
            }
        }
        {   // (what's typed, in capitals: in the middle of the search row)
            const auto [m, s] = draw(L"HI");
            const Rect r = m.searchRect(), band{ r.x + 32, r.y + 5, 40, r.h - 7 };
            const double fill = r.y + 4 + (r.h - 6) / 2;   // (its field: 4 down, 6 shorter)
            CHECK(std::abs(inkCentre(s, band, 0x2a2930) - fill) <= .75);
        }
        {   // (No match: on the same baseline as a label in the first row - its N's ink a label's caps)
            const auto [m, s] = draw(L"zzz");
            const auto& col = m.columns()[0];
            const Rect row{ col.r.x + 23, col.r.y + m.style.pad, c.textWidth(L"N", f.size) - 1, f.rowH };
            CHECK(std::abs(inkCentre(s, row, palette::menu) - (row.y + row.h / 2)) <= .5);
        }
    }
}

TEST_CASE("Canvas relight: an extension point the core fills with nothing - no pass, the caller's CPU path; a registered one is called with the surface and keeps its state", "[canvas][extensions]")
{
    CHECK_FALSE(Canvas::hasRelightPass());   // (this program links no renderer that registers one)
    struct Fake final : Canvas::RelightPass {
        int calls = 0;
        bool device = false, kept = false;
        bool relit(Canvas::GpuTarget& t, const std::wstring&, Rect, const std::function<const bake::GBuffer*(int, int)>&, const ooidget::render3d::Rig&, float, float) override
        {
            ++calls;
            device = t.device && t.target;
            if (t.state) kept = true;
            else t.state = std::make_shared<int>(7);
            return true;
        }
        bool shapeShadow(Canvas::GpuTarget&, const std::wstring&, Rect, Rect, const std::function<const bake::GBuffer*(int, int)>&, float, float, float, float, float, float) override
        {
            ++calls;
            return false;
        }
    };
    Canvas c;
    REQUIRE(c.initialiseOffscreen(40, 40, 96));
    const auto none = [](int, int) -> const bake::GBuffer* { return nullptr; };
    alignas(64) static const unsigned char storage[1024] = {};
    const auto* rig = reinterpret_cast<const ooidget::render3d::Rig*>(storage);   // (a rig the fake never reads: the type is the renderer's, unknown here)
    c.captureNext = true;
    c.begin();
    CHECK_FALSE(c.relit(L"k", { 0, 0, 10, 10 }, none, *rig));   // (no pass: no)
    auto fake = std::make_shared<Fake>();
    Canvas::setRelightPass(fake);
    const bool drawn = c.relit(L"k", { 0, 0, 10, 10 }, none, *rig);
    c.relit(L"k", { 0, 0, 10, 10 }, none, *rig);
    CHECK_FALSE(c.shapeShadow(L"k", { 0, 0, 10, 10 }, { 0, 0, 20, 20 }, none, 1, 1, 1, 0, 1));
    c.end();
    Canvas::setRelightPass(nullptr);
    CHECK_FALSE(Canvas::hasRelightPass());
    if (fake->calls) {
        CHECK(drawn);
        CHECK(fake->device);
        CHECK(fake->kept);
        CHECK(fake->calls == 3);
    }   // (a canvas with a device: the pass called, its state kept between calls)
    else
        WARN("no graphics device here: the pass is never called");
}

// Which characters are drawn as emoji (d2dshim_emoji.h, Linux's text): the emoji blocks (U+1F000-1FAFF: faces, flags'
// letters, skin tones, the newest hands), the basic plane's emoji by default and anything a presentation selector
// follows - not the planes past the emoji blocks (CJK's extensions B-G, the tags block, the private use planes,
// Legacy Computing's symbols), which keep a text face
TEST_CASE("emoji presentation: the emoji blocks, the basic plane's emoji, a selector's - no other plane", "[canvas][fonts][emoji]")
{
    using d2dshim::emojiPresentation;
    for (const uint32_t c : { 0x1f000u, 0x1f600u, 0x1f1ebu, 0x1f3fbu, 0x1faf1u, 0x1faffu, 0x2728u, 0x231au, 0x2b50u }) CHECK(emojiPresentation(c, 0));
    CHECK(emojiPresentation(0x2764, 0xfe0f));   // (a red heart: its selector asks)
    CHECK(emojiPresentation('1', 0xfe0f));   // (a keycap's digit)
    for (const uint32_t c : { 0x20000u, 0x2a6d6u, 0x2b740u, 0x30000u, 0x323afu, 0xe0041u, 0xf0000u, 0x10fffdu, 0x1fb00u, 0x1fbf9u, 0x2764u, (uint32_t)'A', 0x1effu })
        CHECK_FALSE(emojiPresentation(c, 0));
}

#ifdef __linux__
// Colour emoji (d2dshim_cairo.cpp): an emoji drawn from the system's emoji face - fontconfig's "emoji" family, Noto Color
// Emoji -, in its colours whatever the text's; a sequence joined by zero-width joiners shaped whole, one glyph wide
namespace {
bool colourEmojiFace()   // (fontconfig's "emoji" family a colour face: Noto Color Emoji installed)
{
    FcPattern* want = FcNameParse((const FcChar8*)"emoji");
    FcConfigSubstitute(nullptr, want, FcMatchPattern);
    FcDefaultSubstitute(want);
    FcResult r;
    FcPattern* got = FcFontMatch(nullptr, want, &r);
    FcBool colour = FcFalse;
    const bool have = got && FcPatternGetBool(got, FC_COLOR, 0, &colour) == FcResultMatch && colour;
    if (got) FcPatternDestroy(got);
    FcPatternDestroy(want);
    return have;
}
}
TEST_CASE("Canvas text: an emoji in colour from the system's emoji face, a joined sequence one glyph", "[canvas][fonts][emoji]")
{
    if (!colourEmojiFace()) SKIP("no colour emoji face installed (fontconfig's \"emoji\")");
    Canvas c;
    REQUIRE(c.initialiseOffscreen(60, 60, 96));
    const Shot s = shoot(c, 60, 60, [](Canvas& c) { c.text({ 4, 4, 52, 52 }, L"\U0001F600", 36, 0xffffff); });   // (grinning face, its ink white)
    unsigned yellow = 0;   // (its face's yellow: red and green high, blue low - not the white the text asked for)
    for (uint32_t p : s.px) yellow += ((p >> 16) & 0xff) > 200 && ((p >> 8) & 0xff) > 150 && (p & 0xff) < 110;
    CHECK(yellow > 40);
    const float one = c.ink(L"\U0001F469", 36).advance, family = c.ink(L"\U0001F469\u200D\U0001F469\u200D\U0001F467", 36).advance;
    CHECK(one > 20);
    CHECK(c.ink(L"\xD83D\xDC69", 36).advance == one);   // (as the core gives it: UTF-16's surrogate pair, one character)
    CHECK(family < one * 1.5f);   // (one glyph: not three women and girls side by side)
    CHECK(c.ink(L"\u2764\uFE0F", 36).advance > c.ink(L"\u2764", 36).advance * 0.9f);   // (with its selector: the emoji's, as wide)
}

// The cost of a picker's first paint: 320 emoji - each a fallback to the emoji face, found for the first time -, each at
// three sizes (a grid's, a popover's, a detail's glyph), in one frame; its time reported. Not run by default.
TEST_CASE("Canvas text: the first paint of hundreds of emoji at several sizes, timed", "[.][emoji-bench]")
{
    if (!colourEmojiFace()) SKIP("no colour emoji face installed");
    Canvas c;
    REQUIRE(c.initialiseOffscreen(400, 400, 96));
    const auto start = std::chrono::steady_clock::now();
    c.begin();
    for (const float size : { 26.f, 30.f, 104.f })
        for (wchar_t e = 0x1F400; e < 0x1F400 + 320; ++e) c.text({ 0, 0, 400, 400 }, std::wstring(1, e), size, 0xffffff);
    REQUIRE(c.end());
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    WARN("960 emoji (320 at three sizes), first paint: " << ms << " ms");
}

#ifndef _WIN32
TEST_CASE("Canvas SVG parses CSS colours and composes paint alpha", "[canvas][svg][hex-alpha]")
{
    Canvas c;
    REQUIRE(c.initialiseOffscreen(110, 10, 96));
    const auto doc = R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 110 10">
        <defs>
            <linearGradient id="alpha">
                <stop offset="0" stop-color="#0008" stop-opacity="0.5"/>
                <stop offset="1" stop-color="#0008" stop-opacity="0.5"/>
            </linearGradient>
            <linearGradient id="default">
                <stop offset="0"/>
                <stop offset="1"/>
            </linearGradient>
        </defs>
        <rect width="10" height="10" fill=" #0000000a "/>
        <rect x="10" width="10" height="10" fill="#48c8"/>
        <rect x="20" width="10" height="10" fill-opacity="0.5" fill="#0008" opacity="0.5"/>
        <path d="M35,0 V10" fill="none" stroke="#0008" stroke-opacity="0.5" stroke-width="6"/>
        <rect x="40" width="10" height="10" fill="url(#alpha)"/>
        <rect x="50" width="10" height="10" fill="transparent"/>
        <rect x="60" width="10" height="10" fill="rgba(255, 0, 0, 0.5)"/>
        <rect x="70" width="10" height="10" fill="#12345"/>
        <rect x="80" width="10" height="10" fill="#1234567"/>
        <rect x="90" width="10" height="10"/>
        <rect x="100" width="10" height="10" fill="url(#default)"/>
    </svg>)SVG";
    const Shot s = shoot(c, 110, 10, [&](Canvas& c) {
        c.fill({ 0, 0, 110, 10 }, 0xffffff, 1);
        c.svg({ 0, 0, 110, 10 }, L"svg-colour-alpha", doc, 110, 10);
    });
    for (const auto [x, expected] :
         { std::pair{ 5u, 0xf5f5f5u }, std::pair{ 15u, 0x9bc0e4u }, std::pair{ 25u, 0xddddddu }, std::pair{ 35u, 0xbbbbbbu }, std::pair{ 45u, 0xbbbbbbu }, std::pair{ 65u, 0xff7f7fu } }) {
        const uint32_t pixel = s.at(x, 5);
        CAPTURE(x, pixel, expected);
        for (const int shift : { 0, 8, 16 }) CHECK(std::abs(int((pixel >> shift) & 255) - int((expected >> shift) & 255)) <= 1);
    }
    CHECK(s.at(55, 5) == 0xffffff);   // transparent leaves the background untouched
    CHECK(s.at(75, 5) == 0x808080);   // malformed hex cannot be read as a valid prefix
    CHECK(s.at(85, 5) == 0x808080);
    CHECK(s.at(95, 5) == 0);   // the default fill and stop colours must be fully opaque
    CHECK(s.at(105, 5) == 0);
}
#endif

// An SVG's <image> (Linux's renderer: nanosvg and cairo): a data: URL's PNG drawn in its box under the transform it is
// in, at its opacity - how an app's own raster icon (an .icns' or a PNG's picture: the desktop kit's ownIcon) is drawn
TEST_CASE("Canvas svg: an <image>'s PNG drawn in its box, under its group's transform and opacity", "[canvas][svg]")
{
    const std::string red = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAEUlEQVR4nGN4oCDwH4QZYAwASZQIPRhQ4zkAAAAASUVORK5CYII=";   // (2x2, #e02010)
    const std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 20 20\"><g transform=\"translate(10 0)\"><image x=\"0\" y=\"0\" width=\"10\" "
                            "height=\"10\" href=\"" +
                            red + "\"/></g><g opacity=\"0.5\"><image x=\"0\" y=\"10\" width=\"10\" height=\"10\" xlink:href=\"" + red +
                            "\"/></g><image x=\"10\" y=\"10\" width=\"10\" height=\"10\" href=\"https://example.invalid/a.png\"/></svg>";
    Canvas c;
    REQUIRE(c.initialiseOffscreen(40, 40, 96));
    const Shot s = shoot(c, 40, 40, [&](Canvas& c) { c.svg({ 0, 0, 40, 40 }, L"svg-image", doc, 20, 20); });
    const auto channel = [](uint32_t p, int shift) { return (int)((p >> shift) & 0xff); };
    CHECK(s.at(30, 10) == 0xe02010);   // (translated to the right half's top)
    CHECK(s.at(10, 10) == kGround);   // (nothing at the left's top)
    const uint32_t half = s.at(10, 30);   // (at half opacity over the ground: between the two)
    CHECK(std::abs(channel(half, 16) - (0xe0 + channel(kGround, 16)) / 2) <= 2);
    CHECK(s.at(30, 30) == kGround);   // (an href that isn't a data: URL: never read, nothing drawn)

    // (a document whose size isn't its viewBox, the viewBox not at 0, 0: the picture where its box is in the view - x
    // 20..30 of 10..30 is the right half - drawn twice as large; one too wide to make - 5000 across - none, no crash)
    const std::string wide = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAE4gAAAABCAYAAAAyEUSIAAAAMklEQVR42u3DQQ0AAAgEICMYwf6pronG8AMblelVVVVVVVVVVVVVVVVVVVVVVVVV9f8BnUc3USC+a/cAAAAASUVORK5CYII=";
    const std::string viewed = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\" viewBox=\"10 10 20 20\"><image x=\"20\" y=\"10\" width=\"10\" "
                               "height=\"10\" href=\"" +
                               red + "\"/><image x=\"10\" y=\"20\" width=\"10\" height=\"10\" href=\"" + wide + "\"/></svg>";
    const Shot v = shoot(c, 40, 40, [&](Canvas& c) { c.svg({ 0, 0, 40, 40 }, L"svg-image-viewed", viewed, 40, 40); });
    CHECK(v.at(21, 1) == 0xe02010);
    CHECK(v.at(38, 18) == 0xe02010);
    CHECK(v.at(18, 10) == kGround);
    CHECK(v.at(21, 22) == kGround);
    CHECK(v.at(10, 30) == kGround);   // (the picture too wide: not drawn)
}

// A nested <svg> (Linux's renderer): a viewport of its own - its content mapped by its viewBox into its box and clipped
// to it, as a formula's stretched delimiters are written (MathJax's)
TEST_CASE("Canvas svg: a nested svg's content drawn in its viewport by its viewBox, clipped to it", "[canvas][svg]")
{
    const std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 40 40\">"
                            "<g transform=\"translate(5 0)\"><svg x=\"5\" y=\"10\" width=\"20\" height=\"10\" viewBox=\"100 0 10 10\" preserveAspectRatio=\"none\">"
                            "<rect x=\"0\" y=\"0\" width=\"1000\" height=\"5\" fill=\"#ff0000\"/></svg></g>"
                            "<svg x=\"0\" y=\"20\" width=\"20\" height=\"5\" viewBox=\"0 0 10 10\"><rect width=\"10\" height=\"10\" fill=\"#00ff00\"/>"
                            "<svg x=\"0\" y=\"0\" width=\"5\" height=\"10\"><rect width=\"20\" height=\"10\" fill=\"#0000ff\"/></svg></svg>"
                            "<rect x=\"0\" y=\"30\" width=\"40\" height=\"10\" fill=\"#ff00ff\"/></svg>";
    Canvas c;
    REQUIRE(c.initialiseOffscreen(80, 80, 96));
    const Shot s = shoot(c, 80, 80, [&](Canvas& c) { c.svg({ 0, 0, 80, 80 }, L"svg-nested", doc, 40, 40); });
    CHECK(s.at(22, 22) == 0xff0000);   // (its box from 10, 10 to 30, 20, twice the size: the viewBox's top half red)
    CHECK(s.at(58, 28) == 0xff0000);
    CHECK(s.at(18, 22) == kGround);   // (clipped at its left and right, however wide the content)
    CHECK(s.at(62, 22) == kGround);
    CHECK(s.at(30, 32) == kGround);   // (below the half drawn)
    CHECK(s.at(4, 45) == kGround);
    CHECK(s.at(44, 45) == kGround);
    CHECK(s.at(17, 45) == 0x0000ff);   // (the inner one's, its half of the outer's viewBox)
    CHECK(s.at(23, 45) == 0x00ff00);
    CHECK(s.at(2, 62) == 0xff00ff);   // (what follows: neither moved nor clipped)
    CHECK(s.at(78, 78) == 0xff00ff);
}

// A clip-path's shapes are in the coordinates of the element that refers to it (SVG's userSpaceOnUse): its transforms
// move the clip with it, those around the <clipPath> do not
TEST_CASE("Canvas svg: a clip-path in the referring element's coordinates", "[canvas][svg]")
{
    const std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 100 100\">"
                            // (defined at the root, referred to under a translate: at 30..50 across)
                            "<clipPath id=\"a\"><rect x=\"10\" y=\"10\" width=\"20\" height=\"20\"/></clipPath>"
                            "<g transform=\"translate(20 0)\"><g clip-path=\"url(#a)\"><rect width=\"100\" height=\"100\" fill=\"#ff0000\"/></g></g>"
                            // (defined under a transform of its own groups', referred to outside them: where it says, at 60..80, 10..30)
                            "<g transform=\"translate(0 50)\"><clipPath id=\"b\"><rect x=\"60\" y=\"10\" width=\"20\" height=\"20\"/></clipPath></g>"
                            "<rect clip-path=\"url(#b)\" width=\"100\" height=\"100\" fill=\"#00ff00\"/>"
                            // (the referring shape's own transform, after the attribute; the clipPath's own too; defined after use)
                            "<rect clip-path=\"url(#c)\" transform=\"translate(0 40)\" width=\"100\" height=\"60\" fill=\"#0000ff\"/>"
                            "<defs><clipPath id=\"c\" transform=\"translate(5 0)\"><rect x=\"5\" y=\"10\" width=\"20\" height=\"20\"/></clipPath></defs>"
                            // (a group's clip stays where the group's coordinates put it, whatever its children's transforms)
                            "<g clip-path=\"url(#a)\" transform=\"translate(60 60)\"><rect transform=\"translate(-60 -60)\" width=\"100\" height=\"100\" fill=\"#ff00ff\"/></g></svg>";
    Canvas c;
    REQUIRE(c.initialiseOffscreen(100, 100, 96));
    const Shot s = shoot(c, 100, 100, [&](Canvas& c) { c.svg({ 0, 0, 100, 100 }, L"svg-clip-space", doc, 100, 100); });
    CHECK(s.at(40, 20) == 0xff0000);
    CHECK(s.at(20, 20) == kGround);
    CHECK(s.at(70, 20) == 0x00ff00);
    CHECK(s.at(70, 65) == kGround);
    CHECK(s.at(20, 60) == 0x0000ff);   // (10..30 across, 50..70 down)
    CHECK(s.at(7, 60) == kGround);
    CHECK(s.at(20, 20) == kGround);
    CHECK(s.at(80, 80) == 0xff00ff);   // (70..90 both ways)
    CHECK(s.at(65, 65) == kGround);
}

// ... and the clip goes with the viewBox, as what it clips does
TEST_CASE("Canvas svg: a clip path scaled and moved with the viewBox", "[canvas][svg]")
{
    const std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\" viewBox=\"10 10 20 20\"><clipPath id=\"a\"><rect x=\"20\" y=\"10\" "
                            "width=\"10\" height=\"10\"/></clipPath><rect clip-path=\"url(#a)\" width=\"100\" height=\"100\" fill=\"#ff0000\"/></svg>";
    Canvas c;
    REQUIRE(c.initialiseOffscreen(40, 40, 96));
    const Shot s = shoot(c, 40, 40, [&](Canvas& c) { c.svg({ 0, 0, 40, 40 }, L"svg-clip-viewbox", doc, 40, 40); });
    CHECK(s.at(30, 10) == 0xff0000);   // (the right half's top)
    CHECK(s.at(22, 18) == 0xff0000);
    CHECK(s.at(10, 10) == kGround);
    CHECK(s.at(30, 30) == kGround);
}

// A clip on the root holds whatever its children are clipped to besides, and stays in the root's coordinates
TEST_CASE("Canvas svg: the root's clip path holds with its children's own", "[canvas][svg]")
{
    const std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 40 40\" clip-path=\"url(#top)\"><clipPath id=\"top\"><rect width=\"40\" height=\"20\"/></clipPath>"
                            "<clipPath id=\"left\"><rect width=\"20\" height=\"40\"/></clipPath><g clip-path=\"url(#left)\"><rect width=\"40\" height=\"40\" fill=\"#ff0000\"/></g>"
                            "<g transform=\"translate(20 0)\"><rect y=\"10\" width=\"20\" height=\"30\" fill=\"#00ff00\"/></g></svg>";
    Canvas c;
    REQUIRE(c.initialiseOffscreen(40, 40, 96));
    const Shot s = shoot(c, 40, 40, [&](Canvas& c) { c.svg({ 0, 0, 40, 40 }, L"svg-clip-root", doc, 40, 40); });
    CHECK(s.at(10, 10) == 0xff0000);
    CHECK(s.at(10, 30) == kGround);
    CHECK(s.at(30, 15) == 0x00ff00);
    CHECK(s.at(30, 30) == kGround);
}

// A clip referred to under thousands of transforms is kept once, placed as it is drawn
TEST_CASE("Canvas svg: a clip path referred to under many transforms", "[canvas][svg]")
{
    std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 40 40\"><clipPath id=\"a\">";
    for (int i = 0; i < 2000; ++i) doc += "<rect width=\"20\" height=\"1\"/>";
    doc += "</clipPath>";
    for (int i = 0; i < 2000; ++i) doc += "<g transform=\"translate(" + std::to_string(i % 20) + " " + std::to_string(i % 37) + ")\" clip-path=\"url(#a)\"/>";
    doc += "<g transform=\"translate(10 10)\" clip-path=\"url(#a)\"><rect width=\"40\" height=\"40\" fill=\"#ff0000\"/></g>"
           "<g transform=\"scale(0)\" clip-path=\"url(#a)\"><rect width=\"40\" height=\"40\" fill=\"#00ff00\"/></g>"
           "<rect y=\"30\" width=\"10\" height=\"10\" fill=\"#0000ff\"/></svg>";
    Canvas c;
    REQUIRE(c.initialiseOffscreen(40, 40, 96));
    const Shot s = shoot(c, 40, 40, [&](Canvas& c) { c.svg({ 0, 0, 40, 40 }, L"svg-clip-many", doc, 40, 40); });
    CHECK(s.at(15, 10) == 0xff0000);
    CHECK(s.at(15, 12) == kGround);
    CHECK(s.at(5, 35) == 0x0000ff);   // (a clip flattened to nothing leaves the rest drawn)
}

// A <use> draws the element it refers to where it says, with its own paint - nanosvg has none, so they are expanded first
TEST_CASE("Canvas svg: a use draws what it refers to, in its place, with what it passes on", "[canvas][svg]")
{
    const std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 60 40\">"
                            "<defs><rect id=\"r\" width=\"10\" height=\"10\"/><g id='pair'><use href='#r'/><use xlink:href='#r' x='10' fill='#0000ff'/></g></defs>"
                            "<use href=\"#r\" x=\"5\" y=\"5\" fill=\"#ff0000\"/>"
                            "<use xlink:href='#pair' transform='translate(30 20)' fill='#00ff00'/>"
                            "<use href=\"#none\"/></svg>";
    Canvas c;
    REQUIRE(c.initialiseOffscreen(60, 40, 96));
    const Shot s = shoot(c, 60, 40, [&](Canvas& c) { c.svg({ 0, 0, 60, 40 }, L"svg-use", doc, 60, 40); });
    CHECK(s.at(10, 10) == 0xff0000);
    CHECK(s.at(2, 2) == kGround);   // (the definition itself is not drawn)
    CHECK(s.at(35, 25) == 0x00ff00);
    CHECK(s.at(45, 25) == 0x0000ff);
}
#endif

TEST_CASE("a kept picture's version is its place's too: the same drawing moved is recorded again where it is", "[canvas][kept]")
{
    using ooidget_ui::Canvas;
    const uint64_t v = 0x1234;
    CHECK(Canvas::placedVersion(v, { 10, 20, 30, 40 }) == Canvas::placedVersion(v, { 10, 20, 30, 40 }));
    CHECK(Canvas::placedVersion(v, { 10, 20, 30, 40 }) == Canvas::placedVersion(v, { 10, 20, 99, 99 }));   // (its size is the version's)
    CHECK(Canvas::placedVersion(v, { 10, 20, 30, 40 }) != Canvas::placedVersion(v, { 10, 30, 30, 40 }));   // (scrolled)
    CHECK(Canvas::placedVersion(v, { 10, 20, 30, 40 }) != Canvas::placedVersion(v, { 11, 20, 30, 40 }));
    CHECK(Canvas::placedVersion(v, { 10, 20, 30, 40 }) != Canvas::placedVersion(v + 1, { 10, 20, 30, 40 }));
}
