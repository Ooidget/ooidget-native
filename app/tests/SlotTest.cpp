// A root's slots filled by the app: their boxes told to it once when they change; the pointer and keys that fall on a
// filled slot sent to it, in the slot's own units, with a press captured to its release, and the root's widgets seeing none
// of them; and a pixel buffer drawn into the slot's box alone, replaced by a version, set from another thread, taken away
// again for the placeholder, and left pending as the window closes; and a nested document drawn there at a zoom, given the
// pointer and keys, read by its boxes and picks, its commands told to the app, and paced. Headless windows, frames drawn
// offscreen: nothing shown.
#include "Headless.h"
#include <nlohmann/json.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace headless;
using nlohmann::json;

namespace {
// a slot over the whole root (its size follows the window's), and a pad of the fixtures beside a slot of its own
json bundleWith(const std::string& fixtures)
{
    json bundle = json::parse(fixtures);
    bundle["components"]["full"] = json::parse(R"J({ "widget": { "size": [200, 100], "minSize": [100, 50], "layers": [
        { "shape": "rect", "effects": [{ "type": "fill", "color": "#101040" }] }, { "slot": "stage" } ] } })J");
    bundle["components"]["beside"] = json::parse(R"J({ "widget": { "size": [400, 200], "minSize": [200, 100], "state": { "held": "" },
        "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#ffffff" }] }, { "slot": "stage", "box": [200, 20, 150, 100] }],
        "children": [{ "use": "pad", "frame": { "l": 20, "t": 20, "w": 100, "h": 100 }, "bind": { "held": "held" } }] } })J");
    return bundle;
}

struct Heard {
    std::vector<std::string> slots;   // (the boxes told, as JSON)
    std::vector<json> events;   // (the slot input, each with its slot's name)
    std::vector<std::string> commands;
    std::vector<json> slotCommands;   // (a nested document's, each with its slot's name)
};
void onSlots(void* ctx, const char* boxes) { static_cast<Heard*>(ctx)->slots.push_back(boxes); }
void onSlotInput(void* ctx, const char* slot, const char* event)
{
    json e = json::parse(event);
    e["slot"] = slot;
    static_cast<Heard*>(ctx)->events.push_back(std::move(e));
}
void onSlotCommand(void* ctx, const char* slot, const char* command)
{
    json c = json::parse(command);
    c["slot"] = slot;
    static_cast<Heard*>(ctx)->slotCommands.push_back(std::move(c));
}
void onCommand(void* ctx, const char* method, const char*) { static_cast<Heard*>(ctx)->commands.push_back(method); }

// the window's frame on `canvas`, as a window draws it, read back (BGRA)
std::vector<uint32_t> frame(OoWindow* window, ooidget_ui::Canvas& canvas)
{
    canvas.captureNext = true;
    canvas.begin();
    window->drawFrame(canvas);
    canvas.end();
    return canvas.captured;
}

struct Screen {
    ooidget_ui::Canvas canvas;
    OoWindow* window;
    Screen(OoApp* app, OoWindow* w) : window(w)
    {
        app->prepare(canvas);
        const Rect a = w->area();
        if (!canvas.initialiseOffscreen((unsigned)a.w, (unsigned)a.h, 96)) check(false, "an offscreen canvas");
        frame(w, canvas);   // (laid out, as a window's first frames)
    }
    std::vector<uint32_t> shot() { return frame(window, canvas); }
};

// how many of the pixels in the box (x, y, w, h) of a w-wide picture are red, green or whatever
struct Count { int red = 0, green = 0, other = 0; };
Count inBox(const std::vector<uint32_t>& px, int width, int x0, int y0, int w, int h)
{
    Count n;
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x) {
            const uint32_t p = px[(size_t)y * width + x];
            const int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
            if (r > 240 && g < 16 && b < 16) ++n.red;
            else if (g > 240 && r < 16 && b < 16) ++n.green;
            else ++n.other;
        }
    return n;
}

