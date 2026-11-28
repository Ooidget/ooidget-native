// The WinUI 3 kit (kit/winui.mjs): every control, light and dark, in each state (rest, hover, pressed, disabled, focused),
// drawn through OoidgetHost offscreen at 100% - WinUI's own colours where they must be (a pixel's colour read back), and
// what each tells the host. KIT_SHOTS=<dir>: each case written (name.case.json, name.kit.bgra) for kit/webparity.mjs,
// which draws them on the web (the reference) and compares every pixel.
#include <catch2/catch_test_macros.hpp>
#include "Kit.h"
#include "KitShots.h"
#include "WinuiCases.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <fstream>
#include <memory>
#include <thread>

using namespace ooidget_ui;
using json = nlohmann::json;

namespace {
// a case drawn over its window's Mica base
Shot draw(const std::string& name, unsigned w, unsigned h, const json& state, const std::string& tag, float px = -1, float py = -1)
{ return drawOn({ 0xf3f3f3, 0x202020 }, name, w, h, state, tag, px, py); }

// a menu with a submenu (New: Document, Folder), an accelerator, a check and a disabled item - as WinuiRef builds it too
json subMenu()
{
    return json::array({ { { "id", "new" }, { "label", "New" }, { "items", { { { "id", "doc" }, { "label", "Document" } }, { { "id", "folder" }, { "label", "Folder" } } } } },
                         { { "id", "open" }, { "label", "Open" }, { "key", "Ctrl+O" } },
                         { { "separator", true } },
                         { { "id", "wrap" }, { "label", "Word wrap" }, { "checked", true } },
                         { { "id", "off" }, { "label", "Disabled" }, { "disabled", true } } });
}
const std::vector<Case>& cases()
{
    static const std::vector<Case> c = [] {
        std::vector<Case> v = {
            { "winui_button", 120, 40, { { "label", "Button" } } },
            { "winui_button", 120, 40, { { "label", "Accent" }, { "accent_kind", true } } },
            { "winui_button", 40, 40, { { "label", "A" }, { "subtle", true } } },
            { "winui_button", 40, 40, { { "label", "A" }, { "subtle", true }, { "on", true } } },
            { "winui_toggle", 154, 32, { { "checked", false }, { "label", "Off" } } },
            { "winui_toggle", 154, 32, { { "checked", true }, { "label", "On" } } },
            { "winui_check", 160, 32, { { "checked", false } } },
            { "winui_check", 160, 32, { { "checked", true } } },
            { "winui_radio", 160, 32, { { "checked", false } } },
            { "winui_radio", 160, 32, { { "checked", true } } },
            { "winui_slider", 200, 32, { { "value", 0.4 } } },
            { "winui_textbox", 240, 40, { { "text", "" } } },
            { "winui_textbox", 240, 40, { { "text", "Hello" } } },
            { "winui_textbox", 240, 40, { { "text", "Hello world" }, { "selectAll", true } } },   // (its text selected: the accent, white text)
            { "winui_combo", 200, 40, { { "text", "Blue" } } },
            { "winui_nav", 240, 40, { { "label", "Home" }, { "selected", true } } },
            { "winui_nav", 240, 40, { { "label", "Settings" } } },
            { "winui_list", 280, 40, { { "label", "List item" }, { "detail", "12 KB" } } },
            { "winui_list", 280, 40, { { "label", "Selected" }, { "selected", true } } },
            { "winui_scroll", 16, 200, { { "view", 0.3 }, { "pos", 0.2 } } },
            { "winui_scroll", 16, 200, { { "view", 0.3 }, { "pos", 0.2 }, { "expanded", true } } },
            { "winui_tooltip", 97, 44, { { "text", "Tooltip text" } } },   // (as wide as WinUI sizes it: 81, and its shadow's room)
            { "winui_menu", 280, 160, json::object() },
            { "winui_menu", 520, 220, { { "items", subMenu() }, { "width", 248 }, { "open", 0 }, { "subHot", 1 } } },   // (a submenu open beside it)
            { "winui_window", 320, 200, json::object() },
            { "winui_number", 160, 40, { { "value", 42 } } },
            { "winui_combo_list", 232, 160, { { "items", { { { "label", "Light" } }, { { "label", "Dark" } }, { { "label", "Custom" } } } }, { "selected", 1 } } },
            { "winui_selector", 320, 40, json::object() },
            { "winui_dialog",
              480,
              260,
              { { "title", "Save your work?" },
                { "text", "Your changes will be lost if you close\nwithout saving." },
                { "primary", "Save" },
                { "secondary", "Don't save" },
                { "close", "Cancel" },
                { "default", "primary" } } },
            { "winui_dialog", 400, 220, { { "title", "Delete file" }, { "text", "This cannot be undone." }, { "primary", "Delete" }, { "close", "Cancel" }, { "default", "" } } },
            { "winui_card", 560, 69, { { "header", "Transparency effects" }, { "description", "Windows and surfaces show a tint" }, { "icon", "settings" } } },
            { "winui_card_button", 560, 69, { { "header", "Accounts" }, { "description", "Your account" }, { "icon", "settings" } } },
            { "winui_expander", 560, 48, { { "header", "Mode" }, { "description", "Light or dark" }, { "icon", "settings" }, { "headerHeight", 48 } } },
            { "winui_expander",
              560,
              100,
              { { "header", "Mode" }, { "description", "Light or dark" }, { "icon", "settings" }, { "headerHeight", 48 }, { "expanded", true }, { "content", "Content" } } },
            { "winui_infobar", 480, 64, { { "title", "Title" }, { "message", "Essential app message." }, { "severity", "info" } } },
            { "winui_infobar", 480, 64, { { "title", "Done" }, { "message", "Saved." }, { "severity", "success" } } },
            { "winui_infobar", 480, 64, { { "title", "Careful" }, { "message", "Low space." }, { "severity", "warning" } } },
            { "winui_infobar", 480, 64, { { "title", "Error" }, { "message", "Failed." }, { "severity", "error" } } },
            { "winui_progress_bar", 200, 16, { { "value", 0.4 } } },
            { "winui_progress_bar", 200, 16, { { "value", 0.4 }, { "paused", true } } },
            { "winui_progress_bar", 200, 16, { { "value", 0.4 }, { "error", true } } },
            { "winui_progress_ring", 40, 40, { { "value", 0.3 } } },
        };
        const auto& h = hostCases();   // (and what a host drives)
        v.insert(v.end(), h.begin(), h.end());
        return v;
    }();
    return c;
}
}

