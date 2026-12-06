// ooidget_ui::kit - the window chrome, toolbars and buttons as Ooidget components (kit/build.mjs: chrome.kit.json), drawn
// by OoidgetHost here and by the web runtime (ooidget-web) on the web - one definition, the same pixels. Chrome.h / Widgets.h
// draw the same immediate-mode; this is them as data an app composes.
//
//   chrome_window   a frameless window's body and raised right edge (its children: the rest)
//   chrome_header   the header, 48 high, with the caption buttons (minimise, maximise / restore, close) at its right
//   chrome_separator, chrome_hatch   a toolbar's group dots and its hatched spacer (it drags the window)
//   kit_button      a flat button (raised face under the pointer), a dialog's, a primary one: an icon or a label
//   kit_stepper     < name >
//   kit_menu        a drop-down's column of items
//   chrome_status   the status bar, its CPU chip, the window's foot edge and resize grip
//
// What the host does is generic: regions named "drag" move the window (hitTest), the caption buttons send
// window.minimise / window.maximise / window.close (apply), a button its "button" { cmd }, the menu menu.pick { id }.
#pragma once
#include "OoidgetHost.h"
#include <nlohmann/json.hpp>
#include <string>
#include <utility>
#include <vector>

namespace ooidget_ui::kit {
using json = nlohmann::json;

const json& bundle();   // { name, components: { name: { about, widget } } } - chrome and WinUI
// the WinUI 3 controls alone (kit/winui.mjs: winui.kit.json, kit/README.md's table): winui_button, _toggle, _check, _radio,
// _slider, _textbox, _field, _number, _combo, _combo_list, _menu, _nav, _selector, _list, _list_header, _scroll, _tooltip,
// _dialog, _card, _card_button, _expander, _infobar, _progress_bar, _progress_ring, _titlebar, _window - state dark,
// disabled, focused, force ('hover' | 'pressed'), accent, controlled
const json& winui();
// the macOS controls alone (kit/macos.mjs: macos.kit.json): macos_button, _check, _radio, _switch - AppKit's, measured against it
const json& macos();
const json* widget(const std::string& name);   // a kit component's "widget" (null: no such one)
// a host's Resolve: the app's own components first ({ name: { widget } } - its bundle's "components"), then the kit's
OoidgetHost::Resolve resolver(const json* appComponents = nullptr);

// what a frameless window is at a point - Win32's hit codes (HTCAPTION, HTLEFT...): its edges and the grip resize it
// (not maximised), a "drag" region under the point moves it, the rest is the client's
int hitTest(const OoidgetHost& host, float x, float y, float width, float height, bool maximised);

enum class WindowCommand { None, Minimise, Maximise, Close, Tile };
WindowCommand windowCommand(const json& cmd);   // (a host's onCommand: window.* - else None, the app's)
// (a window.* command done to the window - true when it was one; window.maximise { fullScreen: true }, the macOS looks'
// green button, takes it into full screen and out where the compositor has full screen - Wayland's - ⌥ held, zoomed)
bool apply(void* hwnd, const json& cmd);
bool fullScreenAsked(const json& cmd);   // (window.maximise from the green button: { fullScreen: true })

// the box a kit_menu takes for these items, its panel `width` wide (its shadow's room around it)
Rect menuBox(float x, float y, float width, const json& items);

// A winui_menu's layout for its state (items, open, width, subWidth) in a box boxWidth wide, in the box's coordinates - as
// kit/winui.mjs lays it out, from the bundle's tokens.measures.menu: its panels (the main one; an open submenu's beside it),
// each its rows. A host places the menu with it and hit-tests it (a menu bar's, a pop-up's: the chosen row over its button).
struct WinuiMenuRow {
    int index;   // (the item's index in its panel's items)
    Rect r;
    bool item;   // (one that can be taken: not a separator or a header)
};
struct WinuiMenuPanel {
    Rect r;
    std::vector<WinuiMenuRow> rows;
};
std::vector<WinuiMenuPanel> winuiMenuLayout(const json& state, float boxWidth);
// the item at x, y in the box: { its panel (0 the main one, 1 the submenu), its index } - { -1, -1 }: none there
std::pair<int, int> winuiMenuItemAt(const json& state, float boxWidth, float x, float y);
// the box a winui_menu needs, its main panel `width` wide: the panel, its inset at the left, top and right, the shadow's
// room under it
Rect winuiMenuBox(const json& items, float width);
// what a winui_titlebar width wide is at x, for its state's buttons (the default three when it has none): "minimise",
// "maximise", "close" - each tokens.measures.caption wide from its right - else "drag". Its own region drag is fixed (a
// component's regions are), right for the default three; a host whose bar has other buttons hit-tests with this
std::string winuiTitlebarPart(const json& state, float width, float x);
}
