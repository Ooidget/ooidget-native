// A root switched while a field or a multi-line text is edited loses nothing: the old root's edit is committed, and its
// command and what was written told to the app, before the new root is shown - switched from outside the host or from
// inside it. Headless windows: nothing shown.
#include "Headless.h"
#if defined(__linux__)
#include "win32ui_wayland.h"
#endif
#include <cstring>
#include <functional>
#include <string>
#include <vector>

using namespace headless;

namespace {
// (the middles of the fixtures' form's field, notes and pad, and a point of its page - form.json)
constexpr float kFieldX = 300, kFieldY = 34, kNotesX = 300, kNotesY = 76, kPadX = 500, kPadY = 300, kPageX = 700, kPageY = 500;
constexpr const char* kPage = R"({"title":"Next"})";
// (the page's state shown with it: what was given, its other initial members its own)
constexpr const char* kPageShown = R"({"blocks":[],"sideOpen":false,"title":"Next"})";

// what a window told the app, in order, each with the root the window had then
struct Heard {
    OoWindow* window = nullptr;
    std::vector<std::string> told;
    std::function<void(const std::string&)> then;   // (the app's own answer to what it hears)

    void add(const std::string& what)
    {
        told.push_back(window->document.root + ": " + what);
        if (then) then(what);
    }
    bool has(const std::string& what) const
    {
        for (const auto& line : told)
            if (line == what) return true;
        return false;
    }
    void print() const
    {
        for (const auto& line : told) std::fprintf(stderr, "    told %s\n", line.c_str());
    }
};
void command(void* ctx, const char* method, const char* params) { static_cast<Heard*>(ctx)->add(std::string(method) + " " + params); }
void changed(void* ctx, const char* patch) { static_cast<Heard*>(ctx)->add(std::string("change ") + patch); }

// a headless form, laid out, heard
OoWindow* openForm(OoApp* app, const std::string& bundle, Heard& heard)
{
    OoWindow* window = oo_window_new_headless(app, 800, 600, bundle.c_str(), "form");
    check(window != nullptr, "a headless form");
    if (!window) std::exit(1);
    heard.window = window;
    oo_window_on_command(window, command, &heard);
    oo_window_on_change(window, changed, &heard);
    layOut(app, window);
    return window;
}

// the field edited, "!" typed after its text
void editName(OoApp* app, OoWindow* window)
{
    click(window, kFieldX, kFieldY);
    layOut(app, window);
    type(window, "!");
    check(window->host.editing(), "the field edited");
}

void expectName(const Heard& heard, const char* when)
{
    const bool command = heard.has(R"(form: named {"value":"Ada!"})");
    // (the change may carry other members the old root wrote)
    bool change = false;
    for (const auto& line : heard.told) change |= line.rfind("form: change ", 0) == 0 && line.find(R"("name":"Ada!")") != std::string::npos;
    check(command, (std::string(when) + ": the commit's command told for the form").c_str());
    check(change, (std::string(when) + ": the committed name told as the form's change").c_str());
    if (!command || !change) heard.print();
}

void expectPage(OoWindow* window, const char* when)
{
    check(window->document.root == "page", (std::string(when) + ": the page shown").c_str());
    check(std::string(oo_window_state(window)) == kPageShown, (std::string(when) + ": the page's state as given").c_str());
}

// switched by the app outside any input: told before oo_window_set_root returns
void fromOutside(OoApp* app, const std::string& bundle)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    check(oo_window_set_root(window, "page", kPage), "switched from outside");
    expectName(heard, "from outside");
    expectPage(window, "from outside");
    check(!window->host.editing(), "no edit on the page");
    // (before the page's first frame, which adds its own members: nothing is told with the page shown - neither as it
    // was shown, its state the app's own, nor at an input after)
    send(window, WM_MOUSEMOVE, kPageX, kPageY);
    type(window, "?");
    bool asThePage = false;
    for (const auto& line : heard.told) asThePage |= line.starts_with("page: ");
    check(!asThePage, "nothing told once the page is shown");
    if (asThePage) heard.print();
    oo_window_close(window);
}

