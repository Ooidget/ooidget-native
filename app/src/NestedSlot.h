// A slot filled with another document: its own Document and OoidgetHost (state, focus, hover, selection, clock), drawn
// clipped into the slot's box at a zoom and pan, and given the pointer and keys that fall there. The UI thread's alone.
#pragma once
#include "Canvas.h"
#include "Document.h"
#include "Focus.h"
#include "OoidgetHost.h"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace ooidget_app {

class NestedSlot {
public:
    using json = nlohmann::json;
    // a command the document raised, { method, params, from } as JSON: told to the app once its host has returned
    using CommandSink = std::function<void(const std::string& commandJson)>;
    // throws (std::exception, saying why) when the bundle, its root or its state is not good. `outer`: the window's host,
    // whose clipboard the document shares - and nothing else.
    NestedSlot(const char* bundleJson, const char* root, const char* stateJson, const std::filesystem::path& images, const ooidget_ui::OoidgetHost& outer, CommandSink sink);

    // The root drawn at `zoom` nested design units to one of the outer root's (<= 0: the whole root fitted into the box,
    // centred), its top left `pan` (the outer root's units) from the box's, clipped to the box; `outerZoom`: the outer root's
    // as drawn, `env` its environment (the document's own is that, less the window's). Its menus and popups are inside the
    // clip, its tooltips not shown. false: not drawn - the slot's placeholder is.
    bool draw(ooidget_ui::Canvas& c, ooidget::Rect box, float outerZoom, const json& env);
    void view(float zoomAt, float x, float y);
    void merge(const json& patch);   // (into its state: all or none - throws, saying why)

    // The input, the pointer in the outer window's own units - the document is laid out where it is drawn. Each answers
    // whether the document changed what it shows.
    struct Modifiers {
        bool shift, ctrl, alt;
    };
    bool move(float x, float y, Modifiers m);
    bool down(float x, float y, Modifiers m);
    bool up(float x, float y, Modifiers m);
    bool context(float x, float y, Modifiers m);
    bool wheel(float x, float y, float dx, float dy, Modifiers m, bool& used);   // (used: false - the app may zoom or pan with it)
    bool key(int vk, bool pressed, Modifiers m);
    bool character(wchar_t ch, Modifiers m);
    bool leave(Modifiers m);
    bool cancel(Modifiers m);   // (a press that will not end)
    bool focusOut(Modifiers m);
    bool focus(const FocusTarget& target);   // (its focus moved, as oo_window_focus says; false: no shown node there)
    json focused() const { return host.focusedNode(); }   // ({ path, use?, id? }, or null)

    // what the app reads of it, in the root's own design units
    json pick(float x, float y) const;   // { hit, path, use, layer, layerKind, box }
    json boxes() const { return host.boxes(); }
    json size() const;   // [w, h]
    json state() const { return host.state; }
    const std::string& error() const { return error_; }
    int mode = 0;   // 0: the pointer and keys are the document's; 1: they are the app's alone, the document inert
    // drawn in the last frame, so as to be paced: a frame while it moves or its caret blinks
    bool shown = false;
    bool moving() const { return shown && host.animating(); }
    bool blinking() const { return shown && host.editing(); }
    std::string cursor() const { return host.cursor(); }

private:
    bool run(Modifiers m, const std::function<bool()>& call);   // (call into the host with the window's modifiers held)
    bool within(const std::function<bool()>& call);   // (call into the host; the commands it raised told to the app after)
    // where the root is, as the view says: its zoom (screen units a design unit) and the area it fills there
    struct Place {
        float zoom;
        ooidget::Rect area;
    };
    Place placed(ooidget::Rect box, float outerZoom) const;
    void refreshEnv(const json& outerEnv);

    Document document;
    ooidget_ui::OoidgetHost host;
    CommandSink sink;
    std::vector<json> raised;
    std::string error_;
    int inHost = 0;
    float zoom = 0, panX = 0, panY = 0;
};

}
