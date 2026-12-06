// The keyboard focus an app moves and reads - oo_window_focus by id, path or null, oo_window_focused, oo_window_on_focus,
// into a nested document's slot too - and the keys of a multi-line input the app takes over (oo_window_on_edit_key,
// oo_window_edit_state: Tab indents, Shift+Tab outdents, Enter keeps the indent; offsets in UTF-16 units). Headless windows,
// frames drawn offscreen: nothing shown.
#include "Headless.h"
#include <nlohmann/json.hpp>
#include <functional>
#include <string>
#include <vector>

using namespace headless;
using nlohmann::json;

namespace {
// a form of two buttons, a name field, a hidden button and a code editor - each an entry with an id of its own - and a
// slot of a nested document beside them
json bundleWith(const std::string& fixtures)
{
    json bundle = json::parse(fixtures);
    bundle["components"]["editor"] = json::parse(R"J({ "widget": { "size": [380, 80], "state": { "text": "" }, "focusable": true, "role": "textbox",
        "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#fbf8f1" }] },
                   { "text": "s.text", "size": 14, "color": "#1d1d1f", "align": "left", "valign": "top", "box": [4, 4, 372, 72],
                     "input": { "text": true, "live": true, "multiline": true, "value": "s.text", "commit": "v !== s.text ? { text: v } : undefined", "caret": "#1d1d1f" } }] } })J");
    bundle["components"]["shell"] =
        json::parse(R"J({ "widget": { "size": [400, 300], "minSize": [400, 300], "state": { "hideBeta": false }, "layers": [{ "slot": "stage", "box": [250, 10, 140, 100] }],
        "children": [{ "use": "button", "id": "alpha", "frame": { "l": 10, "t": 10, "w": 104, "h": 28 } },
                     { "use": "button", "id": "beta", "when": "!s.hideBeta", "frame": { "l": 10, "t": 50, "w": 104, "h": 28 } },
                     { "use": "field", "id": "name", "frame": { "l": 10, "t": 90, "w": 200, "h": 28 } },
                     { "use": "button", "id": "ghost", "when": "false", "frame": { "l": 10, "t": 130, "w": 104, "h": 28 } },
                     { "use": "editor", "id": "code", "frame": { "l": 10, "t": 130, "w": 380, "h": 80 } }] } })J");
    bundle["components"]["panel"] = json::parse(R"J({ "widget": { "size": [140, 100], "minSize": [140, 100],
        "children": [{ "use": "button", "id": "inner", "frame": { "l": 10, "t": 10, "w": 104, "h": 28 } },
                     { "use": "field", "id": "label", "frame": { "l": 10, "t": 50, "w": 120, "h": 28 } }] } })J");
    return bundle;
}

struct Heard {
    std::vector<json> focus;
    std::vector<json> keys;   // (the edit's keys offered)
    std::string answer;
    json reply = nullptr;   // (what the app answers to a key: a function of the event, set by each test)
    std::function<json(const json&)> decide;
};
void onFocus(void* ctx, const char* now) { static_cast<Heard*>(ctx)->focus.push_back(json::parse(now)); }
const char* onEditKey(void* ctx, const char* event)
{
    auto& heard = *static_cast<Heard*>(ctx);
    const json e = json::parse(event);
    heard.keys.push_back(e);
    const json answer = heard.decide ? heard.decide(e) : json("default");
    heard.answer = answer.is_null() ? std::string() : answer.dump();
    return answer.is_null() ? nullptr : heard.answer.c_str();
}

json focused(OoWindow* window) { return json::parse(oo_window_focused(window)); }
std::string idOf(OoWindow* window) { return focused(window).value("id", std::string()); }
bool focusOn(OoWindow* window, const json& target) { return oo_window_focus(window, target.dump().c_str()) == 1; }

struct Form {
    OoApp* app;
    OoWindow* window = nullptr;
    Heard heard;
    bool shift = false;
    Form(OoApp* a, const std::string& bundle) : app(a)
    {
        window = oo_window_new_headless(app, 400, 300, bundle.c_str(), "shell");
        check(window != nullptr, "a headless form");
        if (!window) return;
        window->keyDown = [this](int vk) { return shift && vk == VK_SHIFT; };
        oo_window_on_focus(window, onFocus, &heard);
        layOut(app, window);
    }
    void key(int vk, bool withShift = false)
    {
        shift = withShift;
        SendMessageW(window->hwnd, WM_KEYDOWN, (WPARAM)vk, 0);
        SendMessageW(window->hwnd, WM_KEYUP, (WPARAM)vk, 0);
        shift = false;
        layOut(app, window);
    }
    // an entry's own state (what it keeps under the root's "#children"): the code editor's text, the field's name
    json own(const char* id, const char* use) const { return window->state()["#children"][std::string("/key:") + id + "|" + use]; }
};

