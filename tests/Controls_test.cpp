// The Tonal kit's controls, driven as a user would, with nothing drawn: their state, commands, focus and accessibility.
// The page tests (wasm/tests/controls.test.mjs) play the same steps in Chrome and compare against the web runtime.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include "ComponentResolve.h"
#include "Core.h"
#include "TokenResolve.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <numbers>

using ooidget::Core;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {
json loadDir(const fs::path& d, json into)
{
    for (const auto& e : fs::directory_iterator(d))
        if (e.path().extension() == ".json") {
            std::ifstream f(e.path());
            into[e.path().stem().string()] = json::parse(f);
        }
    return into;
}

struct Kit {   // (the Tonal components and behaviours, resolved, and its tokens)
    json components, tokens;
    Kit()
    {
        const fs::path kit = fs::path(OOIDGET_CORE_SOURCE) / "kit";
        components = ooidget_ui::resolveComponents(loadDir(kit / "tonal" / "components", loadDir(kit / "behaviours", json::object()))).components;
        std::ifstream tf(kit / "tonal" / "tonal.tokens.json");
        const json file = json::parse(tf);
        std::vector<std::string> sets;
        for (const auto& [k, v] : file.items())
            if (k[0] != '$') sets.push_back(k);
        tokens = ooidget_ui::resolveTokens(file, sets).values;
    }
};
const Kit& kit()
{
    static const Kit k;
    return k;
}

struct Control {   // (one kit component at its size, top left in a page of 400 by 300, its whole state bound to the page's; time moves 16 ms a step)
    Core core;
    json def;
    float w = 400, h = 300, cw, ch;
    double now = 0;
    Core::Resolve resolve = [](const std::string& n) -> const json* {
        const auto& c = kit().components;
        return c.contains(n) && c[n].contains("widget") ? &c[n]["widget"] : nullptr;
    };
    Control(const std::string& name, const json& props, float width, float height) : cw(width), ch(height)
    {
        json state = kit().components.at(name).at("widget").value("state", json::object()), bind = json::object();
        state.update(props);
        for (const auto& [k, v] : state.items()) bind[k] = k;
        def = { { "size", { w, h } },
                { "state", state },
                { "children", json::array({ { { "use", name }, { "frame", { { "l", 0 }, { "t", 0 }, { "w", width }, { "h", height } } }, { "bind", bind } } }) } };
        core.fillArea = true;
        core.tokens = kit().tokens;
        step();
    }
    void step()
    {
        now += 16;
        core.stepHeadless(def, { 0, 0, w, h }, resolve, 1, 1, now);
    }
    json& s() { return core.state; }
    void click(float x, float y)
    {
        core.pointerMove(x, y, now);
        core.pointerDown(x, y, now += 1);
        core.pointerUp(x, y, now += 1);
        step();
    }
    void drag(float x0, float y0, float x1, float y1, int steps = 10)
    {
        core.pointerMove(x0, y0, now);
        core.pointerDown(x0, y0, now += 1);
        for (int k = 1; k <= steps; ++k) core.pointerMove(x0 + (x1 - x0) * k / steps, y0 + (y1 - y0) * k / steps, now += 1);
        step();
        core.pointerUp(x1, y1, now += 1);
        step();
    }
    void wheel(float notches)
    {
        core.pointerMove(cw / 2, ch / 2, now);
        core.wheel(cw / 2, ch / 2, notches, now += 1);
        step();
    }
    void key(const char* name, int vk, bool shift = false)
    {
        core.key(ooidget::KeyEvent{ vk, name, name, shift }, now += 1);
        step();
    }
    void focus()
    {
        core.focusIn(false);
        step();
    }
    json tree() { return core.accessibility(); }
    std::vector<json> commands() { return core.takeCommands(); }
};
constexpr int kLeft = 0x25, kUp = 0x26, kRight = 0x27, kDown = 0x28, kHome = 0x24, kEnd = 0x23, kEnter = 0x0D, kEscape = 0x1B, kSpace = 0x20;

const json* findRole(const json& tree, const std::string& role)   // (the first node of a role, depth first)
{
    if (tree.is_object()) {
        if (tree.value("role", json()) == role) return &tree;
        return tree.contains("children") ? findRole(tree["children"], role) : nullptr;
    }
    if (tree.is_array())
        for (const auto& n : tree)
            if (const json* k = findRole(n, role)) return k;
    return nullptr;
}
}

