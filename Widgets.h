// ooidget-ui's widgets, drawn on a Canvas, immediate-mode: the app lays them out each frame, keeps its own hit list and
// passes the pointer and keys in.
//   - Buttons are flat: no face until the pointer is over one (then the raised face). On shows in the ink (the accent),
//     not a face. In a dialog they keep a gray face (lighter under the pointer); its main action is blue.
//   - The stepper: < name > (a preset bar). Flat too: each part's face only under the pointer.
//   - Menu: a drop-down with sub-categories (FabFilter's preset menu): one panel, its columns side by side - a category's
//     items open beside it as the pointer reaches it - and, at the right, an info column for what is under the pointer
//     (its title, a subtitle, tags, a description). Scrolls where it is taller than the room; kept on screen.
#pragma once
#include "Canvas.h"
#include <functional>
#include <string>
#include <vector>

namespace ooidget_ui {
// --- Tooltips --------------------------------------------------------------------------------------------------------
struct TooltipLayout {
    Rect box;
    float arrowX = 0;
    bool above = false;
};
TooltipLayout tooltipLayout(Rect anchor, Rect bounds, float textWidth);
void tooltip(Canvas&, Rect anchor, Rect bounds, std::wstring_view text, float size = 13);
class TooltipHover {
public:
    bool ready(Rect anchor, bool hovered, double seconds);
    void reset() { since = -1; }

private:
    Rect previous{};
    double since = -1;
};

namespace palette {   // the flat look's (dialogs, lists, menus)
inline constexpr uint32_t flatBody = 0x151418, flatField = 0x1f1e24, blue = 0x2f6fe8, blueHot = 0x4580f0, menu = 0x1b1a20;
}

// --- Buttons ---------------------------------------------------------------------------------------------------------
struct ButtonLook {
    bool hover = false, active = false, enabled = true;
    bool primary = false;   // a dialog's main action: blue, always
    bool dialog = false;   // a dialog's: a gray face always, lighter under the pointer (else the main window's, flat)
    float radius = 6;
};
bool buttonHasFace(const ButtonLook&);
uint32_t buttonInk(const ButtonLook&);   // the label's and icon's colour
void buttonFace(Canvas&, Rect, const ButtonLook&);   // the face, when it has one (draw the label over it)

// --- Stepper: < name > -----------------------------------------------------------------------------------------------
struct StepperLayout { Rect prev, name, next; };
enum class StepperPart { None, Prev, Name, Next };
StepperLayout stepperLayout(Rect r, float arrowW = 0);   // arrowW 0: square arrows (r.h)
StepperPart stepperPart(const StepperLayout&, float x, float y);
// open: its menu is showing (the name's face stays). Chevrons drawn, no icon files needed.
void stepper(Canvas&, Rect r, std::wstring_view name, StepperPart hover, bool open = false, float textSize = 12);
void chevron(Canvas&, float cx, float cy, float size, int direction, uint32_t colour, float width = 1.5f);   // 0 right, 1 down, 2 left, 3 up

// --- Controls: knob, fader, LED, toggle, segmented switch ----------------------------------------------------------
// Flat, in the theme's colours: a value's arc / fill in the control's colour, the rest a dim track. Values 0..1 (a
// bipolar knob or fader: 0.5 is its middle). The app keeps the hits and the dragging; the helpers say where things are.
struct ControlLook {
    uint32_t colour = theme::accent;
    bool hot = false;   // under the pointer / being moved: brighter, the value shown
    bool bipolar = false;   // drawn from the middle
    bool enabled = true;
    uint32_t colour2 = 0;
    int style = 0;   // 0 flat; 1 hardware (a unit's own look: ticked dial, black skirt, silver cap; a slot fader with a ladder)
    uint32_t colour2_ = 0;   // (reserved)      // set: the value drawn as a gradient, colour at its start to colour2 at its end
};
// A ring knob: the arc from 7 to 5 o'clock, the pointer, the label under it and, when r is tall enough for two lines
// under the circle, the value under that (dim; bright while hot) - else the value replaces the label while hot. Its
// circle: the top of r, as wide as r (the label lines in the rest).
void knob(Canvas&, Rect r, float value, const ControlLook&, std::wstring_view label = {}, std::wstring_view valueText = {});
Rect knobCircle(Rect r);
// A fader: a slot and a cap, vertical (bottom = 0) or horizontal (left = 0); the label below (vertical) / at the left.
void fader(Canvas&, Rect r, float value, const ControlLook&, bool vertical = true, std::wstring_view label = {}, std::wstring_view valueText = {});
Rect faderTrack(Rect r, bool vertical);   // where the cap travels
float faderValueAt(Rect r, bool vertical, float x, float y);   // the value under a point (a click on the track)
// An LED: a lit dot (its glow) or a dark one
void led(Canvas&, float cx, float cy, float radius, bool on, uint32_t colour = theme::accent);
// A toggle: an LED and its label, on a flat face (a face under the pointer)
void toggle(Canvas&, Rect r, bool on, const ControlLook&, std::wstring_view label);
// A segmented switch: one segment a choice, the chosen filled. Returns each segment's rect (the hits)
std::vector<Rect> segmentRects(Rect r, int n, bool vertical = false);
std::vector<Rect> segmented(Canvas&, Rect r, const std::vector<std::wstring>& labels, int selected, const ControlLook&, bool vertical = false);
// Waveform icons (a periodic signal's shape): sine, triangle, saw (falling), ramp (rising), square, sample &
// hold, noise - as a choice row: segmented, each segment its icon
enum class Wave { Sine, Triangle, Saw, Ramp, Square, SampleHold, Noise, Pulse };
void waveIcon(Canvas&, Rect r, Wave, uint32_t colour, float width = 1.5f);
std::vector<Rect> waveChoice(Canvas&, Rect r, const std::vector<Wave>& waves, int selected, const ControlLook&);
// An envelope's shape: attack, decay, sustain, release as a curve (a, d, r: 0..1 of their ranges - drawn on a time
// scale that keeps short and long both readable; s: the level), filled under; the stage under `hotStage` brighter
// (0 a, 1 d, 2 s, 3 r; -1 none)
struct EnvelopeStages { float a = 0, d = .3f, s = .7f, r = .3f; };
void envelopeView(Canvas&, Rect r, const EnvelopeStages&, const ControlLook&, int hotStage = -1);
std::vector<float> envelopePoints(Rect r, const EnvelopeStages&);   // the curve's corners: x0,y0 (start) .. x4,y4 (end of release)

// --- Modulation (after FabFilter Twin 3) -----------------------------------------------------------------------------
// A knob's modulations, as rings in each source's colour: lane 0 in the gap between the knob's track and its body, lane
// 1 just outside the track (more lanes share lane 1). A span: the arc a modulation sweeps (dim). Now: the value the
// target has this moment, a bright arc from the knob's own value on lane 0 and a dot on the track. Values 0..1 of the
// knob's range, as knob() draws them (0 at 7 o'clock, 1 at 5).
struct RingGeometry { float cx = 0, cy = 0, radius = 0, width = 0; };
RingGeometry modRingGeometry(Rect knobRect, int lane);
float knobAngle(float value);   // degrees from up, clockwise: -135 .. 135
void modRingSpan(Canvas&, Rect knobRect, int lane, float from, float to, uint32_t colour, bool hot = false);
void modRingNow(Canvas&, Rect knobRect, float base, float now, uint32_t colour);
bool modRingHit(Rect knobRect, int lanes, float x, float y);   // on a ring (the knob's own track excluded: that drags it)
// A source's drag button: a disc in the source's colour with four arrows - drag it onto a target to modulate it; a dot
// at its corner when the source modulates something
void sourceButton(Canvas&, Rect r, uint32_t colour, bool hot, bool dragging, bool inUse);
// While a source is dragged: each target that takes it outlined in the source's colour (bright under the pointer), and
// the cable from the button to the pointer
void dropTarget(Canvas&, Rect r, uint32_t colour, bool over, float radius = 6);
void dragCable(Canvas&, float fromX, float fromY, float x, float y, uint32_t colour);
// A modulation's amount: a horizontal bipolar slider (-1 .. 1, drawn from the middle); bypassed: dim
void amountSlider(Canvas&, Rect r, float amount, uint32_t colour, bool hot, bool bypassed = false);

// --- Menu ------------------------------------------------------------------------------------------------------------
struct MenuItem {
    std::wstring label;
    int id = -1;   // a leaf's: what picking it returns
    std::vector<MenuItem> children;   // a category's items (and sub-categories)
    bool separator = false, enabled = true;
    bool twoColumns = false;
    bool filterable = false;
    bool checked =
        false;   // (checked as a current choice, besides the menu's current id: one per group)           // (a category with a filter box over its list: typing while it is open filters it)           // (a category's items in two columns side by side, row by row, scrolling as one)
    std::wstring icon;   // (an icon before its label: the column keeps a gutter for icons when any has one)
    // the info column, shown while it is under the pointer (or the keys' choice): when any of these is set
    std::wstring infoTitle, infoSubtitle, info;
    std::vector<std::wstring> tags;
    bool isCategory() const { return !children.empty(); }
    bool hasInfo() const { return !info.empty() || !tags.empty() || !infoSubtitle.empty(); }
};

class Menu {
public:
    struct Style {
        int wrapRows = 0;
        float rowH = 22, sepH = 11, textSize = 12, pad = 7, minColW = 150, maxColW = 300, infoW = 322, maxH = 0;
    };   // (maxH: the panel at most this tall, search row included; 0: as the room allows)
    Style style;
    std::function<float(std::wstring_view, float size)> measure;   // text widths (draw() sets the canvas's when unset)
    std::function<float(Canvas&, Rect, const MenuItem&)> infoImage;   // (the info column's picture, over its title: draws in the rect's width, returns the height it took; unset or 0: none)
    std::function<double()> now;   // milliseconds (unset: the steady clock); tests set their own
    bool searchable = true;   // a search row on top: typing filters every item of every category into one list
    float aimDelayMs = 300;   // the pointer heading for an open sub-menu: the row it crosses waits this long