std::vector<uint8_t> solid(int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
{
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (size_t i = 0; i < px.size(); i += 4) px[i] = r, px[i + 1] = g, px[i + 2] = b, px[i + 3] = a;
    return px;
}

bool fill(OoWindow* window, const char* slot, const std::vector<uint8_t>& px, int w, int h, uint64_t version) { return oo_window_slot_pixels(window, slot, px.data(), w, h, w * 4, version) == 1; }

// --- 1: the boxes told ---------------------------------------------------------------------------------------------

void boxes(OoApp* app, const std::string& bundle)
{
    OoWindow* window = oo_window_new_headless(app, 200, 100, bundle.c_str(), "full");
    check(window != nullptr, "a headless window with a slot");
    if (!window) return;
    Heard heard;
    oo_window_on_slots(window, onSlots, &heard);
    layOut(app, window);
    SendMessageW(window->hwnd, WM_PAINT, 0, 0);
    check(heard.slots.size() == 1 && json::parse(heard.slots[0]) == json::parse(R"({ "stage": [0, 0, 200, 100] })"), "the slot's box told at the first frame");
    check(json::parse(oo_window_slots(window)) == json::parse(heard.slots[0]), "oo_window_slots gives the same");
    SendMessageW(window->hwnd, WM_PAINT, 0, 0);
    check(heard.slots.size() == 1, "nothing changed, nothing told");
    const float scale = GetDpiForWindow(window->hwnd) / 96.f;
    sizeClient(window, (int)(300 * scale), (int)(150 * scale));
    layOut(app, window);
    SendMessageW(window->hwnd, WM_PAINT, 0, 0);
    check(heard.slots.size() == 2 && json::parse(heard.slots[1]) == json::parse(R"({ "stage": [0, 0, 300, 150] })"), "the box told again once the window is resized");
    oo_window_close(window);
}

// --- 2: the input --------------------------------------------------------------------------------------------------

std::string types(const Heard& heard, size_t from = 0)
{
    std::string out;
    for (size_t i = from; i < heard.events.size(); ++i) out += (out.empty() ? "" : " ") + heard.events[i]["type"].get<std::string>();
    return out;
}

void pointerOnSlot(OoWindow* window, Heard& heard)
{
    const auto one = std::vector<uint8_t>(solid(1, 1, 255, 0, 0));
    check(fill(window, "stage", one, 1, 1, 1), "the slot filled, so that it takes input");
    send(window, WM_MOUSEMOVE, 250, 50);
    check(heard.events.size() == 1 && heard.events[0]["type"] == "move" && heard.events[0]["x"] == 50 && heard.events[0]["y"] == 30, "a move over the slot: its own units");
    check(heard.events[0]["w"] == 150 && heard.events[0]["h"] == 100 && heard.events[0]["slot"] == "stage", "its box's size and name with it");
    send(window, WM_LBUTTONDOWN, 250, 50);
    send(window, WM_MOUSEMOVE, 390, 190);   // (past the slot's right and bottom edges, still the slot's)
    check(heard.events.size() == 3 && heard.events[2]["x"] == 190 && heard.events[2]["y"] == 170, "captured: moves past the edge are the slot's, outside its box");
    send(window, WM_LBUTTONUP, 390, 190);
    check(types(heard) == "move down move up leave", "released outside: up, then the pointer has left");
    check(window->state().value("held", "x").empty() && heard.commands.empty(), "the root's pad saw none of it");
}

void pointerOnRoot(OoWindow* window, Heard& heard)
{
    const size_t before = heard.events.size();
    send(window, WM_MOUSEMOVE, 50, 50);
    send(window, WM_LBUTTONDOWN, 50, 50);
    send(window, WM_MOUSEMOVE, 250, 50);   // (a press on the pad goes on to the pad over the slot)
    send(window, WM_LBUTTONUP, 250, 50);
    check(heard.events.size() == before, "a press that began on the root's pad never reaches the slot");
    check(window->state().value("held", "") == "release" && heard.commands == std::vector<std::string>{ "released" }, "the pad's press, drag and release are its own");
}

// a wheel notch at x, y: its point in screen pixels, as the window system gives it (headless::send does so on Windows only)
void wheelNotch(OoWindow* window, float x, float y)
{
#if defined(_WIN32)
    send(window, WM_MOUSEWHEEL, x, y, MAKEWPARAM(0, WHEEL_DELTA));
#else
    const float s = GetDpiForWindow(window->hwnd) / 96.f;
    POINT at{ (LONG)std::lround(x * s), (LONG)std::lround(y * s) };
    ClientToScreen(window->hwnd, &at);
    SendMessageW(window->hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(at.x, at.y));
#endif
}

void wheelKeysAndContext(OoWindow* window, Heard& heard)
{
    const size_t before = heard.events.size();
    wheelNotch(window, 250, 50);
    check(heard.events.size() == before + 1 && heard.events.back()["type"] == "wheel" && heard.events.back()["dy"] == 1, "a wheel notch over the slot");
    send(window, WM_RBUTTONUP, 250, 50);
    check(heard.events.back()["type"] == "context", "a secondary click over the slot");
    check(window->state().value("held", "") == "release", "the pad heard neither");
    SendMessageW(window->hwnd, WM_KEYDOWN, 'A', 0);
    check(heard.events.back()["type"] != "key", "no key to the slot before a press began on it");
    send(window, WM_LBUTTONDOWN, 250, 50);
    send(window, WM_LBUTTONUP, 250, 50);
    SendMessageW(window->hwnd, WM_KEYDOWN, 'A', 0);
    SendMessageW(window->hwnd, WM_CHAR, 'a', 0);
    SendMessageW(window->hwnd, WM_KEYUP, 'A', 0);
    check(types(heard, heard.events.size() - 3) == "key char keyup" && heard.events.back()["key"] == 'A', "keys go to the slot pressed last");
    send(window, WM_LBUTTONDOWN, 50, 50);
    send(window, WM_LBUTTONUP, 50, 50);
    const size_t after = heard.events.size();
    SendMessageW(window->hwnd, WM_KEYDOWN, 'A', 0);
    check(heard.events.size() == after, "a press on the root takes the keys back");
}

void leaving(OoWindow* window, Heard& heard)
{
    send(window, WM_MOUSEMOVE, 250, 50);
    send(window, WM_MOUSEMOVE, 50, 50);
    check(types(heard, heard.events.size() - 2) == "move leave", "the pointer moved off the slot onto the pad: left");
    send(window, WM_MOUSEMOVE, 250, 50);
    send(window, WM_MOUSELEAVE, 0, 0);
    check(heard.events.back()["type"] == "leave", "the pointer left the window: left");
    send(window, WM_LBUTTONDOWN, 250, 50);
    SendMessageW(window->hwnd, WM_KILLFOCUS, 0, 0);
    check(types(heard, heard.events.size() - 2) == "cancel leave", "the focus lost mid-press: cancelled");
}

void input(OoApp* app, const std::string& bundle)
{
    OoWindow* window = oo_window_new_headless(app, 400, 200, bundle.c_str(), "beside");
    check(window != nullptr, "a headless window with a pad and a slot");
    if (!window) return;
    Heard heard;
    oo_window_on_slot_input(window, onSlotInput, &heard);
    oo_window_on_command(window, onCommand, &heard);
    layOut(app, window);
    pointerOnSlot(window, heard);
    pointerOnRoot(window, heard);
    wheelKeysAndContext(window, heard);
    leaving(window, heard);
    oo_window_close(window);
}

// --- 3: the pixels -------------------------------------------------------------------------------------------------

void premultiplied()
{
    const auto half = solid(1, 1, 255, 0, 128, 128);
    const auto buffer = ooidget_app::makeSlotBuffer(half.data(), 1, 1, 4, 7);
    check(buffer->px[0] == 0x80800040u, "straight RGBA made premultiplied BGRA");
    bool refused = false;
    try {
        ooidget_app::makeSlotBuffer(half.data(), 1, 1, 3, 1);
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    check(refused, "a stride under a row is refused");
}

void pixels(OoApp* app, const std::string& bundle)
{
    OoWindow* window = oo_window_new_headless(app, 400, 200, bundle.c_str(), "beside");
    check(window != nullptr, "a headless window to fill");
    if (!window) return;
    Screen screen(app, window);
    constexpr int kW = 400, kX = 200, kY = 20, kBoxW = 150, kBoxH = 100;
    const auto inside = [&](const std::vector<uint32_t>& px) { return inBox(px, kW, kX + 2, kY + 2, kBoxW - 4, kBoxH - 4); };
    check(inside(screen.shot()).red == 0, "the placeholder before a fill");

    check(fill(window, "stage", solid(4, 4, 255, 0, 0), 4, 4, 1), "a 4x4 red buffer");
    app->runPosted();
    auto px = screen.shot();
    check(inside(px).other == 0 && inside(px).red > 0, "the slot's box all red: the placeholder gone");
    check(inBox(px, kW, kX - 4, kY, 3, kBoxH).red == 0 && inBox(px, kW, kX + kBoxW + 1, kY, 3, kBoxH).red == 0, "nothing red beside the box");
    check(inBox(px, kW, kX, kY - 4, kBoxW, 3).red == 0 && inBox(px, kW, kX, kY + kBoxH + 1, kBoxW, 3).red == 0, "nor above or below it");

    check(fill(window, "stage", solid(4, 4, 0, 255, 0), 4, 4, 2), "replaced by a green one");
    px = screen.shot();
    check(inside(px).other == 0 && inside(px).green > 0, "the box all green");

    check(fill(window, "stage", solid(4, 4, 255, 0, 0), 4, 4, 2), "the same version again, other pixels");
    px = screen.shot();
    check(inside(px).green > 0 && inside(px).red == 0, "same version: the image stands");

    std::thread other([&] { check(fill(window, "stage", solid(4, 4, 255, 0, 0), 4, 4, 3), "a fill from another thread"); });
    other.join();
    check(window->slotFrameAsked, "a frame asked for on the UI thread");
    app->runPosted();
    check(!window->slotFrameAsked, "the ask ran");
    px = screen.shot();
    check(inside(px).red > 0 && inside(px).green == 0, "the other thread's image drawn");

    check(oo_window_slot_clear(window, "stage") == 1, "the slot cleared");
    app->runPosted();
    check(inside(screen.shot()).red == 0, "the placeholder again");
    check(oo_window_slot_clear(window, "stage") == 0, "a slot with no image: nothing to clear");

    check(!fill(window, "", solid(1, 1, 0, 0, 0), 1, 1, 1) && oo_app_last_error() != nullptr, "a slot with no name refused");
    // (a buffer still pending as the window closes: its ask runs, in oo_app_free, on a window that is gone)
    check(fill(window, "stage", solid(4, 4, 0, 255, 0), 4, 4, 9), "a fill left pending");
    oo_window_close(window);
}

// --- 4: a nested document -------------------------------------------------------------------------------------------

// The nested document: a panel (blue) holding a pill - red, green once clicked, raising "picked" - and a name field
// (and, in another root, a slider: a dot on a motion that runs for ten minutes). The outer root: a slot over most of a window, which "show" hides.
constexpr const char* kNested = R"J({ "components": {
  "pill": { "widget": { "size": [100, 40], "state": { "on": false }, "role": "button", "label": "'Pill'", "focusable": true,
    "interaction": "({ click(s, ui) { return { on: true, $cmd: 'picked', $args: { v: 7 } } } })",
    "layers": [ { "shape": "rect", "radius": 20, "when": "!s.on", "effects": [{ "type": "fill", "color": "#ff0000" }] },
                { "shape": "rect", "radius": 20, "when": "s.on", "effects": [{ "type": "fill", "color": "#00ff00" }] } ] } },
  "tfield": { "widget": { "size": [160, 28], "state": { "name": "" }, "focusable": true, "role": "textbox", "label": "'Name'",
    "layers": [ { "shape": "rect", "effects": [{ "type": "fill", "color": "#ffffff" }] },
                { "runs": [{ "text": "s.name" }], "box": [8, 5, 144, 18], "size": 13, "color": "#000000", "align": "left", "clip": true, "alignBy": "advance",
                  "input": { "text": true, "value": "s.name", "commit": "v !== s.name ? { name: v, $cmd: 'named', $args: { value: v } } : undefined", "caret": "#000000" } } ] } },
  "dot": { "widget": { "size": [10, 10], "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#ffff00" }] }] } },
  "panel": { "interface": { "props": { "on": { "type": "boolean" }, "name": { "type": "string" } } },
    "widget": { "size": [200, 100], "state": { "on": false, "name": "" },
    "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#0000ff" }] }],
    "children": [ { "use": "pill", "frame": { "l": 20, "t": 20, "w": 100, "h": 40 }, "bind": { "on": "on" } },
                  { "use": "tfield", "frame": { "l": 20, "t": 66, "w": 160, "h": 28 }, "bind": { "name": "name" } } ] } },
  "slider": { "widget": { "size": [200, 100], "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#0000ff" }] }],
    "motions": { "slide": { "follow": "1", "duration": 600000, "easing": "linear" } },
    "children": [{ "use": "dot", "frame": { "l": "150 + 30 * m.slide", "t": 4, "w": 10, "h": 10 } }] } } } })J";

