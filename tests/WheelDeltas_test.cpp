// A Wayland pointer frame's scroll as Windows' wheel deltas (compat/WheelDeltas.h): a wheel's notches as they are, a
// touchpad's surface units in proportion with their fractions carried, and its end - the fingers lifted - said apart
// from any delta (the compat layer's WM_OOIDGET_SCROLLEND, never a wheel message of no delta).
#include <catch2/catch_test_macros.hpp>
#include "../compat/WheelDeltas.h"

using win32ui::WheelDeltas;

namespace {
bool same(const WheelDeltas::Step& s, int delta, bool ended) { return s.delta == delta && s.ended == ended; }
}

TEST_CASE("a wheel's notches, as Windows' deltas: up is +, a high-resolution wheel's fractions as they are", "[wheel]")
{
    WheelDeltas v;
    v.wheel(120);   // (Wayland's +: down)
    CHECK(same(v.frame(true), -120, false));
    v.wheel(-30);
    CHECK(same(v.frame(true), 30, false));
    v.wheel(15);   // (two in a frame: together)
    v.wheel(15);
    CHECK(same(v.frame(true), -30, false));
    WheelDeltas h;   // (across: + to the right, as Wayland's)
    h.wheel(120);
    CHECK(same(h.frame(false), 120, false));
    CHECK(same(v.frame(true), 0, false));   // (nothing this frame)
}

TEST_CASE("a touchpad's scroll: 8 a surface unit, its fractions carried to the next frame", "[wheel]")
{
    WheelDeltas v;
    v.axis(1.5);
    CHECK(same(v.frame(true), -12, false));
    v.axis(0.06);   // (0.48 of a delta: carried)
    CHECK(same(v.frame(true), 0, false));
    v.axis(0.06);
    CHECK(same(v.frame(true), 0, false));
    v.axis(0.06);   // (1.44: one, the rest carried)
    CHECK(same(v.frame(true), -1, false));
    WheelDeltas h;   // (across: its own sign, its own carry)
    h.axis(0.1);
    CHECK(same(h.frame(false), 0, false));
    h.axis(0.1);
    CHECK(same(h.frame(false), 1, false));
    CHECK(h.acc > 0.5);
}

TEST_CASE("a wheel's notches and a touchpad's units in one frame: the notches alone; a carry goes on under notches", "[wheel]")
{
    WheelDeltas v;
    v.axis(0.06);   // (0.48 carried)
    CHECK(same(v.frame(true), 0, false));
    v.axis(2);
    v.wheel(120);
    CHECK(same(v.frame(true), -120, false));   // (the units the notch's echo: not added)
    CHECK(v.acc < -0.4);   // (the touchpad's fraction still carried, under the whole notch)
    v.axis(0.1);
    CHECK(same(v.frame(true), -1, false));   // (0.48 + 0.8)
}

TEST_CASE("the fingers lifted: said after the frame's delta, apart from it; what was carried dropped", "[wheel]")
{
    WheelDeltas v;
    v.axis(2);
    v.stop();
    CHECK(same(v.frame(true), -16, true));
    v.axis(0.05);
    v.stop();
    CHECK(same(v.frame(true), 0, true));   // (less than a delta: the end alone)
    CHECK(v.acc == 0);
    v.stop();   // (nothing carried, nothing moved: the end alone)
    CHECK(same(v.frame(true), 0, true));
    v.axis(-0.1);   // (up: a negative carry - 0.8 of a delta)
    CHECK(same(v.frame(true), 0, false));
    CHECK(v.acc > 0.7);
    v.stop();   // (dropped across the end)
    CHECK(same(v.frame(true), 0, true));
    v.axis(-0.1);
    CHECK(same(v.frame(true), 0, false));   // (a fresh start: 0.8 again, not 1.6)
    CHECK(same(v.frame(true), 0, false));   // (and the end said once)
}
