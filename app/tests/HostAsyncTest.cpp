// oo_app_timer_* and oo_app_file_dialog through the C API on a headless window, pumped as a headless test's run loop is:
// a timer ticks on this thread, a stopped one does not; a dialog is answered by the app's responder, later and once, and a
// headless app with none is told "unavailable"; the same for a reveal in the file manager. Nothing is shown.
#include "Fixtures.h"
#include "ooidget_app.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s - %s\n", what, oo_app_last_error());
        ++failures;
    }
}

// the run loop's turns until done() or the time is up
template <class F> bool pumpUntil(F done, std::chrono::milliseconds limit = std::chrono::milliseconds(2000))
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!done() && std::chrono::steady_clock::now() < end) {
        for (MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&msg);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return done();
}

struct Ticks {
    std::thread::id thread;
    int count = 0;
    bool onUiThread = true;
};
void tick(void* ctx)
{
    auto* t = static_cast<Ticks*>(ctx);
    ++t->count;
    t->onUiThread = t->onUiThread && std::this_thread::get_id() == t->thread;
}

void timers(OoApp* app)
{
    Ticks once{ std::this_thread::get_id() }, many{ std::this_thread::get_id() };
    check(oo_app_timer_start(app, 0, 0, tick, &once) == 0, "no time: refused");
    check(oo_app_timer_start(app, 10, 0, nullptr, &once) == 0, "no function: refused");
    const auto oneShot = oo_app_timer_start(app, 20, 0, tick, &once);
    const auto repeating = oo_app_timer_start(app, 15, 1, tick, &many);
    check(oneShot != 0 && repeating != 0 && oneShot != repeating, "two timers started");
    check(pumpUntil([&] { return once.count >= 1 && many.count >= 3; }), "both tick");
    check(once.onUiThread && many.onUiThread, "ticks run on the thread that pumps");
    check(oo_app_timer_stop(app, repeating) == 1, "the repeating one stopped");
    check(oo_app_timer_stop(app, repeating) == 0, "stopped once");
    const int at = many.count;
    pumpUntil([] { return false; }, std::chrono::milliseconds(80));
    check(many.count == at && once.count == 1, "no tick after a stop, a one-shot once");
    // a timer started from another thread, ticking here
    Ticks other{ std::this_thread::get_id() };
    std::thread([&] { oo_app_timer_start(app, 10, 0, tick, &other); }).join();
    check(pumpUntil([&] { return other.count == 1; }), "a timer started on another thread ticks on this one");
    static Ticks leftover;
    oo_app_timer_start(app, 5000, 1, tick, &leftover);   // (stopped by oo_app_free)
}

struct Answer { std::vector<std::string> got; };
void told(void* ctx, const char* answer) { static_cast<Answer*>(ctx)->got.push_back(answer); }

Answer pending;

void dialogs(OoApp* app)
{
    Answer none, chosen;
    check(oo_app_file_dialog(app, "{\"kind\":\"nope\"}", told, &none) == 0, "a bad request refused");
    check(oo_app_file_dialog(app, "{\"kind\":\"open\"}", told, &none) == 1, "a request taken");
    check(none.got.empty(), "never answered from inside the call");
    check(pumpUntil([&] { return !none.got.empty(); }), "answered later");
    check(none.got.size() == 1 && none.got[0].find("\"unavailable\"") != std::string::npos, "headless, no responder: unavailable");

    std::string heard;
    oo_app_set_file_dialog_responder(
        app,
        [](void* ctx, const char* request) -> const char* {
            *static_cast<std::string*>(ctx) = request;
            return "{\"paths\":[\"/tmp/a.png\"],\"filter\":0}";
        },
        &heard);
    check(oo_app_file_dialog(app, "{\"kind\":\"save\",\"name\":\"a.png\",\"filters\":[{\"name\":\"PNG\",\"patterns\":[\"*.png\"]}]}", told, &chosen) == 1, "save asked for");
    check(pumpUntil([&] { return !chosen.got.empty(); }), "the responder answered");
    check(chosen.got.size() == 1 && chosen.got[0].find("\"chosen\"") != std::string::npos && chosen.got[0].find("/tmp/a.png") != std::string::npos, "its paths told");
    check(heard.find("\"save\"") != std::string::npos && heard.find("a.png") != std::string::npos, "the responder was shown the request");
    oo_app_set_file_dialog_responder(app, nullptr, nullptr);
    // (asked for, the app freed before the loop ran it: told "unavailable", never a panel)
    check(oo_app_file_dialog(app, "{\"kind\":\"folder\"}", told, &pending) == 1, "a dialog asked for before the end");
}

