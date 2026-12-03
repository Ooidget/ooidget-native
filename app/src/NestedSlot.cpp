#include "NestedSlot.h"
#include <algorithm>
#include <utility>

namespace ooidget_app {

namespace {
// where the pointer is when it has left: nothing is under it, so the document loses its hover
constexpr float kNowhere = -1e6f;
// what of the window's environment is no nested document's: its frame, and whether it is active or maximised
constexpr const char* kWindowOnly[] = { "windowFrame", "windowActive", "windowMaximised" };
}

NestedSlot::NestedSlot(const char* bundleJson, const char* root, const char* stateJson, const std::filesystem::path& images, const ooidget_ui::OoidgetHost& outer, CommandSink commandSink)
    : document(bundleJson, root, images), sink(std::move(commandSink))
{
    document.adopt(host);
    host.onCommand = [this](const json& cmd) { raised.push_back(cmd); };
    host.clipboardGet = outer.clipboardGet;
    host.clipboardSet = outer.clipboardSet;
    if (stateJson && *stateJson) {
        const json initial = parsed(stateJson);
        if (!initial.is_object()) throw std::invalid_argument("a state is a JSON object");
        document.mergeState(host, document.root, host.state, initial, nullptr);
    }
    host.startState(document.widget(), document.resolver());
}

json NestedSlot::size() const { return document.widget().value("size", json::array({ 100, 40 })); }

// the whole root fitted into the box, centred, or at the view's zoom and pan
NestedSlot::Place NestedSlot::placed(ooidget::Rect box, float outerZoom) const
{
    const json sz = size();
    const float w = sz[0].get<float>(), h = sz[1].get<float>();
    if (zoom <= 0) {
        const float z = std::min(box.w / w, box.h / h);
        return { z, { box.x + (box.w - w * z) / 2, box.y + (box.h - h * z) / 2, w * z, h * z } };
    }
    const float z = zoom * outerZoom;
    return { z, { box.x + panX * outerZoom, box.y + panY * outerZoom, w * z, h * z } };
}

void NestedSlot::refreshEnv(const json& outerEnv)
{
    json own = outerEnv;
    for (const char* key : kWindowOnly) own.erase(key);
    own["themes"] = document.activeThemes();
    if (own != host.hostEnv) host.hostEnv = std::move(own);
}

bool NestedSlot::draw(ooidget_ui::Canvas& c, ooidget::Rect box, float outerZoom, const json& env)
{
    shown = false;
    if (box.w <= 0 || box.h <= 0) return true;   // (nothing to show, nothing to pace: it is not drawn)
    struct Clipped {
        ooidget_ui::Canvas& canvas;
        Clipped(ooidget_ui::Canvas& k, ooidget::Rect to) : canvas(k) { canvas.clip(to); }
        ~Clipped() { canvas.unclip(); }
    };
    try {
        refreshEnv(env);
        const Place at = placed(box, outerZoom);
        const Clipped clipped(c, box);
        within([&] {
            host.draw(c, document.widget(), at.area, document.resolver(), at.zoom);
            return true;
        });
        error_ = host.error;
        shown = true;
        return true;
    } catch (const std::exception& e) {
        error_ = e.what();
        return false;
    }
}

void NestedSlot::view(float zoomAt, float x, float y)
{
    zoom = zoomAt;
    panX = x;
    panY = y;
}

void NestedSlot::merge(const json& patch) { document.mergeState(host, document.root, host.state, patch, nullptr); }

// The host is never left holding a call that the app's answer to a command could change: the app hears them after.
bool NestedSlot::within(const std::function<bool()>& call)
{
    ++inHost;
    bool changed = false;
    try {
        changed = call();
    } catch (...) {
        --inHost;
        throw;
    }
    --inHost;
    if (!inHost && !raised.empty()) {
        const std::vector<json> told = std::exchange(raised, {});
        for (const json& cmd : told) sink(cmd.dump(-1, ' ', false, json::error_handler_t::replace));
    }
    return changed;
}

bool NestedSlot::run(Modifiers m, const std::function<bool()>& call)
{
    host.setModifiers(m.shift, m.ctrl, m.alt);
    return within(call);
}

bool NestedSlot::move(float x, float y, Modifiers m) { return run(m, [&] { return host.mouseMove(x, y); }); }
bool NestedSlot::down(float x, float y, Modifiers m) { return run(m, [&] { return host.mouseDown(x, y); }); }
bool NestedSlot::up(float x, float y, Modifiers m) { return run(m, [&] { return host.mouseUp(x, y); }); }
bool NestedSlot::context(float x, float y, Modifiers m) { return run(m, [&] { return host.contextMenu(x, y); }); }
bool NestedSlot::character(wchar_t ch, Modifiers m) { return run(m, [&] { return host.character(ch); }); }
bool NestedSlot::leave(Modifiers m) { return run(m, [&] { return host.mouseMove(kNowhere, kNowhere); }); }
bool NestedSlot::cancel(Modifiers m) { return run(m, [&] { return host.mouseCancel(); }); }

bool NestedSlot::focusOut(Modifiers m)
{
    return run(m, [&] {
        host.focusOut();
        return true;
    });
}

bool NestedSlot::focus(const FocusTarget& target)
{
    bool found = false;
    within([&] {
        found = focusNode(host, target);
        return found;
    });
    return found;
}

bool NestedSlot::wheel(float x, float y, float dx, float dy, Modifiers m, bool& used)
{
    return run(m, [&] {
        used = dx != 0 ? host.wheelAcross(x, y, dx) : host.wheel(x, y, dy);
        return used;
    });
}

bool NestedSlot::key(int vk, bool pressed, Modifiers m)
{
    return run(m, [&] { return pressed ? host.key(vk, m.shift, m.ctrl, m.alt) : host.keyUp(vk, m.shift, m.ctrl, m.alt); });
}

// the root's units to the screen's and back: its top left and zoom as last drawn
json NestedSlot::pick(float x, float y) const
{
    const ooidget::Rect origin = host.bounds();
    const float z = host.zoom() > 0 ? host.zoom() : 1;
    const auto hit = host.pick(origin.x + x * z, origin.y + y * z);
    if (!hit.hit) return { { "hit", false } };
    const ooidget::Rect r = hit.r;
    return { { "hit", true },
             { "path", hit.path },
             { "use", hit.use },
             { "layer", hit.layer },
             { "layerKind", hit.layerKind },
             { "box", { (r.x - origin.x) / z, (r.y - origin.y) / z, r.w / z, r.h / z } } };
}

}
