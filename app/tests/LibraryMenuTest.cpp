// The library's book menu, as the window system's input reaches it: a secondary click on a card of the grid and on a row
// of the list opens the menu the core draws (Open, Rename…, Export as EPUB…, Move to Trash; a trashed book's Restore and
// Delete Permanently…), its keys pick an item and its pick is the book's command; Rename and F2 edit the title in place,
// the menu key opens the selected book's menu, a trashed book's title is not renamed; the confirmation is modal. A menu
// opened after the canvas last drawn on is gone measures without it. A headless window: nothing shown.
#include "App.h"
#include "ooidget_app.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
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

std::string readText(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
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
constexpr const char* kBookMenu = "Open|Rename…|Export as EPUB…|-|Move to Trash";
// (where the first book is, in design units: the grid's first card's cover - the sidebar 220 wide, the toolbar 52 high,
//  the grid's padding 36 and 28 - and the list's first row - its header 30, the rows' padding 4, a row 52 high)
constexpr float kCardX = 220 + 36 + 74, kCardY = 52 + 28 + 100, kRowX = 220 + 400, kRowY = 52 + 30 + 4 + 26;
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    const std::string bundle = readText(OOIDGET_APP_BUNDLE), sample = readText(OOIDGET_APP_SAMPLE);
    OoWindow* window = oo_window_new_headless(app, 1180, 780, bundle.c_str(), "library");
    check(window != nullptr, "a headless library");
    if (!window) return 1;
    check(oo_window_set_state(window, sample.c_str()), "the library's sample state");
    std::vector<std::string> commands;
    oo_window_on_command(window, heard, &commands);
    {   // (laid out on a canvas that is gone before the click: the host measures the menu's labels without it)
        ooidget_ui::Canvas gone;
        app->prepare(gone);
        check(gone.initialiseOffscreen(1180, 780, 96), "an offscreen canvas");
        layOut(gone, window);
    }
    secondaryClick(window, kCardX, kCardY);
    check(menuLabels(window) == kBookMenu, "a menu opened after the canvas drawn on went");
    key(window, kEscape);
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    check(canvas.initialiseOffscreen(1180, 780, 96), "an offscreen canvas");
    layOut(canvas, window);

    // the grid: the card's menu, drawn; its last item (Up from none) Move to Trash
    secondaryClick(window, kCardX, kCardY);
    check(menuLabels(window) == kBookMenu, "a card's secondary click: the book's menu drawn");
    check(commands.empty(), "no $menu for the app to show");
    key(window, kUp);
    key(window, kEnter);
    check(menuLabels(window).empty(), "a pick closes the menu");
    check(commands.size() == 1 && commands.back() == R"(trash {"id":"0d7c3d6e-salt"})", "Move to Trash: trash, the card's book");
    secondaryClick(window, kCardX, kCardY);
    key(window, kEscape);
    check(menuLabels(window).empty() && commands.size() == 1, "Escape closes the menu, nothing sent");

    // Rename…: the title edited in place, Return renames
    secondaryClick(window, kCardX, kCardY);
    key(window, kDown);
    key(window, kDown);
    key(window, kEnter);
    check(window->host.editing(), "Rename…: the card's title field edited");
    type(window, "Salt");
    key(window, kEnter);
    check(!window->host.editing() && commands.back() == R"(rename {"id":"0d7c3d6e-salt","title":"Salt"})", "Return: rename, the new title");

    // the keys on the selected book: F2 renames, the menu key opens its menu
    click(window, 700, 766);   // (the status line: the library focused, the selection kept)
    key(window, kF2);
    check(window->host.editing(), "F2: the selected book's title edited");
    key(window, kEscape);
    check(!window->host.editing() && commands.back().rfind("rename", 0) == 0 && commands.size() == 2, "Escape gives the rename up");
    key(window, kMenu);
    check(menuLabels(window) == kBookMenu, "the menu key: the selected book's menu");
    key(window, kEscape);

    // the list: a row's menu, the same
    check(oo_window_set_state(window, R"({"view":"list"})"), "the list");
    layOut(canvas, window);
    secondaryClick(window, kRowX, kRowY);
    check(menuLabels(window) == kBookMenu, "a row's secondary click: the book's menu drawn");
    key(window, kUp);
    key(window, kEnter);
    check(commands.back() == R"(trash {"id":"0d7c3d6e-salt"})", "a row's Move to Trash: trash, its book");

    // the Trash: a trashed book's menu
    check(oo_window_set_state(window, R"({"view":"grid","source":"trash","books":[{"id":"t1","title":"Gone","trashed":true}]})"), "the Trash");
    layOut(canvas, window);
    secondaryClick(window, kCardX, kCardY);
    check(menuLabels(window) == "Restore|-|Delete Permanently…", "a trashed book's menu: Restore, Delete Permanently…");
    key(window, kUp);
    key(window, kEnter);
    check(commands.back() == R"(delete {"id":"t1"})", "Delete Permanently…: delete, which the app confirms");
    click(window, 700, 766);
    layOut(canvas, window);   // (the frame a window draws after the click: its parts see the selection)
    check(std::string(oo_window_state(window)).find(R"("selected":"t1")") != std::string::npos, "the trashed book selected");
    check(window->host.focusState().set, "the library focused");
    key(window, kF2);
    check(!window->host.editing(), "F2 on a selected trashed book: no rename");

    // the confirmation: over the window, it takes the keys
    check(oo_window_set_state(window, R"({"confirmTitle":"Delete “Gone” permanently?","confirmMessage":"This can’t be undone.","confirmAction":"Delete"})"), "a confirmation");
    layOut(canvas, window);
    key(window, kEscape);
    check(commands.back() == "cancel {}", "Escape: cancel");
    key(window, kEnter);
    check(commands.back() == "confirm {}", "Return: confirm");
    const size_t heard = commands.size();
    key(window, 0x08);   // (Backspace: the library's Move to Trash, were the keys not the confirmation's)
    key(window, kF2);
    secondaryClick(window, kCardX, kCardY);
    check(commands.size() == heard && menuLabels(window).empty() && !window->host.editing(), "the confirmation is modal: keys and clicks stop at it");

    oo_window_close(window);
    oo_app_free(app);
    if (!failures) std::printf("library menu: all passed (%zu commands)\n", commands.size());
    return failures ? 1 : 0;
}