void byIdAndPath(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    check(focused(f.window).is_null(), "nothing is focused as a window opens");
    check(focusOn(f.window, { { "id", "beta" } }), "focus by id");
    const json now = focused(f.window);
    check(now.value("id", "") == "beta", "oo_window_focused names its id");
    check(now.value("use", "") == "button" && now.contains("path"), "its component and path");
    check(f.heard.focus.size() == 1 && f.heard.focus[0] == now, "and on_focus told it once");
    check(f.window->host.focusState().set, "the host's own focus is there");
    check(focusOn(f.window, { { "id", "beta" } }), "the same focus again");
    check(f.heard.focus.size() == 1, "is not told again");
    check(focusOn(f.window, { { "path", "0" } }), "focus by path");
    check(idOf(f.window) == "alpha", "reaches that node");
    check(focusOn(f.window, now["path"]), "a bare string is a path");
    check(idOf(f.window) == "beta", "and reaches it");
    oo_window_close(f.window);
}

void refused(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    focusOn(f.window, { { "id", "beta" } });
    check(!focusOn(f.window, { { "id", "ghost" } }), "a hidden node is not focused");
    check(std::string(oo_app_last_error()).find("ghost") != std::string::npos, "and the reason says which");
    check(!focusOn(f.window, { { "id", "nobody" } }), "no such id: refused");
    check(!focusOn(f.window, { { "path", "9/9" } }), "no such path: refused");
    check(!focusOn(f.window, { { "id", "a" }, { "path", "0" } }), "an id and a path: refused");
    check(!focusOn(f.window, { { "colour", 1 } }), "a member it does not know: refused");
    check(!focusOn(f.window, 5), "a number: refused");
    check(!focusOn(f.window, json::object()), "an empty object: refused");
    check(idOf(f.window) == "beta", "a refused focus leaves it where it was");
    check(f.heard.focus.size() == 1, "and tells nothing");
    check(focusOn(f.window, { { "path", "" } }), "the root itself");
    check(focused(f.window) == json({ { "path", "" } }), "is named by its empty path");
    check(focusOn(f.window, nullptr), "null clears it");
    check(focused(f.window).is_null() && f.heard.focus.back().is_null(), "and that is told");
    check(f.heard.focus.size() == 3, "three moves told");
    oo_window_close(f.window);
}

// a focus that goes with its node, in a frame and no input: told then
void goneWithItsNode(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    focusOn(f.window, { { "id", "beta" } });
    check(f.heard.focus.size() == 1, "focused");
    check(oo_window_set_state(f.window, R"({ "hideBeta": true })") == 1, "beta hidden");
    layOut(app, f.window);
    SendMessageW(f.window->hwnd, WM_PAINT, 0, 0);
    check(focused(f.window).is_null() && f.heard.focus.size() == 2 && f.heard.focus.back().is_null(), "the node gone, its frame drops the focus, and that is told");
    check(!focusOn(f.window, { { "id", "beta" } }), "and a hidden node cannot be focused");
    oo_window_close(f.window);
}

void withTheKeysAndMouse(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    focusOn(f.window, { { "id", "beta" } });
    f.key(VK_TAB);
    check(idOf(f.window) == "name", "Tab goes on from the node the app focused");
    check(f.heard.focus.back().value("id", "") == "name", "and is told");
    f.key(VK_TAB, true);
    check(idOf(f.window) == "beta", "Shift+Tab goes back");
    click(f.window, 60, 24);   // (alpha)
    check(idOf(f.window) == "alpha", "a click moves it");
    check(f.heard.focus.back().value("id", "") == "alpha", "and is told");
    check(!f.window->host.focusState().visible, "the app's focus has no ring unless asked, as a click's has none");
    focusOn(f.window, { { "id", "beta" }, { "visible", true } });
    check(f.window->host.focusState().visible, "visible: true shows the ring");
}

