#include "Widgets.h"
#include <chrono>
#include <cwctype>
#include <functional>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ooidget_ui {
TooltipLayout tooltipLayout(Rect anchor, Rect bounds, float textWidth)
{
    // Canvas::text requires half a pixel beyond natural width to avoid ellipsis.
    const float width = std::min(std::max(0.f, bounds.w - 12), std::ceil(textWidth) + 24.f);
    const float cx = anchor.x + anchor.w / 2;
    const float x = std::clamp(cx - width / 2, bounds.x + 6, bounds.x + bounds.w - width - 6);
    const bool above = anchor.y - 34 >= bounds.y + 4;
    const float y = std::clamp(above ? anchor.y - 34 : anchor.y + anchor.h + 6, bounds.y + 4, std::max(bounds.y + 4, bounds.y + bounds.h - 32));
    return { { x, y, width, 28 }, std::clamp(cx, x + 12, std::max(x + 12, x + width - 12)), above };
}

void tooltip(Canvas& canvas, Rect anchor, Rect bounds, std::wstring_view text, float size)
{
    const auto layout = tooltipLayout(anchor, bounds, canvas.textWidth(text, size));
    const auto box = layout.box;
    constexpr uint32_t top = 0x24232b, bottom = palette::flatBody;
    canvas.shadow(box, 7, 4, .18f);
    canvas.gradient(box, top, bottom, 1, 1, 7);
    canvas.gradient({ box.x + 1, box.y + 1, box.w - 2, box.h * .48f }, 0xffffff, 0xffffff, .05f, 0, 6);
    canvas.outline(box, 0xffffff, 1, 7, .10f);
    canvas.line(box.x + 7, box.y + 1.5f, box.x + box.w - 7, box.y + 1.5f, 0xffffff, 1, .07f);
    const float x = layout.arrowX, y = layout.above ? box.y + box.h : box.y;
    const float direction = layout.above ? 6.f : -6.f, inset = layout.above ? -1.f : 1.f;
    canvas.polygon({ x - 6, y + inset, x + 6, y + inset, x, y + direction }, layout.above ? bottom : top, 1);
    canvas.line(x - 6, y, x, y + direction, 0xffffff, 1, .10f);
    canvas.line(x, y + direction, x + 6, y, 0xffffff, 1, .10f);
    canvas.text({ box.x + 11, box.y, box.w - 22, box.h }, text, size, theme::text);
}

bool TooltipHover::ready(Rect anchor, bool hovered, double seconds)
{
    if (!hovered) {
        reset();
        return false;
    }
    if (since < 0 || anchor.x != previous.x || anchor.y != previous.y || anchor.w != previous.w || anchor.h != previous.h) {
        previous = anchor;
        since = seconds;
    }
    return seconds - since >= .35;
}

// --- Buttons ---------------------------------------------------------------------------------------------------------
bool buttonHasFace(const ButtonLook& b) { return b.primary || b.dialog || (b.hover && b.enabled); }
uint32_t buttonInk(const ButtonLook& b)
{
    if (!b.enabled) return 0x5c5966;
    if (b.primary) return 0xffffff;
    return b.active ? theme::accent : theme::text;
}
void buttonFace(Canvas& c, Rect r, const ButtonLook& b)
{
    if (b.primary) {
        c.fill(r, !b.enabled ? 0x2a3a5c : b.hover ? palette::blueHot : palette::blue, 1, b.radius);
        return;
    }
    if (!buttonHasFace(b)) return;
    if (b.dialog) {
        c.fill(r, 0xffffff, !b.enabled ? .04f : b.hover ? .14f : .08f, b.radius);
        c.outline(r, 0xffffff, 1, b.radius, .08f);
    }   // (gray: never see-through)
    else
        c.raised(r, b.radius, 0x2a2732, true, b.active);
}

// --- Stepper ---------------------------------------------------------------------------------------------------------
StepperLayout stepperLayout(Rect r, float arrowW)
{
    const float a = arrowW > 0 ? arrowW : r.h;
    return { { r.x, r.y, a, r.h }, { r.x + a, r.y, r.w - 2 * a, r.h }, { r.x + r.w - a, r.y, a, r.h } };
}
StepperPart stepperPart(const StepperLayout& s, float x, float y)
{
    if (s.prev.contains(x, y)) return StepperPart::Prev;
    if (s.next.contains(x, y)) return StepperPart::Next;
    if (s.name.contains(x, y)) return StepperPart::Name;
    return StepperPart::None;
}
void chevron(Canvas& c, float cx, float cy, float size, int dir, uint32_t col, float width)
{
    const float h = size / 2, q = size / 4;   // an open V, `size` across its arms
    std::vector<float> p;
    switch (dir & 3) {
    case 0: p = { cx - q, cy - h, cx + q, cy, cx - q, cy + h }; break;
    case 1: p = { cx - h, cy - q, cx, cy + q, cx + h, cy - q }; break;
    case 2: p = { cx + q, cy - h, cx - q, cy, cx + q, cy + h }; break;
    default: p = { cx - h, cy + q, cx, cy - q, cx + h, cy + q }; break;
    }
    c.polyline(p, col, width);
}
void stepper(Canvas& c, Rect r, std::wstring_view name, StepperPart hover, bool open, float size)
{
    const auto s = stepperLayout(r);
    auto face = [&](Rect f, bool on) {
        if (on) c.fill(f, 0xffffff, .08f, 5);
    };
    face(s.prev, hover == StepperPart::Prev);
    face(s.next, hover == StepperPart::Next);
    face(s.name, hover == StepperPart::Name || open);
    const float cs = std::round(std::min(10.f, r.h * .36f));
    chevron(c, s.prev.x + s.prev.w / 2, r.y + r.h / 2, cs, 2, hover == StepperPart::Prev ? theme::text : theme::dim);
    chevron(c, s.next.x + s.next.w / 2, r.y + r.h / 2, cs, 0, hover == StepperPart::Next ? theme::text : theme::dim);
    c.text({ s.name.x + 6, r.y - 1, s.name.w - 12, r.h }, name, size, theme::text, false, true);
}