json outerWith(const std::string& fixtures)
{
    json bundle = bundleWith(fixtures);
    bundle["components"]["stagehost"] = json::parse(R"J({ "widget": { "size": [400, 300], "minSize": [200, 150], "state": { "show": true },
        "layers": [{ "shape": "rect", "effects": [{ "type": "fill", "color": "#ffffff" }] }, { "slot": "stage", "box": [20, 20, 300, 200], "when": "s.show" }] } })J");
    return bundle;
}

constexpr uint32_t kRed = 0xffff0000u, kGreen = 0xff00ff00u, kBlue = 0xff0000ffu, kWhite = 0xffffffffu;
constexpr int kShotW = 400;

uint32_t colourAt(const std::vector<uint32_t>& px, int x, int y) { return px[(size_t)y * kShotW + x] | 0xff000000u; }

// every pixel outside the slot's box (20, 20, 300, 200) the same in both frames
bool sameOutsideBox(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b)
{
    for (size_t i = 0; i < a.size(); ++i) {
        const int x = (int)(i % kShotW), y = (int)(i / kShotW);
        if (x >= 20 && x < 320 && y >= 20 && y < 220) continue;
        if (a[i] != b[i]) return false;
    }
    return true;
}

json slotGet(OoWindow* window, int what)
{
    const char* text = oo_window_slot_get(window, "stage", what);
    return text ? json::parse(text) : json();
}

