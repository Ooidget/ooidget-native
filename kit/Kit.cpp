#include "Kit.h"
#include "Chrome.h"
#include "TilePicker.h"
#include <algorithm>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif !defined(__APPLE__)
#include "win32ui_wayland.h"   // (full screen: the compositor's)
#endif

namespace ooidget_ui::kit {

const json& bundle()
{
    static const json b = [] {
        static const char* parts[] = {
#include "KitBundle.inc"
        };
        std::string text;
        for (const char* p : parts) text += p;
        json k = json::parse(text);
        for (auto& [name, c] : winui()["components"].items()) k["components"][name] = c;   // (one resolver: chrome, WinUI and macOS)
        for (auto& [name, c] : macos()["components"].items()) k["components"][name] = c;
        return k;
    }();
    return b;
}

const json& winui()
{
    static const json b = [] {
        static const char* parts[] = {
#include "WinuiBundle.inc"
        };
        std::string text;
        for (const char* p : parts) text += p;
        return json::parse(text);
    }();
    return b;
}

const json& macos()
{
    static const json b = [] {
        static const char* parts[] = {
#include "MacosBundle.inc"
        };
        std::string text;
        for (const char* p : parts) text += p;
        return json::parse(text);
    }();
    return b;
}

const json* widget(const std::string& name)
{
    const json& cs = bundle()["components"];
    const auto it = cs.find(name);
    return it != cs.end() && it->contains("widget") ? &(*it)["widget"] : nullptr;
}

OoidgetHost::Resolve resolver(const json* app)
{
    return [app](const std::string& name) -> const json* {
        if (app)
            if (const auto it = app->find(name); it != app->end() && it->contains("widget")) return &(*it)["widget"];
        return widget(name);
    };
}

int hitTest(const OoidgetHost& host, float x, float y, float width, float height, bool maximised)
{
    const std::string region = host.regionAt(x, y);
    return chrome::hitTest(x, y, width, height, maximised, region == "drag");
}

WindowCommand windowCommand(const json& cmd)
{
    const std::string m = cmd.value("method", std::string());
    if (m == "window.minimise") return WindowCommand::Minimise;
    if (m == "window.maximise") return WindowCommand::Maximise;
    if (m == "window.close") return WindowCommand::Close;
    if (m == "window.tile") return WindowCommand::Tile;
    return WindowCommand::None;
}

bool fullScreenAsked(const json& cmd) { return windowCommand(cmd) == WindowCommand::Maximise && cmd.value("params", json::object()).value("fullScreen", false); }

namespace {
// The green button on Wayland: into full screen and out (with ⌥ held, outside full screen: false - zoomed instead);
// elsewhere false (Windows' maximise; macOS's own windows)
bool toggleFullScreen(HWND w)
{
#if defined(_WIN32) || defined(__APPLE__)
    (void)w;
    return false;
#else
    const bool on = win32ui::windowState(w).fullscreen;
    if (!on && GetKeyState(VK_MENU) < 0) return false;
    win32ui::setFullScreen(w, !on);
    return true;
#endif
}
}

#ifdef _WIN32
namespace {
constexpr const wchar_t* tileRestoreProps[] = { L"Ooidget.Restore.Left", L"Ooidget.Restore.Top", L"Ooidget.Restore.Right", L"Ooidget.Restore.Bottom" };
constexpr const wchar_t* tilePlacedProps[] = { L"Ooidget.Placed.Left", L"Ooidget.Placed.Top", L"Ooidget.Placed.Right", L"Ooidget.Placed.Bottom" };
constexpr auto tileRestoreMarker = L"Ooidget.Tile.Restore";

RECT readTileFrame(HWND w, const wchar_t* const (&props)[4])
{
    return readTileFrameProperties<RECT>([&](unsigned i) { return (LONG)(INT_PTR)GetPropW(w, props[i]); });
}

void saveTileFrame(HWND w, const RECT& frame, const wchar_t* const (&props)[4])
{
    writeTileFrameProperties(frame, [&](unsigned i, LONG coordinate) {
        RemovePropW(w, props[i]);
        if (coordinate) SetPropW(w, props[i], (HANDLE)(INT_PTR)coordinate);
    });
}

std::optional<RECT> windowFrame(HWND w)
{
    RECT frame{};
    if (GetWindowRect(w, &frame)) return frame;
    return {};
}

std::optional<TileFrames<RECT>> loadTileFrames(HWND w, const RECT& frame)
{
    if (!GetPropW(w, tileRestoreMarker)) return {};
    return tileFramesAt(std::optional{ TileFrames<RECT>{ readTileFrame(w, tileRestoreProps), readTileFrame(w, tilePlacedProps) } }, frame);
}

void storeTileFrames(HWND w, const std::optional<TileFrames<RECT>>& frames)
{
    if (!frames) {
        RemovePropW(w, tileRestoreMarker);
        return;
    }
    saveTileFrame(w, frames->previous, tileRestoreProps);
    saveTileFrame(w, frames->placed, tilePlacedProps);
    SetPropW(w, tileRestoreMarker, (HANDLE)1);
}

std::optional<unsigned> trackTileMenu(HWND w, const RECT& anchor, bool canRestore)
{
    HMENU menu = CreatePopupMenu();
    if (!menu) return {};
    for (const auto& item : tileMenuItems(canRestore)) AppendMenuW(menu, MF_STRING | (item.enabled ? 0 : MF_GRAYED), item.choice, item.label);
    const auto choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN, anchor.right, anchor.top, 0, w, nullptr);
    DestroyMenu(menu);
    return choice;
}

bool placeWindowsTile(HWND w, RECT work, unsigned choice, RECT frame, std::optional<TileFrames<RECT>> saved)
{
    if (!choice) return true;
    if (IsZoomed(w)) {
        ShowWindow(w, SW_RESTORE);
        frame = windowFrame(w).value_or(frame);
    }
    const auto move = [w](const RECT& box) { return SetWindowPos(w, nullptr, box.left, box.top, box.right - box.left, box.bottom - box.top, SWP_NOZORDER) != FALSE; };
    return placeTile(work, choice, frame, saved, [w] { return windowFrame(w); }, move, [w](const auto& frames) { storeTileFrames(w, frames); });
}

bool showHostTilePicker(HWND w)
{
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    const auto frame = windowFrame(w);
    if (!frame || !GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
    const auto saved = loadTileFrames(w, *frame);
    const auto choice = trackTileMenu(w, *frame, saved.has_value() || IsZoomed(w));
    return choice && placeWindowsTile(w, monitor.rcWork, *choice, *frame, saved);
}

}
#endif

bool apply(void* hwnd, const json& cmd)
{
    const HWND w = (HWND)hwnd;
    switch (windowCommand(cmd)) {
    case WindowCommand::Tile:
#if defined(__linux__)
        win32ui::showWindowMenu(w, cmd.value("params", json::object()).value("keyboard", false));
        return true;
#else
        return showHostTilePicker(w);
#endif
    case WindowCommand::Minimise: ShowWindow(w, SW_MINIMIZE); return true;
    case WindowCommand::Maximise:
        if (fullScreenAsked(cmd) && toggleFullScreen(w)) return true;
        ShowWindow(w, IsZoomed(w) ? SW_RESTORE : SW_MAXIMIZE);
        return true;
    case WindowCommand::Close: PostMessageW(w, WM_CLOSE, 0, 0); return true;
    default: return false;
    }
}

Rect menuBox(float x, float y, float width, const json& items)
{
    float h = 2 * 7;
    for (const auto& m : items) h += m.value("separator", false) ? 11.f : 22.f;
    return { x - 16, y - 16, width + 32, h + 32 };
}

namespace {
const json& winuiMenuMeasures() { return winui()["tokens"]["measures"]["menu"]; }
float winuiMenuNumber(const json& M, const char* k) { return M[k].get<float>(); }
// (a panel's rows from y: each item's height - a separator's, a header's, an item with an accelerator's, else a row's)
WinuiMenuPanel winuiMenuPanel(const json& items, float x, float y, float w, const json& M)
{
    WinuiMenuPanel p{ { x, y, w, 0 }, {} };
    float at = y + winuiMenuNumber(M, "pad");
    for (int i = 0; i < (int)items.size(); ++i) {
        const json& it = items[(size_t)i];
        const bool separator = it.value("separator", false), header = it.contains("header") && !it["header"].is_null();
        const float h = winuiMenuNumber(M, separator ? "separator" : header ? "header" : it.contains("key") && !it["key"].is_null() && it["key"] != "" ? "rowKey" : "row");
        p.rows.push_back({ i, { x, at, w, h }, !separator && !header });
        at += h;
    }
    p.r.h = at - y + winuiMenuNumber(M, "pad");
    return p;
}
}

std::vector<WinuiMenuPanel> winuiMenuLayout(const json& s, float boxWidth)
{
    const json& M = winuiMenuMeasures();
    const float ix = M["inset"][0].get<float>(), iy = M["inset"][1].get<float>();
    const float width = s.value("width", 0.f) > 0 ? s.value("width", 0.f) : boxWidth - 2 * ix;
    const json items = s.value("items", json::array());
    std::vector<WinuiMenuPanel> out{ winuiMenuPanel(items, ix, iy, width, M) };
    const int open = s.value("open", -1);
    if (open >= 0 && open < (int)items.size() && items[(size_t)open].contains("items") &&
        items[(size_t)open]["items"].is_array()) {   // (its submenu: 4 over the main panel's edge, its first row level with its parent)
        const float sub = s.value("subWidth", 0.f) > 0 ? s.value("subWidth", 0.f) : width;
        out.push_back(winuiMenuPanel(items[(size_t)open]["items"], ix + width - winuiMenuNumber(M, "subOverlap"), out[0].rows[(size_t)open].r.y - winuiMenuNumber(M, "pad"), sub, M));
    }
    return out;
}

std::pair<int, int> winuiMenuItemAt(const json& state, float boxWidth, float x, float y)
{
    const auto panels = winuiMenuLayout(state, boxWidth);
    for (int p = (int)panels.size() - 1; p >= 0; --p) {   // (the submenu over the main panel, as the kit's click takes it)
        const Rect& r = panels[(size_t)p].r;
        if (x < r.x || x >= r.x + r.w) continue;
        for (const WinuiMenuRow& row : panels[(size_t)p].rows)
            if (y >= row.r.y && y < row.r.y + row.r.h) return row.item ? std::pair{ p, row.index } : std::pair{ -1, -1 };
    }
    return { -1, -1 };
}

std::string winuiTitlebarPart(const json& state, float width, float x)
{
    const json names = state.contains("buttons") && state["buttons"].is_array() ? state["buttons"] : json::array({ "minimise", "maximise", "close" });
    const float w = winui()["tokens"]["measures"]["caption"][0].get<float>(), left = width - w * (float)names.size();
    if (x < left || x >= width) return "drag";
    const size_t i = std::min(names.size() - 1, (size_t)((x - left) / w));
    return names[i].get<std::string>();
}

Rect winuiMenuBox(const json& items, float width)
{
    const json& M = winuiMenuMeasures();
    const float ix = M["inset"][0].get<float>(), iy = M["inset"][1].get<float>();
    const WinuiMenuPanel p = winuiMenuPanel(items, ix, iy, width, M);
    return { 0, 0, width + 2 * ix, iy + p.r.h + winuiMenuNumber(M, "shadow") };
}
}
