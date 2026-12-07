#pragma once
// OoidgetHost: the headless core (Core.h) drawn on a Canvas, for an application to embed.
//
// Threads: the host and the Canvas it draws on are the UI thread's alone: draw, layout, the pointer, key and edit calls,
// and every hook below (drawUse, drawSlot, drawPrimitive, compiledPainter, and the core's own callbacks) run synchronously
// on the thread that called in, as ooidget_app.h's rule says of its calls. The host takes no lock. The widget scripts run
// (QuickJS, ooidget_ui::Script) on that same thread.
// Ownership: the host owns the document's tree and state and its retained pictures. It does not own a Canvas: the one
// passed to draw is borrowed, and the host keeps a non-owning pointer to the last it drew on (to measure text between
// frames), guarded by Canvas::lifetime(), so a Canvas may be destroyed before the host. painted() and the other const
// accessors give views into the host's own containers: copy what you keep past the next draw.
#include "PrimitiveScene.h"
#include "Core.h"
#include "Occlusion.h"
// Widget components: interactive, reactive parts of an interface, defined as data - the same definition drawn natively
// here and on the web (ooidget-web: its runtime, its framework wrappers). A component's "widget":
//
//   "widget": {
//     "size": [w, h],                          its design units (a pixel at 100%)
//     "state": { "on": false, "tempo": 130 },  its state, as it starts (what its layers show and its behaviour changes)
//     "defs": "<linearGradient .../>",         SVG defs its layers share
//     "layers": [                               drawn in order, each when its "when" holds (JS: s the state, ui its hover)
//       { "use": "loop_lit", "when": "s.on" },  another component - a 2D drawing ("flat"), a 2.5D part ("part"), any
//                                               the app draws - over the whole widget, or "box": [x, y, w, h] of it
//       { "svg": "<rect .../>", "when": "s.on && !ui.down" },   an SVG fragment of its own
//       { "text": "s.tempo.toFixed(0)", "box": [x, y, w, h], "size": 22, "color": "#1b2a33", "align": "right",
//         "bold": true, "font": "Segoe UI" } ],
//     "regions": { "up": [x, y, w, h] },        named parts of it: ui.region is the one under the pointer
//     "interaction": "({ click(s, ui) { return { on: !s.on } } })",   (its "behaviour", as it was called, read too)
//                                               JS: click, press (s, ui), drag (s0, dx, dy, ui: s0 as it was pressed),
//                                               wheel (s, notches, ui) - each returns the state to change (or nothing);
//                                               key (s, name, ui): from the focused node up its parents, until one returns a
//                                               patch or a command; shown (s, ui): an overlay has just come into being
//     A result's "$focus": true this node takes the focus, "a/b" the node at that path under it, false back to where it
//     was; it also returns by itself when the node that took it goes. "$dismiss": what its entry's "dismiss" says is done.
//     "children": [ { "use": "transport_play", "x": 70, "y": 8, "bind": { "playing": "playing" } } ]
//   }                                           other widgets inside it; bind: their state's keys read from and written
//                                               to this one's (unbound keys their own)
//
// ui: { hover, down, region, focused, focusVisible, item } - for the widget (or child) itself. focusVisible: focused, and the
// keyboard last moved or used it (as CSS's :focus-visible); item: a repeated child's index. In key(): ctrl, alt too. Behaviour and expressions run in
// ooidget_ui::Script (QuickJS, sandboxed): the web runs the same code as it is.
#include "Paint.h"
#include "PaintSkia.h"
#include "Canvas.h"
#include <cstdint>