struct Nested {
    OoApp* app;
    OoWindow* window = nullptr;
    Heard heard;
    std::unique_ptr<Screen> screen;
    Nested(OoApp* a, const std::string& outer, const std::string& inner, const char* root = "panel") : app(a)
    {
        window = oo_window_new_headless(app, 400, 300, outer.c_str(), "stagehost");
        check(window != nullptr, "a headless window with a slot for a document");
        if (!window) return;
        oo_window_on_slot_input(window, onSlotInput, &heard);
        oo_window_on_slot_command(window, onSlotCommand, &heard);
        screen = std::make_unique<Screen>(app, window);
        check(oo_window_slot_document(window, "stage", inner.c_str(), root, "") == 1, "a slot filled with a document");
        oo_window_slot_view(window, "stage", 1, 0, 0);   // (a document is fitted until told a view: these tests measure at 1)
    }
};

void documentPixels(OoApp* app, const std::string& outer, const std::string& inner)
{
    OoWindow* window = oo_window_new_headless(app, 400, 300, outer.c_str(), "stagehost");
    check(window != nullptr, "a window to draw a document in");
    if (!window) return;
    Screen screen(app, window);
    const auto placeholder = screen.shot();
    check(oo_window_slot_document(window, "stage", inner.c_str(), "panel", "") == 1, "a document fills the slot");
    auto px = screen.shot();
    check(colourAt(px, 125, 105) == kRed && colourAt(px, 100, 25) == kWhite, "a document is fitted to its box until told a view");
    check(oo_window_slot_view(window, "stage", 1, 0, 0) == 1, "zoom 1");
    px = screen.shot();
    check(px != placeholder && colourAt(px, 90, 60) == kRed && colourAt(px, 30, 30) == kBlue, "zoom 1: the pill and the panel drawn where they are");
    check(sameOutsideBox(placeholder, px), "nothing outside the box touched");
    check(slotGet(window, 5) == json::parse("[200, 100]"), "the root's size told");

    check(oo_window_slot_view(window, "stage", 2, 0, 0) == 1, "zoom 2");
    px = screen.shot();
    check(colourAt(px, 160, 100) == kRed && colourAt(px, 310, 215) == kBlue && colourAt(px, 330, 100) == kWhite, "zoom 2: scaled, and clipped to the box");
    check(sameOutsideBox(placeholder, px), "zoom 2: outside the box untouched");

    check(oo_window_slot_view(window, "stage", 1, -20, 10) == 1, "panned");
    px = screen.shot();
    check(colourAt(px, 70, 70) == kRed && colourAt(px, 25, 35) == kBlue && colourAt(px, 190, 110) == kBlue, "panned: its top left moved");
    check(colourAt(px, 25, 25) == kWhite && colourAt(px, 100, 150) == kWhite, "pan: nothing but the root drawn");

    check(oo_window_slot_view(window, "stage", 0, 0, 0) == 1, "fitted");
    px = screen.shot();
    check(colourAt(px, 125, 105) == kRed && colourAt(px, 100, 25) == kWhite && colourAt(px, 100, 44) == kWhite && colourAt(px, 100, 47) == kBlue, "fitted: 1.5 times, centred in the box");
    check(sameOutsideBox(placeholder, px), "fitted: outside the box untouched");
    oo_window_close(window);
}

