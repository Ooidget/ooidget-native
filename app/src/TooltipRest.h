// When a part's tooltip shows in a window: once the pointer has rested on the part, until it leaves it or a button or
// key is pressed or the wheel turned - then not again until it comes to another part. Where it stands and how it looks
// are the host's (OoidgetHost::drawThemedTooltip).
#pragma once
#include "OoidgetHost.h"
#include <string>

namespace ooidget_app {

inline constexpr unsigned kTooltipMs = 500;   // (the rest before it shows)

class TooltipRest {
public:
    // what the timer is to do after an input: nothing, start again (another part to rest on), or stop
    enum class Timer { keep, start, stop };
    // after an input the host was given; `pressed`: it was a press, a key or the wheel
    Timer follow(const ooidget_ui::OoidgetHost& host, bool pressed)
    {
        std::string text;
        ooidget::Rect part;
        const bool over = host.tooltip(text, part) && !host.pressed();
        if (over && !same(part)) {
            part_ = part;
            state_ = pressed ? State::dismissed : State::waiting;
            return pressed ? Timer::stop : Timer::start;
        }
        if (pressed || host.pressed()) state_ = State::dismissed;
        else if (!over) {
            part_ = {};
            state_ = State::none;
        } else return Timer::keep;
        return Timer::stop;
    }
    void rested()
    {
        if (state_ == State::waiting) state_ = State::shown;
    }
    bool shown() const { return state_ == State::shown; }

private:
    enum class State { none, waiting, shown, dismissed };
    bool same(const ooidget::Rect& r) const { return state_ != State::none && r.x == part_.x && r.y == part_.y && r.w == part_.w && r.h == part_.h; }
    State state_ = State::none;
    ooidget::Rect part_;
};

}
