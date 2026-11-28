// A Wayland pointer frame's scroll on one axis as Windows' wheel deltas (WHEEL_DELTA, 120, a notch): a wheel's notches
// (axis_value120's 120ths, a high-resolution wheel's fractions of them) as they are, a touchpad's scroll (axis: surface
// units, ~15 a notch) in proportion - fractions kept for the next frame -, and whether a touchpad's scroll ended this
// frame (axis_stop: the fingers lifted), which the compat layer says on a message of its own (WM_OOIDGET_SCROLLEND) - never
// as a wheel message: a wheel of no delta is no Windows app's to expect.
#pragma once

namespace win32ui {
struct WheelDeltas {
    static constexpr double kNotch = 120, kNotchUnits = 15;   // (a notch's delta; a touchpad's surface units a notch)
    double v120 = 0, value = 0, acc = 0;   // (this frame's notches and surface units; the fraction carried)
    bool notched = false, stopped = false;

    // a frame's outcome: the wheel delta to post (0: none - less than a delta so far, carried) and whether the scroll
    // ended after it
    struct Step {
        int delta = 0;
        bool ended = false;
    };

    void wheel(double v) { v120 += v, notched = true; }   // (axis_value120)
    void axis(double v) { value += v; }   // (axis)
    void stop() { stopped = true; }   // (axis_stop)
    // the frame's step (+: up or right, as Windows'; flip: the axis' own sign turned - vertical), and this frame's
    // events forgotten. A frame with a wheel's notches takes them alone (a touchpad's units in it are a wheel's own echo)
    Step frame(bool flip)
    {
        const double d = notched ? v120 : value * kNotch / kNotchUnits;
        v120 = value = 0;
        notched = false;
        acc += flip ? -d : d;
        Step s{ (int)acc, stopped };
        acc -= s.delta;
        if (stopped) {   // (the fingers lifted: what was left of a delta dropped - the next scroll starts afresh)
            stopped = false;
            acc = 0;
        }
        return s;
    }
};
}
