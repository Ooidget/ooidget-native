// The sprite font's lettering, opt-in snapped: with snap its baseline lands on a device pixel row at any scaling (the cap
// height and the width untouched); by default, and in a turned or skewed view, it is drawn where it falls.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "Canvas.h"
#include <cmath>
#include <memory>

using namespace ooidget_ui;

namespace {
constexpr unsigned kW = 300, kH = 200;
constexpr float kOx = 3.3f, kOy = 1.7f;   // (a view's offset that is no whole pixel)

// a capital that is one flat box: as tall as the cap height, four across
Canvas::SvgFont blockFont()
{
    Canvas::SvgFont f;
    f.glyphs[L'H'] = { 400, "M0 0H400V100H0Z" };
    return f;
}
std::unique_ptr<Canvas> canvasAt(float dpi)
{
    auto c = std::make_unique<Canvas>();
    REQUIRE(c->initialiseOffscreen(kW, kH, dpi));
    c->addFont(L"block", blockFont());
    return c;
}
template <class Draw> void draw(Canvas& c, float dipW, float dipH, Draw&& d)
{
    c.captureNext = true;
    c.begin();
    c.fill({ 0, 0, dipW, dipH }, 0x000000, 1);
    d();
    REQUIRE(c.end());
}
int ink(const Canvas& c, unsigned x, unsigned y) { return (c.captured[y * c.capturedW + x] >> 8) & 255; }
// the column through the glyph's middle: rows it covers fully, rows it only part covers, and the row under its foot
struct Column { int full = 0, partial = 0, foot = 0; };
Column columnAt(const Canvas& c, unsigned x)
{
    Column k;
    for (unsigned y = 0; y < c.capturedH; ++y) {
        const int v = ink(c, x, y);
        if (v >= 250) {
            ++k.full;
            k.foot = (int)y + 1;
        } else if (v > 5) ++k.partial;
    }
    return k;
}
double area(const Canvas& c)   // (the ink drawn, in whole pixels' worth)
{
    double sum = 0;
    for (unsigned y = 0; y < c.capturedH; ++y)
        for (unsigned x = 0; x < c.capturedW; ++x) sum += ink(c, x, y) / 255.0;
    return sum;
}
// the ink's first and last column on the row through the glyphs, and its first and last row
struct Extent { int left = -1, right = -1, top = -1, bottom = -1; };
Extent extent(const Canvas& c)
{
    Extent e;
    for (unsigned y = 0; y < c.capturedH; ++y)
        for (unsigned x = 0; x < c.capturedW; ++x)
            if (ink(c, x, y) > 5) {
                if (e.left < 0 || (int)x < e.left) e.left = (int)x;
                if ((int)x > e.right) e.right = (int)x;
                if (e.top < 0) e.top = (int)y;
                e.bottom = (int)y;
            }
    return e;
}
}

TEST_CASE("fontText: the default draws where it falls, byte for byte", "[fonttext]")
{
    const float dpi = GENERATE(96.f, 144.f);
    const auto c = canvasAt(dpi);
    const float dip = dpi / 96;
    for (const bool cached : { false, true }) {
        const auto render = [&](auto&& call) {
            draw(*c, kW / dip, kH / dip, [&] {
                c->pushView(1.37f, kOx, kOy);
                call();
                c->popTransform();
            });
            return c->captured;
        };
        const auto plain = render([&] { c->fontText(10.4f, 30.37f, L"HH", L"block", 11.3f, 0xffffff, 'l', 0, cached); });
        const auto off = render([&] { c->fontText(10.4f, 30.37f, L"HH", L"block", 11.3f, 0xffffff, 'l', 0, cached, 1, false); });
        const auto on = render([&] { c->fontText(10.4f, 30.37f, L"HH", L"block", 11.3f, 0xffffff, 'l', 0, cached, 1, true); });
        CHECK(plain == off);
        CHECK(plain != on);
    }
}