TEST_CASE("winui: every control, light and dark, each state, drawn", "[winui]")
{
    int n = 0;
    for (const auto& c : cases())
        for (bool dark : { false, true }) {
            const Shot rest = draw(
                c.name, c.w, c.h,
                [&] {
                    json s = c.state;
                    s["dark"] = dark;
                    return s;
                }(),
                std::string(c.name) + "." + std::to_string(n) + (dark ? ".dark" : ".light") + ".rest");
            INFO(c.name << (dark ? " dark" : " light"));
            CHECK(changed(rest, draw(
                                    c.name, c.w, c.h,
                                    [&] {
                                        json s = c.state;
                                        s["dark"] = !dark;
                                        return s;
                                    }(),
                                    "_flip")) > 0);   // (the theme shows)
            {
                size_t inked = 0;
                const uint32_t page = dark ? 0x202020 : 0xf3f3f3;
                for (uint32_t p : rest.px) inked += (p & 0xffffff) != page;
                if (inked <= 20) {   // (a rare blank: the same drawn again by a new host - transient, or this drawing's)
                    const Shot again = draw(
                        c.name, c.w, c.h,
                        [&] {
                            json s = c.state;
                            s["dark"] = dark;
                            return s;
                        }(),
                        "_again");
                    size_t k = 0;
                    for (uint32_t p : again.px) k += (p & 0xffffff) != page;
                    std::printf("BLANK %s %s: %zu inked of %zu (%ux%u), %lld canvas calls, ended %d; drawn again %zu (%lld calls)\n", c.name, dark ? "dark" : "light", inked, rest.px.size(), rest.w,
                                rest.h, rest.parts, (int)rest.ended, k, again.parts);
                }
                CHECK(inked > 20);
            }   // (it drew: not the page alone - a drawing that throws draws nothing)
            for (const char* st : { "hover", "pressed", "off", "focus" }) {
                json s = c.state;
                s["dark"] = dark;
                if (std::string(st) == "off") s["disabled"] = true;
                else if (std::string(st) == "focus") s["focused"] = true;
                else s["force"] = st;
                draw(c.name, c.w, c.h, s, std::string(c.name) + "." + std::to_string(n) + (dark ? ".dark." : ".light.") + st);
            }
            ++n;
        }
}

TEST_CASE("winui: WinUI's own colours", "[winui]")
{
    // the accent button's face: SystemAccentColorDark1 #005fb8 in light, Light2 #60cdff in dark
    CHECK(rgbNear(draw("winui_button", 120, 40, { { "accent_kind", true }, { "label", "" } }, "_a").at(60, 10), 0x005fb8));
    CHECK(rgbNear(draw("winui_button", 120, 40, { { "accent_kind", true }, { "label", "" }, { "dark", true } }, "_a").at(60, 10), 0x60cdff));
    // the standard button's face: ControlFillColorDefault #b3ffffff over Mica #f3f3f3 -> #fbfbfb; dark #0fffffff over #202020 -> #2d2d2d
    CHECK(rgbNear(draw("winui_button", 120, 40, { { "label", "" } }, "_b").at(60, 10), 0xfbfbfb));
    CHECK(rgbNear(draw("winui_button", 120, 40, { { "label", "" }, { "dark", true } }, "_b").at(60, 10), 0x2d2d2d));
    // the window: Mica's base
    // a host's theme name for dark: "Dark" draws as true does
    CHECK(rgbNear(draw("winui_window", 320, 200, { { "cardTop", -1 }, { "dark", "Dark" } }, "_w").at(10, 10), 0x202020));
    // the subtle kind: nothing at rest, SubtleFillColorSecondary under the pointer (#09000000 over Mica -> #eaeaea)
    CHECK(rgbNear(draw("winui_button", 40, 40, { { "subtle", true }, { "label", "" } }, "_s").at(20, 20), 0xf3f3f3));
    CHECK(!rgbNear(draw("winui_button", 40, 40, { { "subtle", true }, { "label", "" }, { "force", "hover" } }, "_s").at(20, 20), 0xf3f3f3, 1));
    CHECK(rgbNear(draw("winui_window", 320, 200, { { "cardTop", -1 } }, "_w").at(10, 10), 0xf3f3f3));
    CHECK(rgbNear(draw("winui_window", 320, 200, { { "cardTop", -1 }, { "dark", true } }, "_w").at(10, 10), 0x202020));
    // a checked toggle switch's track is the accent; its knob (12, 4 in from the right) on-accent white
    const Shot t = draw("winui_toggle", 154, 32, { { "checked", true }, { "label", "" } }, "_t");
    CHECK(rgbNear(t.at(8, 16), 0x005fb8));
    CHECK(rgbNear(t.at(30, 16), 0xffffff));
    // corners: 4 round - a button's corner pixel is Mica, one in along the diagonal is not
    const Shot b = draw("winui_button", 120, 40, { { "accent_kind", true }, { "label", "" } }, "_c");
    CHECK(rgbNear(b.at(0, 4), 0xf3f3f3));
    CHECK(rgbNear(b.at(3, 7), 0x005fb8, 40));
}

TEST_CASE("winui: the toggle's knob slides as WinUI's does - on its way after the click, home 367 ms later", "[winui]")
{
    json def = *kit::widget("winui_toggle");
    def["state"]["label"] = "";
    OoidgetHost host;
    host.fillArea = true;
    host.retain = false;
    auto frame = [&] {
        Shot s;
        Canvas& c = canvas(154, 40);
        c.captureNext = true;
        c.begin();
        c.fill({ 0, 0, 154, 40 }, 0xf3f3f3, 1);
        host.draw(c, def, { 0, 0, 154, 40 }, kit::resolver());
        c.end();
        return Shot{ c.captured, c.capturedW, c.capturedH };
    };
    auto knobX = [](const Shot& s) {
        float sx = 0, n = 0;
        for (unsigned x = 0; x < 40; ++x) {
            const uint32_t p = s.at(x, 20);
            const int lum = (p & 255);
            if (lum > 230 && ((p >> 16) & 255) > 230 && x > 2) {
                sx += x;
                ++n;
            }
        }
        return n ? sx / n : -1.f;
    };
    frame();
    host.mouseMove(20, 20);
    frame();
    host.mouseDown(20, 20);
    host.mouseUp(20, 20);
    host.mouseMove(120, 5);
    frame();
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    const auto mid = frame();   // (past the 83 ms fade: the knob white, on its way)
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    frame();
    const auto end = frame();
    const float xm = knobX(mid), xe = knobX(end);
    INFO("knob centre on its way " << xm << ", home " << xe);
    CHECK(xe == 29.5f);   // (12 across: pixels 24..35, their middle 29.5)
    CHECK(xm > 10.f);
    CHECK(xm < xe);   // (120 ms in: past the start, not home - the reposition's curve front-loaded)
}

