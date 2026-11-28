// SPDX-FileCopyrightText: 2026 The Ooidget Contributors
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <array>
#include <optional>

namespace ooidget_ui::kit {

inline constexpr std::array tileLabels{ L"Left half", L"Right half", L"Fill", L"Restore" };
inline constexpr unsigned restoreTileChoice = tileLabels.size();

// One placement policy for the native popups; zero is dismissal on both hosts.
template <class Rect> std::optional<Rect> tileArea(Rect work, unsigned choice)
{
    const auto middle = work.left + (work.right - work.left) / 2;
    switch (choice) {
    case 1: work.right = middle; break;
    case 2: work.left = middle; break;
    case 3: break;
    default: return std::nullopt;
    }
    return work;
}

// If the frame was moved or resized externally, it is no longer in our tile.
template <class Rect> bool isTileFrame(const Rect& a, const Rect& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }

// Closing the menu is handled, but must never call the platform's window mover.
template <class Rect, class Move> bool applyTileChoice(Rect work, unsigned choice, Move move, std::optional<Rect> previous = {})
{
    const auto box = choice == restoreTileChoice ? previous : tileArea(work, choice);
    if (box) return move(*box);
    return true;
}

struct TileMenuItem {
    unsigned choice;
    const wchar_t* label;
    bool enabled;
};

inline auto tileMenuItems(bool canRestore)
{
    std::array<TileMenuItem, tileLabels.size()> items{};
    for (unsigned i = 0; i < items.size(); ++i) items[i] = { i + 1, tileLabels[i], i + 1 != restoreTileChoice || canRestore };
    return items;
}

// Window-owned state, independent of menu lifetime. Only persist it after a successful move.
template <class Rect> struct TileFrames { Rect previous, placed; };

template <class Rect> auto tileFramesAt(std::optional<TileFrames<Rect>> frames, const Rect& current)
{
    if (frames && isTileFrame(current, frames->placed)) return frames;
    return std::optional<TileFrames<Rect>>{};
}

// Win32 stores numeric window properties without allocating a window-owned object.
template <class Rect, class Get> Rect readTileFrameProperties(Get get) { return { get(0), get(1), get(2), get(3) }; }

template <class Rect, class Set> void writeTileFrameProperties(const Rect& frame, Set set)
{
    const std::array coordinates{ frame.left, frame.top, frame.right, frame.bottom };
    for (unsigned i = 0; i < coordinates.size(); ++i) set(i, coordinates[i]);
}

// Shared platform adapter: the backend supplies native frame reads, movement, and per-window storage.
template <class Rect, class Read, class Move, class Save> bool placeTile(Rect work, unsigned choice, Rect normal, std::optional<TileFrames<Rect>> saved, Read read, Move move, Save save)
{
    if (choice == restoreTileChoice) {
        if (!saved) return true;
        if (!move(saved->previous)) return false;
        save(std::optional<TileFrames<Rect>>{});
        return true;
    }
    const auto target = tileArea(work, choice);
    if (!target) return true;
    if (!move(*target)) return false;
    save(std::optional{ TileFrames<Rect>{ saved ? saved->previous : normal, read().value_or(*target) } });
    return true;
}

#if defined(__APPLE__)
bool showHostTilePicker(void* window);
#endif

}
