// ooidget_ui::Bench - the designer bench: one component in isolation, large, on its own stage, its parameters on sliders (a
// small immediate-mode panel, Dear ImGui's way: laid out and hit-tested each frame), its definition beside it, kept in
// step. Four views of the component's layers:
//   Composite  all its layers, as it is used
//   Layers     each layer alone, side by side, back to front
//   3D         the layers as sheets in space, stacked by height, seen by an orbiting camera (drag the stage: up / down
//              tilts, sideways spins; Top View resets) - each sheet a flat picture made once, drawn turned and foreshortened
// Generic: what it shows is a subject - how many layers, how to draw one, their names, the parameter sections - so any
// component of any app can be put on it (an app keeps its subject's numbers; the bench only moves them).
#pragma once
#include "Canvas.h"
#include <functional>
#include <string>
#include <vector>

namespace ooidget_ui {

struct BenchParam {
    std::wstring label;
    float* value = nullptr;
    float lo = 0, hi = 1;
    int decimals = 2;
};
struct BenchSection {
    std::wstring heading;
    std::vector<BenchParam> params;
    std::wstring note;
};   // (note: a word beside its heading - where its numbers come from)

// the bench's colours (a modeller's: neutral greys, the value fields a quiet blue, the accent for what is picked)
struct BenchStyle {
    uint32_t stage = 0x2a2b2f, stage3D = 0x26272b, panel = 0x1f2024, box = 0x2a2b30, boxHead = 0x303137, field = 0x18191c, fieldHot = 0x1f2024;
    uint32_t value = 0x40618f, valueHot = 0x4a70a6, text = 0xe4e5e9, label = 0xa3a6ae, dim = 0x7d808a, segment = 0x232428, segmentOn = 0x3a3c43;
};

struct BenchSubject {
    int layers = 1;
    std::function<void(Rect at, int layer)> draw;   // (layer -1: all of them, composed)
    std::function<std::wstring(int layer)> layerName;
    std::vector<BenchSection> sections;
    std::string definition;   // (its definition as text - JSON: shown under the sliders, monospace)
    std::wstring hint;   // (a line over the stage: how to work it)
    uint32_t background = 0x202024;   // (the stage of the flat views)
    size_t key = 0;   // (what it is now: the 3D view's cached sheets are keyed by it)
    bool hostCards = false;   // (the layers view's cards drawn by the host - components - only placed here)
    float cardAspect = 1;   // (the layers view: each card's drawing, width over height)
    float unitsW = 0, unitsH = 0;   // (a board: its size in units - the flat view shown at a zoom, 100% a unit a pixel, and panned)
    float hitRadius = .5f;   // (its part, of the sheet's size: in the 3D view a click there works it)
    // the component worked by hand on the stage (pointer at x, y; dx, dy since the last move; the stage's rect)
    std::function<void(float x, float y, float dx, float dy, bool shift, bool ctrl, Rect stage)> drag;
    // a solid (a turned or lofted part): drawn whole by the 3D view from the orbiting camera (yaw round it, tilt from
    // straight down 0 to its side 90) - in place of its layers as sheets
    std::function<void(Rect at, float yaw, float tilt, int shading)> draw3D;   // (shading: 0 wireframe, 1 solid, 2 shaded, 3 rendered)
    // the layers' views: one picked (a click on it - the Layers view's cell) and marked; selected: the one picked now
    std::function<void(int layer)> selectLayer;
    int selected = -1;
    // the 3D view: what of the subject is under the pointer (true: a press there drags it, not the camera), and what it
    // draws over the solid (handles) - the solid's rect, the camera
    std::function<bool(float x, float y)> hit;
    std::function<void(Canvas& c, Rect at, float yaw, float tilt)> overlay;
    // its bake played (the Baked view): the part as baked, leaning pitch / yaw (degrees, within what the bake allows) and
    // turned by angle (degrees clockwise) - a drag on the part turns it, beside it leans it, the wheel turns it
    std::function<void(Rect at, float pitch, float yaw, float angle)> drawBaked;
    float bakedReach = 0;   // (how far it leans, degrees each way: the drag's limit)
};

class Bench {
public:
    int view = 0;   // 0 composite, 1 layers, 3 3D, 4 baked
    float bakedPitch = 0, bakedYaw = 0, bakedAngle = 0;   // (the Baked view's: the part's lean and its turn)
    int shading = 3;   // (the 3D view's: 0 wireframe, 1 solid, 2 shaded, 3 rendered - the cheaper, the faster)
    float zoom = 1;   // (the 3D view's: the wheel's)
    bool wheel(float x, float y, float notches, bool shift = false);   // (shift: a bake's turn, not its zoom)
    float boardZoom = 0, panX = 0, panY = 0;   // (a board's: 0 - fitted)
    float flatZoom = 1, flatPanX = 0, flatPanY = 0;   // (every other view's: the wheel zooms it about the pointer, the middle button pans)
    float tiltX = 0, tiltY = 0;   // (a board's 3D view: facing it, tilted left / right and up / down - degrees)   // (true: the bench took it - over the 3D stage)
    float tilt = 0, yaw = 0, spread = 0;   // (the 3D view's camera, degrees; explode: its layers lifted apart, of their size)
    void draw(Canvas& c, Rect area, const BenchSubject& s);
    void layout(Rect area, const BenchSubject& s);
    // the layers view's cards: as many columns as make them largest, in order (left to right, then down) - each card, and
    // its drawing's box (padded, under its name)
    struct Card { Rect card, drawing; };
    static std::vector<Card> cards(Rect stage, int n, float aspect);   // (where draw would put the stage, the view it would show - nothing drawn)
    bool mouseDown(float x, float y, bool shift, bool ctrl);   // (true: the bench took it)
    void mouseMove(float x, float y);
    void mouseUp();
    bool grab(float x, float y);   // (the middle button: a board's stage grabbed and dragged - panned - at any zoom)
    bool dragging() const { return drag_ != None; }
    void nextView() { view = view == 0 ? 1 : view == 1 ? 3 : view == 3 && baked_ ? 4 : 0; }
    BenchStyle style;
    float pointerX = -1, pointerY = -1;   // (the pointer: what is under it lit)
    float panelScroll = 0;   // (the parameters' panel: scrolled by the wheel)
    std::vector<std::wstring> collapsed;   // (the panel's sections folded shut, by heading)
    Rect stage() const { return stage_; }
    float panelWidth = 340;
    float boardZoomNow() const { return boardZoom > 0 ? boardZoom : fitZoom_; }   // (a board's zoom as shown: fitted until set)
    bool chrome = true;   // (its own controls over the stage - the view tabs, the hint, Fit: off when the host draws them)
    bool panelShown = true;   // (its properties panel drawn: off when the host draws it - the panel's place still kept)
    // the parameters' fields, Blender's: dragged from their value (fine: a tenth as fast - the app sets it, Shift held), or
    // clicked and typed into - the app passes the keys while editing() (Enter keeps, Escape drops, a click elsewhere keeps)
    bool fine = false;
    bool editing() const { return editValue_ != nullptr; }
    bool key(unsigned vk);
    bool character(wchar_t ch);
    bool endEdit(bool keep);

private:
    std::vector<std::pair<Rect, std::wstring>> heads_;
    Rect panel_{};
    float panelContent_ = 0;
    struct Slider {
        Rect r;
        float* v;
        float lo, hi;
        int decimals = 2;
    };
    float pressX_ = 0, startValue_ = 0;
    bool moved_ = false;   // (a field's drag: from where, from what; moved - else a click, to type)
    float* editValue_ = nullptr;
    std::wstring editText_;
    bool editSeen_ = false, editFresh_ = false;   // (the field being typed into, its text; drawn last frame)
    enum Drag { None, SliderDrag, Part, Orbit, Pan, Tilt, FlatPan, BakedLean, BakedTurn } drag_ = None;
    bool baked_ = false;
    float bakedReach_ = 0;
    Rect bakedPart_{};
    bool flat_ = false;
    Rect flatFit_{};
    std::vector<std::pair<Rect, std::pair<float, float>>> nudges_;   // (a board's tilt buttons: what each adds)
    std::vector<Slider> sliders_;
    std::vector<Rect> tabs_;
    Rect stage_{}, topView_{};
    std::vector<std::pair<Rect, std::pair<float, float>>> presets_;
    std::vector<Rect> shades_;
    Rect fit_{}, full_{};
    bool board_ = false;
    float fitZoom_ = 1;
    bool solid_ = false;
    std::vector<Rect> cells_;
    std::function<void(int)> selectLayer_;
    std::function<bool(float, float)> hit_;
    int slider_ = -1;
    float lastX_ = 0, lastY_ = 0;
    bool shift_ = false, ctrl_ = false;
    float hitR_ = 0, hitCos_ = 1, hitX_ = 0;
    std::vector<float> hitYs_;
    std::function<void(float, float, float, float, bool, bool, Rect)> subjectDrag_;
    // draw's stages, over one frame's shared state (Bench.cpp): the frame begun; the stage's floor or grid; the subject
    // in each view, and their controls; the stage's own controls; the panel, its sections, their fields, the definition
    struct Frame;
    void beginFrame(Rect area, const BenchSubject& s);
    void drawFloor(const Frame& f);
    void drawFlatGrid(const Frame& f);
    void drawView(const Frame& f);
    void drawBakedView(const Frame& f);
    void drawLayerCards(const Frame& f);
    void drawSolid(const Frame& f);
    void drawNudges(const Frame& f);
    void drawPresets(const Frame& f);
    void drawSheets(const Frame& f);
    void drawBoard(const Frame& f);
    void drawFlatFit(const Frame& f);
    void drawTabs(const Frame& f);
    void drawPanel(const Frame& f);
    float drawSection(const Frame& f, const BenchSection& sec, float y);
    float drawParam(const Frame& f, const BenchParam& p, float y);
    void drawEditField(const Frame& f, Rect field);
    float drawDefinition(const Frame& f, float y);
    // mouseDown's: a press on the stage's controls, the stage, the panel (true: taken); mouseMove's drags
    bool clickViewControl(float x, float y);
    bool clickZoomControl(float x, float y);
    bool clickNudge(float x, float y);
    bool pressStage(float x, float y);
    void pressPart(float x, float y);
    bool onPart(float x, float y) const;
    void pressPanel(float x, float y);
    void turnBaked(float x, float y);
    void dragSlider(float x);
};

}