void documentInput(OoApp* app, const std::string& outer, const std::string& inner)
{
    Nested n(app, outer, inner);
    if (!n.window) return;
    OoWindow* const window = n.window;
    n.screen->shot();
    click(window, 350, 100);   // (beside the box)
    check(slotGet(window, 0).value("on", true) == false && n.heard.slotCommands.empty() && n.heard.events.empty(), "a click outside the box is not the document's");
    click(window, 90, 60);
    check(slotGet(window, 0).value("on", false) && n.heard.slotCommands.size() == 1, "a click on the pill: its state, and its command");
    check(n.heard.slotCommands[0].value("method", "") == "picked" && n.heard.slotCommands[0]["params"].value("v", 0) == 7 && n.heard.slotCommands[0]["slot"] == "stage",
          "the command, its params and its slot");
    check(colourAt(n.screen->shot(), 90, 60) == kGreen, "the pill drawn green");
    check(n.heard.events.empty(), "none of it the app's input");

    check(oo_window_slot_set_state(window, "stage", R"({ "on": false })") == 1, "state set from the app");
    check(colourAt(n.screen->shot(), 90, 60) == kRed, "and drawn");
    check(oo_window_slot_set_state(window, "stage", R"({ "nope": 1 })") == 0, "a patch that fits no prop is refused");

    // (zoomed and panned: the point is mapped back)
    oo_window_slot_view(window, "stage", 2, 0, 0);
    n.screen->shot();
    click(window, 50, 100);   // (the panel's own 15, 40: left of the pill, which starts at 20)
    check(!slotGet(window, 0).value("on", false), "zoom 2: a click left of the pill misses");
    click(window, 160, 100);
    check(slotGet(window, 0).value("on", false), "zoom 2: a click on the scaled pill");
    oo_window_close(window);
}