void multiline(OoApp* app, const std::string& bundle)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    click(window, kNotesX, kNotesY);
    layOut(app, window);
    type(window, "salt");
    check(window->host.editing(), "the notes edited");
    check(heard.told.empty() || heard.told.back().find("salt") == std::string::npos, "not yet committed");
    check(oo_window_set_root(window, "page", kPage), "switched mid-notes");
    check(heard.has(R"(form: noted {"value":"salt"})"), "multi-line: the commit's command told");
    check(heard.has(R"(form: change {"notes":"salt"})"), "multi-line: the committed text told");
    expectPage(window, "multi-line");
    oo_window_close(window);
}

// switched from a command's handler while the edit goes on (the wheel sends go: it ends no edit)
void fromInput(OoApp* app, const std::string& bundle)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    heard.then = [&](const std::string& what) {
        if (what != "go {}") return;
        check(oo_window_set_themes(window, R"(["dark"])"), "themes with it");   // (the themes drop the tree: after the edit)
        check(oo_window_set_root(window, "page", kPage), "switched from the command");
        check(window->document.root == "form", "the switch waits for the input");
    };
    send(window, WM_MOUSEWHEEL, kPageX, kPageY, MAKEWPARAM(0, WHEEL_DELTA));
    expectName(heard, "from a command");
    expectPage(window, "from a command");
    check(window->document.themes == std::vector<std::string>{ "dark" }, "the themes on");
    oo_window_close(window);
}

// a message sent to the window from the command's handler (as Windows sends a focus lost from a call such a handler
// makes): the switch still waits for the outer input
void nested(OoApp* app, const std::string& bundle)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    heard.then = [&](const std::string& what) {
        if (what != "go {}") return;
        check(oo_window_set_root(window, "page", kPage), "switched from the command");
        SendMessageW(window->hwnd, WM_KILLFOCUS, 0, 0);
        check(window->document.root == "form", "a message inside the input: the switch still waits");
    };
    send(window, WM_MOUSEWHEEL, kPageX, kPageY, MAKEWPARAM(0, WHEEL_DELTA));
    expectName(heard, "a nested message");
    expectPage(window, "a nested message");
    oo_window_close(window);
}

// the press elsewhere that commits the edit switches by the commit's own command: what the commit wrote - after its
// command, in the same input - is told too
void sameInput(OoApp* app, const std::string& bundle)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    heard.then = [&](const std::string& what) {
        if (what.rfind("named ", 0) == 0) check(oo_window_set_root(window, "page", kPage), "switched from the commit's command");
    };
    click(window, kPageX, kPageY);
    expectName(heard, "the committing press");
    expectPage(window, "the committing press");
    oo_window_close(window);
}

// what the app does as it hears the old root's last: set_state is the waiting root's, a root asked then is the one shown
void answering(OoApp* app, const std::string& bundle)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    heard.then = [&](const std::string& what) {
        if (what.rfind("named ", 0) == 0) check(oo_window_set_state(window, R"({"title":"Answered"})"), "set while leaving");
    };
    check(oo_window_set_root(window, "page", kPage), "switched");
    check(std::string(oo_window_state(window)) == R"({"blocks":[],"sideOpen":false,"title":"Answered"})", "set while leaving: the page's");
    oo_window_close(window);

    Heard again;
    window = openForm(app, bundle, again);
    editName(app, window);
    again.then = [&](const std::string& what) {
        if (what.rfind("named ", 0) == 0) check(oo_window_set_root(window, "list", "{}"), "another root asked while leaving");
    };
    check(oo_window_set_root(window, "page", kPage), "switched");
    check(window->document.root == "list", "the root asked last shown");
    expectName(again, "another root while leaving");
    oo_window_close(window);
}

