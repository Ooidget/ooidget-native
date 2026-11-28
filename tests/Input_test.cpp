// Text input as a text box edits (WinUI's TextBox): a click anywhere on the field puts the caret there - an empty field too -
// and it blinks; the keyboard moves and deletes by characters and words, selects, undoes; the clipboard; a right click asks
// the app for the field's menu (what it can do now), and the app's pick is done (editCommand).
#include <catch2/catch_test_macros.hpp>
#include "OoidgetHost.h"
#include "Canvas.h"
#include <chrono>
#include <thread>

using namespace ooidget_ui;
using json = nlohmann::json;

namespace {
Canvas& canvas()
{
    static Canvas c;
    static bool ready = false;
    if (!ready) {
        ready = c.initialiseOffscreen(240, 40, 96);
        REQUIRE(ready);
    }
    return c;
}
// a filter field: an icon at its left, the text from 30, its caret red (to be found)
json field(const std::string& text)
{
    return { { "size", { 240, 40 } },
             { "fit", true },
             { "focusable", true },
             { "state", { { "filter", text } } },
             { "layers",
               json::array({ { { "shape", "rect" }, { "frame", { { "l", 0 }, { "t", 0 }, { "r", 0 }, { "b", 0 } } }, { "effects", json::array({ { { "type", "fill" }, { "color", "#ffffff" } } }) } },
                             { { "runs", json::array({ { { "text", "s.filter" } } }) },
                               { "frame", { { "l", 30 }, { "t", 0 }, { "r", 10 }, { "b", 0 } } },
                               { "size", 14 },
                               { "color", "#000000" },
                               { "align", "left" },
                               { "input", { { "text", true }, { "live", true }, { "value", "s.filter" }, { "commit", "({ filter: v })" }, { "caret", "#ff0000" } } } } }) } };
}
// a text area over the same box: two lines of 14 in its 40 height, its caret red and its selection solid blue
json area(const std::string& text)
{
    json d = field(text);
    json& in = d["layers"][1]["input"];
    in["multiline"] = true;
    in["selection"] = "#0000ff";
    in["selectionAlpha"] = 1;
    return d;
}
struct Field {
    OoidgetHost host;
    json def;
    std::vector<json> cmds;
    std::string clip;
    explicit Field(const char* text) : Field(field(text)) {}
    explicit Field(json d) : def(std::move(d))
    {
        host.fillArea = true;
        host.retain = false;
        host.onCommand = [this](const json& c) { cmds.push_back(c); };
        host.clipboardGet = [this] { return clip; };
        host.clipboardSet = [this](const std::string& s) { clip = s; };
        draw();
    }
    std::vector<uint32_t> draw()
    {
        Canvas& c = canvas();
        c.captureNext = true;
        c.begin();
        c.fill({ 0, 0, 240, 40 }, 0xffffff, 1);
        host.draw(c, def, { 0, 0, 240, 40 }, nullptr);
        c.end();
        return c.captured;
    }
    int caretX(int row = 20) { return columnOf(row, 16); }   // (the red caret's column: -1 when none shows)
    int selectedX(int row) { return columnOf(row, 0); }   // (the blue selection's first column on a row)
    int columnOf(int row, int channel)
    {   // (the first column on the row strong in the channel - its shift in the pixel - and weak in the others)
        const auto px = draw();
        for (int x = 0; x < 240; ++x) {
            const uint32_t p = px[(size_t)row * 240 + x] & 0xffffff;
            bool strong = true;
            for (int s : { 0, 8, 16 }) strong = strong && (s == channel ? ((p >> s) & 255) > 200 : ((p >> s) & 255) < 80);
            if (strong) return x;
        }
        return -1;
    }
    void click(float x, float y = 20)
    {
        host.mouseMove(x, y);
        host.mouseDown(x, y);
        host.mouseUp(x, y);
        draw();
    }
    void type(const std::string& t)
    {
        for (char ch : t) host.character((wchar_t)ch);
        draw();
    }
    void key(int vk, bool shift = false, bool ctrl = false)
    {
        host.key(vk, shift, ctrl);
        draw();
    }
    std::string text() { return host.state.value("filter", std::string()); }
};
constexpr int kLeft = 0x25, kRight = 0x27, kBack = 0x08, kDel = 0x2E;
}

TEST_CASE("input: an empty field clicked shows its caret, at its text's start", "[input]")
{
    Field f("");
    CHECK(f.caretX() == -1);
    f.click(120);
    const int x = f.caretX();
    INFO("caret at " << x);
    CHECK(x >= 29);
    CHECK(x <= 32);
}

TEST_CASE("input: a click anywhere on the field edits it - on its icon too - the caret where it was clicked", "[input]")
{
    Field f("hello world");
    f.click(8);   // (its icon, left of the text)
    CHECK(f.caretX() >= 0);
    f.click(200);   // (past the text's end: the caret at its end)
    f.type("!");
    CHECK(f.text() == "hello world!");
    f.click(31);
    f.type(">");
    CHECK(f.text() == ">hello world!");   // (at the start: before the first letter)
}