TEST_CASE("a layer's frame that reads an array's length follows the array, patched after the first frame", "[controls][core]")
{
    const json def = json::parse(R"J({ "size": [120, 40], "state": { "items": [], "columns": 4, "cellW": 10 },
      "layers": [ { "name": "face", "shape": "rect", "frame": { "l": 0, "t": 0, "w": "Math.min(s.columns, s.items.length) * s.cellW + 8", "b": 0 }, "effects": [ { "type": "fill", "color": "#808080" } ] } ] })J");
    Core c;
    c.fillArea = true;
    const auto faceW = [&](double ms) {
        const json j = ooidget::toJson(c.frame(def, { 0, 0, 120, 40 }, [](const std::string&) -> const json* { return nullptr; }, 1, 1, ms));
        double w = -1;
        std::function<void(const json&)> walk = [&](const json& v) {
            if (v.is_object()) {
                if (v.contains("rect") && v["rect"].is_array() && v["rect"].size() == 4) w = v["rect"][2].get<double>();
                for (const auto& [k, x] : v.items()) walk(x);
            } else if (v.is_array())
                for (const auto& x : v) walk(x);
        };
        walk(j);
        return w;
    };
    CHECK(faceW(0) == 8);
    c.applyPatch({ { "items", json::array({ 1, 2, 3 }) } });
    CHECK(faceW(16) == 38);
    c.applyPatch({ { "items", json::array({ 1, 2, 3, 4, 5, 6 }) } });
    CHECK(faceW(32) == 48);
}

TEST_CASE("stepper: the arrows step it within its range, the middle opens its grid", "[controls][stepper]")
{
    Control c("tonal_stepper", { { "value", 7 } }, 88, 24);
    c.click(6, 12);
    CHECK(c.s()["value"] == 6);
    c.click(82, 12);
    c.click(82, 12);
    CHECK(c.s()["value"] == 8);
    c.s()["value"] = 16;
    c.click(82, 12);
    CHECK(c.s()["value"] == 16);   // (held at its max)
    c.s()["value"] = 1;
    c.click(6, 12);
    CHECK(c.s()["value"] == 1);   // (and its min)
    c.s()["wrap"] = true;
    c.click(6, 12);
    CHECK(c.s()["value"] == 16);   // (wrapping: round to the other end)
    c.click(44, 12);
    CHECK(c.s()["open"] == true);
    REQUIRE(c.s()["choices"].size() == 16);
    CHECK(c.s()["choices"][0] == json({ { "v", 1 }, { "label", "1" } }));
    c.click(44, 12);
    CHECK(c.s()["open"] == false);
}

TEST_CASE("stepper: a drag scrubs it a step each 8 units, right or up; the wheel and the keys step it", "[controls][stepper]")
{
    Control c("tonal_stepper", { { "value", 7 } }, 88, 24);
    c.drag(44, 12, 44 + 24, 12);
    CHECK(c.s()["value"] == 10);
    CHECK(c.s()["dragging"] == false);
    CHECK(c.s()["open"] == false);
    c.drag(44, 12, 44, 12 + 16);
    CHECK(c.s()["value"] == 8);
    c.wheel(1);
    CHECK(c.s()["value"] == 9);
    c.wheel(-2);
    CHECK(c.s()["value"] == 8);
    c.focus();
    c.key("ArrowUp", kUp);
    CHECK(c.s()["value"] == 9);
    c.key("ArrowLeft", kLeft);
    c.key("ArrowLeft", kLeft);
    CHECK(c.s()["value"] == 7);
    c.key("End", kEnd);
    CHECK(c.s()["value"] == 16);
    c.key("Home", kHome);
    CHECK(c.s()["value"] == 1);
    c.key("Enter", kEnter);
    CHECK(c.s()["open"] == true);
}