// themes set while a press is held let go of it first: its release writes and sends, and may ask for a root or other
// themes, each put on after
void themes(OoApp* app, const std::string& bundle, bool duringInput, const char* answer)
{
    const std::string when = std::string(duringInput ? "themes during input" : "themes from outside") + ", answered by " + answer;
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    send(window, WM_LBUTTONDOWN, kPadX, kPadY);
    heard.then = [&](const std::string& what) {
        if (what == "go {}") check(oo_window_set_themes(window, R"(["dark"])"), "themes from the command");
        if (what != "released {}") return;
        if (std::strcmp(answer, "a root") == 0) check(oo_window_set_root(window, "page", kPage), "a root from the release");
        if (std::strcmp(answer, "themes") == 0) check(oo_window_set_themes(window, R"(["light"])"), "themes from the release");
    };
    if (duringInput) send(window, WM_MOUSEWHEEL, kPageX, kPageY, MAKEWPARAM(0, WHEEL_DELTA));
    else check(oo_window_set_themes(window, R"(["dark"])"), "themes from outside");
    check(heard.has("form: released {}"), (when + ": the held press released, told for the form").c_str());
    bool written = false;
    for (const auto& line : heard.told) written |= line.rfind("form: change ", 0) == 0 && line.find(R"("held":"release")") != std::string::npos;
    check(written, (when + ": what the release wrote told").c_str());
    const std::string on = std::strcmp(answer, "themes") == 0 ? "light" : "dark";
    check(window->document.themes == std::vector<std::string>{ on }, (when + ": the themes asked last on").c_str());
    if (std::strcmp(answer, "a root") == 0) expectPage(window, when.c_str());
    else check(window->document.root == "form", (when + ": still the form").c_str());
    layOut(app, window);
    oo_window_close(window);
}

// a press begun on the old root as it is left (the app's handler sends one) is let go of with it: its release told as
// the old root's, and a root asked for as that is heard waits until the host is done with the one it is letting go of
void pressedWhileLeaving(OoApp* app, const std::string& bundle)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    bool inside = false;
    heard.then = [&](const std::string& what) {
        if (what.rfind("named ", 0) == 0) send(window, WM_LBUTTONDOWN, kPadX, kPadY);
        if (what != "released {}") return;
        check(oo_window_set_root(window, "list", "{}"), "a root asked as the press is let go of");
        inside = window->document.root != "list";
    };
    check(oo_window_set_root(window, "page", kPage), "switched");
    check(heard.has("form: released {}"), "pressed while leaving: released as the form's");
    check(inside, "pressed while leaving: the root asked then waits for the host");
    check(window->document.root == "list", "pressed while leaving: the root asked last shown");
    if (failures) heard.print();
    oo_window_close(window);
}

// themes put on after a frame that asked for them, while a press is held: what its release writes is told then, not at
// the next input. (The frame's command: an overlay's "shown", as the press shows it.)
void themesFromAFrame(OoApp* app)
{
    constexpr const char* kBundle = R"J({ "components": {
      "sheet": { "widget": { "size": [200, 200], "state": { "open": false, "held": "" },
        "interaction": "({ press() { return { open: true, held: 'press' } }, release() { return { held: 'release' } } })",
        "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#ffffff" }] }],
        "children": [{ "use": "note", "frame": { "l": 0, "t": 0, "w": 10, "h": 10 }, "overlay": true, "when": "s.open" }] } },
      "note": { "widget": { "size": [10, 10], "layers": [], "interaction": "({ shown() { return { $cmd: 'noted' } } })" } } } })J";
    Heard heard;
    OoWindow* window = oo_window_new_headless(app, 200, 200, kBundle, "sheet");
    check(window != nullptr, "a headless sheet");
    if (!window) return;
    heard.window = window;
    oo_window_on_command(window, command, &heard);
    oo_window_on_change(window, changed, &heard);
    heard.then = [&](const std::string& what) {
        if (what == "noted {}") check(oo_window_set_themes(window, R"(["dark"])"), "themes from the frame");
    };
    // (a window's own frames, drawn offscreen: WM_PAINT draws on its canvas)
    check(window->canvas.initialiseOffscreen(200, 200, 96), "the window's canvas offscreen");
    window->ready = true;
    SendMessageW(window->hwnd, WM_PAINT, 0, 0);
    send(window, WM_LBUTTONDOWN, 100, 100);
    SendMessageW(window->hwnd, WM_PAINT, 0, 0);
    check(heard.has("sheet: noted {}"), "the frame's command");
    bool released = false;
    for (const auto& line : heard.told) released |= line.rfind("sheet: change ", 0) == 0 && line.find(R"("held":"release")") != std::string::npos;
    check(released, "what the themes' release wrote told with the frame");
    if (!released) heard.print();
    oo_window_close(window);
}