void documentPick(OoApp* app, const std::string& outer, const std::string& inner)
{
    Nested n(app, outer, inner);
    if (!n.window) return;
    n.screen->shot();
    const json boxes = slotGet(n.window, 3);
    std::string pillPath;
    for (const auto& [path, box] : boxes.items())
        if (box == json::parse("[20, 20, 100, 40]")) pillPath = path;
    check(boxes.is_object() && boxes.size() == 3 && !pillPath.empty(), "the nested boxes, the pill's among them");
    const json hit = json::parse(oo_window_slot_pick(n.window, "stage", 70, 40));
    check(hit.value("hit", false) && hit.value("path", "") == pillPath && hit["box"] == json::parse("[20, 20, 100, 40]"), "a pick over the pill: its path and box");
    check(!json::parse(oo_window_slot_pick(n.window, "stage", 500, 500)).value("hit", true), "a pick off the root misses");
    oo_window_slot_view(n.window, "stage", 2, 0, 0);
    n.screen->shot();
    check(slotGet(n.window, 3)[pillPath] == json::parse("[20, 20, 100, 40]") && json::parse(oo_window_slot_pick(n.window, "stage", 70, 40)).value("path", "") == pillPath,
          "boxes and picks stay in the root's own units at zoom 2");
    check(oo_window_slot_get(n.window, "other", 0) == nullptr && oo_app_last_error() != nullptr, "a slot with no document: refused");
    oo_window_close(n.window);
}