TEST_CASE("winui: two toggles side by side draw their own checked - the host's, when it owns it (controlled)", "[winui]")
{
    // (as a host lays out a form: one widget, its children each a winui_toggle given checked - Wi-Fi on, Bluetooth off)
    auto form = [](bool first, bool second, bool controlled) {
        auto toggle = [&](float t, bool checked) {
            return json{ { "use", "winui_toggle" },
                         { "frame", { { "l", 10 }, { "t", t }, { "w", 40 }, { "h", 40 } } },
                         { "props", { { "checked", checked }, { "label", "" }, { "dark", true }, { "controlled", controlled } } } };
        };
        return json{ { "size", { 200, 100 } }, { "children", { toggle(0, first), toggle(50, second) } } };
    };
    for (const bool controlled : { true, false })
        for (const bool retain : { true, false }) {
            OoidgetHost host;
            host.fillArea = true;
            host.retain = retain;
            json got;
            host.onCommand = [&](const json& c) { got = c; };
            auto frame = [&](const json& def) {
                Canvas& c = canvas(200, 100);
                c.captureNext = true;
                c.begin();
                c.fill({ 0, 0, 200, 100 }, 0x202020, 1);
                host.draw(c, def, { 0, 0, 200, 100 }, kit::resolver());
                c.end();
                return Shot{ c.captured, c.capturedW, c.capturedH };
            };
            auto settled = [&](const json& def) {   // (once its fade and slide end)
                frame(def);
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                frame(def);
                return frame(def);
            };
            // (the track's left part: the accent when checked, else the page's grey or the knob)
            auto on = [](const Shot& s, unsigned y) { return rgbNear(s.at(26, y), 0x60cdff, 40); };
            INFO("controlled " << controlled << ", retain " << retain);
            for (int k = 0; k < 3; ++k) {   // (drawn again: kept pictures reused)
                const Shot s = frame(form(true, false, controlled));
                CHECK(on(s, 22));
                CHECK(!on(s, 67));
            }
            const Shot flipped = settled(form(false, true, controlled));   // (the host's props changed: each follows its own)
            CHECK(!on(flipped, 22));
            CHECK(on(flipped, 67));
            // clicked: the first says toggled; the host keeps it off. A child's own state outranks its props in the core, so
            // a toggle that kept its checked would draw on from now on - the cause of OoidUI's Gallery's switch drawn on;
            // controlled, it keeps nothing and draws the host's
            host.mouseMove(30, 22);
            host.mouseDown(30, 22);
            host.mouseUp(30, 22);
            host.mouseMove(150, 95);
            CHECK(got["params"]["checked"] == true);
            CHECK(on(settled(form(false, true, controlled)), 22) == !controlled);
            if (controlled) CHECK(on(settled(form(true, true, controlled)), 22));   // (the host's yes: drawn on)
        }
}

TEST_CASE("winui: what each control tells the host", "[winui]")
{
    auto click = [](const char* name, const json& state, float x, float y, unsigned w, unsigned h) {
        json def = *kit::widget(name);
        for (auto& [k, v] : state.items()) def["state"][k] = v;
        OoidgetHost host;
        host.fillArea = true;
        json got;
        host.onCommand = [&](const json& c) { got = c; };
        Canvas& c = canvas(w, h);
        c.begin();
        host.draw(c, def, { 0, 0, (float)w, (float)h }, kit::resolver());
        c.end();
        host.mouseMove(x, y);
        host.mouseDown(x, y);
        host.mouseUp(x, y);
        return got;
    };
    CHECK(click("winui_button", { { "cmd", "save" } }, 60, 20, 120, 40)["params"]["cmd"] == "save");
    CHECK(click("winui_button", { { "cmd", "save" }, { "disabled", true } }, 60, 20, 120, 40).is_null());
    CHECK(click("winui_toggle", json::object(), 20, 16, 154, 32)["params"]["checked"] == true);
    CHECK(click("winui_check", json::object(), 10, 16, 160, 32)["params"]["checked"] == true);
    CHECK(click("winui_nav", { { "id", "home" } }, 60, 20, 240, 40)["params"]["id"] == "home");
    CHECK(click("winui_menu", json::object(), 100, 60, 280, 160)["params"]["id"] == "copy");
}

namespace {
// a component laid out in a host as a window shows it, its commands kept: clicked, keyed (the focus taken by Tab first, as
// a keyboard reaches it), its state read back
struct Driven {
    OoidgetHost host;
    json def, got;
    unsigned w, h;
    Driven(const char* name, const json& state, unsigned w_, unsigned h_) : def(*kit::widget(name)), w(w_), h(h_)
    {
        for (auto& [k, v] : state.items()) def["state"][k] = v;
        host.fillArea = true;
        host.onCommand = [this](const json& c) { got = c; };
        frame();
    }
    void frame()
    {
        Canvas& c = canvas(w, h);
        c.begin();
        host.draw(c, def, { 0, 0, (float)w, (float)h }, kit::resolver());
        c.end();
    }
    // a frame over the Mica base, its pixels read back
    Shot shot()
    {
        Canvas& c = canvas(w, h);
        c.captureNext = true;
        c.begin();
        c.fill({ 0, 0, (float)w, (float)h }, 0xf3f3f3, 1);
        host.draw(c, def, { 0, 0, (float)w, (float)h }, kit::resolver());
        c.end();
        return Shot{ c.captured, c.capturedW, c.capturedH };
    }
    const json& click(float x, float y)
    {
        got = nullptr;
        host.mouseMove(x, y);
        host.mouseDown(x, y);
        host.mouseUp(x, y);
        frame();
        return got;
    }
    const json& key(int vk, bool shift = false, bool alt = false)
    {
        got = nullptr;
        if (!focused) host.key(0x09, false, false);   // (Tab: the focus to it)
        focused = true;
        host.key(vk, shift, false, alt);
        frame();
        return got;
    }
    const json& state() const { return host.state; }
    bool focused = false;
};
constexpr int kEnter = 0x0D, kEscape = 0x1B, kLeft = 0x25, kUp = 0x26, kRight = 0x27, kDown = 0x28, kTab = 0x09, kPageUp = 0x21;
}