TEST_CASE("stepper: a step of a half, a unit and cmd: each change goes to the app with its value", "[controls][stepper]")
{
    Control c("tonal_stepper", { { "value", 0 }, { "min", -2 }, { "max", 2 }, { "step", 0.5 }, { "decimals", 1 }, { "unit", "st" }, { "cmd", "transpose" }, { "args", { { "voice", 2 } } } }, 88, 24);
    c.click(82, 12);
    CHECK(c.s()["value"] == 0.5);
    const auto cmds = c.commands();
    REQUIRE(cmds.size() == 1);
    CHECK(cmds[0]["method"] == "transpose");
    CHECK(cmds[0]["params"] == json({ { "voice", 2 }, { "value", 0.5 } }));
    const json t = c.tree();
    const json* a = findRole(t, "spinbutton");
    REQUIRE(a);
    CHECK((*a)["value"] == json({ { "now", 0.5 }, { "min", -2 }, { "max", 2 } }));
}

TEST_CASE("stepper's grid: opened on the value taken; arrows by cell and row, Enter takes one and closes it; a click takes one", "[controls][stepper]")
{
    Control c("tonal_stepper", { { "value", 7 }, { "cmd", "steps" } }, 88, 24);
    c.click(44, 12);
    REQUIRE(c.s()["open"] == true);
    c.step();
    const json t = c.tree();
    const json* grid = findRole(t, "listbox");
    REQUIRE(grid);
    CHECK((*grid)["children"].size() == 16);
    CHECK((*grid)["focused"] == true);   // (it takes the focus)
    // (4 columns of 28 by 24, from 4 in, under the field and a gap of 4: 7 is the third of the second row)
    CHECK((*grid)["children"][6]["rect"] == json({ 60, 56, 28, 24 }));
    c.key("ArrowDown", kDown);
    c.key("ArrowRight", kRight);
    c.key("Enter", kEnter);
    CHECK(c.s()["value"] == 12);
    CHECK(c.s()["open"] == false);
    auto cmds = c.commands();
    REQUIRE(!cmds.empty());
    CHECK(cmds.back()["params"]["value"] == 12);
    c.click(44, 12);
    c.step();
    c.click(4 + 28 * 0 + 14, 28 + 4 + 24 * 0 + 12);
    CHECK(c.s()["value"] == 1);
    CHECK(c.s()["open"] == false);
    c.click(44, 12);
    c.step();
    c.key("Escape", kEscape);
    CHECK(c.s()["open"] == false);
    CHECK(c.s()["value"] == 1);
    c.click(44, 12);
    CHECK(c.s()["open"] == true);   // (after Escape, the next click opens it again)
    c.click(300, 200);
    CHECK(c.s()["open"] == false);   // (a press outside closes it)
    c.click(44, 12);
    CHECK(c.s()["open"] == true);
}

namespace {
json three(std::initializer_list<const char*> labels)
{
    json items = json::array();
    for (const char* l : labels) items.push_back({ { "label", l } });
    return items;
}
}

