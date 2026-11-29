// oo_app_post's queue: work waits here until the UI thread runs it. Work whose wake-up could not be sent is never kept,
// so the caller that was told "not posted" may free what the work refers to.
#pragma once
#include <deque>
#include <functional>
#include <mutex>

namespace ooidget_app {

class PostQueue {
public:
    // work queued and the UI thread woken by wake() (called under the queue's lock, so the UI thread cannot take the work
    // before it is known to be posted); false, with nothing queued, when wake fails
    bool post(std::function<void()> work, const std::function<bool()>& wake)
    {
        std::lock_guard lock(mutex_);
        queue_.push_back(std::move(work));
        if (wake()) return true;
        queue_.pop_back();
        return false;
    }

    // everything queued, taken to be run (on the UI thread)
    std::deque<std::function<void()>> take()
    {
        std::deque<std::function<void()>> now;
        std::lock_guard lock(mutex_);
        now.swap(queue_);
        return now;
    }

    size_t size()
    {
        std::lock_guard lock(mutex_);
        return queue_.size();
    }

private:
    std::mutex mutex_;
    std::deque<std::function<void()>> queue_;
};

}