TEST_CASE("winui: the new controls tell the host what WinUI's raise", "[winui]")
{
    // the dialog (320 wide, 189 high: centred at 80, 36): its buttons equal and 8 apart across 270 from 105, 168 down
    const json dlg = { { "title", "Save?" }, { "text", "Lost if not saved." }, { "primary", "Save" }, { "secondary", "Don't" }, { "close", "Cancel" } };
    CHECK(Driven("winui_dialog", dlg, 480, 260).click(140, 180)["params"]["button"] == "primary");
    CHECK(Driven("winui_dialog", dlg, 480, 260).click(330, 180)["params"]["button"] == "close");
    CHECK(Driven("winui_dialog", dlg, 480, 260).click(100, 180).is_null());   // (beside them: nothing)
    // the open list: the second item picked; the menu's submenu opened by its item, its item picked
    const json items = { { "items", { { { "id", "a" }, { "label", "A" } }, { { "id", "b" }, { "label", "B" } } } } };
    CHECK(Driven("winui_combo_list", items, 232, 130).click(100, 8 + 5 + 37 + 18)["params"]["id"] == "b");
    Driven m("winui_menu", { { "items", subMenu() }, { "width", 248 } }, 520, 220);
    CHECK(m.click(100, 20).is_null());
    CHECK(m.state()["open"] == 0);
    CHECK(m.click(16 + 248 - 4 + 40, 8 + 3 + 32 + 16)["params"]["id"] == "folder");   // (the submenu's second item, beside the main one)
    // the selector bar's second item; the number box's spin buttons; the expander; the info bar's close button
    CHECK(Driven("winui_selector", json::object(), 320, 40).click(100, 20)["params"]["index"] == 1);
    Driven n("winui_number", { { "value", 5 } }, 160, 40);
    CHECK(n.click(160 - 40 - 16, 20)["params"]["value"] == 6);
    CHECK(n.click(160 - 4 - 16, 20)["params"]["value"] == 5);
    CHECK(Driven("winui_expander", { { "id", "mode" } }, 560, 69).click(200, 30)["params"]["expanded"] == true);
    CHECK(Driven("winui_infobar", json::object(), 480, 50).click(480 - 25, 25)["method"] == "infobar.close");
    CHECK(Driven("winui_infobar", { { "closable", false } }, 480, 50).click(480 - 25, 25).is_null());
    // a hit only within the part: the list's 16 margin picks no row, a click under the selector bar's 40 no item
    CHECK(Driven("winui_combo_list", items, 232, 130).click(8, 8 + 5 + 37 + 18).is_null());
    CHECK(Driven("winui_selector", json::object(), 320, 60).click(100, 55).is_null());
    // the settings card that is a command: clicked, or reached by Tab and pressed with Enter
    CHECK(Driven("winui_card_button", { { "id", "accounts" } }, 560, 69).click(200, 30)["params"]["id"] == "accounts");
    CHECK(Driven("winui_card_button", { { "id", "accounts" } }, 560, 69).key(kEnter)["params"]["id"] == "accounts");
    CHECK(Driven("winui_card", { { "id", "plain" } }, 560, 69).click(200, 30).is_null());   // (a plain card: a group, no command)
}

TEST_CASE("winui: the keyboard, as WinUI's controls take it", "[winui]")
{
    Driven sl("winui_slider", { { "value", 0.5 } }, 200, 32);   // (the arrows a step, Page Up ten, End its end)
    CHECK(std::abs(sl.key(kRight)["params"]["value"].get<double>() - 0.51) < 1e-9);
    CHECK(std::abs(sl.key(kPageUp)["params"]["value"].get<double>() - 0.61) < 1e-9);
    CHECK(sl.key(0x23)["params"]["value"] == 1);
    Driven n("winui_number", { { "value", 5 } }, 160, 40);
    CHECK(n.key(kUp)["params"]["value"] == 6);
    CHECK(n.key(kPageUp)["params"]["value"] == 16);
    Driven tenths("winui_number", { { "value", 0.2 }, { "step", 0.1 }, { "largeStep", 1 } }, 160, 40);   // (on the step's grid: 0.3, not 0.30000000000000004)
    CHECK(tenths.key(kUp)["params"]["value"] == 0.3);
    Driven sel("winui_selector", json::object(), 320, 40);   // (selection follows the arrows; none past the end)
    CHECK(sel.key(kRight)["params"]["id"] == "shared");
    CHECK(sel.key(0x23)["params"]["id"] == "favourites");
    CHECK(sel.key(kRight).is_null());
    Driven cl("winui_combo_list", { { "selected", 0 } }, 232, 130);   // (current moves, Enter picks it, Escape closes)
    cl.key(kDown);
    CHECK(cl.state()["current"] == 1);
    CHECK(cl.key(kEnter)["params"]["index"] == 1);
    CHECK(cl.key(kEscape)["method"] == "combo.close");
    CHECK(Driven("winui_combo", json::object(), 200, 32).key(kDown, false, true)["method"] == "combo.open");   // (Alt+Down)
    Driven d("winui_dialog", { { "primary", "Save" }, { "close", "Cancel" } }, 480, 260);   // (Enter the default, Tab on, Escape close)
    CHECK(d.key(kEnter)["params"]["button"] == "primary");
    d.key(kTab);
    CHECK(d.key(kEnter)["params"]["button"] == "close");
    CHECK(d.key(kEscape)["params"]["button"] == "close");
    CHECK(Driven("winui_expander", json::object(), 560, 69).key(kEnter)["params"]["expanded"] == true);   // (the core's Enter: its click)
    Driven r("winui_radio", { { "group", "g" }, { "value", "b" } }, 160, 32);   // (Space checks it, the arrows ask the host for the next)
    CHECK(r.key(0x20)["params"]["value"] == "b");
    CHECK(r.key(kDown)["params"]["by"] == 1);
}

