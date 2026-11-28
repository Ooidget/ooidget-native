// A key strip and a piano roll: immediate-mode, as Widgets.h - the app keeps the notes, the hits and the dragging; these
// say where things are and draw them.
//   - Key strip: a row of piano keys (white and black side by side, equal width: each key a slot that holds something),
//     each with an optional mini preview of its content; selected and hovered shown, a drop target while dragging.
//   - Piano roll: a time x pitch grid (beats across, a bar every four), notes as bars with a velocity tint, a velocity
//     lane under it; hit tests for a note's body (move) and its right edge (resize).
#pragma once
#include "Canvas.h"
#include <span>
#include <vector>

namespace ooidget_ui {

struct RollNote {
    float start = 0, length = .25f;   // in beats
    int pitch = 60;
    float velocity = .8f;   // 0..1
    bool selected = false;
};

// --- Key strip ---------------------------------------------------------------------------------------------------------
struct KeyStripLook {
    int selected = -1, hovered = -1, dropTarget = -1;
    uint32_t accent = theme::accent;
};
bool isBlackKey(int midiNote);
Rect keyStripKey(Rect r, int count, int index);
int keyStripHit(Rect r, int count, float x, float y);
// previews[i]: the key's content (empty: an empty slot); lengths[i]: its length in beats (scales the preview)
void keyStrip(Canvas&, Rect r, int firstNote, int count, std::span<const std::vector<RollNote>> previews, std::span<const float> lengths, const KeyStripLook&);

// --- Piano roll --------------------------------------------------------------------------------------------------------
struct RollView {
    Rect r;   // the grid (the velocity lane is separate)
    float beats = 4;   // shown length
    int low = 36, high = 96;   // pitch range shown (inclusive)
    float grid = .25f;   // the snap, in beats
    float rowHeight() const { return r.h / float(high - low + 1); }
    float beatWidth() const { return r.w / beats; }
    Rect noteRect(const RollNote& n) const;
    float beatAt(float x) const { return (x - r.x) / beatWidth(); }
    int pitchAt(float y) const { return high - int((y - r.y) / rowHeight()); }
    float snap(float beat) const;
};
enum class RollPart { None, Body, End };
struct RollHit {
    int index = -1;
    RollPart part = RollPart::None;
};
RollHit rollHit(const RollView&, std::span<const RollNote> notes, float x, float y, float edge = 6);
struct RollLook {
    uint32_t accent = theme::accent;
    int hovered = -1;
    float playhead = -1;   // beats; < 0: none
    int triplets = 0;   // nonzero: the grid's lines in thirds of a beat
};
void pianoRoll(Canvas&, const RollView&, std::span<const RollNote> notes, const RollLook&);
// The velocity lane: a stem per note at its start, its height the velocity
void velocityLane(Canvas&, Rect lane, const RollView&, std::span<const RollNote> notes, const RollLook&);
int velocityHit(Rect lane, const RollView&, std::span<const RollNote> notes, float x, float y);
float velocityAt(Rect lane, float y);

}   // namespace ooidget_ui
