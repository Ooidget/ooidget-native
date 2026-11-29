// A part's context menu, as the window system's input reaches it: a secondary click on an item of the fixtures' list opens
// the menu the core draws, its keys pick an item and its pick is the item's command; Rename and F2 edit the title in
// place, the menu key opens the selected item's menu, a disabled item's title is not renamed; the confirmation is modal.
// A menu opened after the canvas last drawn on is gone measures without it. A headless window: nothing shown.
#include "App.h"
#include "Fixtures.h"
#include "ooidget_app.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

// (each command the window sent, as "method params")
void heard(void* ctx, const char* method, const char* params) { static_cast<std::vector<std::string>*>(ctx)->push_back(std::string(method) + " " + params); }

// a frame of the window's root, offscreen: laid out, so a press finds what is under it (twice, as a window's first frames).
void layOut(ooidget_ui::Canvas& canvas, OoWindow* window)
{
    const Rect a = window->area();
    for (int pass = 0; pass < 2; ++pass) {
        canvas.begin();
        window->host.draw(canvas, window->document.widget(), a, window->document.resolver());
        canvas.end();
    }
}

LPARAM at(OoWindow* window, float x, float y)
{
    const float s = GetDpiForWindow(window->hwnd) / 96.f;
    return MAKELPARAM((int)std::lround(x * s), (int)std::lround(y * s));
}
void click(OoWindow* window, float x, float y)
{
    for (const UINT m : { (UINT)WM_MOUSEMOVE, (UINT)WM_LBUTTONDOWN, (UINT)WM_LBUTTONUP }) SendMessageW(window->hwnd, m, 0, at(window, x, y));
}
void secondaryClick(OoWindow* window, float x, float y)
{
    SendMessageW(window->hwnd, WM_MOUSEMOVE, 0, at(window, x, y));
    SendMessageW(window->hwnd, WM_RBUTTONUP, 0, at(window, x, y));
}
void key(OoWindow* window, WPARAM vk) { SendMessageW(window->hwnd, WM_KEYDOWN, vk, 0); }
void type(OoWindow* window, const char* text)
{
    for (const char* c = text; *c; ++c) SendMessageW(window->hwnd, WM_CHAR, (WPARAM)*c, 0);
}

// the menu's item labels as shown, a separator "-"; empty while none is open
std::string menuLabels(OoWindow* window)
{
    const auto m = window->host.contextMenuShown();
    std::string labels;
    if (!m.is_object()) return labels;
    for (const auto& item : m["items"]) labels += (labels.empty() ? "" : "|") + (item.value("separator", false) ? std::string("-") : item.value("label", std::string()));
    return labels;
}

constexpr WPARAM kUp = 0x26, kDown = 0x28, kEnter = 0x0D, kEscape = 0x1B, kF2 = 0x71, kMenu = 0x5D;
constexpr const char* kMenuLabels = "Open|Rename…|-|Remove";
// (the first item's middle, in design units: the rows 52 down, padded 20, an item 148 x 60 - rows.json, item.json)
constexpr float kItemX = 20 + 74, kItemY = 52 + 20 + 30;
// (a point of the window with nothing on it, below the rows: a click there focuses the list, the selection kept)
constexpr float kBlankX = 400, kBlankY = 580;
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    const std::string bundle = fixtures::bundle(), sample = fixtures::state("list");
    OoWindow* window = oo_window_new_headless(app, 800, 600, bundle.c_str(), "list");
    check(window != nullptr, "a headless list");
    if (!window) return 1;
    check(oo_window_set_state(window, sample.c_str()), "the list's state");
    std::vector<std::string> commands;
    oo_window_on_command(window, heard, &commands);
    {   // (laid out on a canvas that is gone before the click: the host measures the menu's labels without it)
        ooidget_ui::Canvas gone;
        app->prepare(gone);
        check(gone.initialiseOffscreen(800, 600, 96), "an offscreen canvas");
        layOut(gone, window);
    }
    secondaryClick(window, kItemX, kItemY);
    check(menuLabels(window) == kMenuLabels, "a menu opened after the canvas drawn on went");
    key(window, kEscape);
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    check(canvas.initialiseOffscreen(800, 600, 96), "an offscreen canvas");
    layOut(canvas, window);

    // the item's menu, drawn; its last entry (Up from none) Remove
    secondaryClick(window, kItemX, kItemY);
    check(menuLabels(window) == kMenuLabels, "an item's secondary click: its menu drawn");
    check(commands.empty(), "no $menu for the app to show");
    key(window, kUp);
    key(window, kEnter);
    check(menuLabels(window).empty(), "a pick closes the menu");
    check(commands.size() == 1 && commands.back() == R"(trash {"id":"a1"})", "Remove: trash, the item's id");
    secondaryClick(window, kItemX, kItemY);
    key(window, kEscape);
    check(menuLabels(window).empty() && commands.size() == 1, "Escape closes the menu, nothing sent");

    // Rename…: the title edited in place, Return renames
    secondaryClick(window, kItemX, kItemY);
    key(window, kDown);
    key(window, kDown);
    key(window, kEnter);
    check(window->host.editing(), "Rename…: the item's title field edited");
    type(window, "Salt");
    key(window, kEnter);
    check(!window->host.editing() && commands.back() == R"(rename {"id":"a1","title":"Salt"})", "Return: rename, the new title");

    // the keys on the selected item: F2 renames, the menu key opens its menu
    click(window, kBlankX, kBlankY);
    key(window, kF2);
    check(window->host.editing(), "F2: the selected item's title edited");
    key(window, kEscape);
    check(!window->host.editing() && commands.back().rfind("rename", 0) == 0 && commands.size() == 2, "Escape gives the rename up");
    key(window, kMenu);
    check(menuLabels(window) == kMenuLabels, "the menu key: the selected item's menu");
    key(window, kEscape);

    // a disabled item: its own menu, no rename
    check(oo_window_set_state(window, R"({"items":[{"id":"t1","title":"Gone","disabled":true}]})"), "a disabled item");
    layOut(canvas, window);
    secondaryClick(window, kItemX, kItemY);
    check(menuLabels(window) == "Restore|-|Delete…", "a disabled item's menu: Restore, Delete…");
    key(window, kUp);
    key(window, kEnter);
    check(commands.back() == R"(delete {"id":"t1"})", "Delete…: delete, which the app confirms");
    click(window, kBlankX, kBlankY);
    layOut(canvas, window);   // (the frame a window draws after the click: its parts see the selection)
    check(std::string(oo_window_state(window)).find(R"("selected":"t1")") != std::string::npos, "the disabled item selected");
    check(window->host.focusState().set, "the list focused");
    key(window, kF2);
    check(!window->host.editing(), "F2 on a selected disabled item: no rename");

    // the confirmation: over the window, it takes the keys
    check(oo_window_set_state(window, R"({"question":"Delete “Gone”?"})"), "a confirmation");
    layOut(canvas, window);
    key(window, kEscape);
    check(commands.back() == "cancel {}", "Escape: cancel");
    key(window, kEnter);
    check(commands.back() == "confirm {}", "Return: confirm");
    const size_t heard = commands.size();
    key(window, 0x08);   // (Backspace: the list's own key, were the keys not the confirmation's)
    key(window, kF2);
    secondaryClick(window, kItemX, kItemY);
    check(commands.size() == heard && menuLabels(window).empty() && !window->host.editing(), "the confirmation is modal: keys and clicks stop at it");

    oo_window_close(window);
    oo_app_free(app);
    if (!failures) std::printf("menu: all passed (%zu commands)\n", commands.size());
    return failures ? 1 : 0;
}
