// Linux's keys as Windows' virtual keys (compat/KeysymVk.h): Super as the Command key apps take it (VK_LWIN, VK_RWIN -
// a Mac keyboard's ⌘), and the punctuation keys macOS's shortcuts use (Cmd+Shift+. Cmd+[ Cmd+] Cmd+/ ...) as Windows'
// VK_OEM_* - none of which reached an app before, so no Command shortcut worked in Ooidget's apps on Linux.
#include <catch2/catch_test_macros.hpp>
#include "../compat/KeysymVk.h"

using namespace win32ui;

TEST_CASE("Super is the Command key: VK_LWIN and VK_RWIN", "[keys]")
{
    CHECK(vkOfKeysym(XKB_KEY_Super_L) == 0x5B);
    CHECK(vkOfKeysym(XKB_KEY_Super_R) == 0x5C);
    CHECK(vkOfKeysym(XKB_KEY_Control_L) == 0x11);
    CHECK(vkOfKeysym(XKB_KEY_Alt_R) == 0x12);
    CHECK(vkOfKeysym(XKB_KEY_Shift_L) == 0x10);
}

TEST_CASE("the punctuation keys as Windows' VK_OEM_* (a US layout's)", "[keys]")
{
    const std::pair<uint32_t, int> keys[] = { { XKB_KEY_period, 0xBE },    { XKB_KEY_comma, 0xBC },        { XKB_KEY_minus, 0xBD },     { XKB_KEY_equal, 0xBB },
                                              { XKB_KEY_semicolon, 0xBA }, { XKB_KEY_slash, 0xBF },        { XKB_KEY_grave, 0xC0 },     { XKB_KEY_bracketleft, 0xDB },
                                              { XKB_KEY_backslash, 0xDC }, { XKB_KEY_bracketright, 0xDD }, { XKB_KEY_apostrophe, 0xDE } };
    for (const auto& [sym, vk] : keys) CHECK(vkOfKeysym(sym) == vk);
}

TEST_CASE("letters, digits, function and keypad keys, the moving keys; anything else none", "[keys]")
{
    CHECK(vkOfKeysym(XKB_KEY_a) == 'A');
    CHECK(vkOfKeysym(XKB_KEY_Z) == 'Z');
    CHECK(vkOfKeysym(XKB_KEY_7) == '7');
    CHECK(vkOfKeysym(XKB_KEY_F1) == 0x70);
    CHECK(vkOfKeysym(XKB_KEY_F12) == 0x7B);
    CHECK(vkOfKeysym(XKB_KEY_KP_3) == 0x63);
    CHECK(vkOfKeysym(XKB_KEY_KP_Enter) == 0x0D);
    CHECK(vkOfKeysym(XKB_KEY_ISO_Left_Tab) == 0x09);
    CHECK(vkOfKeysym(XKB_KEY_Page_Down) == 0x22);
    CHECK(vkOfKeysym(XKB_KEY_XF86AudioRaiseVolume) == 0);
    CHECK(vkOfKeysym(XKB_KEY_eacute) == 0);
}
