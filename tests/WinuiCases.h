#pragma once
// The WinUI kit's cases a host drives - its field, the menu's icons and headers, a details view (rows and header), the title
// bar, a group card, a dialog the host lays out, combo elision, slider ticks, a look's accent (#1c76cc) - shared by
// Winui_test (each state, light and dark: its shots) and Golden_test (their hashes, light and dark, 1x and 2x).
#include <nlohmann/json.hpp>
#include <vector>

struct Case {
    const char* name;
    unsigned w, h;
    nlohmann::json state;
};
// a menu with a header, icons, a swatch and a check - Files' context menu's kinds of row
inline nlohmann::json iconMenu()
{
    return nlohmann::json::array({ { { "header", "Open with" } },
                                   { { "id", "open" }, { "label", "Open" }, { "icon", "search" }, { "key", "Enter" } },
                                   { { "id", "new" }, { "label", "New" }, { "icon", "add" } },
                                   { { "separator", true } },
                                   { { "id", "blue" }, { "label", "Blue" }, { "swatch", "#1c76cc" } },
                                   { { "id", "wrap" }, { "label", "Word wrap" }, { "checked", true } } });
}
// a details view's columns: name, date, size (end-aligned)
inline nlohmann::json columns()
{
    return nlohmann::json::array({ { { "key", "name" }, { "label", "Name" }, { "x", 0 }, { "w", 260 } },
                                   { { "key", "date" }, { "label", "Date modified" }, { "x", 260 }, { "w", 160 } },
                                   { { "key", "size" }, { "label", "Size" }, { "x", 420 }, { "w", 100 }, { "align", "end" } } });
}
// the cases themselves
inline const std::vector<Case>& hostCases()
{
    using json = nlohmann::json;
    static const std::vector<Case> c = {
        { "winui_field", 240, 40, json::object() },
        { "winui_field", 240, 40, { { "text", "Hello world" }, { "caret", 5 }, { "anchor", 5 }, { "focused", true } } },
        { "winui_field", 240, 40, { { "text", "Hello world" }, { "caret", 0 }, { "anchor", 5 }, { "focused", true }, { "search", true } } },
        { "winui_field", 240, 40, { { "text", "secret" }, { "secure", true } } },
        { "winui_combo", 200, 40, { { "text", "A rather long choice that cannot fit" } } },
        { "winui_slider", 200, 40, { { "value", 0.5 }, { "ticks", 5 } } },
        { "winui_menu", 280, 220, { { "items", iconMenu() } } },
        { "winui_list_header", 520, 32, json::object() },
        { "winui_list",
          520,
          32,
          { { "columns", columns() },
            { "cells", { { "name", "Documents" }, { "date", "19/11/2026 06:00" }, { "size", "" } } },
            { "icon", "settings" },
            { "expandable", true },
            { "selected", true } } },
        { "winui_list", 520, 32, { { "columns", columns() }, { "cells", { { "name", "A file with a long name that is elided" }, { "date", "Yesterday" }, { "size", "12 KB" } } }, { "depth", 1 } } },
        { "winui_titlebar", 480, 32, { { "title", "Files" }, { "icon", "settings" }, { "focused", true }, { "hot", 2 } } },
        { "winui_titlebar", 480, 32, { { "title", "Files" }, { "zoomed", true }, { "active", false } } },
        { "winui_titlebar", 480, 32, { { "title", "Dialog" }, { "buttons", { "close" } } } },
        { "winui_list_header", 520, 32, { { "columns", columns() }, { "sort", "size" }, { "ascending", false } } },
        { "winui_card", 560, 200, { { "header", "" }, { "title", "Network" }, { "footer", "Wi-Fi joins the networks it knows." }, { "dividers", { 52 } } } },
        { "winui_dialog",
          480,
          260,
          { { "title", "Delete?" },
            { "lines", { "It goes to the Recycle Bin.", "You can restore it." } },
            { "buttons", false },
            { "panel", { { "x", 60 }, { "y", 30 }, { "w", 360 }, { "h", 200 } } } } },
        // the look's accent (Redmond's dark #1c76cc): white ink on it
        { "winui_button", 120, 40, { { "label", "Accent" }, { "accent_kind", true }, { "accent", "#1c76cc" } } },
        { "winui_toggle", 154, 32, { { "checked", true }, { "label", "On" }, { "accent", "#1c76cc" } } },
        { "winui_check", 160, 32, { { "checked", true }, { "accent", "#1c76cc" } } },
        { "winui_radio", 160, 32, { { "checked", true }, { "accent", "#1c76cc" } } },
        { "winui_infobar", 480, 64, { { "title", "Note" }, { "message", "In the accent." }, { "severity", "info" }, { "accent", "#1c76cc" } } },
    };
    return c;
}
