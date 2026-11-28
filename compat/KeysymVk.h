// A key's xkb symbol - its unshifted one, as Windows' virtual keys name keys - as the virtual key the compat layer posts
// (Windows' values): the editing and moving keys, the modifiers (Super as Windows' VK_LWIN / VK_RWIN: the Command key of
// a Mac's keyboard, which apps take as Command), the function keys, the keypad's digits, letters and digits, and the
// punctuation keys a US layout names VK_OEM_* - 0 for any other.
#pragma once
#include <cstdint>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace win32ui {
namespace vk {
// (Windows' virtual-key values, those the compat headers' enums don't all name)
enum : int {
    kBack = 0x08,
    kTab = 0x09,
    kReturn = 0x0D,
    kShift = 0x10,
    kControl = 0x11,
    kMenu = 0x12,
    kPause = 0x13,
    kCapital = 0x14,
    kEscape = 0x1B,
    kSpace = 0x20,
    kPrior = 0x21,
    kNext = 0x22,
    kEnd = 0x23,
    kHome = 0x24,
    kLeft = 0x25,
    kUp = 0x26,
    kRight = 0x27,
    kDown = 0x28,
    kInsert = 0x2D,
    kDelete = 0x2E,
    kLWin = 0x5B,
    kRWin = 0x5C,
    kNumpad0 = 0x60,
    kF1 = 0x70,
    kOem1 = 0xBA,
    kOemPlus = 0xBB,
    kOemComma = 0xBC,
    kOemMinus = 0xBD,
    kOemPeriod = 0xBE,
    kOem2 = 0xBF,
    kOem3 = 0xC0,
    kOem4 = 0xDB,
    kOem5 = 0xDC,
    kOem6 = 0xDD,
    kOem7 = 0xDE,
};
}

// the named keys' symbols, each its virtual key (0: not one of them)
inline int namedVk(uint32_t s)
{
    struct Pair {
        uint32_t sym;
        int vk;
    };
    static constexpr Pair kNamed[] = {
        { XKB_KEY_Return, vk::kReturn },     { XKB_KEY_KP_Enter, vk::kReturn },
        { XKB_KEY_Escape, vk::kEscape },     { XKB_KEY_BackSpace, vk::kBack },
        { XKB_KEY_Delete, vk::kDelete },     { XKB_KEY_KP_Delete, vk::kDelete },
        { XKB_KEY_Tab, vk::kTab },           { XKB_KEY_ISO_Left_Tab, vk::kTab },
        { XKB_KEY_space, vk::kSpace },       { XKB_KEY_Left, vk::kLeft },
        { XKB_KEY_KP_Left, vk::kLeft },      { XKB_KEY_Right, vk::kRight },
        { XKB_KEY_KP_Right, vk::kRight },    { XKB_KEY_Up, vk::kUp },
        { XKB_KEY_KP_Up, vk::kUp },          { XKB_KEY_Down, vk::kDown },
        { XKB_KEY_KP_Down, vk::kDown },      { XKB_KEY_Home, vk::kHome },
        { XKB_KEY_KP_Home, vk::kHome },      { XKB_KEY_End, vk::kEnd },
        { XKB_KEY_KP_End, vk::kEnd },        { XKB_KEY_Page_Up, vk::kPrior },
        { XKB_KEY_KP_Page_Up, vk::kPrior },  { XKB_KEY_Page_Down, vk::kNext },
        { XKB_KEY_KP_Page_Down, vk::kNext }, { XKB_KEY_Insert, vk::kInsert },
        { XKB_KEY_KP_Insert, vk::kInsert },  { XKB_KEY_Pause, vk::kPause },
        { XKB_KEY_Caps_Lock, vk::kCapital }, { XKB_KEY_Shift_L, vk::kShift },
        { XKB_KEY_Shift_R, vk::kShift },     { XKB_KEY_Control_L, vk::kControl },
        { XKB_KEY_Control_R, vk::kControl }, { XKB_KEY_Alt_L, vk::kMenu },
        { XKB_KEY_Alt_R, vk::kMenu },        { XKB_KEY_Meta_L, vk::kMenu },
        { XKB_KEY_Meta_R, vk::kMenu },       { XKB_KEY_Super_L, vk::kLWin },
        { XKB_KEY_Super_R, vk::kRWin },      { XKB_KEY_minus, vk::kOemMinus },
        { XKB_KEY_equal, vk::kOemPlus },     { XKB_KEY_plus, vk::kOemPlus },
        { XKB_KEY_comma, vk::kOemComma },    { XKB_KEY_period, vk::kOemPeriod },
        { XKB_KEY_semicolon, vk::kOem1 },    { XKB_KEY_slash, vk::kOem2 },
        { XKB_KEY_grave, vk::kOem3 },        { XKB_KEY_bracketleft, vk::kOem4 },
        { XKB_KEY_backslash, vk::kOem5 },    { XKB_KEY_bracketright, vk::kOem6 },
        { XKB_KEY_apostrophe, vk::kOem7 },
    };
    for (const Pair& p : kNamed)
        if (p.sym == s) return p.vk;
    return 0;
}

// any key's symbol: a named key's, a function key's, the keypad's digits, a letter (its capital's code) or a digit
inline int vkOfKeysym(uint32_t s)
{
    if (const int named = namedVk(s)) return named;
    if (s >= XKB_KEY_F1 && s <= XKB_KEY_F12) return vk::kF1 + (int)(s - XKB_KEY_F1);
    if (s >= XKB_KEY_KP_0 && s <= XKB_KEY_KP_9) return vk::kNumpad0 + (int)(s - XKB_KEY_KP_0);
    if (s >= XKB_KEY_a && s <= XKB_KEY_z) return 'A' + (int)(s - XKB_KEY_a);
    if ((s >= XKB_KEY_A && s <= XKB_KEY_Z) || (s >= XKB_KEY_0 && s <= XKB_KEY_9)) return (int)s;
    return 0;
}
}
