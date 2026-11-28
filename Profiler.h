// ooidget_ui::Profiler - where an app's time goes, measured where it is spent: named timings (a frame, a render of a kind, a
// load) kept as their last, a running mean, the worst and how many - from any thread. Cheap: a clock read either side and
// a short lock. What an editor's profile readout and its MCP tool show; what optimising is checked against.
#pragma once
#include "Trace.h"
#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>
#include <set>
#include <string>

namespace ooidget_ui {

class Profiler {
public:
    struct Stat {
        double last = 0, mean = 0, worst = 0;
        unsigned long long count = 0;
    };
    static Profiler& global()
    {
        static Profiler p;
        return p;
    }
    void add(const std::string& name, double ms)
    {
        std::lock_guard l(m_);
        Stat& s = stats_[name];
        s.last = ms;
        s.worst = std::max(s.worst, ms);
        s.mean = s.count ? s.mean + (ms - s.mean) * .1 : ms;
        ++s.count;   // (the mean: the last ten or so, weighted)
    }
    std::map<std::string, Stat> snapshot() const
    {
        std::lock_guard l(m_);
        return stats_;
    }
    void reset()
    {
        std::lock_guard l(m_);
        stats_.clear();
    }

private:
    mutable std::mutex m_;
    std::map<std::string, Stat> stats_;
};

// a name kept for a trace capture's lifetime (a scope's name made at run time): interned, once a name
inline const char* traceName(const std::string& n)
{
    static std::mutex m;
    static std::set<std::string> names;
    std::lock_guard l(m);
    return names.insert(n).first->c_str();
}
// a scope timed: its name's stat gets how long it ran - and, while a trace capture runs, it is one of its scopes
class ProfileScope {
public:
    explicit ProfileScope(std::string name) : name_(std::move(name)), t0_(std::chrono::steady_clock::now()), trace_(trace::active() ? traceName(name_) : "") {}
    ~ProfileScope() { Profiler::global().add(name_, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0_).count()); }
    ProfileScope(const ProfileScope&) = delete;
    ProfileScope& operator=(const ProfileScope&) = delete;

private:
    std::string name_;
    std::chrono::steady_clock::time_point t0_;
    trace::Scope trace_;
};

}