TEST_CASE("winui: the menu's keys - hot, a submenu opened and closed, a pick", "[winui]")
{
    Driven m("winui_menu", { { "items", subMenu() }, { "width", 248 } }, 520, 220);
    m.key(kDown);
    CHECK(m.state()["hot"] == 0);
    m.key(kRight);   // (New's submenu: open, its first item hot)
    CHECK(m.state()["open"] == 0);
    CHECK(m.state()["subHot"] == 0);
    m.key(kDown);
    CHECK(m.key(kEnter)["params"]["id"] == "folder");
    m.key(kDown);
    m.key(kRight);
    m.key(kLeft);   // (closed again, the main menu's hot kept)
    CHECK(m.state()["open"] == -1);
    m.key(kDown);
    m.key(kDown);
    m.key(kDown);   // (past the separator to Word wrap; Disabled passed over)
    CHECK(m.state()["hot"] == 3);
    CHECK(m.key(kEscape)["method"] == "menu.close");
}

TEST_CASE("winui: accessibility - roles, names and states for the tree", "[winui]")
{
    auto tree = [](const char* name, const json& state) {
        Driven d(name, state, 480, 260);
        return d.host.accessibility();
    };
    CHECK(tree("winui_dialog", { { "title", "Save?" } })["role"] == "dialog");
    CHECK(tree("winui_dialog", { { "title", "Save?" } })["name"] == "Save?");
    CHECK(tree("winui_expander", { { "header", "Mode" }, { "expanded", true } })["aria"]["expanded"] == "true");
    CHECK(tree("winui_selector", json::object())["items"].size() == 3);
    CHECK(tree("winui_number", { { "value", 3 } })["value"]["now"] == 3);
    CHECK(tree("winui_progress_bar", { { "value", 0.25 } })["value"]["now"] == 0.25);
    CHECK(tree("winui_check", { { "checked", true }, { "label", "Wrap" } })["checked"] == true);
    // every component named: its own name, else what it shows, else its kind; values as ARIA's
    for (const char* name : { "winui_button",   "winui_toggle",  "winui_check",        "winui_radio",         "winui_slider", "winui_textbox",     "winui_number",  "winui_combo", "winui_combo_list",
                              "winui_menu",     "winui_nav",     "winui_selector",     "winui_list",          "winui_scroll", "winui_tooltip",     "winui_dialog",  "winui_card",  "winui_card_button",
                              "winui_expander", "winui_infobar", "winui_progress_bar", "winui_progress_ring", "winui_field",  "winui_list_header", "winui_titlebar" }) {
        INFO(name);
        const json t = tree(name, json::object());
        CHECK(t["name"].is_string());
        CHECK(!t["name"].get<std::string>().empty());
    }
    CHECK(tree("winui_slider", { { "name", "Volume" } })["name"] == "Volume");
    CHECK(tree("winui_slider", json::object())["name"] == "Slider");
    CHECK(tree("winui_selector", json::object())["name"] == "Recent");   // (the selected item's label)
    CHECK(tree("winui_slider", { { "value", 0.25 } })["aria"]["valuenow"] == "0.25");
    CHECK(tree("winui_progress_ring", { { "value", 0.5 } })["aria"]["valuemax"] == "1");
    CHECK(tree("winui_window", json::object())["role"] == "group");   // (decorative: no role of its own - the tree's root group alone)
    CHECK(tree("winui_window", json::object())["name"].is_null());
}