// the window closed by the app as it hears the old root's last: nothing after it
void closing(OoApp* app, const std::string& bundle, bool fromCommand)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    heard.then = [&](const std::string& what) {
        if (what == "go {}") check(oo_window_set_root(window, "page", kPage), "switched from the command");
        if (what.rfind("named ", 0) == 0) oo_window_close(window);
    };
    if (fromCommand) send(window, WM_MOUSEWHEEL, kPageX, kPageY, MAKEWPARAM(0, WHEEL_DELTA));
    else check(oo_window_set_root(window, "page", kPage), "switched");
    check(window->hwnd == nullptr, "closed while leaving");
    check(!heard.told.empty() && heard.told.back().find("named ") != std::string::npos, "nothing told after the close");
}

// a window closed while a field is edited - by the app, by its close button (WM_CLOSE), or by the app from a command's
// handler while the edit goes on: the edit committed, its command and change told, before the close
void closedMidEdit(OoApp* app, const std::string& bundle, const std::string& how)
{
    const std::string when = "closed " + how;
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    oo_window_on_close(window, [](void* ctx) { static_cast<Heard*>(ctx)->add("closed"); }, &heard);
    editName(app, window);
    if (how == "by the app") oo_window_close(window);
    else if (how == "by its button") SendMessageW(window->hwnd, WM_CLOSE, 0, 0);
    else {
        heard.then = [&](const std::string& what) {
            if (what != "go {}") return;
            oo_window_close(window);
            check(window->hwnd != nullptr, (when + ": the close waits for the input").c_str());
        };
        send(window, WM_MOUSEWHEEL, kPageX, kPageY, MAKEWPARAM(0, WHEEL_DELTA));
    }
    check(window->hwnd == nullptr, (when + ": closed").c_str());
    expectName(heard, when.c_str());
    check(!heard.told.empty() && heard.told.back() == "form: closed", (when + ": the close told last").c_str());
}

#if defined(__linux__)
// the compositor moves the keyboard away mid-edit - to no window, or to another of the app's: the window that had it is
// told (WM_KILLFOCUS), and its edit committed
void keyboardLeft(OoApp* app, const std::string& bundle, bool toAnother)
{
    const std::string when = toAnother ? "the keyboard to another window" : "the keyboard gone";
    Heard heard, other;
    OoWindow* window = openForm(app, bundle, heard);
    OoWindow* second = openForm(app, bundle, other);
    win32ui::keyboardMoved(window->hwnd);
    editName(app, window);
    win32ui::keyboardMoved(toAnother ? second->hwnd : nullptr);
    check(!window->host.editing(), (when + ": the edit ended").c_str());
    expectName(heard, when.c_str());
    check(other.told.empty(), (when + ": nothing of the other window's").c_str());
    win32ui::keyboardMoved(nullptr);
    oo_window_close(second);
    oo_window_close(window);
}
#endif

