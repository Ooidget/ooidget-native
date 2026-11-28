// SPDX-FileCopyrightText: 2026 The Ooidget Contributors
// SPDX-License-Identifier: Apache-2.0

#include "kit/TilePicker.h"
#include <catch2/catch_test_macros.hpp>
#include <string>

TEST_CASE("Tile picker choices place a window in the work area, or leave it alone on dismissal", "[tile-picker]")
{
    struct Box { int left, top, right, bottom; };
    const Box work{ -301, 29, 700, 800 };
    const auto left = ooidget_ui::kit::tileArea(work, 1);
    const auto right = ooidget_ui::kit::tileArea(work, 2);
    const auto fill = ooidget_ui::kit::tileArea(work, 3);
    REQUIRE(left);
    REQUIRE(right);
    REQUIRE(fill);
    CHECK(left->left == work.left);
    CHECK(left->right == right->left);
    CHECK(right->right == work.right);
    CHECK(fill->top == work.top);
    CHECK(fill->bottom == work.bottom);
    int moves = 0;
    const auto move = [&](const Box& box) {
        ++moves;
        CHECK(box.left == right->left);
        CHECK(box.right == work.right);
        return false;
    };
    CHECK(ooidget_ui::kit::applyTileChoice(work, 0, move));
    CHECK(moves == 0);
    CHECK_FALSE(ooidget_ui::kit::applyTileChoice(work, 2, move));
    CHECK(moves == 1);
}

TEST_CASE("Restore moves back to the pre-tile frame only when that frame is available", "[tile-picker]")
{
    struct Box { int left, top, right, bottom; };
    const Box work{ 0, 32, 800, 600 }, prior{ -44, 61, 304, 462 };
    int moves = 0;
    const auto move = [&](const Box& box) {
        ++moves;
        CHECK(box.left == prior.left);
        CHECK(box.top == prior.top);
        CHECK(box.right == prior.right);
        CHECK(box.bottom == prior.bottom);
        return true;
    };
    CHECK(ooidget_ui::kit::applyTileChoice(work, ooidget_ui::kit::restoreTileChoice, move));
    CHECK(moves == 0);
    CHECK(ooidget_ui::kit::applyTileChoice(work, ooidget_ui::kit::restoreTileChoice, move, std::optional{ prior }));
    CHECK(moves == 1);
}

namespace {
using namespace ooidget_ui::kit;

template <class Rect> struct WindowProperties {
    using Coord = decltype(Rect{}.left);
    std::optional<std::array<Coord, 8>> properties;

    void save(const std::optional<TileFrames<Rect>>& frames)
    {
        if (!frames) {
            properties.reset();
            return;
        }
        auto& values = properties.emplace();
        writeTileFrameProperties(frames->previous, [&](unsigned i, Coord v) { values[i] = v; });
        writeTileFrameProperties(frames->placed, [&](unsigned i, Coord v) { values[i + 4] = v; });
    }
    std::optional<TileFrames<Rect>> load() const
    {
        if (!properties) return {};
        return TileFrames<Rect>{ readTileFrameProperties<Rect>([&](unsigned i) { return (*properties)[i]; }), readTileFrameProperties<Rect>([&](unsigned i) { return (*properties)[i + 4]; }) };
    }
};

template <class Rect> struct WindowInstance {
    std::optional<TileFrames<Rect>> frames;
    void save(const std::optional<TileFrames<Rect>>& next) { frames = next; }
    auto load() const { return frames; }
};

template <class Rect, class Store> void verifyHostPlacement(Store store)
{
    const Rect normal{ -9, 0, 99, 140 }, work{ -100, 0, 701, 600 };
    Rect current = normal;
    bool succeeds = true;
    int moves = 0;
    const auto pick = [&](unsigned choice) {
        return placeTile(
            work, choice, current, tileFramesAt(store.load(), current), [&] { return std::optional{ current }; },
            [&](const Rect& frame) {
                ++moves;
                if (succeeds) current = frame;
                return succeeds;
            },
            [&](const auto& frames) { store.save(frames); });
    };
    for (unsigned initial : { 1u, 3u }) {
        CHECK_FALSE(tileMenuItems(store.load().has_value()).back().enabled);
        REQUIRE(pick(initial));
        REQUIRE(store.load());
        CHECK(isTileFrame(store.load()->previous, normal));
        CHECK(isTileFrame(store.load()->placed, current));
        const auto menu = tileMenuItems(store.load().has_value());
        CHECK(std::wstring(menu.back().label) == std::wstring(L"Restore"));
        CHECK(menu.back().enabled);
        CHECK(pick(0));
        CHECK(pick(2));
        CHECK(isTileFrame(store.load()->previous, normal));
        succeeds = false;
        CHECK_FALSE(pick(menu.back().choice));
        CHECK(store.load().has_value());
        succeeds = true;
        CHECK(pick(menu.back().choice));
        CHECK_FALSE(store.load());
        CHECK(isTileFrame(current, normal));
    }
    CHECK(moves == 8);
    REQUIRE(pick(3));
    CHECK_FALSE(tileFramesAt(store.load(), normal));
}
}

TEST_CASE("Native popup model and Win32 window properties retain the pre-placement frame", "[tile-picker]")
{
    struct Rect { long left, top, right, bottom; };
    verifyHostPlacement<Rect>(WindowProperties<Rect>{});
}

TEST_CASE("Native popup model and AppKit window-instance storage retain the pre-placement frame", "[tile-picker]")
{
    struct Rect { double left, top, right, bottom; };
    verifyHostPlacement<Rect>(WindowInstance<Rect>{});
}