TEST_CASE("segmented: a click takes a segment, its index to the app; the arrows take the next at once, past a disabled one, round the ends", "[controls][segmented]")
{
    json items = three({ "Sine", "Saw", "Square", "Noise" });
    items[2]["disabled"] = true;
    Control c("tonal_segmented", { { "items", items }, { "value", 0 }, { "cmd", "wave" } }, 192, 28);
    c.click(48 + 24, 14);
    CHECK(c.s()["value"] == 1);
    CHECK(c.s()["items"][1]["on"] == true);
    CHECK(c.s()["items"][0]["on"] == false);
    auto cmds = c.commands();
    REQUIRE(cmds.size() == 1);
    CHECK(cmds[0]["method"] == "wave");
    CHECK(cmds[0]["params"] == json({ { "value", 1 } }));
    c.click(48 * 2 + 24, 14);
    CHECK(c.s()["value"] == 1);
    CHECK(c.commands().empty());   // (disabled: nothing)
    c.click(48 + 24, 14);
    CHECK(c.commands().empty());   // (taken already: nothing sent)
    c.focus();
    c.key("ArrowRight", kRight);
    CHECK(c.s()["value"] == 3);
    CHECK(c.s()["current"] == 3);
    c.key("ArrowRight", kRight);
    CHECK(c.s()["value"] == 0);
    c.key("ArrowLeft", kLeft);
    CHECK(c.s()["value"] == 3);
    c.key("Home", kHome);
    CHECK(c.s()["value"] == 0);
    const json t = c.tree();
    const json* g = findRole(t, "radiogroup");
    REQUIRE(g);
    REQUIRE((*g)["children"].size() == 4);
    CHECK((*g)["children"][0]["role"] == "radio");
    CHECK((*g)["children"][0]["checked"] == true);
    CHECK((*g)["children"][3]["checked"] == false);
    CHECK((*g)["children"][1]["name"] == "Saw");
    CHECK((*g)["children"][1]["rect"] == json({ 48, 0, 48, 28 }));
}

TEST_CASE("toggle set: a click turns one on or off; the arrows move, Space and Enter turn; each turn to the app", "[controls][segmented]")
{
    json items = three({ "1", "2", "3" });
    items[0]["on"] = true;
    Control c("tonal_toggle_set", { { "items", items }, { "cmd", "lane" }, { "args", { { "row", 4 } } } }, 94, 28);
    // (three of 30 with a gap of 2)
    c.click(32 + 15, 14);
    CHECK(c.s()["items"][1]["on"] == true);
    CHECK(c.s()["items"][0]["on"] == true);
    auto cmds = c.commands();
    REQUIRE(cmds.size() == 1);
    CHECK(cmds[0]["params"] == json({ { "row", 4 }, { "index", 1 }, { "on", true } }));
    c.click(15, 14);
    CHECK(c.s()["items"][0]["on"] == false);
    CHECK(c.s()["current"] == -1);   // (no ring from a click)
    c.focus();
    c.key("ArrowRight", kRight);
    CHECK(c.s()["current"] == 1);
    CHECK(c.s()["items"][1]["on"] == true);   // (moved, nothing turned)
    c.key(" ", kSpace);
    CHECK(c.s()["items"][1]["on"] == false);
    c.key("ArrowRight", kRight);
    c.key("Enter", kEnter);
    CHECK(c.s()["items"][2]["on"] == true);
    const json t = c.tree();
    const json* g = findRole(t["children"], "group");
    REQUIRE(g);   // (under the page's own group)
    const json* box = findRole(t, "checkbox");
    REQUIRE(box);
    CHECK((*box)["checked"] == false);
    CHECK((*g)["children"].size() == 3);
    CHECK((*g)["children"][2]["checked"] == true);
    CHECK((*g)["children"][2]["rect"] == json({ 64, 0, 30, 28 }));
}

TEST_CASE("pressable: each release activates once, including a drag back inside", "[controls][toggle]")
{
    Control c("tonal_toggle", { { "label", "Sync" }, { "cmd", "sync" } }, 120, 28);
    c.click(16, 14);
    CHECK(c.s()["on"] == true);
    REQUIRE(c.commands().size() == 1);
    c.drag(16, 14, 24, 14);
    CHECK(c.s()["on"] == false);
    REQUIRE(c.commands().size() == 1);
    c.drag(16, 14, 150, 14);
    CHECK(c.s()["on"] == false);
    CHECK(c.commands().empty());
    c.click(16, 14);
    CHECK(c.s()["on"] == true);
    CHECK(c.commands().size() == 1);
}

