// The UI thread need not be the main one: an app, a headless window, its state and posted work, all on a thread of their
// own while the main thread runs its run loop - as a Swift test runner's tests do. On macOS the app is made without
// AppKit's main-thread-only menu (it threw: "the app could not start"), and its wakes leave the main run loop alone (a
// post there stopped it, ending the test process). A shown window off the main thread is refused there, saying why.
// Nothing shown.
#include "Fixtures.h"
#include "ooidget_app.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace {
std::atomic<int> failures{ 0 };
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s - %s\n", what, oo_app_last_error());
        ++failures;
    }
}

std::atomic<bool> done{ false };

void stopMainLoop()
{
#ifdef __APPLE__
    // (queued on the main loop, so a stop asked before it runs is not lost)
    CFRunLoopRef main = CFRunLoopGetMain();
    CFRunLoopPerformBlock(main, kCFRunLoopDefaultMode, ^{ CFRunLoopStop(main); });
    CFRunLoopWakeUp(main);
#endif
}

void uiThread()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app made on a thread not the main one");
    if (app) {
        const std::string bundle = fixtures::bundle(), sample = fixtures::state("list");
        OoWindow* window = oo_window_new_headless(app, 400, 300, bundle.c_str(), "list");
        check(window != nullptr, "a headless window on that thread");
        if (window) {
            check(oo_window_set_state(window, sample.c_str()), "its state set (the window to draw again: a wake)");
            check(oo_app_post(app, [](void*) {}, nullptr), "work posted (a wake)");
            oo_window_close(window);
        }
#ifdef __APPLE__
        OoWindow* shown = oo_window_new(app, "tests", 400, 300, bundle.c_str(), "list");
        check(shown == nullptr, "a shown window refused off the main thread");
        check(std::string(oo_app_last_error()).find("main thread") != std::string::npos, "the refusal says why");
        if (shown) oo_window_close(shown);
#endif
        oo_app_free(app);
    }
    done = true;
    stopMainLoop();
}
}

int main()
{
    std::thread ui(uiThread);
#ifdef __APPLE__
    constexpr CFTimeInterval kLimitSeconds = 30;
    // (the main thread waits in its run loop, as a Swift program's async main does: only the UI thread's end stops it)
    const CFRunLoopRunResult ended = CFRunLoopRunInMode(kCFRunLoopDefaultMode, kLimitSeconds, false);
    const bool finishedFirst = done;   // (read before the join: a stop by a wake comes while the UI thread still runs)
    if (ended == kCFRunLoopRunTimedOut) {   // (the UI thread stuck: fail now rather than wait on it forever)
        std::fprintf(stderr, "FAILED: the UI thread still running after %.0f s\n", kLimitSeconds);
        std::_Exit(1);
    }
    ui.join();
    check(ended == kCFRunLoopRunStopped, "the main run loop ran until stopped");
    check(finishedFirst, "the main run loop not stopped by the UI thread's wakes");
#else
    ui.join();
#endif
    if (failures == 0) std::printf("ui thread: ok\n");
    return failures == 0 ? 0 : 1;
}