void documentText(OoApp* app, const std::string& outer, const std::string& inner)
{
    Nested n(app, outer, inner);
    if (!n.window) return;
    OoWindow* const window = n.window;
    n.screen->shot();
    click(window, 120, 100);   // (the name field: its centre, 100, 80 in the panel)
    n.screen->shot();
    type(window, "ab");
    SendMessageW(window->hwnd, WM_KEYDOWN, VK_RETURN, 0);
    check(slotGet(window, 0).value("name", "") == "ab", "the text typed into a nested field arrives");
    check(!n.heard.slotCommands.empty() && n.heard.slotCommands.back().value("method", "") == "named", "and its commit is the document's command");
    check(n.heard.events.empty(), "none of it the app's");
    oo_window_close(window);
}

void documentUnusedKeys(OoApp* app, const std::string& outer, const std::string& inner)
{
    Nested n(app, outer, inner);
    if (!n.window) return;
    OoWindow* const window = n.window;
    n.screen->shot();
    click(window, 90, 60);   // (the pill: the document has the keys now)
    n.heard.events.clear();
    SendMessageW(window->hwnd, WM_KEYDOWN, 'Q', 0);
    check(n.heard.events.size() == 1 && n.heard.events[0]["type"] == "key" && n.heard.events[0]["key"] == 'Q' && n.heard.events[0]["slot"] == "stage",
          "a key the document does not use goes to the app");
    n.heard.events.clear();
    SendMessageW(window->hwnd, WM_KEYDOWN, VK_TAB, 0);
    check(n.heard.events.empty(), "a key the document uses (Tab to its field) does not");
    oo_window_close(window);
}

void documentWheelAndMode(OoApp* app, const std::string& outer, const std::string& inner)
{
    Nested n(app, outer, inner);
    if (!n.window) return;
    OoWindow* const window = n.window;
    n.screen->shot();
    wheelNotch(window, 100, 100);
    check(n.heard.events.size() == 1 && n.heard.events[0]["type"] == "wheel" && n.heard.events[0]["dy"] == 1 && n.heard.events[0]["slot"] == "stage",
          "a wheel the document does not use goes to the app");
    check(oo_window_slot_mode(window, "stage", 1) == 1, "the app takes the input");
    n.heard.events.clear();
    click(window, 90, 60);
    SendMessageW(window->hwnd, WM_KEYDOWN, 'A', 0);
    check(types(n.heard) == "move down up key", "mode 1: every event is the app's");
    check(!slotGet(window, 0).value("on", false) && n.heard.slotCommands.empty(), "and the document saw none");
    oo_window_slot_mode(window, "stage", 0);
    click(window, 90, 60);
    check(slotGet(window, 0).value("on", false), "mode 0 again: the document's");
    oo_window_close(window);
}

void documentPacing(OoApp* app, const std::string& outer, const std::string& inner)
{
    Nested still(app, outer, inner);
    if (!still.window) return;
    const auto paintedFrame = [](Nested& n) {
        n.screen->shot();
        SendMessageW(n.window->hwnd, WM_PAINT, 0, 0);
    };
    paintedFrame(still);
    paintedFrame(still);
    check(still.window->timerMs == 0, "a still document asks for no frames");
    oo_window_close(still.window);

    Nested moving(app, outer, inner, "slider");
    if (!moving.window) return;
    OoWindow* const window = moving.window;
    paintedFrame(moving);
    paintedFrame(moving);
    check(window->timerMs != 0, "a document with a motion running keeps frames coming");
    oo_window_set_state(window, R"({ "show": false })");
    paintedFrame(moving);
    check(window->timerMs == 0, "a slot not shown asks for none");
    oo_window_set_state(window, R"({ "show": true })");
    paintedFrame(moving);
    paintedFrame(moving);
    check(window->timerMs != 0, "shown again: they come again");
    check(oo_window_slot_clear(window, "stage") == 1, "the slot cleared");
    paintedFrame(moving);
    check(window->timerMs == 0, "no frames once the document is gone");
    oo_window_close(window);
}