namespace ooidget_ui {

// The headless core (Core.h) drawn on a Canvas: the core's clock the system's, its text measured on the canvas, its hooks
// for what an app draws itself. What applications compile against.
class OoidgetHost : public ooidget::Core {
public:
    using json = nlohmann::json;
    // a layer's "use": the app draws that component into r (screen) - its 2D or 2.5D drawing, as it draws it anywhere
    std::function<void(Canvas&, const std::string& use, Rect r, const json& layer)> drawUse;
    // A layer { "slot": "stage" }: its box the host's to draw (an app's stage, a code pane) - and its pointer the host's.
    // false: this slot is not the host's to fill, and its placeholder is drawn - so a host fills some slots and not others
    std::function<bool(Canvas&, const std::string& slot, Rect r)> drawSlot;
    // A layer { "primitive": "lcd", ... }: drawn by the host, its box r (screen) - a drawing plain layers cannot say (a
    // front's LCD dots), the layer and the state it reads given
    std::function<void(Canvas&, const json& layer, Rect r, const json& state)> drawPrimitive;
    // A painter's compiled form, by its source (Paint.h): the host's say when set (a plugin's; null: interpreted), else
    // this program's own registry's; none found: its source run in QuickJS
    std::function<NativePainter(const std::string& source)> compiledPainter;
    // Painters on Skia (PaintSkia.h: the pixels CanvasKit draws on the web) where it is built in; false: on the Canvas
    bool skiaPainters = true;
    // each painter layer's pixels as last drawn on Skia, by "path|layer" - drawn again when what it reads changes
    struct Painted {
        uint64_t hash = 0;
        PaintedPixels pixels;
    };
    const std::unordered_map<std::string, Painted>& painted() const { return painted_; }
    // A widget's "tooltip" (an expression: its text) shown under it while hovered - drawn by this, called by the host
    // last in its frame (over everything); bounds the box keeps inside (the window). Its colours are the app's.
    void drawTooltip(Canvas& c, Rect bounds, uint32_t fill = 0x2a2b31, uint32_t ink = 0xece8f4);
    // The same in the context menu's look: the design tokens menu.background, .text, .separator (its edge) and .shadow,
    // light or dark as env.dark says
    void drawThemedTooltip(Canvas& c, Rect bounds);
    // Where a tooltip stands: under its part - one larger than a button, by the pointer - or beside it, over it where
    // there is no room under, never over the pointer, inside the bounds
    bool tooltipLayout(Canvas& c, Rect bounds, std::string& text, Rect& box);

