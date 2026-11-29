// Linux's GPU path (compat/d2dshim_gl.cpp): a window's frame drawn on the graphics card as Cairo draws it. The same frames
// through a window's swap chain - on the card: NanoVG on OpenGL ES 3, Mesa's surfaceless EGL, no compositor needed - and
// offscreen (Cairo), compared pixel by pixel. Where the CPU's frame is flat (a pixel's 3 x 3 alike) within 2 levels, the
// parity tests' tolerance; at edges (NanoVG's antialiasing is a fringe, Cairo's exact coverage) most within a few levels.
// Skipped with no GPU: built without EGL, OOIDGET_UI_GPU=0, or a software renderer (OOIDGET_UI_GPU=1: that one too).
// OOIDGET_GPU_OUT=<dir>: each pair kept (name.gpu.bgra, name.cpu.bgra: width, height, then the pixels) to look at.
#include <catch2/catch_test_macros.hpp>
#include "OffscreenWindow.h"
#include "ConformanceCases.h"
#include "OoidgetHost.h"
#include <filesystem>
#include "../compat/d2dshim_gl.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <string>

extern int d2dshim_patchMisses;   // (d2dshim's: text patches drawn anew)

using namespace ooidget_ui;

namespace {
constexpr unsigned W = 960, H = 600;
struct Frame {
    std::vector<uint32_t> px;
    unsigned w = 0, h = 0;
};
// a frame drawn twice (its caches made, then used), the second captured
Frame drawn(Canvas& c, const std::function<void()>& draw)
{
    for (int pass = 0; pass < 2; ++pass) {
        c.captureNext = pass == 1;
        REQUIRE(c.begin());
        draw();
        REQUIRE(c.end());
    }
    return { c.captured, c.capturedW, c.capturedH };
}
// the first frame drawn, captured: its caches made in it (drawn's second frame only uses them)
Frame firstFrame(Canvas& c, const std::function<void()>& draw)
{
    c.captureNext = true;
    REQUIRE(c.begin());
    draw();
    REQUIRE(c.end());
    return { c.captured, c.capturedW, c.capturedH };
}
bool onCard()   // (this machine's windows draw on the GPU)
{
    offscreen::OffscreenWindow probe(8, 8);
    std::unique_ptr<d2dshim::gpu::Target> t(d2dshim::gpu::create(&probe, 8, 8));
    return t != nullptr;
}
struct Compared {
    size_t flat = 0, flatOff = 0, edge = 0, edgeOff = 0;   // (flat: within 2 levels; an edge: within 16)
    int flatWorst = 0;
};
int channelDiff(uint32_t a, uint32_t b)
{
    int d = 0;
    for (int s = 0; s < 24; s += 8) d = std::max(d, std::abs((int)((a >> s) & 255) - (int)((b >> s) & 255)));
    return d;
}
Compared compare(const Frame& gpu, const Frame& cpu)
{
    Compared c;
    for (unsigned y = 1; y + 1 < cpu.h; ++y)
        for (unsigned x = 1; x + 1 < cpu.w; ++x) {
            const size_t i = (size_t)y * cpu.w + x;
            bool flat = true;
            for (int j = -1; j <= 1 && flat; ++j)
                for (int k = -1; k <= 1 && flat; ++k) flat = cpu.px[(size_t)((int)y + j) * cpu.w + (size_t)((int)x + k)] == cpu.px[i];
            const int d = channelDiff(gpu.px[i], cpu.px[i]);
            if (flat) {
                ++c.flat;
                c.flatOff += d > 2;
                c.flatWorst = std::max(c.flatWorst, d);
            } else {
                ++c.edge;
                c.edgeOff += d > 16;
            }
        }
    return c;
}
void keep(const std::string& name, const Frame& f)
{
    const char* dir = std::getenv("OOIDGET_GPU_OUT");
    if (!dir) return;
    std::ofstream o(std::string(dir) + "/" + name + ".bgra", std::ios::binary);
    o.write((const char*)&f.w, 4);
    o.write((const char*)&f.h, 4);
    o.write((const char*)f.px.data(), (std::streamsize)f.px.size() * 4);
}
// the card's frame against the CPU's, pixel by pixel
void expectAlike(const std::string& name, const Frame& g, const Frame& c)
{
    REQUIRE(g.w == c.w);
    REQUIRE(g.h == c.h);
    keep(name + ".gpu", g);
    keep(name + ".cpu", c);
    const Compared k = compare(g, c);
    INFO(name << ": " << k.flatOff << " of " << k.flat << " flat pixels off by more than 2 (worst " << k.flatWorst << "), " << k.edgeOff << " of " << k.edge << " edge pixels by more than 16");
    CHECK(k.flat > 0);
    CHECK(k.flatOff * 1000 <= k.flat);   // (1 in 1000 at most: a flat pixel beside a shape's edge, the fringe a pixel out)
    CHECK(k.edgeOff * 20 <= k.edge);   // (5% at most)
}
// the frame drawn by both, and compared
void check(const std::string& name, const std::function<void(Canvas&)>& draw)
{
    static offscreen::OffscreenWindow window(W, H);
    static Canvas gpu, cpu;
    static const bool ready = gpu.initialise(&window) && cpu.initialiseOffscreen(W, H, 96);
    REQUIRE(ready);
    const Frame g = drawn(gpu, [&] { draw(gpu); }), c = drawn(cpu, [&] { draw(cpu); });
    REQUIRE(g.w == W);
    expectAlike(name, g, c);
}
// a toolbar's toggle, as the app's: a group (a bitmap target on the card) with an SVG icon in it - rasterised the first time
// it is drawn, by a bitmap target's frame begun and ended inside the group's - then more of the group drawn after it
void groupedIcon(Canvas& c, const std::wstring& key, float w)
{
    c.fill({ 0, 0, w, 400 }, 0x202024);
    REQUIRE(c.pushGroup(0, { 0, 0, w, 400 }));
    c.fill({ 16, 16, w - 32, 64 }, 0x3a3a40, 1, 10);
    c.svg({ 28, 24, 48, 48 }, key, R"(<svg viewBox="0 0 24 24"><rect x="3" y="3" width="7" height="7" fill="#ffffff"/><rect x="14" y="14" width="7" height="7" fill="#ffffff"/></svg>)", 24, 24);
    c.fill({ 96, 24, 240, 48 }, 0x40a0ff, 1, 8);   // (the group's drawing after the icon's raster)
    c.popGroup();
}
// what the canvas draws, a few of each: shapes, strokes, gradients, clips, layers, text, SVG, a cached drawing (a sprite: a
// bitmap target on the card), dashes (Cairo's, in a patch)
void sheet(Canvas& c)
{
    c.fill({ 0, 0, (float)W, (float)H }, 0x202024);
    c.fill({ 20, 20, 120, 80 }, 0x3070d0);
    c.fill({ 160, 20, 120, 80 }, 0xd07030, .6f, 12);
    c.ellipse(360, 60, 50, 36, 0x30a070);
    c.outline({ 440, 20, 120, 80 }, 0xffffff, 3, 8);
    c.line(580, 20, 700, 100, 0xffd040, 4);
    c.arc(780, 60, 36, 30, 300, 0x40c0ff, 6, 1, true);
    c.gradient({ 20, 120, 260, 80 }, 0xff4040, 0x4040ff, 1, 1, 10);
    c.radial(400, 160, 90, 40, 400, 160, { { 0, 0xffffff, 1 }, { .6f, 0x40a0ff, 1 }, { 1, 0x102040, 1 } });
    c.linearFill({ 520, 120, 260, 80 }, 520, 120, 780, 200, { { 0, 0x30c060, 1 }, { .5f, 0xc0c030, .7f }, { 1, 0xc03060, 1 } }, 6);
    c.clipRounded({ 20, 220, 260, 120 }, 24);
    c.fill({ 0, 200, 320, 200 }, 0x8040c0);
    c.unclip();
    c.fade({ 300, 220, 260, 120 }, .5f);
    c.fill({ 300, 220, 260, 120 }, 0xffffff);
    c.circle(430, 280, 40, 0xff0000);
    c.unclip();
    c.cachedDrawing(L"gpu-sheet-sprite", { 580, 220, 200, 120 }, [&](Rect r) {
        c.fill(r, 0x304050, 1, 10);
        c.circle(r.x + r.w / 2, r.y + r.h / 2, 40, 0xffcc00);
    });
    c.text({ 20, 360, 400, 30 }, L"Ooidget on the GPU - 128 BPM", 18, 0xffffff, true);
    c.text({ 20, 400, 400, 24 }, L"lanes, clips, curves", 13, 0xb0b0b8);
    c.svg({ 440, 360, 120, 120 }, L"gpu-sheet-svg", R"(<svg viewBox="0 0 100 100"><circle cx="50" cy="50" r="40" fill="#40c0a0"/><path d="M20 80 L50 20 L80 80 Z" fill="#ffffff"/></svg>)", 100, 100);
    c.dashedOutline({ 600, 380, 180, 100 }, 0xffffff, 2, 6, 1, 6, 4, 0);
    c.polyline({ 20, 560, 120, 460, 220, 560, 320, 460 }, 0x80ff80, 3, 1, true);
}
}

TEST_CASE("GPU frames: drawn on the card as Cairo draws them", "[gpu]")
{
    if (!onCard()) SKIP("no GPU here (no EGL / GLES 3, OOIDGET_UI_GPU=0, or a software renderer)");
    check("sheet", sheet);
}

// The app's toolbar on Wayland at 1.25: the segmented toggle's icons drawn at twice their size by the window's top left. A
// bitmap target's frame inside another's (an icon's raster inside a group) went back to the window's framebuffer at its
// end, not the group's: the group's drawing after it went to the window, in the group's (supersampled) pixels.
TEST_CASE("GPU frames: a picture made inside a group, at 1.25 and after a resize", "[gpu]")
{
    if (!onCard()) SKIP("no GPU here (no EGL / GLES 3, OOIDGET_UI_GPU=0, or a software renderer)");
    constexpr float kDpi = 120;   // (a scale of 1.25)
    constexpr unsigned kNarrower = 120, kShorter = 40;   // (the nested KWin check's resize)
    offscreen::OffscreenWindow window(W, H);
    Canvas gpu, cpu;
    gpu.forcedDpi = kDpi;
    REQUIRE(gpu.initialise(&window));
    REQUIRE(cpu.initialiseOffscreen(W, H, kDpi));
    const auto both = [&](const std::string& name, const std::wstring& key) {
        const float dips = (float)window.w * 96 / kDpi;
        expectAlike(name, firstFrame(gpu, [&] { groupedIcon(gpu, key, dips); }), firstFrame(cpu, [&] { groupedIcon(cpu, key, dips); }));
    };
    both("grouped-icon", L"grouped-icon");
    window.w -= kNarrower;
    window.h -= kShorter;
    gpu.resize(window.w, window.h);
    REQUIRE(cpu.resizeOffscreen(window.w, window.h));
    both("grouped-icon-resized", L"grouped-icon-resized");   // (a new key: its raster made in this frame too)
}

namespace {
// A window target with two bitmap targets on it - a group, and an icon drawn inside it - their frames begun each inside the
// one before (a group's bitmap, and its icon's raster); each 32 px square
struct Nested {
    static constexpr unsigned kSide = 32;
    static constexpr uint32_t kRed = 0xffff0000;   // (BGRA, premultiplied: opaque red)
    offscreen::OffscreenWindow host{ kSide, kSide };
    std::unique_ptr<d2dshim::gpu::Target> window{ d2dshim::gpu::create(&host, kSide, kSide) };
    std::unique_ptr<d2dshim::gpu::Target> group{ window ? window->createSub(kSide, kSide) : nullptr };
    std::unique_ptr<d2dshim::gpu::Target> icon{ window ? window->createSub(kSide, kSide) : nullptr };
    void begin()
    {
        REQUIRE(window);
        REQUIRE(group);
        REQUIRE(icon);
        window->beginFrame();
        window->clear({ 0, 0, 0, 1 });
        group->beginFrame();
        icon->beginFrame();
    }
    static void fillRed(d2dshim::gpu::Target& t)
    {
        d2dshim::gpu::Brush red;
        red.colour = { 1, 0, 0, 1 };
        t.fill({ d2dshim::gpu::Shape::Rect, 0, 0, (float)kSide, (float)kSide }, red, {}, false, 0);
    }
    static size_t redPixels(d2dshim::gpu::Target& t)
    {
        std::vector<uint32_t> px(kSide * kSide);
        t.read(px.data());
        return (size_t)std::ranges::count(px, kRed);
    }
};
}

// A bitmap target destroyed while a frame begun inside its own is still open (a group's bitmap let go in the middle of its
// icon's raster): the inner frame's end resumes the frame below the one gone - the window's - not the target freed.
TEST_CASE("GPU frames: a target gone in the middle of a frame begun inside its own", "[gpu]")
{
    if (!onCard()) SKIP("no GPU here (no EGL / GLES 3, OOIDGET_UI_GPU=0, or a software renderer)");
    Nested n;
    n.begin();
    n.group.reset();
    n.icon->endFrame();
    Nested::fillRed(*n.window);   // (into the window's frame again)
    n.window->endFrame();
    CHECK(Nested::redPixels(*n.window) == Nested::kSide * Nested::kSide);
}

// The target drawing destroyed in the middle of its frame (an icon's raster let go): the frame it began inside - the
// group's - goes on, drawn into its own framebuffer.
TEST_CASE("GPU frames: the drawing target gone in the middle of its frame", "[gpu]")
{
    if (!onCard()) SKIP("no GPU here (no EGL / GLES 3, OOIDGET_UI_GPU=0, or a software renderer)");
    Nested n;
    n.begin();
    n.icon.reset();
    Nested::fillRed(*n.group);
    n.group->endFrame();
    n.window->endFrame();
    CHECK(Nested::redPixels(*n.group) == Nested::kSide * Nested::kSide);
}

namespace {
// a chapter's worth of prose, as one paragraph
std::wstring chapterText(int sentences)
{
    std::wstring text;
    for (int i = 0; i < sentences; ++i) text += L"The member initializer list runs before the constructor body, so use it rather than assigning. ";
    return text;
}
// a white page with a chapter wrapped in a box of the given width, kTall units tall - taller than the card keeps whole at a
// scale of 2 -, drawn on the card and by Cairo and compared: twice, the second frame from what the card kept of the first;
// then scrolled, drawn anew
void tallParagraphAlike(const std::string& name, float width)
{
    constexpr float kDpi = 192;
    constexpr float kTall = 3000;   // (6000 px at this scale)
    const std::wstring chapter = chapterText(300);
    offscreen::OffscreenWindow window(W, H);
    Canvas gpu, cpu;
    gpu.forcedDpi = kDpi;
    REQUIRE(gpu.initialise(&window));
    REQUIRE(cpu.initialiseOffscreen(W, H, kDpi));
    float top = 20;
    const auto page = [&](Canvas& c) {
        c.fill({ 0, 0, W * 96 / kDpi, H * 96 / kDpi }, 0xffffff);
        c.paragraph({ 20, top, width, kTall }, chapter, 15, 0x1a1a1a, true);
    };
    expectAlike(name, drawn(gpu, [&] { page(gpu); }), drawn(cpu, [&] { page(cpu); }));
    top = -37;   // (scrolled: its band drawn anew)
    expectAlike(name + "-scrolled", drawn(gpu, [&] { page(gpu); }), drawn(cpu, [&] { page(cpu); }));
}
// (the card's largest image side forced for a test, the card's own again after it)
struct ForcedImageSide {
    explicit ForcedImageSide(int side) { d2dshim::gpu::forceMaxImageSideForTests(side); }
    ~ForcedImageSide() { d2dshim::gpu::forceMaxImageSideForTests(0); }
    ForcedImageSide(const ForcedImageSide&) = delete;
    ForcedImageSide& operator=(const ForcedImageSide&) = delete;
};
}

// The app's chapter editor at a scale of 2: a chapter wrapped in a box taller than the card's largest kept picture (4096 px a
// side), its first lines in sight. The card keeps a text's picture whole, so one that big was not drawn at all - a blank
// chapter; it is drawn as the CPU draws it.
TEST_CASE("GPU frames: a wrapped text taller than the largest kept picture", "[gpu]")
{
    if (!onCard()) SKIP("no GPU here (no EGL / GLES 3, OOIDGET_UI_GPU=0, or a software renderer)");
    tallParagraphAlike("tall-paragraph", 400);
}

// The same on a card that takes images only 512 px a side: what is seen of the text (1844 x 1162 px of the 1920 x 1200
// frame) drawn in 4 x 3 tiles, each where it belongs.
TEST_CASE("GPU frames: a wrapped text too big to keep drawn in tiles the card takes", "[gpu]")
{
    if (!onCard()) SKIP("no GPU here (no EGL / GLES 3, OOIDGET_UI_GPU=0, or a software renderer)");
    const ForcedImageSide side(512);
    tallParagraphAlike("tall-paragraph-tiled", 920);
}

// A paragraph of styled runs, as the app's reader draws: on the card one picture kept by what it shows, against Cairo's
// frame drawn glyph by glyph - as first made, moved by whole units (the same picture, none made anew), in another ink
// (never the old picture), and after more pictures than their byte cap holds.
TEST_CASE("GPU frames: a paragraph's runs drawn as one picture", "[gpu]")
{
    if (!onCard()) SKIP("no GPU here (no EGL / GLES 3, OOIDGET_UI_GPU=0, or a software renderer)");
    OoidgetHost host;
    std::string ink = "#1a1a1a";
    float top = 20, size = 17;
    int lines = 1;
    const auto page = [&](Canvas& c) {
        nlohmann::json layers = nlohmann::json::array();
        for (int i = 0; i < lines; ++i)
            layers.push_back({ { "box", { 20, top + (float)i, 880, 60 } },
                               { "size", size },
                               { "color", ink },
                               { "runs", nlohmann::json::array({ { { "text", "'" + std::to_string(i) + " The member initializer list runs before the constructor body, so use it. '" } },
                                                                 { { "text", "'Bold words follow here.'" }, { "weight", 700 } } }) } });
        const nlohmann::json def = { { "size", { (float)W, (float)H } }, { "layers", layers } };
        c.fill({ 0, 0, (float)W, (float)H }, 0xffffff);
        host.draw(c, def, { 0, 0, (float)W, (float)H }, {}, 1);
    };
    const bool pictures = !d2dshim::gpu::sceneSelected();   // (the scene renderer keeps none: its frames compared alone)
    check("runs-group", page);
    const uint64_t made = d2dshim_patchMisses;
    top = 60;
    check("runs-group-moved", page);
    if (pictures) CHECK(d2dshim_patchMisses == made);
    ink = "#c02020";
    check("runs-group-recoloured", page);
    if (pictures) CHECK(d2dshim_patchMisses > made);
    ink = "#1a1a1a";
    top = 20;
    check("runs-group-again", page);
    if (!pictures) return;
    // Twenty pictures of 200 KB or more a frame, each line its own, a new ink each of 40 frames - frames too few for age alone to prune the
    // first -, together past the byte cap: only it lets the first go.
    size = 30;
    lines = 20;
    offscreen::OffscreenWindow window(W, H);
    Canvas card;
    REQUIRE(card.initialise(&window));
    const auto inked = [&](int i) {
        char hex[8];
        std::snprintf(hex, sizeof hex, "#%06x", i);
        ink = hex;
        firstFrame(card, [&] { page(card); });
    };
    for (int i = 1; i <= 40; ++i) inked(i);
    const int before = d2dshim_patchMisses;
    inked(40);
    CHECK(d2dshim_patchMisses == before);
    inked(1);
    CHECK(d2dshim_patchMisses > before);
}

// What a frame of such a text costs on the card (not run by default: a measure, its times printed): a chapter 10 000 units
// tall - 20 000 px at a scale of 2 - in windows of 2360 x 1560, 3840 x 2160 and 5120 x 2880 px, in a column 720 wide (as
// The app's editor) and across the window; still, and then scrolled a unit a frame.
TEST_CASE("GPU frames: the cost of a wrapped text taller than the largest kept picture", "[.gpu-tall-cost]")
{
    if (!onCard()) SKIP("no GPU here (no EGL / GLES 3, OOIDGET_UI_GPU=0, or a software renderer)");
    constexpr float kDpi = 192, kTall = 10000, kSide = 56;
    constexpr int kFrames = 120;
    const std::wstring chapter = chapterText(1000);
    for (const auto [pw, ph] : { std::pair{ 2360u, 1560u }, std::pair{ 3840u, 2160u }, std::pair{ 5120u, 2880u } }) {
        const float w = pw * 96 / kDpi, h = ph * 96 / kDpi;
        offscreen::OffscreenWindow window(pw, ph);
        Canvas gpu;
        gpu.forcedDpi = kDpi;
        REQUIRE(gpu.initialise(&window));
        const auto msPerFrame = [&](float columnWidth, float scrollPerFrame) {
            const auto start = std::chrono::steady_clock::now();
            for (int f = 0; f < kFrames; ++f) {
                REQUIRE(gpu.begin());
                gpu.fill({ 0, 0, w, h }, 0xffffff);
                gpu.paragraph({ (w - columnWidth) / 2, 60 - f * scrollPerFrame, columnWidth, kTall }, chapter, 15, 0x1a1a1a, true);
                REQUIRE(gpu.end());
            }
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / kFrames;
        };
        for (const float column : { 720.f, w - 2 * kSide }) {
            msPerFrame(column, 0);   // (its layout made, and the card warm)
            const double still = msPerFrame(column, 0), scrolled = msPerFrame(column, 1);
            std::printf("a wrapped text 20000 px tall, %u x %u px, column %.0f units: %.2f ms a frame still, %.2f ms scrolled\n", pw, ph, column, still, scrolled);
        }
    }
}

namespace {
using ooidget_conformance::json;
namespace fs = std::filesystem;

struct VisualDiff { double mean, over24; };

VisualDiff visualDiff(const Frame& a, const Frame& b)
{
    REQUIRE(a.w == b.w);
    REQUIRE(a.h == b.h);
    REQUIRE(a.px.size() == b.px.size());
    REQUIRE(!a.px.empty());
    size_t over24 = 0;
    uint64_t absolute = 0;
    for (size_t i = 0; i < a.px.size(); ++i) {
        int maximum = 0;
        for (int shift = 0; shift < 32; shift += 8) {
            const int delta = std::abs((int)((a.px[i] >> shift) & 255) - (int)((b.px[i] >> shift) & 255));
            absolute += delta;
            maximum = std::max(maximum, delta);
        }
        over24 += maximum > 24;
    }
    return { (double)absolute / (4 * a.px.size()), (double)over24 / a.px.size() };
}

void checkVisual(const std::string& name, const Frame& g, const Frame& c)
{
    const auto [mean, over24] = visualDiff(g, c);
    if (std::getenv("OOIDGET_GPU_OUT")) {
        keep(name + ".gpu", g);
        keep(name + ".cpu", c);
    }
    std::printf("visual %s mean=%.4f over24=%.4f%%\n", name.c_str(), mean, over24 * 100);
    INFO(name);
    CHECK(mean <= 2);
    CHECK(over24 <= .02);
}

struct VisualCanvases {
    offscreen::OffscreenWindow window;
    Canvas gpu, cpu;
    OoidgetHost gpuHost, cpuHost;

    VisualCanvases(unsigned w, unsigned h) : window(w, h)
    {
        REQUIRE(gpu.initialise(&window));
        REQUIRE(cpu.initialiseOffscreen(w, h, 96));
    }
    bool check(const std::string& name, const ooidget::Frame& frame)
    {
        const auto draw = [&](Canvas& c, OoidgetHost& h) {
            return drawn(c, [&] {
                c.clear(0x242834);
                h.paintFrame(c, frame);
            });
        };
        const auto g = draw(gpu, gpuHost), c = draw(cpu, cpuHost);
        const bool drawable = std::ranges::any_of(c.px, [](uint32_t p) { return p != 0xff242834; });
        if (drawable) checkVisual(name, g, c);
        else CHECK(g.px == c.px);
        return drawable;
    }
};

size_t checkSpecScene(const json& test, const std::string& name)
{
    using ooidget::Core;
    const auto& components = test["components"];
    const auto modules = test.value("modules", json::object());
    const Core::ModuleOf from = [&](const std::string& n) { return modules.value(n, std::string()); };
    std::vector<std::string> names;
    for (const auto& [n, value] : modules.items()) names.push_back(n);
    std::map<std::string, json> runtime;
    for (const auto& [n, value] : components.items()) runtime[n] = Core::runtimeWidget(value, n, from, names);
    const Core::Resolve resolve = [&](const std::string& n) -> const json* {
        const auto found = runtime.find(n);
        return found == runtime.end() ? nullptr : &found->second;
    };
    const auto& root = runtime.at(test["root"].get<std::string>());
    const Rect area{ 0, 0, test["size"][0].get<float>(), test["size"][1].get<float>() };
    Core core;
    core.fillArea = true;
    core.styles = test.value("styles", json::object());
    core.tokens = ooidget_conformance::resolvedTokens(test);
    core.behaviourOf = [&](const std::string& n) { return components.contains(n) ? Core::sharedInteraction(components[n]) : std::string(); };
    ooidget_conformance::Scene scene{ core, root, area, resolve };
    VisualCanvases canvases((unsigned)std::ceil(area.w), (unsigned)std::ceil(area.h));
    size_t drawable = 0;
    int index = 0;
    for (const auto& step : test["steps"]) {
        const double now = 16.0 * ++index;
        core.frame(root, area, resolve, 1, 1, now);
        scene.input(step, now);
        const auto frame = core.frame(root, area, resolve, 1, 1, now);
        drawable += canvases.check(name + "." + std::to_string(index), frame);
    }
    return drawable;
}
}

TEST_CASE("scene visual: retained shadows, borders, text and an ordered path fallback", "[.scene-visual]")
{
    if (!onCard()) SKIP("no EGL/GLES target");
    const auto widget = json::parse(R"({
        "size": [268, 190],
        "layers": [
            { "shape": "rect", "box": [18, 15, 232, 153], "radius": [16, 10, 16, 8],
              "effects": [
                { "type": "dropShadow", "x": 2, "y": 4, "blur": 16, "color": "#000000", "opacity": 0.72 },
                { "type": "fill", "color": "#4568ab" },
                { "type": "stroke", "color": "#aad7fa", "width": 2 }
              ] },
            { "shape": "path", "d": "M 132 25 L 232 138 L 132 158 Z",
              "effects": [{ "type": "fill", "color": "#762476", "opacity": 0.75 }] },
            { "text": "'Repeated letters'", "box": [32, 68, 180, 32], "size": 18, "color": "#ffffff" }
        ] })");
    ooidget::Core core;
    core.fillArea = true;
    VisualCanvases canvases(300, 220);
    for (const float x : { 0.f, 12.f }) {
        const Rect area{ x, 0, 268, 190 };
        const auto frame = core.frame(widget, area, {}, 1, 1, 0);
        REQUIRE(canvases.check(x ? "primitives-moved" : "primitives", frame));
    }
}

TEST_CASE("scene visual: backdrop fallback reads pending scene instances", "[.scene-visual]")
{
#if OOIDGET_UI_GL
    if (!d2dshim::gpu::sceneSelected() || !onCard()) SKIP("enable the GLES scene renderer");
    const auto widget = json::parse(R"({
        "size": [160, 100],
        "layers": [
            { "shape": "rect", "effects": [{ "type": "fill", "color": "#bd5433" }] },
            { "shape": "rect", "box": [70, 0, 90, 100],
              "effects": [{ "type": "fill", "color": "#4883ab" }] },
            { "shape": "rect", "box": [30, 20, 105, 55],
              "effects": [{ "type": "backdrop", "blur": 14 }] }
        ] })");
    ooidget::Core core;
    core.retain = false;
    core.fillArea = true;
    VisualCanvases canvases(160, 100);
    REQUIRE(canvases.check("backdrop-order", core.frame(widget, { 0, 0, 160, 100 }, {}, 1, 1, 0)));
#else
    SKIP("built without GLES");
#endif
}

TEST_CASE("scene visual: draw steps from spec conformance", "[.scene-visual]")
{
    if (!onCard()) SKIP("no EGL/GLES target");
    const char* suite = std::getenv("OOIDGET_CONFORMANCE");
    if (!suite || !fs::is_directory(fs::path(suite) / "tests")) SKIP("set OOIDGET_CONFORMANCE");
    size_t cases = 0, drawable = 0;
    for (const auto& entry : fs::directory_iterator(fs::path(suite) / "tests")) {
        std::ifstream stream(entry.path());
        const auto file = json::parse(stream);
        size_t index = 0;
        for (const auto& test : file["cases"]) {
            if (test.value("kind", std::string()) != "scene") continue;
            const auto name = entry.path().stem().string() + "." + std::to_string(++index);
            drawable += checkSpecScene(test, name);
            ++cases;
        }
    }
    std::printf("visual conformance: %zu drawable steps across %zu scene cases\n", drawable, cases);
    CHECK(drawable > 0);
}