TEST_CASE("toggle: a click, Enter or Space turns it, each turn to the app; a switch, checked as it is, named by its label", "[controls][toggle]")
{
    for (const char* shape : { "pill", "square" }) {
        Control c("tonal_toggle", { { "label", "Sync" }, { "shape", shape }, { "cmd", "sync" } }, 120, 28);
        c.click(16, 14);
        CHECK(c.s()["on"] == true);
        c.click(80, 14);
        CHECK(c.s()["on"] == false);   // (its label too)
        auto cmds = c.commands();
        REQUIRE(cmds.size() == 2);
        CHECK(cmds[0]["params"] == json({ { "on", true } }));
        CHECK(cmds[1]["params"] == json({ { "on", false } }));
        c.focus();
        c.key(" ", kSpace);
        CHECK(c.s()["on"] == true);
        c.key("Enter", kEnter);
        CHECK(c.s()["on"] == false);
        c.s()["on"] = true;
        c.step();
        const json t = c.tree();
        const json* sw = findRole(t, "switch");
        REQUIRE(sw);
        CHECK((*sw)["checked"] == true);
        CHECK((*sw)["name"] == "Sync");
        c.s()["disabled"] = true;
        c.click(16, 14);
        CHECK(c.s()["on"] == true);
    }
}

TEST_CASE("value bar: a drag sideways moves it by the field's width (Shift finer), the wheel and the keys step it, a double click sets it back", "[controls][valuebar]")
{
    Control c("tonal_value_bar", { { "label", "Amount" }, { "value", 0.5 }, { "cmd", "cut" } }, 200, 24);
    c.drag(100, 12, 150, 12);
    CHECK(c.s()["value"] == Catch::Approx(0.75));
    CHECK(c.s()["dragging"] == false);
    c.drag(100, 12, 20, 12);
    CHECK(c.s()["value"] == Catch::Approx(0.35));
    c.drag(100, 12, -400, 12);
    CHECK(c.s()["value"] == 0);   // (held at its min)
    c.core.setModifiers(true, false);
    c.drag(100, 12, 200, 12);
    c.core.setModifiers(false, false);
    CHECK(c.s()["value"] == Catch::Approx(0.05));
    c.wheel(1);
    CHECK(c.s()["value"] == Catch::Approx(0.06));
    c.focus();
    c.key("ArrowLeft", kLeft);
    CHECK(c.s()["value"] == Catch::Approx(0.05));
    c.key("End", kEnd);
    CHECK(c.s()["value"] == 1);
    c.core.pointerMove(100, 12, c.now);
    for (int k = 0; k < 2; ++k) {
        c.core.pointerDown(100, 12, c.now += 1);
        c.core.pointerUp(100, 12, c.now += 1);
    }
    c.step();
    CHECK(c.s()["value"] == 0);   // (a double click: back to its min)
    const auto cmds = c.commands();
    REQUIRE(!cmds.empty());
    CHECK(cmds.back()["method"] == "cut");
    CHECK(cmds.back()["params"]["value"] == 0);
    const json t = c.tree();
    const json* a = findRole(t, "slider");
    REQUIRE(a);
    CHECK((*a)["name"] == "Amount");
    CHECK((*a)["value"]["now"] == 0);
}

TEST_CASE("value bar, bipolar: back to zero on a double click; its bar from zero, either way", "[controls][valuebar]")
{
    Control c("tonal_value_bar", { { "value", -0.5 }, { "min", -1 }, { "max", 1 }, { "bipolar", true } }, 200, 24);
    c.drag(100, 12, 150, 12);
    CHECK(c.s()["value"] == Catch::Approx(0));
    c.drag(100, 12, 125, 12);
    CHECK(c.s()["value"] == Catch::Approx(0.25));
    c.core.pointerMove(100, 12, c.now);
    for (int k = 0; k < 2; ++k) {
        c.core.pointerDown(100, 12, c.now += 1);
        c.core.pointerUp(100, 12, c.now += 1);
    }
    c.step();
    CHECK(c.s()["value"] == 0);
}

