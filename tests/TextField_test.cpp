// The text box's editing: typing over a selection, the clipboard keys, moving by characters and words.
#include <catch2/catch_test_macros.hpp>
#include "TextField.h"

using namespace ooidget_ui;

namespace {
constexpr unsigned kEscape = 0x1B, kEnd = 0x23, kHome = 0x24, kLeft = 0x25, kRight = 0x27, kDelete = 0x2E;

struct FakeClipboard {
    std::wstring held;
    TextClipboard hooks()
    {
        return { [this] { return held; }, [this](const std::wstring& t) { held = t; } };
    }
};

TextField field(const wchar_t* text)
{
    TextField f;
    f.text = text;
    f.caret = f.anchor = (int)f.text.size();
    return f;
}
}

TEST_CASE("A text field types at its caret and over its selection", "[textfield]")
{
    FakeClipboard clip;
    TextField f = field(L"abc");
    CHECK(f.typed(L'd', clip.hooks()));
    CHECK(f.text == L"abcd");
    f.anchor = 1;
    f.caret = 3;
    CHECK(f.typed(L'x', clip.hooks()));
    CHECK(f.text == L"axd");
    CHECK(f.caret == 2);
    CHECK(f.caret == f.anchor);
}

TEST_CASE("A text field's backspace and delete take a character or the selection", "[textfield]")
{
    FakeClipboard clip;
    TextField f = field(L"abcd");
    CHECK(f.typed(8, clip.hooks()));
    CHECK(f.text == L"abc");
    f.caret = f.anchor = 0;
    CHECK_FALSE(f.typed(8, clip.hooks()));
    CHECK(f.key(kDelete, false, false));
    CHECK(f.text == L"bc");
    f.caret = f.anchor = 2;
    CHECK_FALSE(f.key(kDelete, false, false));
}

TEST_CASE("A text field's select all, copy, cut and paste", "[textfield]")
{
    FakeClipboard clip;
    TextField f = field(L"hello");
    CHECK_FALSE(f.typed(1, clip.hooks()));
    CHECK(f.selection() == L"hello");
    CHECK_FALSE(f.typed(3, clip.hooks()));
    CHECK(clip.held == L"hello");
    CHECK(f.typed(24, clip.hooks()));
    CHECK(f.text.empty());
    clip.held = L"a\r\nb\tc";
    CHECK(f.typed(22, clip.hooks()));
    CHECK(f.text == L"a  b c");   // (one line: breaks and tabs come in as spaces)
}

TEST_CASE("A text field ignores control characters", "[textfield]")
{
    FakeClipboard clip;
    TextField f = field(L"a");
    CHECK_FALSE(f.typed(127, clip.hooks()));
    CHECK_FALSE(f.typed(27, clip.hooks()));
    CHECK(f.text == L"a");
}

TEST_CASE("A text field's caret moves by characters and words, and extends with shift", "[textfield]")
{
    TextField f = field(L"one two");
    f.key(kLeft, true, false);
    CHECK(f.caret == 4);
    f.key(kLeft, true, false);
    CHECK(f.caret == 0);
    f.key(kRight, true, false);
    CHECK(f.caret == 4);
    f.key(kRight, false, true);
    CHECK(f.caret == 5);
    CHECK(f.anchor == 4);
    f.key(kLeft, false, false);   // (a selection collapses to its start, not one further)
    CHECK(f.caret == 4);
    f.key(kHome, false, false);
    CHECK(f.caret == 0);
    f.key(kEnd, false, false);
    CHECK(f.caret == 7);
    f.key(kRight, false, false);
    CHECK(f.caret == 7);
}

TEST_CASE("A text field's escape clears it, then leaves it", "[textfield]")
{
    TextField f = field(L"abc");
    f.focus = true;
    CHECK(f.key(kEscape, false, false));
    CHECK(f.text.empty());
    CHECK(f.caret == 0);
    CHECK(f.focus);
    CHECK_FALSE(f.key(kEscape, false, false));
    CHECK_FALSE(f.focus);
}
