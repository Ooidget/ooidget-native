// A waveform's data: no Canvas, no window.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "extensions/waveform/Peaks.h"
#include <vector>

using namespace ooidget_ui::waveform;
using Catch::Approx;

TEST_CASE("waveform pyramid: each level the max of the one under it, down to one value", "[waveform]")
{
    const std::vector<float> p{ .1f, .9f, .2f, .3f, .5f };
    const Pyramid py(p);
    REQUIRE(py.depth() == 4);
    CHECK(py.level(1) == std::vector<float>{ .9f, .3f, .5f });
    CHECK(py.level(2) == std::vector<float>{ .9f, .5f });
    CHECK(py.level(3) == std::vector<float>{ .9f });
    CHECK(Pyramid(std::span<const float>()).empty());
}

TEST_CASE("waveform peak: the max over a wide span, whatever its level, never missing one", "[waveform]")
{
    std::vector<float> p(4096, .1f);
    p[1234] = .8f;
    const Pyramid py(p);
    CHECK(peakOver(p, py, 0, 4096) == .8f);
    CHECK(peakOver(p, py, 1200, 1300) == .8f);
    CHECK(peakOver(p, py, 1234, 1236) == .8f);
    CHECK(peakOver(p, py, 3000, 3100) == .1f);
    CHECK(peakOver(p, py, 4000, 90000) == .1f);   // (past the end: held to it)
}

TEST_CASE("waveform peak: narrower than a value, interpolated, no staircase", "[waveform]")
{
    const std::vector<float> p{ 0.f, 1.f };
    const Pyramid py(p);
    CHECK(peakOver(p, py, .5f, .5f) == Approx(0));
    CHECK(peakOver(p, py, .9, 1.1) == Approx(.5));
    CHECK(peakOver(p, py, -5, -4.5) == Approx(0));
    CHECK(peakOver(p, py, 5, 5.5) == Approx(1));
    CHECK(peakOver({}, Pyramid(), 0, 1) == 0);
}

TEST_CASE("waveform pyramids: kept per array while read, dropped when not", "[waveform]")
{
    const std::vector<float> a{ 1, 2, 3 }, b{ 4, 5, 6, 7 };
    PyramidCache cache;
    const auto* first = &cache.of(a, 1);
    cache.of(b, 1);
    CHECK(&cache.of(a, 2) == first);
    CHECK(cache.size() == 2);
    cache.of(a, 100);
    cache.trim(100, 50);
    CHECK(cache.size() == 1);
    cache.clear();
    CHECK(cache.size() == 0);
}

TEST_CASE("waveform tiles: whole width and the tiles a span shows", "[waveform]")
{
    CHECK(wholeWidth(1000, 2, 0, 1) == 2000);
    CHECK(wholeWidth(1000, 1, .5, .5) == 0);
    CHECK(wholeWidth(1000, 1, .5, .4) == 0);
    CHECK(wholeWidth(1e6f, 1e4f, 0, 1e-3) == 0);   // (absurd: none)
    const auto all = tilesFor(2048, 0, 1, 512);
    CHECK(all.first == 0);
    CHECK(all.last == 3);   // (ending exactly on an edge: not the next tile)
    const auto mid = tilesFor(2048, .25, .3, 512);
    CHECK(mid.first == 1);
    CHECK(mid.last == 1);
}

TEST_CASE("waveform settle: on the move on a first frame, held from the next frame in a row", "[waveform]")
{
    Settle s;
    CHECK_FALSE(s.held("a", 10));
    CHECK(s.held("a", 11));
    CHECK(s.held("a", 11));   // (twice in a frame: a second region of it)
    CHECK(s.held("a", 12));
    CHECK_FALSE(s.held("a", 20));   // (away and back)
    CHECK_FALSE(s.held("b", 21));
    s.trim(200, 50);
    CHECK(s.size() == 0);
}