    OoidgetHost();
    ~OoidgetHost();
    // the widget drawn fitted into `area` (its aspect kept, centred; zoom 0: fitted, else that zoom); a new definition
    // (another widget, or this one edited) keeps its state where the keys are still there
    void draw(Canvas& c, const json& widget, Rect area, const Resolve& resolve, float zoom = 0);
    // Paint an already evaluated frame, retaining its pictures under the core's hashes.
    // Host operations call this host's drawing hooks.
    void paintFrame(Canvas& c, const ooidget::Frame& frame);
    // laid out only - its tree built where draw would put it, nothing painted: what it shows, where, picked and clicked as
    // drawn (a headless app's interface, its frames made but never drawn)
    void layout(const json& widget, Rect area, const Resolve& resolve, float zoom = 0);
    // the core's events, at this moment on the clock
    bool mouseMove(float x, float y) { return pointerMove(x, y, clock()); }
    bool mouseDown(float x, float y) { return pointerDown(x, y, clock()); }
    bool mouseUp(float x, float y) { return pointerUp(x, y, clock()); }
    bool mouseCancel() { return pointerCancel(clock()); }
    bool contextMenu(float x, float y) { return Core::contextMenu(x, y, clock()); }
    bool middleClick(float x, float y) { return Core::auxClick(x, y, clock()); }
    bool wheel(float x, float y, float notches) { return Core::wheel(x, y, notches, clock()); }
    bool wheelAcross(float x, float y, float notches) { return Core::wheelAcross(x, y, notches, clock()); }   // (+ to the right; Shift with wheel() comes here too)
    bool key(int vk, bool shift, bool ctrl, bool alt = false) { return Core::key(vk, shift, ctrl, alt, clock()); }
    bool keyUp(int vk, bool shift, bool ctrl, bool alt = false) { return Core::keyUp(ooidget::KeyEvent{ vk, {}, {}, shift, ctrl, alt, false }, clock()); }
    bool character(wchar_t ch) { return Core::character(ch, clock()); }
    bool editCommand(const std::string& what) { return Core::editCommand(what, clock()); }
    float lastDrawMs = 0;   // (the last draw's time - its layers issued to the canvas, not the GPU's work)
    size_t retainedHits = 0, retainedDrawn = 0;
    // a shape a draw list hands over: drawn as a shape layer is, its box in canvas units, zoom canvas units a design unit;
    // key: its place, for its blurs' pictures
    void drawShapeLayer(Canvas& c, const json& layer, Rect box, float zoom, const std::string& key);
    bool skiaShapes = true;   // (shape layers on Skia, as the web's SVG of them is drawn - where built with it)
    size_t layersLive = 0, layersKept = 0;   // (layers drawn live / from a kept run's picture, since reset)
    bool profileLayers = false;
    std::map<std::string, double> layerMs;   // (each layer's drawing time in ms - "path#index" - summed while profiled)
    std::vector<std::string> redrawn;   // (the nodes drawn anew this frame - their paths)
    // A still subtree drawn as one picture: one whose every node is a kept picture (no live layer, no live text, no slot,
    // no blend or fade), the same two frames running - so a still panel of fifty nodes costs one picture, not fifty
    bool flatten = true;
    bool occlusion = true;   // render-only: covered nodes retain their input and focus state
    size_t occludedNodes = 0, occlusionCandidates = 0;
    size_t treesKept = 0, treesDrawn = 0;   // (subtrees drawn from their picture / into it, since reset)
    std::vector<std::pair<std::string, const char*>> liveNodes;   // (this frame's nodes live by their own doing, and why: what stops their subtrees being one picture)

private:
    ooidget::OcclusionPlan occlusionPlan_;
    void textStyle(Canvas& c, const json& layer, bool on);
    struct CanvasMeasure;
    std::unique_ptr<CanvasMeasure> canvasMeasure_;
    std::wstring pictureKey_;   // (its pictures' keys: this host's own - two hosts drawing the same paths never share one)
    std::unordered_map<std::string, Painted> painted_;
    void paintNode(Canvas& c, const ooidget::DrawNode& n);
    void paintNodeItself(Canvas& c, const ooidget::DrawNode& n);   // (paintNode, the subtree's picture aside)
    void paintKids(Canvas& c, const ooidget::DrawNode& n);
    struct Tree {
        uint64_t sig = 0;
        bool still = false;
        Rect bounds{};
    };
    std::unordered_map<const ooidget::DrawNode*, Tree> trees_;   // (this frame's subtrees: their signatures, whether still, their reach)
    struct TreeSeen {
        uint64_t sig = 0;
        int frames = 0;
    };
    std::unordered_map<std::string, TreeSeen> treesSeen_;   // (each subtree's signature over the frames: how long the same)
    bool inTree_ = false;   // (painting into a subtree's picture: none nested in it)
    const Tree& treeOf(const ooidget::DrawNode& n);
    // paintKids' stages: whether a kid's subtree is a still picture to join a run; a run of kids [i, j)'s signature and
    // the box they reach; and the run drawn as its kept picture once still long enough (false: not drawn so)
    bool stillKid(const ooidget::DrawNode& n, size_t i) const;
    uint64_t runSignature(const ooidget::DrawNode& n, size_t i, size_t j, Rect& bounds);
    bool paintKeptRun(Canvas& c, const ooidget::DrawNode& n, size_t i, size_t j);
    struct SceneSegment {
        uint64_t hash = 0;
        Rect rect;
        size_t first = 0;
        std::vector<prim::Primitive> data;
    };
    std::unordered_map<std::string, std::vector<SceneSegment>> sceneSegments_;
    size_t sceneSegmentCount_ = 0;
    const SceneSegment* sceneSegmentFor(const ooidget::DrawNode&, const ooidget::DrawSegment&, bool& hit);
    bool paintSceneSegment(Canvas&, const ooidget::DrawNode&, const ooidget::DrawSegment&, bool& hit);
    void paintSegments(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawSegments& segs);
    void paintOps(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawOps& ops);
    // each kind of op, as paintOp hands it on
    void paintOp(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawOp& op);
    void paintSvgOp(Canvas& c, const ooidget::DrawNode& n, const ooidget::SvgOp& v);
    void paintHostOp(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawOp& op, const ooidget::HostOp& h);
    void paintPainterOp(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawOp& op, const ooidget::HostOp& h, const json& view);
    void paintImageOp(Canvas& c, const ooidget::ImageOp& i, Rect box);
    void paintShapeOp(Canvas& c, const std::string& path, const ooidget::ShapeOp& s);
    void paintRunsOp(Canvas& c, const ooidget::RunsOp& r);
    void paintTextOp(Canvas& c, const json& layer, const ooidget::TextOp& t);
    void paintShape(Canvas& c, const std::string& path, const ooidget::ShapeOp& shape);
    struct ShapePaint;   // (a shape op as paintShape paints it: its outline, box, zoom, opacity and turn - its effects each drawn by it)
};

}
