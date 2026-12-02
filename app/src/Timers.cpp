#include "Timers.h"

namespace ooidget_app {

Timers::Timers(Post post) : post_(std::move(post)) {}

Timers::~Timers() { shutdown(); }

uint64_t Timers::start(unsigned ms, bool repeat, std::function<void()> fn)
{
    if (ms == 0 || !fn) return 0;
    auto entry = std::make_shared<Entry>();
    entry->period = std::chrono::milliseconds(ms);
    entry->repeat = repeat;
    entry->fn = std::move(fn);
    std::lock_guard lock(lock_);
    if (stopping_) return 0;
    const uint64_t id = ++next_;
    entries_[id] = entry;
    due_.emplace(Clock::now() + entry->period, id);
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    wake_.notify_one();   // (the new one may be due before the one the thread sleeps for)
    return id;
}

bool Timers::stop(uint64_t id)
{
    std::lock_guard lock(lock_);
    const auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    it->second->live = false;   // (a tick already handed over finds it so and does nothing)
    entries_.erase(it);
    return true;
}

void Timers::shutdown()
{
    {
        std::lock_guard lock(lock_);
        stopping_ = true;
        for (auto& [id, entry] : entries_) entry->live = false;
        entries_.clear();
        due_.clear();
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

// the tick for the UI thread: skipped when the last one has not run (a repeating timer on a busy loop)
void Timers::fire(const std::shared_ptr<Entry>& entry)
{
    if (entry->queued.exchange(true)) return;
    const bool posted = post_([entry] {
        entry->queued = false;
        if (entry->live) entry->fn();
    });
    if (!posted) entry->queued = false;
}

void Timers::reschedule(uint64_t id, const Entry& entry, Clock::time_point due, Clock::time_point now)
{
    auto next = due + entry.period;
    if (next <= now) next = now + entry.period;
    due_.emplace(next, id);
}

void Timers::run()
{
    std::unique_lock lock(lock_);
    while (!stopping_) {
        if (due_.empty()) {
            wake_.wait(lock);
            continue;
        }
        const auto first = due_.begin();
        const auto now = Clock::now();
        if (first->first > now) {
            wake_.wait_until(lock, first->first);
            continue;
        }
        const auto [due, id] = *first;
        due_.erase(first);
        const auto it = entries_.find(id);
        if (it == entries_.end()) continue;   // (stopped while waiting)
        const std::shared_ptr<Entry> entry = it->second;
        if (entry->repeat) reschedule(id, *entry, due, now);
        else entries_.erase(it);
        lock.unlock();   // (post takes the app's lock: never held with ours)
        fire(entry);
        lock.lock();
    }
}

}
