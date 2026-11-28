// Which characters text draws as emoji on Linux (d2dshim_cairo.cpp: their face fontconfig's "emoji" family's, a colour
// one, before a sans serif's black and white one) - its own header so that its tests can ask it directly.
#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <utility>

namespace d2dshim {

// the basic plane's characters drawn as emoji by default (Unicode's Emoji_Presentation there: a watch, a hot beverage,
// a high voltage sign, sparkles, a star...): first and last of each range
constexpr std::pair<uint32_t, uint32_t> kEmojiPresentation[] = {
    { 0x231a, 0x231b }, { 0x23e9, 0x23ec }, { 0x23f0, 0x23f0 }, { 0x23f3, 0x23f3 }, { 0x25fd, 0x25fe }, { 0x2614, 0x2615 }, { 0x2648, 0x2653 }, { 0x267f, 0x267f }, { 0x2693, 0x2693 },
    { 0x26a1, 0x26a1 }, { 0x26aa, 0x26ab }, { 0x26bd, 0x26be }, { 0x26c4, 0x26c5 }, { 0x26ce, 0x26ce }, { 0x26d4, 0x26d4 }, { 0x26ea, 0x26ea }, { 0x26f2, 0x26f3 }, { 0x26f5, 0x26f5 },
    { 0x26fa, 0x26fa }, { 0x26fd, 0x26fd }, { 0x2705, 0x2705 }, { 0x270a, 0x270b }, { 0x2728, 0x2728 }, { 0x274c, 0x274c }, { 0x274e, 0x274e }, { 0x2753, 0x2755 }, { 0x2757, 0x2757 },
    { 0x2795, 0x2797 }, { 0x27b0, 0x27b0 }, { 0x27bf, 0x27bf }, { 0x2b1b, 0x2b1c }, { 0x2b50, 0x2b50 }, { 0x2b55, 0x2b55 },
};
// the second plane's emoji blocks: from Mahjong Tiles (U+1F000) through Symbols and Pictographs Extended-A (U+1FAFF) -
// faces, animals, regional indicators (flags), skin tones. Not past them: Legacy Computing's symbols, the ideographic
// planes (CJK's extensions B-G), the tags block and the private use planes are text.
constexpr uint32_t kEmojiFirst = 0x1f000, kEmojiLast = 0x1faff;

// a character drawn as an emoji: one asking for it (an emoji presentation selector, U+FE0F, after it - a red heart, a
// keycap's digit), one of the basic plane's emoji by default, or one of the emoji blocks'
constexpr bool emojiPresentation(uint32_t c, uint32_t next)
{
    if (next == 0xfe0f || (c >= kEmojiFirst && c <= kEmojiLast)) return true;
    return std::any_of(std::begin(kEmojiPresentation), std::end(kEmojiPresentation), [c](const auto& r) { return c >= r.first && c <= r.second; });
}

}
