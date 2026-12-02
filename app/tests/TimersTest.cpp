// The timers behind oo_app_timer_start: each fires when due, a repeating one repeats, a stopped one never ticks, a busy UI
// thread is not flooded, and the thread sleeps between ticks (no polling). The "UI thread" here is this one, running what
// the timers post.
#include "Timers.h"
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <ctime>
#include <thread>

using namespace std::chrono_literals;
using ooidget_app::Timers;

static int failures = 0;
#define CHECK(cond)                                                                                                                                                                                    \
    do {                                                                                                                                                                                               \
        if (!(cond)) {                                                                                                                                                                                 \
            std::fprintf(stderr, "FAILED: %s (line %d)\n", #cond, __LINE__);                                                                                                                           \
            ++failures;                                                                                                                                                                                \
        }                                                                                                                                                                                              \
    } while (0)

namespace {
// what the timers post, to be run by the test's own "UI thread"
struct Loop {
    std::mutex lock;
    std::condition_variable woke;
    std::deque<std::function<void()>> work;
    bool accept = true;

    bool post(std::function<void()> w)
    {
        std::lock_guard l(lock);
        if (!accept) return false;
        work.push_back(std::move(w));
        woke.notify_one();
        return true;
    }
    // runs what arrives for up to `span`; how many ran
    int pump(std::chrono::milliseconds span)
    {
        int ran = 0;
        const auto end = std::chrono::steady_clock::now() + span;
        std::unique_lock l(lock);
        while (woke.wait_until(l, end, [&] { return !work.empty(); })) {
            auto w = std::move(work.front());
            work.pop_front();
            l.unlock();
            w();
            ++ran;
            l.lock();
        }
        return ran;
    }
};

double cpuSeconds()
{
    timespec t{};
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

void oneShot()
{
    Loop loop;
    Timers timers([&](auto w) { return loop.post(std::move(w)); });
    int ticks = 0;
    const auto began = std::chrono::steady_clock::now();
    CHECK(timers.start(40, false, [&] { ++ticks; }) != 0);
    CHECK(loop.pump(10ms) == 0 && ticks == 0);   // (not before it is due)
    CHECK(loop.pump(300ms) == 1 && ticks == 1);
    CHECK(std::chrono::steady_clock::now() - began >= 40ms);
    CHECK(loop.pump(150ms) == 0);   // (once)
    CHECK(timers.start(0, false, [] {}) == 0);   // (no time: refused)
}

void repeating()
{
    Loop loop;
    Timers timers([&](auto w) { return loop.post(std::move(w)); });
    int ticks = 0;
    const uint64_t id = timers.start(20, true, [&] { ++ticks; });
    loop.pump(210ms);
    CHECK(ticks >= 5 && ticks <= 10);
    CHECK(timers.stop(id));
    const int at = ticks;
    CHECK(!timers.stop(id));   // (already stopped)
    loop.pump(100ms);
    CHECK(ticks == at);
}

void stoppedBeforeItRuns()
{
    Loop loop;
    Timers timers([&](auto w) { return loop.post(std::move(w)); });
    int ticks = 0;
    const uint64_t id = timers.start(10, true, [&] { ++ticks; });
    std::this_thread::sleep_for(60ms);   // (a tick is waiting on the loop, not run)
    CHECK(timers.stop(id));
    CHECK(loop.pump(50ms) <= 1 && ticks == 0);   // (it runs, finds the timer stopped, and does nothing)
}

void busyLoopNotFlooded()
{
    Loop loop;
    Timers timers([&](auto w) { return loop.post(std::move(w)); });
    int ticks = 0;
    timers.start(5, true, [&] { ++ticks; });
    std::this_thread::sleep_for(150ms);   // (the UI thread busy: ~30 periods pass)
    CHECK(loop.work.size() == 1);
    loop.pump(1ms);
    CHECK(ticks >= 1 && ticks <= 3);   // (a few at most, though ~30 periods passed)
}

void stopInsideTick()
{
    Loop loop;
    Timers timers([&](auto w) { return loop.post(std::move(w)); });
    int ticks = 0;
    uint64_t id = 0;
    id = timers.start(10, true, [&] {
        ++ticks;
        timers.stop(id);
    });
    loop.pump(120ms);
    CHECK(ticks == 1);
}

void droppedWhenNoWindow()
{
    Loop loop;
    loop.accept = false;
    Timers timers([&](auto w) { return loop.post(std::move(w)); });
    int ticks = 0;
    timers.start(10, true, [&] { ++ticks; });
    std::this_thread::sleep_for(50ms);
    loop.accept = true;   // (a window is there now: the next tick comes)
    CHECK(loop.pump(100ms) >= 1 && ticks >= 1);
}

void shutdown()
{
    Loop loop;
    Timers timers([&](auto w) { return loop.post(std::move(w)); });
    int ticks = 0;
    timers.start(10, true, [&] { ++ticks; });
    std::this_thread::sleep_for(40ms);
    timers.shutdown();
    loop.pump(30ms);   // (a tick handed over before it does nothing)
    CHECK(ticks == 0);
    CHECK(timers.start(10, false, [] {}) == 0);   // (for good)
    timers.shutdown();   // (idempotent)
}

void sleepsBetweenTicks()
{
    Loop loop;
    Timers timers([&](auto w) { return loop.post(std::move(w)); });
    timers.start(1000, false, [] {});
    const double before = cpuSeconds();
    std::this_thread::sleep_for(300ms);
    CHECK(cpuSeconds() - before < 0.03);   // (a timer thread that polled would use more of the 300 ms)
}
}

int main()
{
    oneShot();
    repeating();
    stoppedBeforeItRuns();
    busyLoopNotFlooded();
    stopInsideTick();
    droppedWhenNoWindow();
    shutdown();
    sleepsBetweenTicks();
    if (!failures) std::printf("timers: all passed\n");
    return failures ? 1 : 0;
}