// --- Controls --------------------------------------------------------------------------------------------------------
namespace {
uint32_t mixc(uint32_t a, uint32_t b, float t)   // a towards b by t
{
    uint32_t o = 0;
    for (int s = 0; s < 24; s += 8) o |= (uint32_t)std::lround(((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t) << s;
    return o;
}
constexpr uint32_t kTrack = 0x34313b, kBody = 0x1a1820;

// what a knob or fader draws with: the canvas, its look, its ink (the colour, lit when hot, dim when disabled) and the
// texts under it
struct ControlDraw {
    Canvas& c;
    const ControlLook& k;
    uint32_t col;
    std::wstring_view label, valueText;
    // (one line: the value while hot, else the label - in idle)
    void caption(Rect lab, float size, uint32_t idle, bool centred = true) const
    {
        if (k.hot && !valueText.empty()) c.text(lab, valueText, size, col, false, centred);
        else if (!label.empty()) c.text(lab, label, size, idle, false, centred);
    }
};
uint32_t controlInk(const ControlLook& k) { return k.enabled ? (k.hot ? mixc(k.colour, 0xffffff, .2f) : k.colour) : theme::dim; }
}

Rect knobCircle(Rect r)
{
    const bool two = r.h - 32 >= .75f * r.w;   // (two lines under it - name, value - when that costs the circle at most a quarter)
    const float d = std::min(r.w, r.h - (two ? 32 : 18));
    return { r.x + (r.w - d) / 2, r.y, d, d };
}

namespace {
struct KnobRing { float cx, cy, rad, w; };
KnobRing knobRing(Rect r)   // (as knob() draws it)
{
    const Rect o = knobCircle(r);
    return { o.x + o.w / 2, o.y + o.h / 2, o.w / 2 - 2, std::max(2.f, o.w * .085f) };
}

// the hardware's knob: a ring of ticks (lit in the ink up to the value), a black skirt, a silver cap
void hardwareKnob(const ControlDraw& d, const KnobRing& g, float v)
{
    Canvas& c = d.c;
    const ControlLook& k = d.k;
    const float cx = g.cx, cy = g.cy, rad = g.rad;
    const float to = -135 + 270 * v;
    const uint32_t c2 = k.colour2 ? k.colour2 : d.col;
    for (int i = 0; i <= 20; ++i) {
        const float deg = -135 + 270 * i / 20.f, a = (deg - 90) * std::numbers::pi_v<float> / 180;
        const bool major = i % 5 == 0, lit = k.bipolar ? (deg >= std::min(0.f, to) && deg <= std::max(0.f, to)) : deg <= to + .01f;
        const float r0 = rad * (major ? .8f : .86f);
        c.line(cx + std::cos(a) * r0, cy + std::sin(a) * r0, cx + std::cos(a) * rad, cy + std::sin(a) * rad, lit && k.enabled ? mixc(d.col, c2, i / 20.f) : 0xd8d8d8, major ? 2.f : 1.4f,
               lit ? 1.f : .55f);
    }
    const float sk = rad * .72f, cap = rad * .5f;
    c.shadow({ cx - sk, cy - sk + 2, sk * 2, sk * 2 }, sk, 6, .6f);
    c.gradient({ cx - sk, cy - sk, sk * 2, sk * 2 }, 0x2a2b2f, 0x08080a, 1, 1, sk);
    c.gradient({ cx - cap, cy - cap, cap * 2, cap * 2 }, k.hot ? 0xffffff : 0xf2f2ef, 0xa9adb4, 1, 1, cap);
    c.arc(cx, cy, cap - .5f, 110, 250, 0x000000, 1, .25f, true);
    const float a = (to - 90) * std::numbers::pi_v<float> / 180;
    c.line(cx + std::cos(a) * cap * .15f, cy + std::sin(a) * cap * .15f, cx + std::cos(a) * cap * .95f, cy + std::sin(a) * cap * .95f, 0x1a1a1c, std::max(1.5f, cap * .14f));
    c.line(cx + std::cos(a) * cap * 1.08f, cy + std::sin(a) * cap * 1.08f, cx + std::cos(a) * sk * .95f, cy + std::sin(a) * sk * .95f, 0xf0f0f0, 1.5f);
}

// the flat knob's value, swept from `from` to `to` on its track: in the ink, or a gradient along the sweep
void knobSweep(const ControlDraw& d, const KnobRing& g, float from, float to)
{
    Canvas& c = d.c;
    const ControlLook& k = d.k;
    const float cx = g.cx, cy = g.cy, rad = g.rad, w = g.w;
    if (!k.colour2 || !k.enabled) c.arc(cx, cy, rad, std::min(from, to), std::max(from, to), d.col, w, 1, true);
    else {   // a gradient along the sweep: short overlapping arcs, colour at the start to colour2 at the end of the range
        const float a0 = std::min(from, to), a1 = std::max(from, to);
        const uint32_t c2 = k.hot ? mixc(k.colour2, 0xffffff, .2f) : k.colour2;
        const int n = std::max(2, (int)((a1 - a0) / 4));
        for (int i = 0; i < n; ++i) {
            const float s0 = a0 + (a1 - a0) * i / n, s1 = a0 + (a1 - a0) * (i + 1) / n;
            const float t = ((s0 + s1) / 2 + 135) / 270;   // (by place on the dial: the same colour at the same angle)
            c.arc(cx, cy, rad, s0, std::min(a1, s1 + .8f), mixc(d.col, c2, std::clamp(t, 0.f, 1.f)), w, 1, i == 0 || i == n - 1);
        }
    }
}

// the flat knob's cap: between flat and real - a soft shadow, lit from above (a gradient), a thin light rim on its upper
// edge; then its pointer at `to`
void knobCap(const ControlDraw& d, const KnobRing& g, float to)
{
    Canvas& c = d.c;
    const ControlLook& k = d.k;
    const float cx = g.cx, cy = g.cy, rad = g.rad, w = g.w;
    {
        const float br = rad - w - 2;
        const Rect b{ cx - br, cy - br, br * 2, br * 2 };
        c.shadow({ b.x, b.y + 2, b.w, b.h }, br, 6, .5f);
        c.gradient(b, k.hot ? 0x4a4d5a : 0x3e414c, 0x17181d, 1, 1, br);
        c.arc(cx, cy, br - .5f, -70, 70, 0xffffff, 1, .12f, true);
        c.circle(cx, cy, br * .72f, 0x24262d, .55f);
    }
    const float a = (to - 90) * std::numbers::pi_v<float> / 180, ri = rad - w - 3;
    c.line(cx + std::cos(a) * ri * .3f, cy + std::sin(a) * ri * .3f, cx + std::cos(a) * ri * .92f, cy + std::sin(a) * ri * .92f, k.hot ? 0xffffff : 0xeeeaf4, std::max(1.5f, w * .6f));
}

// the flat knob's texts under its circle o: two lines - the label, the value - when there is room, else one
void knobLabels(const ControlDraw& d, Rect r, Rect o)
{
    const ControlLook& k = d.k;
    const float below = r.y + r.h - (o.y + o.h + 1);
    if (below >= 26) {   // two lines: the label, the value
        const Rect l1{ r.x - 8, o.y + o.h + 1, r.w + 16, 16 }, l2{ r.x - 8, o.y + o.h + 16, r.w + 16, 15 };
        if (!d.label.empty()) d.c.text(l1, d.label, 12, k.enabled ? (k.hot ? theme::text : 0xb8b3c6) : 0x5c5966, false, true);
        if (!d.valueText.empty()) d.c.text(l2, d.valueText, 11, k.hot ? d.col : 0x77738a, false, true);
    } else d.caption({ r.x - 6, o.y + o.h + 1, r.w + 12, std::max(14.f, below) }, 12, k.enabled ? 0xa8a3b6 : 0x5c5966);
}
}

void knob(Canvas& c, Rect r, float v, const ControlLook& k, std::wstring_view label, std::wstring_view valueText)
{
    v = std::clamp(v, 0.f, 1.f);
    const Rect o = knobCircle(r);
    const KnobRing g = knobRing(r);
    const ControlDraw d{ c, k, controlInk(k), label, valueText };
    if (k.style == 1) {
        hardwareKnob(d, g, v);
        return;
    }
    c.arc(g.cx, g.cy, g.rad, -135, 135, kTrack, g.w, 1, true);
    const float from = k.bipolar ? 0.f : -135.f, to = -135 + 270 * v;
    if (std::abs(to - from) > .5f) knobSweep(d, g, from, to);
    knobCap(d, g, to);
    knobLabels(d, r, o);
}

// --- Modulation ------------------------------------------------------------------------------------------------------
float knobAngle(float v) { return -135 + 270 * std::clamp(v, 0.f, 1.f); }

RingGeometry modRingGeometry(Rect r, int lane)
{
    const KnobRing k = knobRing(r);
    const float w = std::max(1.5f, k.w * .45f);
    if (lane <= 0) return { k.cx, k.cy, k.rad - k.w / 2 - 1 - w / 2, w };   // (in the gap: the body starts at rad - w - 2)
    return { k.cx, k.cy, k.rad + k.w / 2 + 1 + w / 2, w };
}

void modRingSpan(Canvas& c, Rect r, int lane, float from, float to, uint32_t colour, bool hot)
{
    const RingGeometry g = modRingGeometry(r, lane);
    const float a = knobAngle(std::min(from, to)), b = knobAngle(std::max(from, to));
    if (b - a < .5f) {
        const float t = (a - 90) * std::numbers::pi_v<float> / 180;
        c.circle(g.cx + std::cos(t) * g.radius, g.cy + std::sin(t) * g.radius, g.width * .6f, colour, hot ? .9f : .55f);
        return;
    }
    c.arc(g.cx, g.cy, g.radius, a, b, colour, g.width, hot ? .75f : .42f, true);
}

void modRingNow(Canvas& c, Rect r, float base, float now, uint32_t colour)
{
    const RingGeometry g = modRingGeometry(r, 0);
    const float a = knobAngle(std::min(base, now)), b = knobAngle(std::max(base, now));
    if (b - a > .5f) c.arc(g.cx, g.cy, g.radius, a, b, mixc(colour, 0xffffff, .25f), g.width, 1, true);
    const KnobRing k = knobRing(r);
    const float t = (knobAngle(now) - 90) * std::numbers::pi_v<float> / 180;
    const float x = k.cx + std::cos(t) * k.rad, y = k.cy + std::sin(t) * k.rad;
    c.circle(x, y, k.w * .5f + 1.2f, kBody);
    c.circle(x, y, k.w * .5f + .4f, mixc(colour, 0xffffff, .35f));
}

bool modRingHit(Rect r, int lanes, float x, float y)
{
    if (lanes <= 0) return false;
    const KnobRing k = knobRing(r);
    const float d = std::hypot(x - k.cx, y - k.cy);
    const RingGeometry in = modRingGeometry(r, 0);
    if (d >= in.radius - in.width / 2 - 3.5f && d < k.rad - k.w / 2) return true;   // (lane 0 and the body's rim, to the track's inner edge)
    if (lanes > 1) {
        const RingGeometry out = modRingGeometry(r, 1);
        if (d > k.rad + k.w / 2 && d <= out.radius + out.width / 2 + 2) return true;
    }
    return false;
}

void sourceButton(Canvas& c, Rect r, uint32_t colour, bool hot, bool dragging, bool inUse)
{
    const float cx = r.x + r.w / 2, cy = r.y + r.h / 2, rad = std::min(r.w, r.h) / 2 - 1;
    c.circle(cx, cy, rad, colour, dragging ? .35f : hot ? .30f : .18f);
    c.arc(cx, cy, rad - .75f, -180, 180, colour, 1.5f, hot || dragging ? 1.f : .8f);
    // four arrows from the centre: "drag me"
    const uint32_t ink = hot || dragging ? mixc(colour, 0xffffff, .55f) : colour;
    const float s = rad * .55f, h = rad * .22f;
    c.line(cx - s, cy, cx + s, cy, ink, 1.4f);
    c.line(cx, cy - s, cx, cy + s, ink, 1.4f);
    for (int q = 0; q < 4; ++q) {
        const float dx = q == 0 ? 1.f : q == 1 ? -1.f : 0.f, dy = q == 2 ? 1.f : q == 3 ? -1.f : 0.f;
        const float tx = cx + dx * s, ty = cy + dy * s;
        c.polygon({ tx + dx * h, ty + dy * h, tx - dx * h * .4f - dy * h, ty - dy * h * .4f - dx * h, tx - dx * h * .4f + dy * h, ty - dy * h * .4f + dx * h }, ink);
    }
    if (inUse) {
        c.circle(r.x + r.w - 3, r.y + 3, 3.4f, kBody);
        c.circle(r.x + r.w - 3, r.y + 3, 2.4f, mixc(colour, 0xffffff, .3f));
    }
}

void dropTarget(Canvas& c, Rect r, uint32_t colour, bool over, float radius)
{
    if (over) c.fill(r, colour, .14f, radius);
    c.outline(r, colour, over ? 2.f : 1.f, radius, over ? 1.f : .55f);
}

void dragCable(Canvas& c, float x0, float y0, float x, float y, uint32_t colour)
{
    c.line(x0, y0, x, y, colour, 1.5f, .7f);
    c.circle(x, y, 6, colour, .35f);
    c.circle(x, y, 3, mixc(colour, 0xffffff, .4f));
}

void amountSlider(Canvas& c, Rect r, float amount, uint32_t colour, bool hot, bool bypassed)
{
    amount = std::clamp(amount, -1.f, 1.f);
    const float th = 4, ty = r.y + r.h / 2 - th / 2, mid = r.x + r.w / 2;
    c.fill({ r.x, ty, r.w, th }, kTrack, 1, 2);
    const uint32_t col = bypassed ? theme::dim : hot ? mixc(colour, 0xffffff, .2f) : colour;
    const float x = mid + amount * r.w / 2;
    c.fill({ std::min(mid, x), ty, std::abs(x - mid), th }, col, bypassed ? .5f : 1, 2);
    c.line(mid, r.y + 2, mid, r.y + r.h - 2, 0xffffff, 1, .18f);
    c.circle(x, r.y + r.h / 2, hot ? 5.5f : 4.5f, bypassed ? 0x77738a : theme::text);
}

Rect faderTrack(Rect r, bool vertical)
{
    if (vertical) {
        const float lab = 16, cap = 8;
        return { r.x + r.w / 2 - 2, r.y + cap, 4, std::max(8.f, r.h - lab - 2 * cap) };
    }
    const float lab = std::min(60.f, r.w * .3f), cap = 6;
    return { r.x + lab + cap, r.y + r.h / 2 - 2, std::max(8.f, r.w - lab - 2 * cap), 4 };
}

float faderValueAt(Rect r, bool vertical, float x, float y)
{
    const Rect t = faderTrack(r, vertical);
    return std::clamp(vertical ? 1 - (y - t.y) / t.h : (x - t.x) / t.w, 0.f, 1.f);
}

namespace {
// the hardware's fader, on its track t: a black slot, a ladder of ticks beside it, a black cap with a white line
void hardwareFader(const ControlDraw& d, Rect r, Rect t, float v)
{
    Canvas& c = d.c;
    const ControlLook& k = d.k;
    const float sx = r.x + r.w * .6f, top = t.y, h = t.h, y = top + h * (1 - v);
    for (int i = 0; i <= 10; ++i) {
        const float ty = top + h * i / 10.f;
        c.line(r.x + r.w * .08f, ty, r.x + r.w * .3f, ty, 0xe8e8e8, 1.6f, i == 0 || i == 10 || i == 5 ? 1.f : .7f);
    }
    c.fill({ sx - 2.5f, top - 3, 5, h + 6 }, 0x050506, 1, 2.5f);
    const float y0 = k.bipolar ? top + h / 2 : top + h;
    if (k.enabled) c.gradient({ sx - 1, std::min(y, y0), 2, std::abs(y0 - y) }, k.colour2 ? k.colour2 : d.col, d.col, 1, 1, 1);
    const float cw = std::min(r.w * .8f, 26.f), ch = std::max(10.f, std::min(16.f, h * .12f));
    const Rect cap{ sx - cw / 2, y - ch / 2, cw, ch };
    c.shadow({ cap.x, cap.y + 2, cap.w, cap.h }, 2, 6, .65f);
    c.gradient(cap, k.hot ? 0x4a4b50 : 0x36373c, 0x0b0b0d, 1, 1, 2);
    c.line(cap.x + 1, y, cap.x + cap.w - 1, y, 0xf4f4f4, 2);
    d.caption({ r.x - 4, r.y + r.h - 15, r.w + 8, 15 }, 12, 0xd8d8d8);
}

// the flat vertical fader's fill, cap and caption
void verticalFader(const ControlDraw& d, Rect r, Rect t, float v)
{
    Canvas& c = d.c;
    const ControlLook& k = d.k;
    const uint32_t col = d.col;
    const float y = t.y + t.h * (1 - v), y0 = k.bipolar ? t.y + t.h / 2 : t.y + t.h;
    const Rect f{ t.x, std::min(y, y0), t.w, std::abs(y0 - y) };
    if (k.colour2 && k.enabled)
        c.gradient(f, mixc(col, k.hot ? mixc(k.colour2, 0xffffff, .2f) : k.colour2, 1 - (f.y - t.y) / std::max(1.f, t.h)), col, 1, 1, 2);   // (the gradient by height: the top end the warmer)
    else c.fill(f, col, 1, 2);
    const Rect cap{ r.x + r.w / 2 - std::min(11.f, r.w / 2 - 1), y - 4, std::min(22.f, r.w - 2), 8 };
    c.shadow({ cap.x, cap.y + 2, cap.w, cap.h }, 2, 5, .55f);
    c.gradient(cap, k.hot ? 0x6a6d7a : 0x5a5d68, 0x24262d, 1, 1, 2);   // (a lit cap, as the knob's)
    c.line(cap.x + 2, cap.y + .5f, cap.x + cap.w - 2, cap.y + .5f, 0xffffff, 1, .18f);
    c.line(cap.x + 3, y, cap.x + cap.w - 3, y, k.colour2 ? k.colour2 : col, 1.5f);
    d.caption({ r.x - 4, r.y + r.h - 15, r.w + 8, 15 }, 12, 0xa8a3b6);
}

// the flat horizontal fader's fill, cap and caption (left of the track)
void horizontalFader(const ControlDraw& d, Rect r, Rect t, float v)
{
    Canvas& c = d.c;
    const ControlLook& k = d.k;
    const float x = t.x + t.w * v, x0 = k.bipolar ? t.x + t.w / 2 : t.x;
    c.fill({ std::min(x, x0), t.y, std::abs(x - x0), t.h }, d.col, 1, 2);
    const Rect cap{ x - 4, r.y + r.h / 2 - std::min(9.f, r.h / 2 - 1), 8, std::min(18.f, r.h - 2) };
    c.fill(cap, k.hot ? 0x4a4656 : 0x3a3744, 1, 2);
    c.line(x, cap.y + 3, x, cap.y + cap.h - 3, d.col, 1.5f);
    d.caption({ r.x, r.y, std::min(60.f, r.w * .3f), r.h }, 10.5f, 0xa8a3b6, false);
}
}

void fader(Canvas& c, Rect r, float v, const ControlLook& k, bool vertical, std::wstring_view label, std::wstring_view valueText)
{
    v = std::clamp(v, 0.f, 1.f);
    const Rect t = faderTrack(r, vertical);
    const ControlDraw d{ c, k, controlInk(k), label, valueText };
    if (k.style == 1 && vertical) {
        hardwareFader(d, r, t, v);
        return;
    }
    c.fill(t, kTrack, 1, 2);
    if (vertical) verticalFader(d, r, t, v);
    else horizontalFader(d, r, t, v);
}

void led(Canvas& c, float cx, float cy, float rad, bool on, uint32_t colour)
{
    if (on) {
        c.glow(cx, cy, rad * 3, colour, .35f);
        c.circle(cx, cy, rad, colour);
        c.circle(cx - rad * .3f, cy - rad * .3f, rad * .35f, 0xffffff, .5f);
    } else {
        c.circle(cx, cy, rad, mixc(colour, 0x000000, .75f));
        c.ellipseOutline(cx, cy, rad, rad, 0x000000, 1, .5f);
    }
}

void toggle(Canvas& c, Rect r, bool on, const ControlLook& k, std::wstring_view label)
{
    if (k.hot) c.fill(r, 0xffffff, .06f, 5);
    led(c, r.x + 10, r.y + r.h / 2, 4, on, k.colour);
    c.text({ r.x + 20, r.y, r.w - 22, r.h }, label, 11, on ? theme::text : 0xa8a3b6);
}

std::vector<Rect> segmentRects(Rect r, int n, bool vertical)
{
    std::vector<Rect> out;
    if (n <= 0) return out;
    for (int i = 0; i < n; ++i) out.push_back(vertical ? Rect{ r.x, r.y + r.h * i / n, r.w, r.h / n } : Rect{ r.x + r.w * i / n, r.y, r.w / n, r.h });
    return out;
}

std::vector<Rect> segmented(Canvas& c, Rect r, const std::vector<std::wstring>& labels, int sel, const ControlLook& k, bool vertical)
{
    const auto segs = segmentRects(r, (int)labels.size(), vertical);
    c.fill(r, 0x000000, .25f, 5);
    c.outline(r, 0xffffff, 1, 5, .07f);
    for (size_t i = 0; i < segs.size(); ++i) {
        const Rect s{ segs[i].x + 1.5f, segs[i].y + 1.5f, segs[i].w - 3, segs[i].h - 3 };
        if ((int)i == sel) c.fill(s, k.colour, .9f, 4);
        const float tw = c.textWidth(labels[i], 10.5f, (int)i == sel), fit = std::clamp(10.5f * (s.w - 6) / std::max(1.f, tw), 8.f, 10.5f);   // (shrunk to fit, not cut)
        c.text(s, labels[i], fit, (int)i == sel ? 0x141218 : 0xc9c5d3, (int)i == sel, true);
    }
    return segs;
}

void waveIcon(Canvas& c, Rect r, Wave w, uint32_t col, float width)
{
    const float x0 = r.x + 2, x1 = r.x + r.w - 2, y0 = r.y + 2, y1 = r.y + r.h - 2, ym = (y0 + y1) / 2, wx = x1 - x0;
    std::vector<float> p;
    switch (w) {
    case Wave::Sine:
        for (int i = 0; i <= 24; ++i) {
            const float t = i / 24.f;
            p.push_back(x0 + wx * t);
            p.push_back(ym - std::sin(t * 6.2831853f) * (ym - y0));
        }
        break;
    case Wave::Triangle: p = { x0, ym, x0 + wx * .25f, y0, x0 + wx * .75f, y1, x1, ym }; break;
    case Wave::Saw: p = { x0, y0, x1, y1, x1, y0 }; break;
    case Wave::Ramp: p = { x0, y1, x1, y0, x1, y1 }; break;
    case Wave::Square: p = { x0, y0, x0 + wx / 2, y0, x0 + wx / 2, y1, x1, y1 }; break;
    case Wave::Pulse: p = { x0, y0, x0 + wx * .25f, y0, x0 + wx * .25f, y1, x1, y1 }; break;
    case Wave::SampleHold:
        p = { x0, ym, x0 + wx * .25f, ym, x0 + wx * .25f, y0, x0 + wx * .5f, y0, x0 + wx * .5f, y1 - (y1 - y0) * .3f, x0 + wx * .75f, y1 - (y1 - y0) * .3f, x0 + wx * .75f, y1, x1, y1 };
        break;
    case Wave::Noise: {
        uint32_t s = 12345;
        for (int i = 0; i <= 16; ++i) {
            s = s * 1664525u + 1013904223u;
            p.push_back(x0 + wx * i / 16.f);
            p.push_back(y0 + (y1 - y0) * ((s >> 8) & 255) / 255.f);
        }
        break;
    }
    }
    c.polyline(p, col, width);
}

std::vector<Rect> waveChoice(Canvas& c, Rect r, const std::vector<Wave>& waves, int sel, const ControlLook& k)
{
    const auto segs = segmentRects(r, (int)waves.size());
    c.fill(r, 0x000000, .25f, 5);
    c.outline(r, 0xffffff, 1, 5, .07f);
    for (size_t i = 0; i < segs.size(); ++i) {
        const Rect s{ segs[i].x + 1.5f, segs[i].y + 1.5f, segs[i].w - 3, segs[i].h - 3 };
        if ((int)i == sel) c.fill(s, k.colour, .9f, 4);
        const float m = std::min(s.w, s.h) * .22f;
        waveIcon(c, { s.x + m, s.y + m, s.w - 2 * m, s.h - 2 * m }, waves[i], (int)i == sel ? 0x141218 : 0xc9c5d3);
    }
    return segs;
}

std::vector<float> envelopePoints(Rect r, const EnvelopeStages& e)
{
    // each time stage gets up to a quarter of the width, by the square root of its share (short ones stay visible)
    const float q = r.w / 4, ta = q * std::sqrt(std::clamp(e.a, 0.f, 1.f)), td = q * std::sqrt(std::clamp(e.d, 0.f, 1.f)), tr = q * std::sqrt(std::clamp(e.r, 0.f, 1.f));
    const float top = r.y + 2, bot = r.y + r.h - 2, sy = bot - (bot - top) * std::clamp(e.s, 0.f, 1.f);
    const float xa = r.x + ta, xd = xa + td, xs = r.x + r.w - tr - 2, xr = r.x + r.w - 2;
    return { r.x, bot, xa, top, xd, sy, std::max(xs, xd), sy, xr, bot };
}

void envelopeView(Canvas& c, Rect r, const EnvelopeStages& e, const ControlLook& k, int hot)
{
    c.fill(r, 0x000000, .3f, 5);
    c.outline(r, 0xffffff, 1, 5, .06f);
    const auto p = envelopePoints(r.inset(4), e);
    // the curve: attack straight, decay and release as exponentials (bowed down)
    std::vector<float> curve{ p[0], p[1], p[2], p[3] };
    auto bow = [&](float xa, float ya, float xb, float yb) {
        for (int i = 1; i <= 16; ++i) {
            const float t = i / 16.f, f = 1 - std::exp(-4 * t);
            curve.push_back(xa + (xb - xa) * t);
            curve.push_back(ya + (yb - ya) * f / (1 - std::exp(-4.f)));
        }
    };
    bow(p[2], p[3], p[4], p[5]);
    curve.push_back(p[6]);
    curve.push_back(p[7]);
    bow(p[6], p[7], p[8], p[9]);
    std::vector<float> area = curve;
    area.push_back(p[8]);
    area.push_back(p[1]);
    area.push_back(p[0]);
    area.push_back(p[1]);
    c.polygonGradient(area, r.y, r.y + r.h, k.colour, k.colour, .28f, .04f);
    c.polyline(curve, k.colour, 1.8f);
    for (int i = 1; i <= 4; ++i) {   // the stage corners: the hot one larger
        const bool h = hot == i - 1;
        c.circle(p[(size_t)i * 2], p[(size_t)i * 2 + 1], h ? 4.f : 2.5f, h ? theme::text : k.colour);
    }
}

// --- Menu ------------------------------------------------------------------------------------------------------------
Menu& Menu::operator=(const Menu& o)
{
    if (this == &o) return *this;
    style = o.style;
    measure = o.measure;
    now = o.now;
    searchable = o.searchable;
    aimDelayMs = o.aimDelayMs;
    root = o.root;
    found = o.found;
    query = o.query;
    anchor = o.anchor;
    area = o.area;
    panel = o.panel;
    info = o.info;
    searchRow = o.searchRow;
    clearBtn = o.clearBtn;
    lastX = o.lastX;
    lastY = o.lastY;
    pend = o.pend;
    opened = o.opened;
    infoColumn = o.infoColumn;
    currentId = o.currentId;
    pickedId = o.pickedId;
    focus = o.focus;
    cols = o.cols;
    subQuery = o.subQuery;
    subFound = o.subFound;
    subBox = o.subBox;
    subOrig = nullptr;
    for (size_t k = 0; k < cols.size(); ++k) {   // each column's items: the one hot in the column before (the first: the root, or the search's)
        const bool wasSub = o.cols[k].parent == &o.subFound;
        cols[k].parent = k == 0 ? (query.empty() ? &root : &found) : &cols[k - 1].parent->children[(size_t)cols[k - 1].hot];
        if (o.subOrig && o.cols[k].parent == o.subOrig) subOrig = cols[k].parent;
        if (wasSub && k > 0) {
            subOrig = cols[k].parent;
            cols[k].parent = &subFound;
        }
    }
    return *this;
}

bool Menu::findPath(const MenuItem& m, int id, std::vector<int>& path)
{
    for (size_t i = 0; i < m.children.size(); ++i) {
        const auto& k = m.children[i];
        path.push_back((int)i);
        if ((!k.isCategory() && k.id == id) || (k.isCategory() && findPath(k, id, path))) return true;
        path.pop_back();
    }
    return false;
}

float Menu::columnWidth(const MenuItem& parent) const
{
    float w = style.minColW;
    for (auto& k : parent.children)
        if (!k.separator) w = std::max(w, (measure ? measure(k.label, style.textSize) : 7.f * k.label.size()) + 52 + (k.icon.empty() ? 0.f : 8.f));
    return std::min(w, style.maxColW);
}

// rows are rowH tall, a separator sepH: a list's height, and where its i-th row starts
static float itemH(const Menu::Style& s, const MenuItem& m) { return m.separator ? s.sepH : s.rowH; }
static float listH(const Menu::Style& s, const std::vector<MenuItem>& v)
{
    float h = 0;
    for (auto& m : v) h += itemH(s, m);
    return h;
}
static float topOf(const Menu::Style& s, const std::vector<MenuItem>& v, size_t i)
{
    float h = 0;
    for (size_t k = 0; k < i && k < v.size(); ++k) h += itemH(s, v[k]);
    return h;
}

int Menu::wrapRows(const Column& c) const
{
    const auto& v = c.parent->children;
    if (style.wrapRows <= 0 || (int)v.size() <= style.wrapRows || !query.empty()) return 0;
    for (auto& m : v)
        if (m.isCategory() || m.separator) return 0;   // (a flat list of values only)
    return style.wrapRows;
}

float Menu::contentH(const Column& c) const
{
    if (const int wr = wrapRows(c)) return wr * style.rowH;
    if (c.parent->twoColumns) return (float)((c.parent->children.size() + 1) / 2) * style.rowH;
    return listH(style, c.parent->children);
}

float Menu::maxScroll(const Column& c) const
{
    if (wrapRows(c)) return 0;
    const float content = 2 * style.pad + contentH(c);
    return std::max(0.f, std::ceil((content - c.r.h) / style.rowH) * style.rowH);   // (whole rows: the last page lands on a row too)
}

double Menu::clock() const { return now ? now() : std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

namespace {
std::wstring lowered(std::wstring s)
{
    for (auto& ch : s) ch = (wchar_t)towlower(ch);
    return s;
}
// (a search's words: split at spaces, lower case)
std::vector<std::wstring> searchWords(const std::wstring& q)
{
    std::vector<std::wstring> words;
    std::wstring w;
    for (wchar_t ch : q) {
        if (ch == L' ') {
            if (!w.empty()) words.push_back(w);
            w.clear();
        } else w += (wchar_t)towlower(ch);
    }
    if (!w.empty()) words.push_back(w);
    return words;
}
bool holdsAll(const std::wstring& hay, const std::vector<std::wstring>& words)
{
    for (auto& w : words)
        if (hay.find(w) == std::wstring::npos) return false;
    return true;
}
}

// An open filterable list, filtered: its items whose label holds every word typed into its filter
void Menu::subFilter()
{
    if (!subOrig) return;
    const std::vector<std::wstring> words = searchWords(subQuery);
    subFound = *subOrig;
    subFound.children.clear();
    for (auto& k : subOrig->children) {
        if (k.separator) continue;
        if (holdsAll(lowered(k.label), words)) subFound.children.push_back(k);
    }
    for (auto& c : cols)
        if (c.parent == subOrig || c.parent == &subFound) {
            c.parent = subQuery.empty() ? subOrig : &subFound;
            c.scroll = 0;
            c.hot = -1;
        }
    layout();
}

// The search: every leaf whose label (or its categories') holds every typed word, in the menu's order, one column; each
// one's categories as its subtitle
void Menu::filter()
{
    pend = {};
    if (query.empty()) {
        cols.assign(1, Column{ &root });
        focus = 0;
        layout();
        return;
    }
    const std::vector<std::wstring> words = searchWords(query);
    found = MenuItem{};
    std::function<void(const MenuItem&, const std::wstring&)> walk = [&](const MenuItem& m, const std::wstring& path) {
        for (const auto& k : m.children) {
            if (k.separator) continue;
            if (k.isCategory()) {
                walk(k, path.empty() ? k.label : path + L" \u203a " + k.label);
                continue;
            }
            if (!holdsAll(lowered(path + L" " + k.label), words)) continue;
            MenuItem f = k;
            if (f.infoSubtitle.empty()) f.infoSubtitle = path;
            found.children.push_back(std::move(f));
        }
    };
    walk(root, L"");
    cols.assign(1, Column{ &found });
    cols[0].hot = found.children.empty() ? -1 : 0;
    focus = 0;
    layout();
}

void Menu::open(MenuItem r, Rect a, Rect b, int current)
{
    root = std::move(r);
    anchor = a;
    area = b;
    currentId = current;
    pickedId = -1;
    opened = true;
    focus = 0;
    query.clear();
    found = MenuItem{};
    pend = {};
    lastX = lastY = -1e9f;
    {
        std::function<bool(const MenuItem&)> any = [&](const MenuItem& m) {
            for (auto& k : m.children)
                if (k.hasInfo() || any(k)) return true;
            return false;
        };
        infoColumn = any(root);
    }
    cols.assign(1, Column{ &root });
    std::vector<int> path;
    if (current >= 0 && findPath(root, current, path)) {
        for (size_t k = 0; k < path.size(); ++k) {
            cols[k].hot = path[k];
            if (k + 1 < path.size()) cols.push_back(Column{ &cols[k].parent->children[(size_t)path[k]] });
        }
        focus = (int)cols.size() - 1;
    }
    layout();
    for (auto& c : cols)
        if (c.hot >= 0) reveal(c, c.hot);
}

// (below when the panel fits there - its search row too, and as many rows as a long list shows at least - or when
//  there's more room below than above; else above the anchor; sh: the search row's height)
Menu::Fit Menu::fitHeight(float sh) const
{
    float rows = 0;   // (the tallest list's height)
    for (auto& c : cols) rows = std::max(rows, contentH(c));
    if (!query.empty()) rows = std::max(rows, style.rowH);   // (room for "no match")
    const float below = area.y + area.h - (anchor.y + anchor.h) - 4, above = anchor.y - area.y - 4;
    float tallest = rows;   // (a category's own list counts: opening it mustn't run off the bottom)
    std::function<void(const MenuItem&)> deepest = [&](const MenuItem& m) {
        for (auto& k : m.children)
            if (k.isCategory()) {
                tallest = std::max(tallest, listH(style, k.children));
                deepest(k);
            }
    };
    if (searchable) deepest(root);   // (a searchable list - the devices - keeps one height; a context menu is as tall as what it shows)
    const float need = std::min(tallest + 2 * style.pad, 320.f) + sh;
    const bool down = below >= need || below >= above;
    const float room = std::max(style.rowH * 3, (down ? below : above) - sh);
    // (its height: by its longest list, so it never changes as categories open; a cap - style.maxH - scrolls the rest)
    const float rootH = cols.empty() ? 0.f : contentH(cols.front()) + 2 * style.pad;   // (the first list always whole: a cap only shortens the lists opened from it)
    const float subCap = style.maxH > 0 ? style.maxH - sh : 1e9f;   // (a list opened from the first: at most this tall, scrolling)
    return { down, std::min(room, std::max(rootH, std::min(tallest + 2 * style.pad, subCap))) };
}

float Menu::spanWidth(const Column& c) const
{
    const int wr = wrapRows(c);
    return columnWidth(*c.parent) * (wr ? (float)((c.parent->children.size() + wr - 1) / wr) : (float)across(c));
}

// Reserve the longest reachable path before opening a category. Moving the
// root after hover can put a leaf under the same pending pointer-down.
float Menu::pathWidth(const MenuItem& parent) const
{
    const float own = spanWidth(Column{ &parent });
    float child = 0;
    for (const auto& item : parent.children)
        if (item.isCategory()) child = std::max(child, pathWidth(item));
    return own + child;
}

float Menu::placeColumns(float x, float y, float h)
{
    for (size_t k = 0; k < cols.size(); ++k) {
        auto& c = cols[k];
        c.r.x = x;
        c.r.y = y;
        c.r.h = h;   // (every column the panel's full height: its divider top to bottom, a longer list scrolling)
        if (k > 0 && (c.parent->filterable || c.parent == &subFound)) {
            const float bh = style.rowH + 8;
            subBox = { c.r.x + style.pad, c.r.y + style.pad, c.r.w - 2 * style.pad, bh - 4 };
            c.r.y += bh;
            c.r.h -= bh;
        }
        x += c.r.w;
        c.scroll = std::clamp(c.scroll, 0.f, maxScroll(c));
    }
    return x;
}

// The panel: every open column at one height (the tallest's, within the room), side by side from the anchor's left;
// the info column after them. Below the anchor, or above it when there's more room there; moved left to stay inside.
void Menu::layout()
{
    if (cols.empty()) return;
    const float sh = searchable ? style.rowH + 6 : 0;
    const Fit fit = fitHeight(sh);
    const float h = fit.h;
    float w = 0;
    for (auto& c : cols) {
        c.r.w = spanWidth(c);
        w += c.r.w;
    }
    const float iw = infoColumn ? style.infoW : 0;   // (fixed: the panel keeps its width whatever is under the pointer)
    const float reserved = std::min(area.w, std::max(w + iw, pathWidth(query.empty() ? root : found) + iw));
    float x = std::min(anchor.x, area.x + area.w - reserved);
    x = std::max(x, area.x);
    const float top = fit.down ? anchor.y + anchor.h + 2 : anchor.y - 2 - h - sh, y = top + sh;
    panel = { x, top, w + iw, h + sh };
    searchRow = searchable ? Rect{ x, top, w + iw, sh } : Rect{};
    clearBtn = searchable ? Rect{ x + w + iw - sh, top, sh, sh } : Rect{};
    x = placeColumns(x, y, h);
    info = infoColumn ? Rect{ x, y, iw, h } : Rect{};
}

const MenuItem* Menu::infoItem() const
{
    if (cols.empty()) return nullptr;
    // the deepest hot item: a leaf with something to say, or a category's (shown until one of its items is hot)
    const auto& last = cols.back();
    if (last.hot >= 0) {
        const auto& m = last.parent->children[(size_t)last.hot];
        if (!m.isCategory() && m.hasInfo()) return &m;
    }
    if (cols.size() >= 2) {
        const auto& prev = cols[cols.size() - 2];
        if (last.hot < 0 && prev.hot >= 0) {
            const auto& m = prev.parent->children[(size_t)prev.hot];
            if (m.hasInfo()) return &m;
        }
    }
    return nullptr;
}

bool Menu::dragBar(float y)
{
    if (barCol < 0 || barCol >= (int)cols.size()) return false;
    auto& c = cols[(size_t)barCol];
    const float content = 2 * style.pad + contentH(c), th = std::max(20.f, c.r.h * c.r.h / content);
    c.scroll = std::clamp(std::round((y - barGrab - c.r.y) / std::max(1.f, c.r.h - th) * maxScroll(c) / style.rowH) * style.rowH, 0.f, maxScroll(c));   // (on a row)
    return true;
}

int Menu::rowAt(const Column& c, float x, float y) const
{
    const float at = y - c.r.y - style.pad + c.scroll;
    if (at < 0) return -1;
    if (c.parent->twoColumns) {   // (two columns, row by row: its row, then which side)
        const float sw = columnWidth(*c.parent);
        const int side = std::clamp((int)((x - c.r.x) / sw), 0, 1), row = (int)(at / style.rowH);
        const int i = row * 2 + side;
        return i >= 0 && i < (int)c.parent->children.size() ? i : -1;
    }
    if (const int wr = wrapRows(c)) {   // (flowed into columns: which one, then its row)
        const float sw = columnWidth(*c.parent);
        const int sub = (int)((x - c.r.x) / sw), row = (int)(at / style.rowH);
        const int i = sub * wr + row;
        return row < wr && i >= 0 && i < (int)c.parent->children.size() ? i : -1;
    }
    const auto& v = c.parent->children;
    float top = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const float h = itemH(style, v[i]);
        if (at < top + h) return (int)i;
        top += h;
    }
    return -1;
}

void Menu::reveal(Column& c, int row)
{
    if (wrapRows(c)) return;
    if (c.parent->twoColumns) {
        const float top = style.pad + (float)(row / 2) * style.rowH, bottom = top + style.rowH;
        if (top - c.scroll < style.pad) c.scroll = top - style.pad;
        if (bottom - c.scroll > c.r.h - style.pad) c.scroll = bottom - (c.r.h - style.pad);
        c.scroll = std::clamp(c.scroll, 0.f, maxScroll(c));
        return;
    }
    const float top = style.pad + topOf(style, c.parent->children, (size_t)std::max(row, 0)), bottom = top + style.rowH;
    if (top - c.scroll < style.pad) c.scroll = top - style.pad;
    if (bottom - c.scroll > c.r.h - style.pad) c.scroll = bottom - (c.r.h - style.pad);
    c.scroll = std::clamp(c.scroll, 0.f, maxScroll(c));
}

void Menu::openAt(size_t col, int row)
{
    if (col >= cols.size()) return;
    const MenuItem* m = row >= 0 ? &cols[col].parent->children[(size_t)row] : nullptr;
    if (cols[col].hot == row && col + 1 < cols.size() && cols[col + 1].parent == m) {
        layout();
        return;
    }   // (already open: its column keeps its place)
    cols[col].hot = row;
    cols.resize(col + 1);
    if (m && m->isCategory()) {
        cols.push_back(Column{ m });
        if (m->filterable) {
            subOrig = m;
            subQuery.clear();
        }
    }
    layout();
}

// The pointer between where it was and the open sub-menu's near edge (a little past its ends): on its way there
bool Menu::aiming(float x, float y, const Rect& sub) const
{
    if (lastX < -1e8f || x < lastX - 1) return false;
    const float ax = sub.x, ay = sub.y - style.rowH, by = sub.y + sub.h + style.rowH, px = lastX, py = lastY;
    auto side = [](float x1, float y1, float x2, float y2, float x3, float y3) { return (x1 - x3) * (y2 - y3) - (x2 - x3) * (y1 - y3); };
    const float d1 = side(x, y, px, py, ax, ay), d2 = side(x, y, ax, ay, ax, by), d3 = side(x, y, ax, by, px, py);
    const bool neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(neg && pos);
}

void Menu::tick()
{
    if (!opened || pend.col < 0 || clock() < pend.at) return;
    const Pending p = pend;
    pend = {};
    if ((size_t)p.col < cols.size()) {
        openAt((size_t)p.col, p.row);
        focus = p.col;
    }
}

bool Menu::move(float x, float y)
{
    if (!opened) return false;
    const float px = lastX, py = lastY;
    lastX = x;
    lastY = y;
    for (size_t k = 0; k < cols.size(); ++k) {
        const auto& c = cols[k];
        if (!c.r.contains(x, y)) continue;
        const int row = rowAt(c, x, y);
        if (row < 0 || c.parent->children[(size_t)row].separator || !c.parent->children[(size_t)row].enabled) {
            pend = {};
            return true;
        }
        if (row != c.hot && k + 1 < cols.size()) {   // (a sub-menu is open beside: heading there, the row waits)
            lastX = px;
            lastY = py;
            const bool aim = aiming(x, y, cols[k + 1].r);
            lastX = x;
            lastY = y;
            if (aim) {
                pend = { (int)k, row, clock() + aimDelayMs };
                return true;
            }
        }
        pend = {};
        openAt(k, row);
        focus = (int)k;
        return true;
    }
    return panel.contains(x, y);
}

bool Menu::grabBar(size_t k, float x, float y)
{
    const auto& c = cols[k];
    if (!(maxScroll(c) > 0 && x > c.r.x + c.r.w - 12)) return false;
    const float content = 2 * style.pad + contentH(c), th = std::max(20.f, c.r.h * c.r.h / content);
    const float ty = c.r.y + (c.r.h - th) * (c.scroll / maxScroll(c));
    barCol = (int)k;
    barGrab = y >= ty && y < ty + th ? y - ty : th / 2;
    dragBar(y);
    return true;
}

Menu::Click Menu::clickRow(size_t k, float x, float y)
{
    const auto& c = cols[k];
    const int row = rowAt(c, x, y);
    if (row < 0) return Click::Inside;
    const auto& m = c.parent->children[(size_t)row];
    if (m.separator || !m.enabled) return Click::Inside;
    if (m.isCategory()) {
        openAt(k, row);
        focus = (int)k;
        return Click::Inside;
    }
    pickedId = m.id;
    close();
    return Click::Picked;
}

Menu::Click Menu::down(float x, float y)
{
    if (!opened) return Click::Outside;
    if (!panel.contains(x, y)) {
        close();
        return Click::Outside;
    }
    pend = {};
    if (searchable && searchRow.contains(x, y)) {
        if (!query.empty() && clearBtn.contains(x, y)) {
            query.clear();
            filter();
        }
        return Click::Inside;
    }
    for (size_t k = 0; k < cols.size(); ++k) {
        if (!cols[k].r.contains(x, y)) continue;
        if (grabBar(k, x, y)) return Click::Inside;   // (its scrollbar: held - a press off the thumb jumps there first)
        return clickRow(k, x, y);
    }
    return Click::Inside;
}

bool Menu::wheel(float x, float y, float notches)
{
    if (!opened) return false;
    for (auto& c : cols)
        if (c.r.contains(x, y)) {   // (a notch: a whole page of rows, landing on a row)
            const float page = std::max(style.rowH, std::floor((c.r.h - 2 * style.pad) / style.rowH) * style.rowH);
            c.scroll = std::clamp(std::round((c.scroll - notches * page) / style.rowH) * style.rowH, 0.f, maxScroll(c));
            return true;
        }
    return panel.contains(x, y);
}

int Menu::nextRow(const Column& c, int from, int d) const
{
    const int n = (int)c.parent->children.size();
    for (int i = from + d; i >= 0 && i < n; i += d) {
        const auto& m = c.parent->children[(size_t)i];
        if (!m.separator && m.enabled) return i;
    }
    return from;
}

void Menu::stepHot(int d)
{
    const auto& c = cols[(size_t)focus];
    const int n = (int)c.parent->children.size();
    const int r = nextRow(c, c.hot >= 0 ? c.hot : d > 0 ? -1 : n, d);   // (none hot: from just past the end it leaves)
    if (d > 0 ? r >= 0 : r < n) {
        openAt((size_t)focus, r);
        reveal(cols[(size_t)focus], r);
    }
}

void Menu::enter(bool pick)
{
    const auto& c = cols[(size_t)focus];
    if (c.hot < 0) return;
    const auto& m = c.parent->children[(size_t)c.hot];
    if (m.isCategory()) {
        if ((size_t)focus + 1 >= cols.size()) openAt((size_t)focus, c.hot);
        ++focus;
        auto& d = cols[(size_t)focus];
        if (d.hot < 0) {
            int first = -1;
            for (int i = 0; i < (int)d.parent->children.size(); ++i)
                if (!d.parent->children[(size_t)i].separator) {
                    first = i;
                    break;
                }
            if (first >= 0) openAt((size_t)focus, first);
        }
        return;
    }
    if (pick) {
        pickedId = m.id;
        close();
    }
}

bool Menu::key(unsigned vk)
{
    if (!opened) return false;
    focus = std::clamp(focus, 0, (int)cols.size() - 1);
    switch (vk) {
    case VK_ESCAPE:
        if (!query.empty()) {
            query.clear();
            filter();
        } else close();
        return true;
    case VK_BACK: return searchable;   // (its character, 8, arrives through text())
    case VK_DOWN: stepHot(1); return true;
    case VK_UP: stepHot(-1); return true;
    case VK_RIGHT:
    case VK_RETURN: enter(vk == VK_RETURN); return true;
    case VK_LEFT:
        if (focus > 0) {
            cols.resize((size_t)focus);
            --focus;
            layout();
        }
        return true;
    }
    return false;
}

bool Menu::typeInto(std::wstring& q, wchar_t c, void (Menu::*refilter)())
{
    if (c == 8) {
        if (!q.empty()) {
            q.pop_back();
            (this->*refilter)();
        }
        return true;
    }
    if (c < 32 || c == 127) return false;
    q += c;
    (this->*refilter)();
    return true;
}

bool Menu::text(wchar_t c)
{
    if (opened && !searchable && subOrig && std::any_of(cols.begin(), cols.end(), [&](const Column& k) { return k.parent == subOrig || k.parent == &subFound; }))
        return typeInto(subQuery, c, &Menu::subFilter);
    if (!opened || !searchable) return false;
    return typeInto(query, c, &Menu::filter);
}

// the search row: a magnifier, what's typed (or how to), the caret and the clear cross
void Menu::drawSearch(Canvas& cv, float optical)
{
    const Rect s = searchRow;
    cv.fill({ s.x + 5, s.y + 4, s.w - 10, s.h - 6 }, 0xffffff, .06f, 5);
    const float cy = s.y + s.h / 2 + 1;
    cv.circle(s.x + 18, cy - 1.5f, 4.5f, theme::dim);
    cv.circle(s.x + 18, cy - 1.5f, 3.f, palette::menu);
    cv.line(s.x + 21, cy + 1.5f, s.x + 24.5f, cy + 5, theme::dim, 1.6f);
    const bool typed = !query.empty();
    const Rect field{ s.x + 5, s.y + 4, s.w - 10, s.h - 6 };   // (its text in the middle of its field)
    cv.text({ s.x + 32, field.y + optical, s.w - 32 - (typed ? s.h : 8), field.h }, typed ? query : L"Type to search", style.textSize, typed ? theme::text : theme::dim);
    if (!typed) return;
    const float tx = s.x + 32 + std::min(measure(query, style.textSize), s.w - 40 - s.h) + 1;
    cv.line(tx, s.y + 8, tx, s.y + s.h - 6, theme::text, 1, .7f);   // (the caret)
    const float bx = clearBtn.x + clearBtn.w / 2, by = clearBtn.y + clearBtn.h / 2 + 1;
    cv.line(bx - 4, by - 4, bx + 4, by + 4, theme::dim, 1.6f);
    cv.line(bx - 4, by + 4, bx + 4, by - 4, theme::dim, 1.6f);
    if (cols.size() == 1 && cols[0].parent->children.empty()) cv.text({ cols[0].r.x + 23, cols[0].r.y + style.pad + optical, cols[0].r.w - 30, style.rowH }, L"No match", style.textSize, theme::dim);
}

// a column: its edges, its filter box (a filterable sub-list's), its rows and, when it scrolls, where its view is
void Menu::drawColumn(Canvas& cv, size_t k, float optical)
{
    const auto& c = cols[k];
    if (k > 0) cv.line(c.r.x + .5f, c.r.y + 8, c.r.x + .5f, c.r.y + c.r.h - 8, 0xffffff, 1, .07f);
    const int wr = wrapRows(c);
    const bool two = c.parent->twoColumns;
    const float sw = wr || two ? columnWidth(*c.parent) : c.r.w;   // (once a column: measuring every label per row was ~n^2 text measures a frame)
    if (two) {
        const float mx = c.r.x + sw + .5f;
        cv.line(mx, c.r.y + 8, mx, c.r.y + c.r.h - 8, 0xffffff, 1, .07f);
    }   // (between its two columns too)
    if (k > 0 && (c.parent->filterable || c.parent == &subFound)) drawFilterBox(cv, c, optical);
    drawRows(cv, c, sw, optical);
    if (maxScroll(c) > 0) {   // where in the column the view is: a thin bar at its right
        const float content = 2 * style.pad + contentH(c), th = std::max(20.f, c.r.h * c.r.h / content);
        const float ty = c.r.y + (c.r.h - th) * (c.scroll / maxScroll(c));
        cv.fill({ c.r.x + c.r.w - 4, ty + 2, 2, th - 4 }, 0xffffff, .18f, 1);
    }
}

// a row's top in its column: wrapped rows column by column, two columns side by side, else a plain list's running top
// (runTop: the heights of the rows above it), scrolled
float Menu::rowTop(const Column& c, size_t i, float runTop) const
{
    if (const int wr = wrapRows(c)) return c.r.y + style.pad + (float)(i % (size_t)wr) * style.rowH;
    if (c.parent->twoColumns) return c.r.y + style.pad + (float)(i / 2) * style.rowH - c.scroll;
    return c.r.y + style.pad + runTop - c.scroll;
}

// a column's rows, clipped to it: only whole rows, each sw wide (a sub-column's, when its list flows into columns)
void Menu::drawRows(Canvas& cv, const Column& c, float sw, float optical)
{
    const int wr = wrapRows(c);
    const bool two = c.parent->twoColumns;
    cv.clip({ c.r.x, c.r.y + 2, c.r.w, c.r.h - 4 });
    const auto& kids = c.parent->children;
    const bool iconCol = std::any_of(kids.begin(), kids.end(), [](const MenuItem& m) { return !m.icon.empty(); });
    float runTop = 0;   // (a plain list's row tops: running, not re-summed per row)
    for (size_t i = 0; i < kids.size(); ++i) {
        const float y = rowTop(c, i, runTop);
        if (!wr && !two) runTop += itemH(style, kids[i]);
        if (!wr && y > c.r.y + c.r.h) break;   // (past the bottom: nothing below shows)
        if (y < c.r.y + style.pad - .5f || y + itemH(style, kids[i]) > c.r.y + c.r.h - 1) continue;   // (only whole rows, inside the list - never under its filter box)
        const float sx = c.r.x + (wr ? (float)(i / (size_t)wr) * sw : two ? (float)(i % 2) * sw : 0.f);
        if (wr && i % (size_t)wr == 0 && i > 0) cv.line(sx + .5f, c.r.y + 6, sx + .5f, c.r.y + c.r.h - 6, 0xffffff, 1, .07f);   // (between its columns)
        const Rect row{ sx + style.pad + 1, y, sw - 2 * (style.pad + 1), style.rowH };   // (the panel's padding on every side)
        drawRow(cv, kids[i], row, (int)i == c.hot, iconCol, optical);
    }
    cv.unclip();
}

// a filterable sub-list's filter box above it: what was typed, else a hint ("No match" in the list when nothing does)
void Menu::drawFilterBox(Canvas& cv, const Column& c, float optical)
{
    cv.line(c.r.x + 6, c.r.y - 1.5f, c.r.x + c.r.w - 6, c.r.y - 1.5f, 0xffffff, 1, .08f);   // (the list below it: its own area)
    cv.fill(subBox, 0x000000, .28f, 5);
    cv.outline(subBox, 0xffffff, 1, 5, subQuery.empty() ? .1f : .25f);
    const Rect t{ subBox.x + 10, subBox.y + optical, subBox.w - 20, subBox.h };
    if (subQuery.empty()) cv.text(t, L"Type to filter", style.textSize, theme::dim);
    else cv.text(t, subQuery, style.textSize, theme::text);
    if (c.parent->children.empty()) cv.text({ c.r.x + 18, c.r.y + style.pad + optical, c.r.w - 24, style.rowH }, L"No match", style.textSize, theme::dim);
}

// a row: a separator's line, or its item - hovered a grey row, the chosen one checked, its icon, label and a category's chevron
void Menu::drawRow(Canvas& cv, const MenuItem& m, Rect row, bool hot, bool iconCol, float optical)
{
    const float y = row.y;
    if (m.separator) {
        cv.line(row.x + 6, y + style.sepH / 2 + .5f, row.x + row.w - 6, y + style.sepH / 2 + .5f, 0xffffff, 1, .08f);
        return;
    }
    if (hot) cv.fill(row, 0xffffff, .1f, 4);   // (hovered: a grey row)
    const bool cur = isCurrent(m);
    const uint32_t ink = !m.enabled ? 0x5c5966 : hot ? 0xffffff : cur ? theme::accent : theme::text;   // (white on the grey row)
    const float tx = iconCol ? 26.f : 18.f;   // (its label after the gutter: the check's, or the icons')
    drawRowMark(cv, m, row, hot, cur, iconCol);
    cv.text({ row.x + tx, y + optical, row.w - tx - (m.isCategory() ? 22 : 6), style.rowH }, m.label, style.textSize, ink);
    if (m.isCategory()) chevron(cv, row.x + row.w - 11, y + style.rowH / 2, 9, 0, hot ? 0xffffff : theme::dim);
}

// a row's mark in its gutter: the chosen one's checkmark, else its icon
void Menu::drawRowMark(Canvas& cv, const MenuItem& m, Rect row, bool hot, bool cur, bool iconCol)
{
    const float y = row.y;
    if (cur) cv.icon({ row.x + (iconCol ? 6 : 3), y + style.rowH / 2 - 6.5f, 13, 13 }, L"check", hot ? 0xffffff : theme::accent);
    else if (!m.icon.empty()) cv.icon({ row.x + 6, y + style.rowH / 2 - 7, 14, 14 }, m.icon, !m.enabled ? 0x5c5966 : hot ? 0xffffff : theme::dim);
}

// the info column: the item under the pointer - its picture, title (two lines at most), subtitle, tags as wrapping chips
// and its text
void Menu::drawInfo(Canvas& cv, const MenuItem& m)
{
    const Rect r = info.inset(14);
    cv.line(info.x + .5f, info.y + 8, info.x + .5f, info.y + info.h - 8, 0xffffff, 1, .07f);
    float y = r.y;
    if (infoImage)
        if (const float ih = infoImage(cv, { r.x, y, r.w, r.h }, m); ih > 0) y += ih + 14;
    const std::wstring& title = m.infoTitle.empty() ? m.label : m.infoTitle;
    if (measure(title, 17) <= r.w) {
        cv.text({ r.x, y, r.w, 24 }, title, 17, theme::text);
        y += 38;
    } else {
        cv.paragraph({ r.x, y, r.w, 46 }, title, 17, theme::text, true);
        y += 60;
    }
    if (!m.infoSubtitle.empty()) {
        cv.text({ r.x, y, r.w, 18 }, m.infoSubtitle, 12, theme::dim);
        y += 26;
    }
    float tx = r.x;
    for (auto& t : m.tags) {
        const float tw = measure(t, 12) + 18;
        if (tx + tw > r.x + r.w && tx > r.x) {
            tx = r.x;
            y += 30;
        }
        cv.fill({ tx, y, tw, 24 }, 0xffffff, .14f, 4);
        cv.text({ tx, y - 1, tw, 24 }, t, 12, theme::text, false, true);
        tx += tw + 6;
    }
    if (!m.tags.empty()) y += 34;
    if (!m.info.empty()) {
        if (!m.tags.empty() || !m.infoSubtitle.empty()) {
            cv.line(r.x, y - 4.5f, r.x + r.w, y - 4.5f, 0xffffff, 1, .08f);
            y += 6;
        }
        cv.paragraph({ r.x, y, r.w, r.y + r.h - y }, m.info, 12, theme::dim, true);
    }
}

void Menu::draw(Canvas& cv)
{
    if (!opened) return;
    tick();
    if (!measure) {
        measure = [&cv](std::wstring_view s, float size) { return cv.textWidth(s, size); };
        layout();
    }
    const float optical = cv.opticalShift(style.textSize);   // (text in a row: the face's caps in its middle)
    cv.shadow({ panel.x + 2, panel.y + 3, panel.w - 4, panel.h - 2 }, 8, 12, .24f);   // (small and soft, cast down from above - not a dark rim round it)
    cv.fill(panel, palette::menu, 1, 8);
    if (searchable) drawSearch(cv, optical);
    for (size_t k = 0; k < cols.size(); ++k) drawColumn(cv, k, optical);
    if (infoColumn && !infoItem()) cv.line(info.x + .5f, info.y + 8, info.x + .5f, info.y + info.h - 8, 0xffffff, 1, .07f);   // (empty: its edge only)
    if (const MenuItem* m = infoItem()) drawInfo(cv, *m);
    cv.outline(panel, 0xffffff, 1, 8, .10f);
}
}