TEST_CASE("input: a double click selects it all, the click that began the edit its first", "[input]")
{
    Field f("hello");
    f.click(120);
    f.click(120);
    f.type("x");
    CHECK(f.text() == "x");
}

TEST_CASE("input: the caret blinks while editing", "[input]")
{
    Field f("");
    f.click(120);
    bool shown = false, hidden = false;
    const auto t0 = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1400)) {
        (f.caretX() >= 0 ? shown : hidden) = true;
        CHECK(f.host.animating());   // (it asks for frames while it blinks)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(shown);
    CHECK(hidden);
    f.type("a");
    CHECK(f.caretX() >= 0);   // (typing shows it at once)
}

TEST_CASE("input: words - Ctrl+arrows move by them, Ctrl+Backspace / Delete take one; Shift selects", "[input]")
{
    Field f("hello big world");
    f.click(220);
    f.key(kLeft, false, true);
    f.type("X");
    CHECK(f.text() == "hello big Xworld");
    f.key(kLeft, false, true);
    f.key(kLeft, false, true);
    f.type("Y");
    CHECK(f.text() == "hello Ybig Xworld");
    f.key(kBack, false, true);
    CHECK(f.text() == "hello big Xworld");   // (the word before the caret: "Y")
    f.key(kBack, false, true);
    CHECK(f.text() == "big Xworld");
    f.key(kDel, false, true);
    CHECK(f.text() == "Xworld");   // (to the next word's start, its space too - as Windows does)
    f.key(kRight, true, true);
    f.type("Z");
    CHECK(f.text() == "Z");   // (Shift+Ctrl+Right selected up to the next word's end)
}

TEST_CASE("input: Ctrl+Z undoes, Ctrl+Y redoes", "[input]")
{
    Field f("abc");
    f.click(220);
    f.type("d");
    f.key(kBack);
    f.key(kBack);
    CHECK(f.text() == "ab");
    f.key('Z', false, true);
    CHECK(f.text() == "abc");
    f.key('Z', false, true);
    CHECK(f.text() == "abcd");
    f.key('Z', false, true);
    CHECK(f.text() == "abc");
    f.key('Y', false, true);
    CHECK(f.text() == "abcd");
}

TEST_CASE("input: the clipboard - copy, cut, paste over the selection", "[input]")
{
    Field f("one two");
    f.click(220);
    f.key('A', false, true);
    f.key('C', false, true);
    CHECK(f.clip == "one two");
    f.key(kLeft, false, true);
    f.key(kRight, true, true);
    f.key('X', false, true);   // ("two" selected and cut)
    CHECK(f.clip == "two");
    CHECK(f.text() == "one ");
    f.clip = "2";
    f.key('V', false, true);
    CHECK(f.text() == "one 2");
}

TEST_CASE("input: a right click asks the app for the field's menu, what it can do now; its pick is done", "[input]")
{
    Field f("one two");
    f.click(220);
    f.host.mouseMove(60, 20);
    f.host.contextMenu(60, 20);
    REQUIRE(!f.cmds.empty());
    const json m = f.cmds.back();
    CHECK(m.value("method", "") == "input.menu");
    CHECK(m["params"].value("cut", true) == false);   // (nothing selected)
    CHECK(m["params"].value("copy", true) == false);
    CHECK(m["params"].value("paste", false) == false);   // (the clipboard empty)
    CHECK(m["params"].value("selectAll", false) == true);
    CHECK(m["params"].value("x", 0.f) == 60.f);
    CHECK(f.host.editCommand("selectAll"));
    CHECK(f.host.editCommand("copy"));
    CHECK(f.clip == "one two");
    f.clip = "three";
    CHECK(f.host.editCommand("paste"));
    f.draw();
    CHECK(f.text() == "three");
    CHECK(f.host.editCommand("undo"));
    f.draw();
    CHECK(f.text() == "one two");
}

TEST_CASE("input: a text area - the caret drawn on the line clicked, Up to the line above, the selection on every line it covers", "[input][multiline]")
{
    constexpr int kUp = 0x26, firstRow = 9, secondRow = 28;   // (rows inside its two lines, 18.9 apart at size 14)
    Field f(area("first\nsecond"));
    f.click(200, (float)secondRow);   // (past the second line's end)
    const int end = f.caretX(secondRow);
    INFO("caret at " << end);
    CHECK(end > 40);
    CHECK(f.caretX(firstRow) == -1);
    f.type("!");
    CHECK(f.text() == "first\nsecond!");
    f.key(kUp);   // (to the shorter first line's end)
    const int up = f.caretX(firstRow);
    CHECK(up > 30);
    CHECK(up < end);
    CHECK(f.caretX(secondRow) == -1);
    f.key('A', false, true);
    for (int row : { firstRow, secondRow }) {
        const int x = f.selectedX(row);
        INFO("row " << row << " selected from " << x);
        CHECK(x >= 29);
        CHECK(x <= 32);
    }
}
