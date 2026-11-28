#include <catch2/catch_test_macros.hpp>
#include "Roll.h"

using namespace ooidget_ui;

TEST_CASE("ooidget-ui key strip: equal slots, a hit names its key, none outside", "[ooidget-ui][roll]")
{
    const Rect r{ 10, 0, 480, 40 };
    CHECK(keyStripKey(r, 48, 0).x == 10);
    CHECK(keyStripKey(r, 48, 47).x == 10 + 470);
    CHECK(keyStripHit(r, 48, 15, 20) == 0);
    CHECK(keyStripHit(r, 48, 489, 20) == 47);
    CHECK(keyStripHit(r, 48, 5, 20) == -1);
    CHECK(isBlackKey(37));
    CHECK_FALSE(isBlackKey(36));
    CHECK(isBlackKey(-11));
}

TEST_CASE("ooidget-ui piano roll: beats and pitches map to the grid; hits tell a note's body from its end", "[ooidget-ui][roll]")
{
    RollView v{ { 0, 0, 400, 610 }, 4, 36, 96, .25f };   // 61 rows of 10, 100 px a beat
    CHECK(v.beatAt(250) == 2.5f);
    CHECK(v.pitchAt(5) == 96);
    CHECK(v.pitchAt(605) == 36);
    CHECK(v.snap(1.13f) == 1.25f);
    const RollNote notes[] = { { 1, 1, 60 }, { 1.5f, .5f, 60 } };   // the second over the first
    const Rect n0 = v.noteRect(notes[0]);
    CHECK(n0.x == 100);
    CHECK(n0.w == 100);
    CHECK(n0.y == 360);
    CHECK(rollHit(v, notes, 120, 365).index == 0);
    CHECK(rollHit(v, notes, 120, 365).part == RollPart::Body);
    CHECK(rollHit(v, notes, 160, 365).index == 1);   // the topmost wins
    CHECK(rollHit(v, notes, 198, 365).part == RollPart::End);
    CHECK(rollHit(v, notes, 50, 365).index == -1);
}

TEST_CASE("ooidget-ui velocity lane: a stem near the pointer, the height as the value", "[ooidget-ui][roll]")
{
    RollView v{ { 0, 0, 400, 100 }, 4, 60, 72, .25f };
    const Rect lane{ 0, 110, 400, 54 };
    const RollNote notes[] = { { 0, 1, 60, .5f }, { 2, 1, 62, 1 } };
    CHECK(velocityHit(lane, v, notes, 202, 130) == 1);
    CHECK(velocityHit(lane, v, notes, 100, 130) == -1);
    CHECK(velocityAt(lane, 110 + 54 - 2) == 0);
    CHECK(velocityAt(lane, 112) == 1);
}
