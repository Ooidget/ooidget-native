// A close asked from outside the app may be refused (oo_window_on_close_request): the system's WM_CLOSE (what a title bar's
// button and the compositor's xdg_toplevel close send), a root's "window.close" command, oo_window_request_close and
// oo_app_request_quit ask the app; oo_window_close and a layer surface already gone ask no one; with no say asked for,
// every request closes. An edit under way is committed and told before the app is asked. Headless windows: nothing shown.
#include "Headless.h"
#if defined(__linux__)
#include "win32ui_wayland.h"
#endif
#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace headless;
using json = nlohmann::json;

namespace {
// (the middle of the fixtures' form's field - form.json)
constexpr float kFieldX = 300, kFieldY = 34;

// what a window told the app, and what the app answers when asked to let it close
struct Heard {
    OoWindow* window = nullptr;
    int answer = 0;
    int asked = 0;
    int closed = 0;
    std::vector<std::string> told;
    std::vector<std::string> toldWhenAsked;
    bool editingWhenAsked = false;
    std::string focusWhenAsked;
    void (*whenAsked)(Heard&) = nullptr;
    void (*whenTold)(Heard&, const std::string&) = nullptr;
};

int mayClose(void* ctx)
{
    auto& app = *static_cast<Heard*>(ctx);
    ++app.asked;
    app.toldWhenAsked = app.told;
    app.editingWhenAsked = app.window->host.editing();
    app.focusWhenAsked = oo_window_focused(app.window);
    if (app.whenAsked) app.whenAsked(app);
    return app.answer;
}
void gone(void* ctx) { ++static_cast<Heard*>(ctx)->closed; }
void command(void* ctx, const char* method, const char* params)
{
    auto& app = *static_cast<Heard*>(ctx);
    app.told.push_back(std::string(method) + " " + params);
    if (app.whenTold) app.whenTold(app, method);
}

template <class F> bool pumpUntil(F done, std::chrono::milliseconds limit = std::chrono::milliseconds(2000))
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!done() && std::chrono::steady_clock::now() < end) {
        for (MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&msg);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return done();
}
// what is posted, done
void settle()
{
    pumpUntil([] { return false; }, std::chrono::milliseconds(30));
}

std::string bundle;

// a headless form; `heard` hears it, and is asked about its closing unless it has no say
void open(OoApp* app, Heard& heard, bool hasSay = true)
{
    heard.window = oo_window_new_headless(app, 800, 600, bundle.c_str(), "form");
    check(heard.window != nullptr, "a headless form");
    if (!heard.window) std::exit(1);
    oo_window_on_command(heard.window, command, &heard);
    oo_window_on_close(heard.window, gone, &heard);
    if (hasSay) oo_window_on_close_request(heard.window, mayClose, &heard);
    layOut(app, heard.window);
}

void noSay(OoApp* app)
{
    Heard posted, sent;
    open(app, posted, false);
    check(oo_window_request_close(posted.window) == 1, "a close asked");
    check(posted.closed == 0, "asked from the run loop, not from inside the call");
    check(pumpUntil([&] { return posted.closed == 1; }), "with no say, a request closes");
    open(app, sent, false);
    SendMessageW(sent.window->hwnd, WM_CLOSE, 0, 0);
    check(sent.closed == 1 && sent.asked == 0, "with no say, the system's close closes at once");
}

void refusedThenAllowed(OoApp* app)
{
    Heard heard;
    open(app, heard);
    SendMessageW(heard.window->hwnd, WM_CLOSE, 0, 0);   // (as the compositor's close arrives)
    check(heard.asked == 1 && heard.closed == 0 && heard.window->hwnd, "refused: the window stays");
    check(oo_window_request_close(heard.window) == 1, "asked again");
    check(pumpUntil([&] { return heard.asked == 2; }) && heard.closed == 0, "refused again");
    heard.window->fromInput([&] {
        heard.window->command(json{ { "method", "window.close" } });   // (a root's own close button)
        return true;
    });
    check(pumpUntil([&] { return heard.asked == 3; }) && heard.closed == 0, "a window.close command asks too");
    heard.answer = 1;
    oo_window_request_close(heard.window);
    check(pumpUntil([&] { return heard.closed == 1; }) && heard.asked == 4, "allowed: closed, told once");
    check(oo_window_request_close(heard.window) == 0, "no window to ask any more");
}