namespace {
// WCAG's contrast between two colours (0xrrggbb)
double contrast(uint32_t a, uint32_t b)
{
    auto lum = [](uint32_t c) {
        double v[3];
        for (int i = 0; i < 3; ++i) {
            const double x = ((c >> (16 - 8 * i)) & 255) / 255.0;
            v[i] = x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
        }
        return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
    };
    const double la = lum(a), lb = lum(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}
// every command a host is told while a press, its drags and its release go by
struct Pressed {
    OoidgetHost host;
    json def;
    std::vector<json> got;
    Pressed(const char* name, const json& state, unsigned w, unsigned h) : def(*kit::widget(name))
    {
        for (auto& [k, v] : state.items()) def["state"][k] = v;
        host.fillArea = true;
        host.onCommand = [this](const json& c) { got.push_back(c); };
        Canvas& c = canvas(w, h);
        c.begin();
        host.draw(c, def, { 0, 0, (float)w, (float)h }, kit::resolver());
        c.end();
    }
};
}

TEST_CASE("winui: the host's controls - the slider's slide and slid, the field's press, the title bar's buttons", "[winui]")
{
    // the slider: pressed at 50, dragged to 150, let go - slide, slide, slid, each with its id and the value at the pointer
    Pressed sl("winui_slider", { { "id", "volume" }, { "value", 0.5 } }, 200, 32);
    sl.host.mouseMove(50, 16);
    sl.host.mouseDown(50, 16);
    sl.host.mouseMove(150, 16);
    sl.host.mouseUp(150, 16);
    REQUIRE(sl.got.size() >= 3);
    CHECK(sl.got.front()["method"] == "slider.slide");
    CHECK(sl.got.front()["params"]["id"] == "volume");
    CHECK(std::abs(sl.got.front()["params"]["value"].get<double>() - 41.0 / 182) < 1e-6);
    CHECK(sl.got.back()["method"] == "slider.slid");
    CHECK(std::abs(sl.got.back()["params"]["value"].get<double>() - 141.0 / 182) < 1e-6);
    // ticks: the value snapped to them, the keys a tick at a time
    CHECK(Driven("winui_slider", { { "value", 0.5 }, { "ticks", 5 } }, 200, 32).click(80, 16)["params"]["value"] == 0.5);
    Driven ticks("winui_slider", { { "value", 0.5 }, { "ticks", 5 } }, 200, 32);
    CHECK(ticks.key(kRight)["params"]["value"] == 0.75);
    CHECK(ticks.got["method"] == "slider.slid");
    // the field: pressed, x from its text's start (11 in); its delete button, focused with text; its query button
    CHECK(Driven("winui_field", { { "id", "name" } }, 240, 32).click(41, 16)["params"]["x"] == 30);
    CHECK(Driven("winui_field", { { "id", "name" } }, 240, 32).click(41, 16)["method"] == "field");
    CHECK(Driven("winui_field", { { "id", "name" }, { "text", "Ada" }, { "focused", true } }, 240, 32).click(240 - 16, 16)["method"] == "field.clear");
    CHECK(Driven("winui_field", { { "id", "q" }, { "search", true } }, 240, 32).click(240 - 16, 16)["method"] == "field.search");
    CHECK(Driven("winui_field", { { "id", "q" }, { "search", true }, { "text", "x" }, { "focused", true } }, 240, 32).click(240 - 48, 16)["method"] == "field.clear");
    // the title bar's buttons, 46 each from its right: minimise, maximise, close; the rest of it the drag region
    CHECK(Driven("winui_titlebar", json::object(), 480, 32).click(480 - 23, 16)["method"] == "window.close");
    CHECK(Driven("winui_titlebar", json::object(), 480, 32).click(480 - 69, 16)["method"] == "window.maximise");
    CHECK(Driven("winui_titlebar", json::object(), 480, 32).click(480 - 115, 16)["method"] == "window.minimise");
    CHECK(Driven("winui_titlebar", json::object(), 480, 32).click(100, 16).is_null());
    CHECK(Driven("winui_titlebar", { { "buttons", { "close" } } }, 480, 32).click(480 - 69, 16).is_null());   // (a dialog's: close alone)
    Driven bar("winui_titlebar", json::object(), 480, 32);
    CHECK(bar.host.regionAt(100, 16) == "drag");
    CHECK(bar.host.regionAt(480 - 23, 16).empty());
    // a dialog the host lays out: no buttons of its own, Escape still its close
    const json hosted = { { "buttons", false }, { "panel", { { "x", 60 }, { "y", 30 }, { "w", 360 }, { "h", 200 } } } };
    CHECK(Driven("winui_dialog", hosted, 480, 260).click(140, 200).is_null());
    CHECK(Driven("winui_dialog", hosted, 480, 260).key(kEscape)["params"]["button"] == "close");
}

TEST_CASE("winui: the menu's geometry - Kit.h's layout is where the kit takes its clicks", "[winui]")
{
    // every row of the main panel and of an open submenu: its centre clicked picks that row's item (or nothing, for a
    // separator or a header)
    for (const json& state : { json{ { "items", iconMenu() }, { "width", 248 } }, json{ { "items", subMenu() }, { "width", 248 }, { "open", 0 } } }) {
        const auto panels = kit::winuiMenuLayout(state, 520);
        for (size_t p = 0; p < panels.size(); ++p)
            for (const kit::WinuiMenuRow& row : panels[p].rows) {
                const float x = row.r.x + row.r.w / 2, y = row.r.y + row.r.h / 2;
                INFO("panel " << p << ", row " << row.index);
                const json items = p ? state["items"][(size_t)state["open"].get<int>()]["items"] : state["items"];
                const json& it = items[(size_t)row.index];
                CHECK(kit::winuiMenuItemAt(state, 520, x, y) == (row.item ? std::pair{ (int)p, row.index } : std::pair{ -1, -1 }));
                Driven d("winui_menu", state, 520, 220);
                const json got = d.click(x, y);
                if (!row.item || it.value("disabled", false) || (!p && it.contains("items"))) continue;   // (a submenu's parent opens it)
                CHECK(got["params"]["index"] == row.index);
                CHECK(got["params"]["id"] == it["id"]);
                if (p) CHECK(got["params"]["parent"] == 0);
            }
    }
    // the box: the panel inset 16, 8 and the shadow's 24 under it - a header 28, two rows (one 33 with its key), a separator
    // 3, two more, the 3 of padding at each end
    CHECK(kit::winuiMenuBox(iconMenu(), 248).w == 280);
    CHECK(kit::winuiMenuBox(iconMenu(), 248).h == 8 + 3 + 28 + 33 + 32 + 3 + 32 + 32 + 3 + 24);
    CHECK(kit::winuiMenuItemAt(json{ { "items", iconMenu() }, { "width", 248 } }, 520, 4, 60) == std::pair{ -1, -1 });   // (left of the panel)
}

TEST_CASE("winui: a details view - its header sorts, its rows open and pick", "[winui]")
{
    const json header = { { "columns", columns() }, { "sort", "name" }, { "ascending", true } };
    const json sorted = Driven("winui_list_header", header, 520, 32).click(300, 16);
    CHECK(sorted["method"] == "list.sort");
    CHECK(sorted["params"]["key"] == "date");
    CHECK(sorted["params"]["ascending"] == true);
    CHECK(Driven("winui_list_header", header, 520, 32).click(100, 16)["params"]["ascending"] == false);   // (the sorted one: the other way)
    Driven keys("winui_list_header", header, 520, 32);   // (the keys from the sorted column: Right to Date, Enter sorts)
    keys.key(kRight);
    CHECK(keys.state()["hot"] == 1);
    CHECK(keys.key(kEnter)["params"]["key"] == "date");
    // a row: its chevron (12 in, a level's 16 in) opens it; elsewhere it is picked; Right / Left open and close it
    const json row = { { "id", "docs" }, { "columns", columns() }, { "cells", { { "name", "Docs" } } }, { "expandable", true }, { "depth", 1 } };
    const json opened = Driven("winui_list", row, 520, 32).click(12 - 4 + 16 + 10, 16);
    CHECK(opened["method"] == "list.expand");
    CHECK(opened["params"]["open"] == true);
    CHECK(Driven("winui_list", row, 520, 32).click(200, 16)["method"] == "list.pick");
    CHECK(Driven("winui_list", row, 520, 32).key(kRight)["params"]["open"] == true);
    CHECK(Driven("winui_list", row, 520, 32).key(kLeft).is_null());   // (closed already)
    CHECK(Driven("winui_list", row, 520, 32).key(kEnter)["method"] == "list.pick");
}

TEST_CASE("winui: the look's accent - its ink chosen for contrast (WCAG 2.2 AA)", "[winui]")
{
    // WinUI's own: white on #005fb8, black on #60cdff - a checked toggle's knob; a look's darker dark accent (Redmond's
    // #1c76cc): white, as on the light one
    const json knob = { { "checked", true }, { "label", "" } };
    auto knobAt = [&](bool dark, const char* accent) {
        json s = knob;
        s["dark"] = dark;
        if (*accent) s["accent"] = accent;
        return draw("winui_toggle", 154, 32, s, "_k").at(30, 16);
    };
    CHECK(rgbNear(knobAt(false, ""), 0xffffff));
    CHECK(rgbNear(knobAt(true, ""), 0x000000));
    CHECK(rgbNear(knobAt(true, "#1c76cc"), 0xffffff));
    const Shot b = draw("winui_button", 120, 40, { { "accent_kind", true }, { "label", "" }, { "dark", true }, { "accent", "#1c76cc" } }, "_ka");
    CHECK(rgbNear(b.at(60, 10), 0x1c76cc));   // (the accent from its props, not WinUI's #60cdff)
    // the text on each accent at least 4.5:1; the accent's pill on the pages at least 3:1 (a non-text indicator)
    for (const uint32_t accent : { 0x005fb8u, 0x1c76ccu }) CHECK(contrast(accent, 0xffffff) >= 4.5);
    CHECK(contrast(0x60cdff, 0x000000) >= 4.5);
    CHECK(contrast(0x1c76cc, 0x202020) >= 3);
    CHECK(contrast(0x005fb8, 0xf3f3f3) >= 3);
    // the field's selection: the accent, its text in the ink on it
    const Shot f = draw("winui_field", 240, 40, { { "text", "MMMMMM" }, { "caret", 0 }, { "anchor", 6 }, { "focused", true }, { "dark", true }, { "accent", "#1c76cc" } }, "_ks");
    size_t accent = 0, white = 0;
    for (unsigned x = 11; x < 60; ++x) accent += rgbNear(f.at(x, 11), 0x1c76cc, 8), white += rgbNear(f.at(x, 20), 0xffffff, 40);
    CHECK(accent > 40);
    CHECK(white > 0);
    // the caption's close button under the keyboard: the system's red, white on it (5.7:1)
    CHECK(rgbNear(draw("winui_titlebar", 480, 32, { { "focused", true }, { "hot", 2 }, { "force", "hover" } }, "_kc").at(480 - 6, 6), 0xc42b1c));
    CHECK(contrast(0xc42b1c, 0xffffff) >= 4.5);
}

TEST_CASE("winui: a long combo box text is cut short of its chevron", "[winui]")
{
    // (no ink in the 12 between the text's room and the chevron's 38: the text cut short of it)
    const Shot s = draw("winui_combo", 200, 40, { { "text", "A rather long choice that cannot fit at all" } }, "_e");
    size_t inked = 0;
    for (unsigned x = 200 - 50; x < 200 - 38; ++x)
        for (unsigned y = 12; y < 28; ++y) inked += !rgbNear(s.at(x, y), s.at(200 - 40, 6), 12);
    CHECK(inked == 0);
}

TEST_CASE("winui: controlled covers a typed value - the number box's commit keeps nothing the host owns", "[winui]")
{
    // (the value typed: clicked into, all selected, 7, Enter - told as number { value }; kept only when not controlled)
    for (const bool controlled : { true, false }) {
        Driven n("winui_number", { { "value", 5 }, { "controlled", controlled } }, 160, 32);
        n.host.mouseMove(30, 16);
        n.host.mouseDown(30, 16);
        n.host.mouseUp(30, 16);
        n.frame();
        n.host.key('A', false, true);
        n.host.character(L'7');
        n.host.key(0x0D, false, false);
        n.frame();
        INFO("controlled " << controlled);
        CHECK(n.got["method"] == "number");
        CHECK(n.got["params"]["value"] == 7);
        CHECK(n.state()["value"] == (controlled ? 5 : 7));
    }
}

TEST_CASE("winui: the column header's hot is the keyboard's - a click leaves no fill behind it", "[winui]")
{
    // clicked on Date modified, the pointer gone: drawn as a header sorted by date that was never clicked
    Driven clicked("winui_list_header", { { "columns", columns() }, { "sort", "name" }, { "ascending", true } }, 520, 32);
    CHECK(clicked.click(300, 16)["params"]["key"] == "date");
    clicked.host.mouseMove(300, 200);
    clicked.frame();
    Driven fresh("winui_list_header", { { "columns", columns() }, { "sort", "date" }, { "ascending", true } }, 520, 32);
    CHECK(changed(clicked.shot(), fresh.shot()) == 0);
    CHECK(clicked.state().value("hot", -1) == -1);
    // hot without the focus draws nothing; with it, the focus rect
    const Shot rest = Driven("winui_list_header", { { "columns", columns() }, { "hot", 1 } }, 520, 32).shot();
    CHECK(changed(rest, Driven("winui_list_header", { { "columns", columns() } }, 520, 32).shot()) == 0);
    CHECK(changed(rest, Driven("winui_list_header", { { "columns", columns() }, { "hot", 1 }, { "focused", true } }, 520, 32).shot()) > 0);
}

TEST_CASE("winui: the title bar reached by the keyboard - its first button current, its focus shown, Enter presses it", "[winui]")
{
    // (the host makes it a tab stop: its entry's focusable - here its definition's)
    auto bar = [](const json& state) {
        auto d = std::make_unique<Driven>("winui_titlebar", state, 480, 32);
        d->def["focusable"] = true;
        d->frame();   // (drawn so: the core's tab order is the last frame's)
        return d;
    };
    const Shot unfocused = bar(json::object())->shot();
    auto tabbed = bar(json::object());
    tabbed->host.key(kTab, false, false);
    tabbed->frame();
    CHECK(changed(unfocused, tabbed->shot()) > 0);   // (the focus rect on minimise as the focus lands)
    CHECK(bar(json::object())->key(kEnter)["method"] == "window.minimise");
    auto keyed = bar(json::object());
    keyed->key(kRight);
    CHECK(keyed->key(kEnter)["method"] == "window.maximise");
    CHECK(bar({ { "buttons", { "close" } } })->key(kEnter)["method"] == "window.close");
    // hot without the focus lights nothing (left over after the focus went)
    CHECK(changed(unfocused, bar({ { "hot", 2 } })->shot()) == 0);
    // what a host hit-tests: the buttons shown, the rest drag - a dialog's close alone, the 92 left of it drag
    CHECK(kit::winuiTitlebarPart(json::object(), 480, 480 - 23) == "close");
    CHECK(kit::winuiTitlebarPart(json::object(), 480, 480 - 69) == "maximise");
    CHECK(kit::winuiTitlebarPart(json::object(), 480, 480 - 115) == "minimise");
    CHECK(kit::winuiTitlebarPart(json::object(), 480, 100) == "drag");
    CHECK(kit::winuiTitlebarPart({ { "buttons", { "close" } } }, 480, 480 - 69) == "drag");
    CHECK(kit::winuiTitlebarPart({ { "buttons", { "close" } } }, 480, 480 - 23) == "close");
    CHECK(Driven("winui_titlebar", json::object(), 480, 32).host.regionAt(480 - 160, 16) == "drag");   // (its own region: the default three's)
}

TEST_CASE("winui: the info bar's informational severity in the look's accent", "[winui]")
{
    // (its icon's ring, left of its mark: the accent - WinUI's #005fb8 / the look's #1c76cc - not the fixed attention blue)
    CHECK(rgbNear(draw("winui_infobar", 480, 64, { { "severity", "info" } }, "_ia").at(19, 32), 0x005fb8, 24));
    CHECK(rgbNear(draw("winui_infobar", 480, 64, { { "severity", "info" }, { "dark", true }, { "accent", "#1c76cc" } }, "_ib").at(19, 32), 0x1c76cc, 24));
    CHECK(rgbNear(draw("winui_infobar", 480, 64, { { "severity", "error" } }, "_ic").at(19, 32), 0xc42b1c, 24));   // (the others their own)
}

TEST_CASE("winui: a narrow selector fits and can select its last item", "[winui]")
{
    const json items = json::array({ { { "label", "First option" } }, { { "label", "Second option" } }, { { "label", "Last option" } } });
    Driven selector("winui_selector", { { "items", items }, { "selected", 0 } }, 108, 40);
    CHECK(selector.click(103, 20)["params"]["index"] == 2);
}

// Opt-in capture target: the existing fixtures and shared shot path at native
// physical DPI. Hidden from the ordinary Catch2 suite; certification is Cortex's
// complete-matrix gate, not successful rendering alone.
TEST_CASE("winui: native fidelity matrix captures", "[.fidelity-render]")
{
    const char* selected = std::getenv("FIDELITY_COMPONENT");
    int index = 0;
    for (const auto& c : cases())
        for (bool dark : { false, true }) {
            const int current = index++;
            if (selected && std::string(selected) != c.name) continue;
            for (const char* state : { "rest", "hover", "pressed", "off", "focus" }) {
                json input = c.state;
                input["dark"] = dark;
                if (std::string(state) == "off") input["disabled"] = true;
                else if (std::string(state) == "focus") input["focused"] = true;
                else if (std::string(state) != "rest") input["force"] = state;
                const std::string tag = std::string(c.name) + "." + std::to_string(current) + (dark ? ".dark." : ".light.") + state;
                const Shot shot = draw(c.name, c.w, c.h, input, tag);
                REQUIRE(shot.ended);
                REQUIRE(shot.w == (unsigned)std::lround(c.w * shotScale()));
                REQUIRE(shot.h == (unsigned)std::lround(c.h * shotScale()));
                REQUIRE(shot.px.size() == (size_t)shot.w * shot.h);
            }
        }
}

// One explicit profile drives native and Ooidget captures, avoiding index-based
// mappings which silently lose checked, theme or DPI coordinates.
TEST_CASE("winui: scoped reconstruction captures", "[.fidelity-round3]")
{
    const char* matrix = std::getenv("FIDELITY_MATRIX");
    REQUIRE(matrix);
    std::ifstream file(matrix);
    REQUIRE(file.good());
    const json rows = json::parse(file);
    for (const auto& row : rows) {
        if (std::abs(row.at("scale").get<float>() - shotScale()) > 0.001f) continue;
        const std::string id = row.at("id");
        json input = row.at("input");
        input["_fidelityCoordinate"] = id;
        const Shot shot = draw(row.at("component"), row.at("w"), row.at("h"), input, id);
        INFO(id);
        REQUIRE(shot.ended);
        REQUIRE(shot.w == (unsigned)std::lround(row.at("w").get<unsigned>() * shotScale()));
        REQUIRE(shot.h == (unsigned)std::lround(row.at("h").get<unsigned>() * shotScale()));
    }
}

TEST_CASE("winui: menu item visual states distinguish pressed and disabled", "[winui]")
{
    const json items = json::array({ { { "label", "Open" }, { "id", "open" } } });
    const json hover = { { "items", items }, { "hot", 0 }, { "force", "hover" } };
    json pressed = hover, disabled = hover;
    pressed["force"] = "pressed";
    disabled["disabled"] = true;
    const Shot over = draw("winui_menu", 280, 80, hover, "_menuhover");
    CHECK(changed(over, draw("winui_menu", 280, 80, pressed, "_menupressed")) > 0);
    CHECK(changed(over, draw("winui_menu", 280, 80, disabled, "_menudisabled")) > 0);
}

// Source-derived Nucleus conformance checks stay under the opt-in fidelity
// label while the older look-local keyboard handlers are being replaced.
TEST_CASE("winui: native activation waits for key release", "[.fidelity-behavior]")
{
    for (const char* name : { "winui_button", "winui_check", "winui_toggle" }) {
        INFO(name);
        Driven control(name, json::object(), 160, 40);
        control.key(0x20);
        CHECK(control.got.is_null());
        control.got = nullptr;
        control.host.keyUp(0x20, false, false);
        control.frame();
        CHECK(control.got.is_object());
    }
}

TEST_CASE("winui: a two-state checkbox accepts native numpad set and clear", "[.fidelity-behavior]")
{
    Driven control("winui_check", json::object(), 160, 32);
    control.key(0x6B);
    CHECK(control.state()["checked"] == true);
    control.key(0x6D);
    CHECK(control.state()["checked"] == false);
}