TEST_CASE("a layer's frame reads its motions, m: a part slides as its motion runs", "[controls][core]")
{
    const json def = json::parse(R"J({ "size": [120, 40], "state": { "on": false },
      "motions": { "x": { "follow": "s.on ? 1 : 0", "duration": 100, "easing": "linear" } },
      "layers": [ { "name": "thumb", "shape": "rect", "frame": { "l": "100 * (m.x ?? 0)", "t": 0, "w": 10, "b": 0 }, "effects": [ { "type": "fill", "color": "#808080" } ] } ] })J");
    Core c;
    c.fillArea = true;
    const auto thumbX = [&](double ms) {
        const json j = ooidget::toJson(c.frame(def, { 0, 0, 120, 40 }, [](const std::string&) -> const json* { return nullptr; }, 1, 1, ms));
        double x = -1;
        std::function<void(const json&)> walk = [&](const json& v) {
            if (v.is_object()) {
                if (v.contains("rect") && v["rect"].is_array() && v["rect"].size() == 4) x = v["rect"][0].get<double>();
                for (const auto& [k, e] : v.items()) walk(e);
            } else if (v.is_array())
                for (const auto& e : v) walk(e);
        };
        walk(j);
        return x;
    };
    CHECK(thumbX(0) == 0);
    c.applyPatch({ { "on", true } });
    thumbX(10);
    const double mid = thumbX(60);
    CHECK(mid > 20);
    CHECK(mid < 80);
    CHECK(thumbX(400) == Catch::Approx(100));
}

namespace {
const json kFamilies = json::parse(R"J([ { "label": "Bass", "items": [ { "label": "Sub", "id": "b1" }, { "label": "Reese", "id": "b2" } ] },
  { "label": "Lead", "items": [ { "label": "Saw lead", "id": "l1" }, { "label": "Square lead", "id": "l2" }, { "label": "Pluck", "id": "l3" } ] },
  { "label": "Pad", "items": [ { "label": "Warm", "id": "p1" } ] } ])J");
}

TEST_CASE("menu field: the arrows, keys and wheel step through every item of every family, round the ends; each change to the app", "[controls][menu]")
{
    Control c("tonal_menu_field", { { "groups", kFamilies }, { "value", "b2" }, { "cmd", "patch" } }, 176, 24);
    c.click(170, 12);
    CHECK(c.s()["value"] == "l1");   // (from Bass's last to Lead's first)
    c.click(6, 12);
    c.click(6, 12);
    CHECK(c.s()["value"] == "b1");
    c.click(6, 12);
    CHECK(c.s()["value"] == "p1");   // (round to the last)
    c.focus();
    c.key("ArrowDown", kDown);
    CHECK(c.s()["value"] == "b1");
    c.wheel(-1);
    CHECK(c.s()["value"] == "b2");
    const auto cmds = c.commands();
    REQUIRE(cmds.size() == 6);
    CHECK(cmds.back()["params"] == json({ { "value", "b2" } }));
    const json t = c.tree();
    const json* box = findRole(t, "combobox");
    REQUIRE(box);
    CHECK((*box)["focused"] == true);
}

