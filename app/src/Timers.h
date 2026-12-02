// oo_app_timer_start's timers: one thread sleeps until the earliest is due (a condition variable's timed wait: no
// polling) and hands the tick to the UI thread through the post it was given, so a timer's function runs where the app's
// other calls do - in the app's run loop, or in a headless test's pump.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace ooidget_app {

class Timers {
public:
    // a tick's work brought to the UI thread; false when it could not be (no window to wake): that tick is dropped
    using Post = std::function<bool(std::function<void()>)>;
    explicit Timers(Post post);
    ~Timers();
    Timers(const Timers&) = delete;
    Timers& operator=(const Timers&) = delete;

    // fn on the UI thread after ms, and then every ms while repeat. Any thread. The id (never 0) to stop it by; 0 when ms
    // is 0 or the timers were shut down. A repeating timer whose last tick has not run yet skips the next one, so a busy
    // UI thread is never flooded; a late timer ticks at the next whole period from now, not in a burst to catch up.
    uint64_t start(unsigned ms, bool repeat, std::function<void()> fn);
    // The timer's function is never called after this returns on the UI thread; from another thread, a tick already
    // handed over may still run once. False for an id that is not running (a one-shot that fired, one stopped before).
    bool stop(uint64_t id);
    // every timer stopped and the thread joined, for good (the app is freed: no tick runs after). Any thread; idempotent.
    void shutdown();

private:
    using Clock = std::chrono::steady_clock;
    struct Entry {
        std::chrono::milliseconds period;
        bool repeat;
        std::function<void()> fn;
        std::atomic<bool> live{ true };
        std::atomic<bool> queued{ false };   // (a tick handed to the UI thread has not run yet)
    };
    void run();
    void fire(const std::shared_ptr<Entry>& entry);
    void reschedule(uint64_t id, const Entry& entry, Clock::time_point due, Clock::time_point now);

    Post post_;
    std::mutex lock_;
    std::condition_variable wake_;
    std::map<uint64_t, std::shared_ptr<Entry>> entries_;
    std::multimap<Clock::time_point, uint64_t> due_;
    uint64_t next_ = 0;
    bool stopping_ = false;
    std::thread thread_;   // (started by the first timer)
};

}