void focusEndsAnEdit(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    focusOn(f.window, { { "id", "name" } });
    f.key(VK_RETURN);
    type(f.window, "ab");
    check(f.window->host.editing(), "the name is edited");
    focusOn(f.window, { { "id", "alpha" } });
    check(!f.window->host.editing(), "focusing elsewhere ends the edit");
    check(f.own("name", "field").value("name", "") == "ab", "committed");
    oo_window_close(f.window);
}

void intoASlot(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    check(!focusOn(f.window, { { "slot", "stage" } }), "a slot with no document: refused");
    check(std::string(oo_app_last_error()).find("stage") != std::string::npos, "and the reason says which");
    check(oo_window_slot_document(f.window, "stage", bundle.c_str(), "panel", "") == 1, "a slot filled with a document");
    oo_window_slot_view(f.window, "stage", 1, 0, 0);
    layOut(app, f.window);
    focusOn(f.window, { { "id", "alpha" } });
    check(focusOn(f.window, { { "slot", "stage" }, { "id", "label" } }), "focus a node of the document");
    const json now = focused(f.window);
    check(now.value("slot", "") == "stage" && now.value("id", "") == "label", "oo_window_focused names the slot and its node");
    check(f.heard.focus.back() == now, "and on_focus told it");
    check(!f.window->host.focusState().set, "the root's widgets have none then");
    check(!focusOn(f.window, { { "slot", "stage" }, { "id", "ghost" } }), "a node the document has not: refused");
    check(focused(f.window) == now, "the focus kept");
    focusOn(f.window, { { "id", "beta" } });
    check(idOf(f.window) == "beta" && focused(f.window).value("slot", "").empty(), "a root's node takes the keys back");
    focusOn(f.window, { { "slot", "stage" } });
    check(focused(f.window).value("slot", "") == "stage", "the slot alone has the keys");
    focusOn(f.window, nullptr);
    check(focused(f.window).is_null(), "null clears the slot's too");
    oo_window_close(f.window);
}

// the text of the line the caret is on, up to the caret: its leading blanks
std::string indentBefore(const std::string& text, int caret)
{
    const size_t start = text.rfind('\n', caret ? (size_t)caret - 1 : 0);
    const size_t from = start == std::string::npos || caret == 0 ? 0 : start + 1;
    size_t n = 0;
    while (from + n < text.size() && text[from + n] == ' ') ++n;
    return text.substr(from, n);
}

// the code editor's keys, as an app writes them from the offered event (ASCII text: units are bytes)
json codeKeys(const json& e)
{
    const std::string text = e["text"];
    const int caret = e["caret"], anchor = e["anchor"];
    const std::string key = e["key"];
    if (key == "Tab" && !e["shift"]) return { { "text", text.substr(0, caret) + "  " + text.substr(caret) }, { "caret", caret + 2 } };
    if (key == "Tab") {   // (outdent: two blanks off the start of the line)
        const size_t line = text.rfind('\n', caret ? caret - 1 : 0);
        const size_t from = line == std::string::npos || caret == 0 ? 0 : line + 1;
        if (text.compare(from, 2, "  ") != 0) return json::object();   // (taken, nothing to do)
        return { { "text", text.substr(0, from) + text.substr(from + 2) }, { "caret", caret - 2 } };
    }
    if (key == "Enter" && !e["ctrl"]) {
        const std::string pad = "\n" + indentBefore(text, caret);
        return { { "text", text.substr(0, caret) + pad + text.substr(caret) }, { "caret", caret + (int)pad.size() } };
    }
    (void)anchor;
    return "default";
}

// the edit under way, as the app reads it
json editOf(OoWindow* w) { return json::parse(oo_window_edit_state(w)); }

// an editor holding "ab", begun by Enter with the app's code keys heard: the whole text selected, as an edit begins
struct Code {
    Form form;
    OoWindow* w;
    Code(OoApp* app, const std::string& bundle) : form(app, bundle), w(form.window)
    {
        if (!w) return;
        focusOn(w, { { "id", "code" } });
        form.key(VK_RETURN);   // (no hook yet: Enter begins the edit)
        type(w, "ab");
        form.key(VK_TAB);
        oo_window_on_edit_key(w, onEditKey, &form.heard);
        form.heard.decide = codeKeys;
        focusOn(w, { { "id", "code" } });
        form.key(VK_RETURN);
    }
    std::string text() const { return form.own("code", "editor").value("text", ""); }
};