TEST_CASE("fontText: snap puts the baseline on a pixel row at any scaling", "[fonttext]")
{
    const float dpi = GENERATE(96.f, 120.f, 144.f, 168.f);
    const auto c = canvasAt(dpi);
    const float dip = dpi / 96;
    for (const float zoom : { 1.f, 1.25f, 1.37f })
        for (const float cap : { 8.6f, 11.3f, 13.f })
            for (const float baseline : { 30.f, 30.37f, 30.5f, 30.81f })
                for (const bool cached : { false, true }) {
                    draw(*c, kW / dip, kH / dip, [&] {
                        c->pushView(zoom, kOx, kOy);
                        c->fontText(10.4f, baseline, L"H", L"block", cap, 0xffffff, 'l', 0, cached, 1, true);
                        c->popTransform();
                    });
                    const float k = zoom * dip;
                    const Column col = columnAt(*c, (unsigned)((10.4f * zoom + kOx) * dip + 2 * cap * k));
                    INFO("dpi " << dpi << " zoom " << zoom << " cap " << cap << " baseline " << baseline << " cached " << cached << ": " << col.full << " full, " << col.partial << " partial, foot "
                                << col.foot);
                    // (the foot is a flat edge on a row: no part-covered row under it; the top is the cap height's own, so may be part covered)
                    const float device = (baseline * zoom + kOy) * dip;
                    if (cached) CHECK(std::abs(col.foot - device) <= 1.5f);
                    else CHECK(col.foot == (int)std::round(device));
                    CHECK(col.partial <= 1);
                    CHECK(std::abs(col.full + col.partial - cap * k) <= 1.01f);
                }
}

TEST_CASE("fontText: snap leaves the width and the sprite's box alone", "[fonttext]")
{
    const float dpi = GENERATE(96.f, 144.f);
    const auto c = canvasAt(dpi);
    const float dip = dpi / 96;
    for (const float cap : { 8.5f, 10.5f, 11.3f })
        for (const char align : { 'l', 'c', 'r' })
            for (const bool cached : { false, true }) {
                const auto render = [&](bool snap) {
                    draw(*c, kW / dip, kH / dip, [&] { c->fontText(150.f, 40.37f, L"HHH", L"block", cap, 0xffffff, align, 0, cached, 1, snap); });
                    return std::pair{ extent(*c), area(*c) };
                };
                const auto [plain, plainArea] = render(false);
                const auto [snapped, snappedArea] = render(true);
                INFO("dpi " << dpi << " cap " << cap << " align " << align << " cached " << cached);
                CHECK(snapped.left == plain.left);
                CHECK(snapped.right == plain.right);
                CHECK(std::abs((snapped.bottom - snapped.top) - (plain.bottom - plain.top)) <= 1);   // (a row more or less at most)
                CHECK(std::abs(snappedArea - plainArea) < plainArea * .01);   // (nothing clipped, nothing lost)
            }
}

TEST_CASE("fontText: snap in a turned or skewed view is drawn where it falls", "[fonttext]")
{
    const float dpi = GENERATE(96.f, 144.f);
    const auto c = canvasAt(dpi);
    const float dip = dpi / 96;
    const float cap = 11.3f, expected = 4 * cap * cap * dip * dip;
    const auto check = [&](const char* name, const auto& push) {
        for (const bool cached : { false, true }) {
            const auto render = [&](bool snap) {
                draw(*c, kW / dip, kH / dip, [&] {
                    push();
                    c->fontText(40.4f, 60.37f, L"H", L"block", cap, 0xffffff, 'l', 0, cached, 1, snap);
                    c->popTransform();
                });
                return c->captured;
            };
            const auto plain = render(false);
            INFO(name << " dpi " << dpi << " cached " << cached << ": ink " << area(*c) << ", expected " << expected);
            CHECK(std::abs(area(*c) - expected) < expected * .012);
            CHECK(render(true) == plain);
        }
    };
    check("turned", [&] { c->pushRotation(30, 60, 60); });
    check("skewed across", [&] { c->pushAffine(1, 0, .3f, 1, 0, 0); });
    check("skewed down", [&] { c->pushAffine(1, .2f, 0, 1, 0, 0); });
}