void documentReplaced(OoApp* app, const std::string& outer, const std::string& inner)
{
    Nested n(app, outer, inner);
    if (!n.window) return;
    OoWindow* const window = n.window;
    const auto inside = [&] { return inBox(n.screen->shot(), kShotW, 22, 22, 296, 196); };
    check(inside().other > 0, "the document drawn");
    check(fill(window, "stage", solid(4, 4, 255, 0, 0), 4, 4, 1), "pixels replace the document");
    app->runPosted();
    const Count red = inside();
    check(red.other == 0 && red.red > 0 && oo_window_slot_get(window, "stage", 0) == nullptr, "the box all red: no document left");
    check(oo_window_slot_document(window, "stage", inner.c_str(), "panel", "{ \"name\": \"x\" }") == 1, "the document again, with a state");
    oo_window_slot_view(window, "stage", 1, 0, 0);
    check(slotGet(window, 0).value("name", "") == "x" && colourAt(n.screen->shot(), 30, 30) == kBlue, "it has the state it was given, and the pixels are gone");
    check(oo_window_slot_document(window, "stage", "{ nope", "panel", "") == 0 && oo_app_last_error() != nullptr, "a bundle that does not parse is refused");
    check(oo_window_slot_document(window, "stage", inner.c_str(), "nobody", "") == 0, "a root it has not");
    check(oo_window_slot_document(window, "stage", inner.c_str(), "panel", R"({ "nope": 1 })") == 0, "a state its props refuse");
    check(slotGet(window, 0).value("name", "") == "x", "a refused fill leaves the earlier one");
    // (the app clears the slot as it hears the command that slot raised: the document is held until its call returns)
    oo_window_on_slot_command(window, [](void* ctx, const char* slot, const char*) { oo_window_slot_clear(static_cast<OoWindow*>(ctx), slot); }, window);
    n.screen->shot();
    click(window, 90, 60);
    check(oo_window_slot_get(window, "stage", 0) == nullptr, "cleared from inside its own command");
    oo_window_on_slot_command(window, onSlotCommand, &n.heard);
    check(oo_window_slot_document(window, "stage", inner.c_str(), "panel", "") == 1, "filled again");
    std::thread other([&] { oo_window_slot_clear(window, "stage"); });   // (a document let go of, from another thread)
    other.join();
    app->runPosted();
    check(oo_window_slot_document(window, "stage", inner.c_str(), "panel", "") == 1, "and once more, left live as the window closes");
    n.screen->shot();
    oo_window_close(window);
}

void documents(OoApp* app, const std::string& fixtures)
{
    const std::string outer = outerWith(fixtures).dump();
    const std::string inner = kNested;
    documentPixels(app, outer, inner);
    documentInput(app, outer, inner);
    documentPick(app, outer, inner);
    documentText(app, outer, inner);
    documentUnusedKeys(app, outer, inner);
    documentWheelAndMode(app, outer, inner);
    documentPacing(app, outer, inner);
    documentReplaced(app, outer, inner);
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    fullMotion(app);
    if (!app) return 1;
    const std::string fixtures = fixtures::bundle();
    const std::string bundle = bundleWith(fixtures).dump();
    premultiplied();
    boxes(app, bundle);
    input(app, bundle);
    pixels(app, bundle);
    for (int round = 0; round < 2; ++round) documents(app, fixtures);   // (twice: what a round leaves behind shows in the next)
    oo_app_free(app);
    if (!failures) std::printf("slots: all passed\n");
    return failures ? 1 : 0;
}