    Menu() = default;
    Menu(const Menu& o) { *this = o; }
    Menu& operator=(const Menu& o);   // (its columns point into its own items: re-pointed on a copy)

    // Opens below `anchor` (above it when there is no room), within `bounds`; the item with id `current` is marked and
    // its path open (-1: none).
    void open(MenuItem root, Rect anchor, Rect bounds, int current = -1);
    void close()
    {
        opened = false;
        barCol = -1;
    }
    bool isOpen() const { return opened; }

    bool move(float x, float y);   // true over the menu
    enum class Click { Outside, Inside, Picked };
    Click down(float x, float y);   // Outside closes it; Picked: picked() says what
    bool wheel(float x, float y, float notches);   // true when it scrolled a column (or was over the menu)
    bool dragBar(float y);   // a column's scrollbar held (down() on it): follows the pointer; true while held
    void releaseBar() { barCol = -1; }
    bool key(unsigned vk);   // VK_UP/DOWN/LEFT/RIGHT/RETURN/ESCAPE (true: taken); RETURN on a leaf picks;
    // ESCAPE clears the search first, closes on the next
    bool text(wchar_t c);   // a typed character (WM_CHAR) into the search; backspace (8) takes one off
    void tick();   // a row the pointer crossed on its way to a sub-menu opens once it rests
    bool waiting() const { return pend.col >= 0; }   // (a row waiting to open: keep drawing)
    const std::wstring& search() const { return query; }
    void setSearch(std::wstring q)
    {
        query = std::move(q);
        filter();
    }
    Rect searchRect() const { return searchRow; }
    Rect clearRect() const { return clearBtn; }
    int picked() const { return pickedId; }
    void draw(Canvas&);