// oo_app_reveal: refused when bad, answered later and once, "missing" for what is not there, "unavailable" headless with no
// responder, the responder's answer otherwise (and shown the path as the host cleaned it)
void reveals(OoApp* app)
{
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "ooidget-host-async-reveal.txt";
    std::ofstream(file) << "x";
    const std::string request = "{\"path\":\"" + file.string() + "\"}";
    Answer none, missing, shown;
    check(oo_app_reveal(app, "{\"path\":\"relative.txt\"}", told, &none) == 0, "a relative path refused");
    check(oo_app_reveal(app, "{}", told, &none) == 0, "no path refused");
    check(oo_app_reveal(app, request.c_str(), nullptr, &none) == 0, "no function to tell refused");
    check(oo_app_reveal(app, request.c_str(), told, &none) == 1, "a request taken");
    check(none.got.empty(), "never answered from inside the call");
    check(pumpUntil([&] { return !none.got.empty(); }), "answered later");
    check(none.got.size() == 1 && none.got[0].find("\"unavailable\"") != std::string::npos, "headless, no responder: unavailable");
    check(oo_app_reveal(app, "{\"path\":\"/nonexistent/ooidget/none.txt\"}", told, &missing) == 1, "a missing path taken");
    check(pumpUntil([&] { return !missing.got.empty(); }) && missing.got[0].find("\"missing\"") != std::string::npos, "a path that is not there: missing");

    std::string heard;
    oo_app_set_reveal_responder(
        app,
        [](void* ctx, const char* asked) -> const char* {
            *static_cast<std::string*>(ctx) = asked;
            return "{\"status\":\"shown\"}";
        },
        &heard);
    check(oo_app_reveal(app, request.c_str(), told, &shown) == 1, "a reveal asked for");
    check(pumpUntil([&] { return !shown.got.empty(); }), "the responder answered");
    check(shown.got.size() == 1 && shown.got[0].find("\"shown\"") != std::string::npos, "its answer told");
    check(heard.find(file.string()) != std::string::npos && heard.find("\"select\":true") != std::string::npos, "the responder was shown the path and select");
    oo_app_set_reveal_responder(app, nullptr, nullptr);
    std::filesystem::remove(file);
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    if (!app) return 1;
    const std::string bundle = fixtures::bundle(), sample = fixtures::state("list");
    check(oo_app_timer_start(app, 10, 0, [](void*) {}, nullptr) != 0, "a timer needs no window to be started (its ticks wait for one)");
    Answer noWindow;
    check(oo_app_reveal(app, "{\"path\":\"/tmp\"}", told, &noWindow) == 0, "a reveal with no window is refused");
    check(std::string(oo_app_last_error()).find("no window") != std::string::npos, "and says why");
    OoWindow* window = oo_window_new_headless(app, 400, 300, bundle.c_str(), "list");
    check(window != nullptr, "a headless window");
    if (window) {
        timers(app);
        dialogs(app);
        reveals(app);
        oo_window_close(window);
    }
    oo_app_free(app);
    check(pending.got.size() == 1 && pending.got[0].find("\"unavailable\"") != std::string::npos, "freed with a dialog pending: told unavailable, once");
    if (!failures) std::printf("host async: all passed\n");
    return failures ? 1 : 0;
}