TEST_CASE("family menu: opened on the family of the value; the arrows move in a column and across, Enter takes; typing searches every family", "[controls][menu]")
{
    Control c("tonal_menu_field", { { "groups", kFamilies }, { "value", "l2" } }, 176, 24);
    c.click(88, 12);
    REQUIRE(c.s()["open"] == true);
    c.step();
    {
        const json t = c.tree();
        const json* m = findRole(t, "listbox");
        REQUIRE(m);
        CHECK((*m)["focused"] == true);
        REQUIRE((*m)["children"].size() == 6);   // (three families, Lead's three items)
        CHECK((*m)["children"][3]["name"] == "Saw lead");
    }
    c.key("ArrowDown", kDown);
    c.key("Enter", kEnter);
    CHECK(c.s()["value"] == "l3");
    CHECK(c.s()["open"] == false);
    c.click(88, 12);
    c.step();
    c.key("ArrowLeft", kLeft);
    c.key("ArrowUp", kUp);
    c.key("Enter", kEnter);
    c.key("Enter", kEnter);   // (to Bass, across, its first)
    CHECK(c.s()["value"] == "b1");
    c.click(88, 12);
    c.step();
    c.key("e", 0x45);
    c.key("a", 0x41);   // ("ea": Lead's name holds it - its every item; no item of another family does)
    {
        const json t = c.tree();
        const json* m = findRole(t, "listbox");
        REQUIRE(m);
        std::vector<std::string> names;
        for (const auto& k : (*m)["children"]) names.push_back(k.value("name", ""));
        CHECK(names == std::vector<std::string>({ "Bass", "Lead", "Pad", "Saw lead", "Square lead", "Pluck" }));
    }
    c.key("Backspace", 0x08);
    c.key("Backspace", 0x08);
    c.key("w", 0x57);
    c.key("a", 0x41);
    c.key("Enter", kEnter);   // ("wa": Warm alone) CHECK(c.s()["value"] == "p1");
    // (a click: Bass on the left, then its Reese on the right)
    c.click(88, 12);
    c.step();
    const float rows = 24 + 4 + 24 + 8;   // (the field, the gap, the search, its margins)
    c.click(40, rows + 13);
    c.click(170, rows + 26 + 13);
    CHECK(c.s()["value"] == "b2");
    CHECK(c.s()["open"] == false);
}

TEST_CASE("icon tile group: a click takes a tile; the arrows by one and Up and Down by a row; radios, named by their tips", "[controls][tiles]")
{
    json items = json::array();
    for (int i = 0; i < 8; ++i) items.push_back({ { "icon", i % 2 ? "tonal_icon_ring" : "tonal_icon_square" }, { "tip", "Tile " + std::to_string(i) } });
    items[5]["disabled"] = true;
    Control c("tonal_tile_group", { { "items", items }, { "value", 0 }, { "cmd", "shape" } }, 134, 66);
    // (4 columns, 2 rows of 32 by 32, 2 apart)
    c.click(34 * 2 + 16, 34 + 16);
    CHECK(c.s()["value"] == 6);
    c.click(34 * 1 + 16, 34 + 16);
    CHECK(c.s()["value"] == 6);   // (5: disabled)
    auto cmds = c.commands();
    REQUIRE(cmds.size() == 1);
    CHECK(cmds[0]["params"] == json({ { "value", 6 } }));
    c.focus();
    c.key("ArrowUp", kUp);
    CHECK(c.s()["value"] == 2);
    CHECK(c.s()["current"] == 2);
    c.key("ArrowUp", kUp);
    CHECK(c.s()["value"] == 2);   // (the top row: held)
    c.key("ArrowRight", kRight);
    CHECK(c.s()["value"] == 3);
    c.key("ArrowDown", kDown);
    CHECK(c.s()["value"] == 7);
    const json t = c.tree();
    const json* g = findRole(t, "radiogroup");
    REQUIRE(g);
    REQUIRE((*g)["children"].size() == 8);
    CHECK((*g)["children"][7]["checked"] == true);
    CHECK((*g)["children"][1]["name"] == "Tile 1");
    CHECK((*g)["children"][6]["rect"] == json({ 68, 34, 32, 32 }));
}