void noHook(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    OoWindow* const w = f.window;
    focusOn(w, { { "id", "code" } });
    f.key(VK_RETURN);
    type(w, "ab");
    check(editOf(w)["text"] == "ab", "the edit state: its text");
    f.key(VK_TAB);
    check(!w->host.editing(), "with no hook Tab ends the edit as it always did");
    check(f.own("code", "editor").value("text", "") == "ab", "its text committed");
    check(editOf(w).is_null(), "no edit: the state is null");
    oo_window_close(w);
}

void selectionRead(OoApp* app, const std::string& bundle)
{
    Code c(app, bundle);
    if (!c.w) return;
    check(c.w->host.editing(), "an edit begun");
    check(c.form.heard.keys.empty(), "the key that begins it is not the edit's");
    json st = editOf(c.w);
    check(st["caret"] == 2 && st["anchor"] == 0, "it begins with its text selected: the caret at the end, the anchor at the start");
    check(st["start"] == 0 && st["end"] == 2 && st["id"] == "code", "the selection's ends in order, the id");
    c.form.key(VK_END);
    st = editOf(c.w);
    check(st["caret"] == 2 && st["anchor"] == 2, "End: a caret alone");
    check(st["start"] == 2 && st["end"] == 2, "both ends one");
    oo_window_close(c.w);
}

void tabAndEnter(OoApp* app, const std::string& bundle)
{
    Code c(app, bundle);
    if (!c.w) return;
    c.form.key(VK_HOME);
    c.form.heard.keys.clear();
    c.form.key(VK_TAB);
    check(c.w->host.editing(), "the edit goes on");
    check(c.text() == "  ab" && editOf(c.w)["caret"] == 2, "Tab inserts two spaces, the caret after");
    check(c.form.heard.keys.size() == 1, "the app was asked once");
    const json key = c.form.heard.keys.empty() ? json::object() : c.form.heard.keys[0];
    check(key["key"] == "Tab" && key["shift"] == false && key["id"] == "code", "for Tab, with its modifiers and the edit's id");
    check(key["text"] == "ab" && key["caret"] == 0 && key["anchor"] == 0, "and the edit as it stood");
    c.form.key(VK_END);
    c.form.key(VK_RETURN);
    check(c.text() == "  ab\n  " && editOf(c.w)["caret"] == 7, "Enter keeps the indent");
    oo_window_close(c.w);
}

void outdentAndUndo(OoApp* app, const std::string& bundle)
{
    Code c(app, bundle);
    if (!c.w) return;
    c.form.key(VK_HOME);
    c.form.key(VK_TAB);
    c.form.key(VK_END);
    c.form.key(VK_RETURN);
    c.form.key(VK_TAB, true);
    check(c.text() == "  ab\n", "Shift+Tab takes two blanks off the line");
    check(editOf(c.w)["caret"] == 5, "the caret with them");
    c.form.key(VK_TAB, true);
    check(c.text() == "  ab\n", "with none to take, the key is taken and nothing happens");
    check(c.w->host.editing(), "the edit goes on");
    c.w->host.editCommand("undo");
    check(c.text() == "  ab\n  ", "one undo step per change: the outdent undone");
    c.w->host.editCommand("selectAll");
    const json all = editOf(c.w);
    check(all["start"] == 0 && all["end"] == 7, "a selection's ends read");
    check(all["caret"] == 7 && all["anchor"] == 0, "and its caret and anchor");
    oo_window_close(c.w);
}

void leftToTheEdit(OoApp* app, const std::string& bundle)
{
    Code c(app, bundle);
    if (!c.w) return;
    c.form.heard.keys.clear();
    c.form.key(VK_LEFT);
    check(c.form.heard.keys.size() == 1 && c.form.heard.keys[0]["key"] == "ArrowLeft", "an arrow is offered too");
    check(editOf(c.w)["caret"] == 1 && editOf(c.w)["anchor"] == 1, "and a default answer leaves it to the edit: the caret moved");
    c.form.heard.decide = [](const json&) { return json("default"); };
    c.form.key(VK_TAB);
    check(!c.w->host.editing(), "a default answer to Tab: the edit ends");
    oo_window_close(c.w);
}