    struct Column {
        const MenuItem* parent = nullptr;
        Rect r;
        float scroll = 0;
        int hot = -1;
    };
    const std::vector<Column>& columns() const { return cols; }
    const MenuItem* infoItem() const;   // what the info column shows (null: no column)
    Rect infoRect() const { return info; }
    Rect bounds() const { return panel; }
    bool isCurrent(const MenuItem& m) const { return m.checked || (m.id >= 0 && m.id == currentId); }

private:
    MenuItem root, found;
    Rect anchor{}, area{}, panel{}, info{}, searchRow{}, clearBtn{};
    std::wstring query;
    float lastX = -1e9f, lastY = -1e9f;
    struct Pending {
        int col = -1, row = -1;
        double at = 0;
    } pend;
    double clock() const;
    void filter();   // the columns from the search (empty: the menu itself)
    bool aiming(float x, float y, const Rect& sub) const;
    bool opened = false;
    int currentId = -1, pickedId = -1;
    bool infoColumn = false;   // some item has something to say: the info column is always there, one width
    int focus = 0;   // the column the keys move in
    std::vector<Column> cols;
    void layout();   // columns from the open path (keeps their hot rows and scrolls)
    // layout's stages: the panel's side of the anchor (down: below it) and height; a column's width, its list flowed into
    // its sub-columns; the widest path of columns from a list; the columns placed from x (returns where they end)
    struct Fit {
        bool down;
        float h;
    };
    Fit fitHeight(float sh) const;
    float spanWidth(const Column& c) const;
    float pathWidth(const MenuItem& parent) const;
    float placeColumns(float x, float y, float h);
    // down's: a press on column k's scrollbar holds it (false: not on it); a press on one of its rows
    bool grabBar(size_t k, float x, float y);
    Click clickRow(size_t k, float x, float y);
    // key's: the next row from `from` that can be chosen (past separators), d rows a step (none: from); the focused
    // column's hot row a row down (d 1) or up (-1); into the hot category (pick: a hot leaf picked)
    int nextRow(const Column& c, int from, int d) const;
    void stepHot(int d);
    void enter(bool pick);
    // text's: a character into a search q, refilter run when it changed (false: not one it takes)
    bool typeInto(std::wstring& q, wchar_t c, void (Menu::*refilter)());
    float columnWidth(const MenuItem& parent) const;
    int barCol = -1;
    float barGrab = 0;   // (a scrollbar held: its column, where on the thumb)
    int rowAt(const Column& c, float x, float y) const;
    int wrapRows(const Column& c) const;
    std::wstring subQuery;
    MenuItem subFound;
    const MenuItem* subOrig = nullptr;
    Rect subBox;   // (an open filterable list's filter)
    void subFilter();
    float contentH(const Column& c) const;   // (its list's height as laid out: wrapped, two columns, or one)
    int across(const Column& c) const { return c.parent->twoColumns ? 2 : 1; }   // (rows a sub-column when its list flows into columns; 0: it doesn't)
    void reveal(Column& c, int row);   // scroll so the row shows
    void openAt(size_t col, int row);   // that row hot; its category's column beside it (or none)
    static bool findPath(const MenuItem& m, int id, std::vector<int>& path);
    float maxScroll(const Column& c) const;
    // draw's parts: the search row, a column and each of its rows, the info column
    void drawSearch(Canvas& cv, float optical);
    void drawColumn(Canvas& cv, size_t k, float optical);
    void drawFilterBox(Canvas& cv, const Column& c, float optical);
    float rowTop(const Column& c, size_t i, float runTop) const;
    void drawRows(Canvas& cv, const Column& c, float sw, float optical);
    void drawRow(Canvas& cv, const MenuItem& m, Rect row, bool hot, bool iconCol, float optical);
    void drawRowMark(Canvas& cv, const MenuItem& m, Rect row, bool hot, bool cur, bool iconCol);
    void drawInfo(Canvas& cv, const MenuItem& m);
};
}