void theAppsOwnCloseAsksNoOne(OoApp* app)
{
    Heard heard;
    open(app, heard);
    oo_window_close(heard.window);
    check(heard.asked == 0 && heard.closed == 1, "oo_window_close: no one asked");
}

void anEditIsCommittedFirst(OoApp* app)
{
    Heard heard;
    open(app, heard);
    click(heard.window, kFieldX, kFieldY);
    layOut(app, heard.window);
    type(heard.window, "!");
    check(heard.window->host.editing() && heard.told.empty(), "the field edited, not yet committed");
    const std::string at = oo_window_focused(heard.window);
    SendMessageW(heard.window->hwnd, WM_CLOSE, 0, 0);
    check(heard.asked == 1 && heard.toldWhenAsked == std::vector<std::string>{ R"(named {"value":"Ada!"})" }, "the commit told before the app is asked");
    check(!heard.editingWhenAsked, "no edit under way as it is asked");
    check(heard.focusWhenAsked == at && at != "null", "the focus left on the field");
    check(heard.closed == 0 && std::string(oo_window_state(heard.window)).find("Ada!") != std::string::npos, "kept, the committed text in it");
    oo_window_close(heard.window);
}

void theAnswerMayClose(OoApp* app)
{
    Heard heard;
    open(app, heard);
    heard.whenAsked = [](Heard& a) {
        SendMessageW(a.window->hwnd, WM_CLOSE, 0, 0);   // (asked again from inside the answer)
        oo_window_close(a.window);
    };
    SendMessageW(heard.window->hwnd, WM_CLOSE, 0, 0);
    check(heard.asked == 1 && heard.closed == 1, "closed from inside the answer: asked once, told once");
    settle();
}

void askedFromInsideTheHost(OoApp* app)
{
    Heard heard;
    open(app, heard);
    static int askedInside = -1;
    heard.whenTold = [](Heard& a, const std::string& method) {
        if (method != "go") return;
        SendMessageW(a.window->hwnd, WM_CLOSE, 0, 0);
        askedInside = a.asked;
    };
    send(heard.window, WM_MOUSEWHEEL, 700, 500, MAKEWPARAM(0, WHEEL_DELTA));
    check(askedInside == 0, "not asked with the host's input under way");
    check(pumpUntil([&] { return heard.asked == 1; }) && heard.closed == 0, "asked once it was done");
    oo_window_close(heard.window);
}

void quit(OoApp* app)
{
    Heard first, second;
    open(app, first);
    open(app, second);
    first.answer = 1;
    check(oo_app_request_quit(app) == 1, "a quit asked");
    check(first.asked == 0, "from the run loop, not from inside the call");
    check(pumpUntil([&] { return second.asked == 1; }), "every window asked");
    settle();
    check(first.asked == 1 && first.closed == 0 && second.closed == 0, "one refusing: none closed");
    second.answer = 1;
    oo_app_request_quit(app);
    check(pumpUntil([&] { return first.closed == 1 && second.closed == 1; }), "all willing: all closed");
    check(first.asked == 2 && second.asked == 2, "each asked once a quit");
    check(oo_app_request_quit(app) == 1, "a quit with no window is a quit");
}

#if defined(__linux__)
void aSurfaceGoneCannotStay(OoApp* app)
{
    Heard heard;
    open(app, heard);
    SendMessageW(heard.window->hwnd, WM_CLOSE, win32ui::kCloseSurfaceGone, 0);
    check(heard.asked == 0 && heard.closed == 1, "a surface the compositor closed: no one asked");
}
#endif
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    bundle = fixtures::bundle();
    noSay(app);
    refusedThenAllowed(app);
    theAppsOwnCloseAsksNoOne(app);
    anEditIsCommittedFirst(app);
    theAnswerMayClose(app);
    askedFromInsideTheHost(app);
    quit(app);
#if defined(__linux__)
    aSurfaceGoneCannotStay(app);
#endif
    oo_app_free(app);
    if (!failures) std::printf("close requests: all passed\n");
    return failures ? 1 : 0;
}