// the offsets are UTF-16 units: an accented letter is one, an emoji two (4 UTF-8 bytes), however many bytes each takes
void unitsAreUtf16(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    OoWindow* const w = f.window;
    oo_window_on_edit_key(w, onEditKey, &f.heard);
    focusOn(w, { { "id", "code" } });
    f.key(VK_RETURN);
    for (const wchar_t unit : { L'\u00e9', (wchar_t)0xD83D, (wchar_t)0xDE00, L'z' }) SendMessageW(w->hwnd, WM_CHAR, (WPARAM)unit, 0);
    const json st = editOf(w);
    check(st["text"] == "\xC3\xA9\xF0\x9F\x98\x80z", "e-acute, an emoji and z typed");
    check(st["caret"] == 4 && st["anchor"] == 4, "the caret after them is 4 units (8 bytes)");
    f.heard.decide = [](const json& e) -> json {
        if (e["key"] == "Tab") return { { "caret", 1 } };   // (between the accented letter and the emoji)
        if (e["key"] == "Enter") return { { "text", "\xF0\x9F\x98\x80x" }, { "caret", 3 }, { "anchor", 2 } };   // (the emoji, then x: the selection is x's)
        return "default";
    };
    f.key(VK_TAB);
    check(f.heard.keys.back()["caret"] == 4, "the app was given units");
    check(editOf(w)["caret"] == 1, "a caret moved alone, by units");
    check(editOf(w)["text"] == "\xC3\xA9\xF0\x9F\x98\x80z", "the text kept");
    f.key(VK_RETURN);
    const json after = editOf(w);
    check(after["text"] == "\xF0\x9F\x98\x80x", "a new text");
    check(after["anchor"] == 2 && after["caret"] == 3 && after["start"] == 2 && after["end"] == 3, "a selection in units");
    f.heard.decide = [](const json&) -> json { return { { "caret", 1 } }; };   // (inside the emoji: the character's start)
    f.key(VK_TAB);
    check(editOf(w)["caret"] == 0, "a unit inside a surrogate pair rounds down to its start");
    oo_window_close(w);
}

void wrongReply(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    OoWindow* const w = f.window;
    oo_window_on_edit_key(w, onEditKey, &f.heard);
    focusOn(w, { { "id", "code" } });
    f.key(VK_RETURN);
    f.heard.decide = [](const json&) -> json { return { { "caret", -1 } }; };
    f.key(VK_TAB);
    check(!w->host.editing(), "a reply that is wrong: the key is the edit's own (Tab ends it)");
    check(std::string(oo_app_last_error()).find("caret") != std::string::npos, "and the reason is kept");
    f.key(VK_RETURN);
    oo_window_on_edit_key(w, nullptr, nullptr);
    f.heard.keys.clear();
    f.key(VK_TAB);
    check(!w->host.editing(), "no hook: Tab ends it");
    check(f.heard.keys.empty(), "and nobody was asked");
    oo_window_close(w);
}

// a hook is not asked about a field that is not multi-line, nor about a modifier alone
void onlyMultiline(OoApp* app, const std::string& bundle)
{
    Form f(app, bundle);
    if (!f.window) return;
    oo_window_on_edit_key(f.window, onEditKey, &f.heard);
    f.heard.decide = [](const json&) -> json { return json::object(); };
    focusOn(f.window, { { "id", "name" } });
    f.key(VK_RETURN);
    check(f.window->host.editing(), "a single-line field is edited");
    f.key(VK_TAB);
    check(f.heard.keys.empty(), "its keys are not offered");
    check(!f.window->host.editing(), "Tab ends it as always");
    focusOn(f.window, { { "id", "code" } });
    f.key(VK_RETURN);
    f.key(VK_SHIFT);
    check(f.heard.keys.empty(), "a modifier alone is not offered");
    oo_window_close(f.window);
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    if (!app) return 1;
    const std::string bundle = bundleWith(fixtures::bundle()).dump();
    byIdAndPath(app, bundle);
    refused(app, bundle);
    withTheKeysAndMouse(app, bundle);
    focusEndsAnEdit(app, bundle);
    goneWithItsNode(app, bundle);
    intoASlot(app, bundle);
    noHook(app, bundle);
    selectionRead(app, bundle);
    tabAndEnter(app, bundle);
    outdentAndUndo(app, bundle);
    leftToTheEdit(app, bundle);
    unitsAreUtf16(app, bundle);
    wrongReply(app, bundle);
    onlyMultiline(app, bundle);
    oo_app_free(app);
    if (!failures) std::printf("focus: all passed\n");
    return failures ? 1 : 0;
}