TEST_CASE("knob sizes: one knob in proportion, small, medium and large; dragged up a step each 200 units, its value shown while dragged", "[controls][knob]")
{
    for (const auto& [name, side] : std::vector<std::pair<std::string, float>>{ { "tonal_knob_small", 36 }, { "tonal_knob", 52 }, { "tonal_knob_large", 72 } }) {
        INFO(name);
        Control c(name, { { "value", 0.5 } }, side, side);
        c.core.pointerMove(side / 2, side / 2, c.now);
        c.core.pointerDown(side / 2, side / 2, c.now += 1);
        for (int k = 1; k <= 10; ++k) c.core.pointerMove(side / 2, side / 2 - 2.f * k, c.now += 1);
        c.step();
        CHECK(c.s()["dragging"] == true);
        CHECK(c.s()["value"] == Catch::Approx(0.6));
        CHECK(ooidget::toJson(c.core.frame(c.def, { 0, 0, c.w, c.h }, c.resolve, 1, 1, c.now += 16)).dump().find("\"60\"") != std::string::npos);   // (its value drawn in its middle)
        c.core.pointerUp(side / 2, side / 2 - 20, c.now += 1);
        c.step();
        CHECK(c.s()["dragging"] == false);
        const json t = c.tree();
        const json* k = findRole(t, "slider");
        REQUIRE(k);
        CHECK((*k)["rect"] == json({ 0, 0, side, side }));
    }
}
TEST_CASE("knob bipolar and accent: its arc from the start, from the middle, or out from the middle both ways; a hue of its own for the arc and pointer", "[controls][knob]")
{
    const auto drawn = [](const std::string& name, float side, const json& props) {
        Control c(name, props, side, side);
        return ooidget::toJson(c.core.frame(c.def, { 0, 0, c.w, c.h }, c.resolve, 1, 1, c.now += 16)).dump();
    };
    const auto at = [](float side, double v) {   // (the point on its arc for a value, as the knob writes it)
        const double c = side / 2, r = side / 2 - 3, a = std::numbers::pi * .75 + std::numbers::pi * 1.5 * v;
        char b[64];
        std::snprintf(b, sizeof b, "%.2f %.2f", c + r * std::cos(a), c + r * std::sin(a));
        return std::string(b);
    };
    for (const auto& [name, side] : std::vector<std::pair<std::string, float>>{ { "tonal_knob_small", 36 }, { "tonal_knob", 52 }, { "tonal_knob_large", 72 } }) {
        INFO(name);
        const std::string off = drawn(name, side, { { "value", 0.75 } }), one = drawn(name, side, { { "value", 0.75 }, { "bipolar", 1 } }),
                          two = drawn(name, side, { { "value", 0.75 }, { "bipolar", 2 } });
        const std::string from0 = "M" + at(side, 0) + "A", fromMid = "M" + at(side, .5) + "A", fromQuarter = "M" + at(side, .25) + "A";
        CHECK(off.find(fromMid) == std::string::npos);
        CHECK(one.find(fromMid) != std::string::npos);
        CHECK(one.find(at(side, .75) + "\\\"") != std::string::npos);   // (bipolar 1: from the middle to the value)
        CHECK(two.find(fromQuarter) != std::string::npos);   // (bipolar 2: 0.25 above the middle either way - from 0.25 to 0.75)
        const std::string below = drawn(name, side, { { "value", 0.2 }, { "bipolar", 1 } });
        CHECK(below.find("M" + at(side, .2) + "A") != std::string::npos);   // (below the middle: from the value up to it)
        const std::string hue = drawn(name, side, { { "value", 0.75 }, { "accent", "#ff2200" } });
        CHECK(off.find("#ff2200") == std::string::npos);
        size_t n = 0;
        for (size_t p = hue.find("#ff2200"); p != std::string::npos; p = hue.find("#ff2200", p + 1)) ++n;
        CHECK(n == 2);   // (its value arc and its pointer)
        CHECK(drawn(name, side, { { "value", 0.75 }, { "accent", "#ff2200" }, { "disabled", true } }).find("#ff2200") == std::string::npos);   // (disabled: its off ink)
    }
}