// a close asked while themes set mid-edit are put on - by the app as it hears what the last frame wrote, the edit
// still under way - is done once they are
void closedWhileThemed(OoApp* app)
{
    constexpr const char* kBundle = R"J({ "components": {
      "note": { "widget": { "size": [200, 100], "state": { "t": "", "tall": 0 },
        "layers": [{ "text": "s.t", "box": [0, 0, 200, 100],
          "input": { "text": true, "multiline": true, "value": "s.t", "commit": "({ t: v, $cmd: 'noted' })", "contentHeight": "tall" } }] } } } })J";
    Heard heard;
    OoWindow* window = oo_window_new_headless(app, 200, 100, kBundle, "note");
    check(window != nullptr, "a headless note");
    if (!window) return;
    heard.window = window;
    oo_window_on_command(window, command, &heard);
    oo_window_on_change(window, changed, &heard);
    layOut(app, window);
    click(window, 100, 10);
    type(window, "salt");
    SendMessageW(window->hwnd, WM_KEYDOWN, VK_RETURN, 0);   // (a second line: taller)
    layOut(app, window);   // (the frame writes the text's height: not yet told)
    check(window->host.editing(), "the note edited");
    heard.then = [&](const std::string& what) {
        if (what.rfind("note: change ", 0) != 0 && what.rfind("change ", 0) != 0) return;
        oo_window_close(window);
    };
    check(oo_window_set_themes(window, R"(["dark"])"), "themes mid-edit");
    check(window->hwnd == nullptr, "closed while themed: closed");
    check(heard.has("note: noted {}"), "closed while themed: the edit committed and told");
    if (window->hwnd) oo_window_close(window);
}

// themes put on while a field is edited: the edit goes on, typed into before the frame in them and after it, and is
// committed as any - here by Enter
void themedMidEdit(OoApp* app, const std::string& bundle, bool duringInput)
{
    const std::string when = duringInput ? "themes during input, mid-edit" : "themes mid-edit";
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    if (duringInput) {
        heard.then = [&](const std::string& what) {
            if (what == "go {}") check(oo_window_set_themes(window, R"(["dark"])"), "themes from the command");
        };
        send(window, WM_MOUSEWHEEL, kPageX, kPageY, MAKEWPARAM(0, WHEEL_DELTA));
    } else check(oo_window_set_themes(window, R"(["dark"])"), "themes from outside");
    check(window->host.editing(), (when + ": the edit goes on").c_str());
    type(window, "?");
    layOut(app, window);
    type(window, ".");
    SendMessageW(window->hwnd, WM_KEYDOWN, VK_RETURN, 0);
    check(heard.has(R"(form: named {"value":"Ada!?."})"), (when + ": all that was typed committed").c_str());
    if (!heard.has(R"(form: named {"value":"Ada!?."})")) heard.print();
    oo_window_close(window);
}

// themes, then another root with no frame between: the edit under way is still committed
void themedThenSwitched(OoApp* app, const std::string& bundle)
{
    Heard heard;
    OoWindow* window = openForm(app, bundle, heard);
    editName(app, window);
    check(oo_window_set_themes(window, R"(["dark"])"), "themes");
    check(oo_window_set_root(window, "page", kPage), "switched with no frame since");
    expectName(heard, "themes then a switch");
    oo_window_close(window);
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    const std::string bundle = fixtures::bundle();
    fromOutside(app, bundle);
    multiline(app, bundle);
    fromInput(app, bundle);
    sameInput(app, bundle);
    nested(app, bundle);
    answering(app, bundle);
    closing(app, bundle, false);
    closing(app, bundle, true);
    themedMidEdit(app, bundle, false);
    themedMidEdit(app, bundle, true);
    themedThenSwitched(app, bundle);
    pressedWhileLeaving(app, bundle);
    themesFromAFrame(app);
    closedWhileThemed(app);
    for (const char* how : { "by the app", "by its button", "from a command" }) closedMidEdit(app, bundle, how);
#if defined(__linux__)
    for (const bool toAnother : { false, true }) keyboardLeft(app, bundle, toAnother);
#endif
    for (const bool duringInput : { false, true })
        for (const char* answer : { "nothing", "a root", "themes" }) themes(app, bundle, duringInput, answer);
    oo_app_free(app);
    if (!failures) std::printf("switch: all passed\n");
    return failures ? 1 : 0;
}
