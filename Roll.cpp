#include "Roll.h"
#include <algorithm>
#include <cmath>
#include <string>

namespace ooidget_ui {

bool isBlackKey(int note)
{
    const int k = ((note % 12) + 12) % 12;
    return k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
}

Rect keyStripKey(Rect r, int count, int index)
{
    const float w = r.w / float(std::max(count, 1));
    return { r.x + w * float(index), r.y, w, r.h };
}

int keyStripHit(Rect r, int count, float x, float y)
{
    if (!r.contains(x, y) || count <= 0) return -1;
    return std::clamp(int((x - r.x) / (r.w / float(count))), 0, count - 1);
}

namespace {
// A key's preview: the content's notes (len beats long) as ticks, low pitch at the bottom
void keyPreview(Canvas& c, Rect k, const std::vector<RollNote>& notes, float len, uint32_t accent, bool black)
{
    int lo = 127, hi = 0;
    for (const auto& n : notes) {
        lo = std::min(lo, n.pitch);
        hi = std::max(hi, n.pitch);
    }
    const float span = float(std::max(hi - lo, 11));
    const Rect p{ k.x + 2, k.y + 4, k.w - 4, k.h - 22 };
    for (const auto& n : notes) {
        const float x = p.x + p.w * n.start / len, w = std::max(1.5f, p.w * n.length / len);
        const float y = p.y + p.h - p.h * float(n.pitch - lo) / span;
        c.fill({ x, y - 1, std::min(w, p.x + p.w - x), 2 }, accent, black ? .95f : .85f);
    }
}
}

void keyStrip(Canvas& c, Rect r, int firstNote, int count, std::span<const std::vector<RollNote>> previews, std::span<const float> lengths, const KeyStripLook& look)
{
    static const wchar_t* names[12] = { L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B" };
    for (int i = 0; i < count; ++i) {
        const int note = firstNote + i;
        Rect k = keyStripKey(r, count, i).inset(1);
        const bool black = isBlackKey(note);
        c.fill(k, black ? 0x26252c : 0xd8d6de, 1, 3);
        const bool has = size_t(i) < previews.size() && !previews[size_t(i)].empty();
        if (has) keyPreview(c, k, previews[size_t(i)], size_t(i) < lengths.size() && lengths[size_t(i)] > 0 ? lengths[size_t(i)] : 4.f, look.accent, black);
        if (i == look.selected) c.outline(k, look.accent, 2, 3);
        else if (i == look.dropTarget) c.dashedOutline(k, look.accent, 1.5f, 3, 1, 3, 2, 0);
        else if (i == look.hovered) c.outline(k, look.accent, 1, 3, .5f);
        // the name under C keys, and the octave
        if (note % 12 == 0 || i == 0) {
            std::wstring name = names[note % 12] + std::to_wstring(note / 12 - 1);
            c.text({ k.x, k.y + k.h - 16, k.w, 14 }, name, 9, black ? 0xc9c5d3 : 0x2b2a30, false, true);
        }
    }
}

Rect RollView::noteRect(const RollNote& n) const
{
    const float rh = rowHeight();
    return { r.x + n.start * beatWidth(), r.y + float(high - n.pitch) * rh, std::max(3.f, n.length * beatWidth()), rh };
}

float RollView::snap(float beat) const { return grid > 0 ? std::round(beat / grid) * grid : beat; }

RollHit rollHit(const RollView& v, std::span<const RollNote> notes, float x, float y, float edge)
{
    // (the last drawn wins: the topmost)
    for (int i = int(notes.size()) - 1; i >= 0; --i) {
        const Rect nr = v.noteRect(notes[size_t(i)]);
        if (!nr.contains(x, y)) continue;
        return { i, x >= nr.x + nr.w - std::min(edge, nr.w / 3) ? RollPart::End : RollPart::Body };
    }
    return {};
}

void pianoRoll(Canvas& c, const RollView& v, std::span<const RollNote> notes, const RollLook& look)
{
    const Rect& r = v.r;
    const float rh = v.rowHeight();
    c.fill(r, 0x17161b);
    for (int p = v.low; p <= v.high; ++p) {   // the rows: black keys darker, a line at each C
        const float y = r.y + float(v.high - p) * rh;
        if (isBlackKey(p)) c.fill({ r.x, y, r.w, rh }, 0x111015);
        if (p % 12 == 0) c.line(r.x, y + rh, r.x + r.w, y + rh, 0x3a3842, 1);
    }
    const float step = look.triplets ? 1.f / 3.f : std::max(v.grid, 1.f / 16.f);
    for (float b = 0; b <= v.beats + 1e-4f; b += step) {   // the grid: bars bright, beats dim, steps dimmer
        const float x = r.x + b * v.beatWidth();
        const bool bar = std::fabs(std::fmod(b, 4.f)) < 1e-3f, beat = std::fabs(b - std::round(b)) < 1e-3f;
        c.line(x, r.y, x, r.y + r.h, bar ? 0x5a5866 : beat ? 0x34323c : 0x24232a, bar ? 1.5f : 1);
    }
    for (size_t i = 0; i < notes.size(); ++i) {
        const auto& n = notes[i];
        const Rect nr = v.noteRect(n);
        const float a = .45f + .55f * std::clamp(n.velocity, 0.f, 1.f);
        c.fill(nr.inset(.5f), look.accent, a, 2);
        if (n.selected) c.outline(nr, 0xffffff, 1.5f, 2);
        else if (int(i) == look.hovered) c.outline(nr, 0xffffff, 1, 2, .6f);
    }
    if (look.playhead >= 0) {
        const float x = r.x + look.playhead * v.beatWidth();
        c.line(x, r.y, x, r.y + r.h, 0xffffff, 1.5f, .8f);
    }
    c.outline(r, 0x2c2b33);
}

void velocityLane(Canvas& c, Rect lane, const RollView& v, std::span<const RollNote> notes, const RollLook& look)
{
    c.fill(lane, 0x141318);
    for (size_t i = 0; i < notes.size(); ++i) {
        const auto& n = notes[i];
        const float x = v.r.x + n.start * v.beatWidth(), h = (lane.h - 4) * std::clamp(n.velocity, 0.f, 1.f);
        c.line(x + 1, lane.y + lane.h - 2, x + 1, lane.y + lane.h - 2 - h, look.accent, n.selected || int(i) == look.hovered ? 3 : 2);
        c.circle(x + 1, lane.y + lane.h - 2 - h, 3, look.accent);
    }
    c.outline(lane, 0x2c2b33);
}

int velocityHit(Rect lane, const RollView& v, std::span<const RollNote> notes, float x, float y)
{
    if (!lane.contains(x, y)) return -1;
    int best = -1;
    float bestD = 6;
    for (size_t i = 0; i < notes.size(); ++i) {
        const float d = std::fabs(v.r.x + notes[i].start * v.beatWidth() + 1 - x);
        if (d < bestD) {
            bestD = d;
            best = int(i);
        }
    }
    return best;
}

float velocityAt(Rect lane, float y) { return std::clamp((lane.y + lane.h - 2 - y) / std::max(1.f, lane.h - 4), 0.f, 1.f); }

}   // namespace ooidget_ui
