// ooidget_app_drive <script.json>: an application's screens tested through a headless window, as the window system
// delivers input - for tests in any language, which write the script and check what it observed. No window is shown, and
// the window's clipboard is a fake one: the desktop's is never touched.
//
// The script: { "uiFont": file, "fonts": [[family, file]], "bundle": file or object, "steps": [step] }, each step an
// object of one member:
//   "open": { "root", "width", "height", "state"? }   a headless window in place of the one before
//   "set": patch                                      oo_window_set_state
//   "draw": null or a PNG to write                    a frame offscreen (two passes, as a window's first)
//   "canvasScale": factor                             the canvas drawn on from now on at that scale (1: 96 DPI)
//   "settle": member                                  frames drawn until that state member stays (at most 40)
//   "dropCanvas": true                                the canvas drawn on let go of
//   "drawOnCard": { "png", "scale" }                  a frame on the graphics card at that scale; observed "onCard"
//                                                     says whether there is one (Linux)
//   "click", "shiftClick" (with Shift held), "rightClick", "down", "move", "up": [x, y]     the pointer, in design units
//   "wheel": [x, y, notches]
//   "key": "F2", "Ctrl+C", "Ctrl+Shift+R" ...         a key (names below), with Ctrl+ and then Shift+ before it or not
//   "type": text                                      typed, a character at a time (ASCII)
//   "onCommand": { "command", "root", "state" }       when the window sends command, another root shown from its handler
//   "refuseClipboard": bool                           whether the clipboard takes what is copied from now on
//   "copy": text                                      oo_window_copy_text; observed "copied" says whether it was taken
//   "select": selection or null                       oo_window_select
//   "loop": true                                      the run loop's turn: posted work run
//   "wait": milliseconds
//   "observe": name                                   what the window is now, under that name in the output
// The output, on stdout: { name: { "root", "state", "editing", "focused", "error", "menu" (its labels, "|" between,
// "-" a separator), "commands" ("method params", all so far), "clipboard", "cursor" ("ibeam", "arrow" or "other"),
// "selection", "boxes", "minTrackSize" (pixels), "scale", "copied", "onCard", "switched" ({ "accepted", "rootInside",
// "toldAfter" (what on_change told since), "leaving" (the commands told before the new root was shown) }, once
// onCommand's switch was asked) } }. A step that cannot be done: its reason on stderr, exit 1.
#include "App.h"
#include "Png.h"
#include "ooidget_app.h"
#if defined(__linux__)
#include "../../compat/d2dshim_gl.h"
#include "OffscreenWindow.h"   // (the library's tests: a window with no display, its frames drawn on the card)
#endif
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using nlohmann::json;

namespace {

// A script's path, UTF-8 whatever the system's code page.
std::filesystem::path fromUtf8(const std::string& path) { return std::u8string(path.begin(), path.end()); }

std::string readText(const std::string& path)
{
    std::ifstream in(fromUtf8(path), std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

void require(bool ok, const std::string& what)
{
    if (!ok) throw std::runtime_error(what + ": " + oo_app_last_error());
}

struct Driver {
    OoApp* app = nullptr;
    OoWindow* window = nullptr;
    std::unique_ptr<ooidget_ui::Canvas> canvas;
    std::string bundle, clipboard;
    bool refuses = false;
    float scale = 1;   // (the canvas's, over 96 DPI)
    json commands = json::array(), observed = json::object(), onCommand = json::object(), switched;
    json last = json::object();   // ("copied", "onCard": of the last step that says)

    void open(const json& step)
    {
        if (window) oo_window_close(window);
        canvas.reset();
        window = oo_window_new_headless(app, step.at("width"), step.at("height"), bundle.c_str(), step.at("root").get<std::string>().c_str());
        require(window != nullptr, "a headless window");
        window->clipboard = { [this] { return clipboard; },
                              [this](const std::string& text) {
                                  if (!refuses) clipboard = text;
                                  return !refuses;
                              } };
        oo_window_on_command(window, command, this);
        oo_window_on_change(window, changed, this);
        oo_window_on_root(window, rootShown, this);
        if (step.contains("state")) require(oo_window_set_state(window, step["state"].dump().c_str()), "the window's state");
    }

    static void command(void* ctx, const char* method, const char* params)
    {
        auto& d = *static_cast<Driver*>(ctx);
        d.commands.push_back(std::string(method) + " " + params);
        if (d.onCommand.value("command", std::string()) != method) return;
        const bool accepted = oo_window_set_root(d.window, d.onCommand.at("root").get<std::string>().c_str(), d.onCommand.at("state").dump().c_str()) != 0;
        d.switched = { { "accepted", accepted }, { "rootInside", d.window->document.root }, { "toldAfter", "" } };
    }

    static void rootShown(void* ctx, const char*)
    {
        auto& d = *static_cast<Driver*>(ctx);
        if (!d.switched.is_null()) d.switched["leaving"] = d.commands;
    }

    static void changed(void* ctx, const char* patch)
    {
        auto& d = *static_cast<Driver*>(ctx);
        if (!d.switched.is_null()) d.switched["toldAfter"] = d.switched["toldAfter"].get<std::string>() + patch;
    }

    OoWindow& shown() const
    {
        if (!window) throw std::runtime_error("no window: \"open\" comes first");
        return *window;
    }

    // two passes on c, the second kept
    void drawOn(ooidget_ui::Canvas& c) const
    {
        OoWindow& w = shown();
        for (int pass = 0; pass < 2; ++pass) {
            c.captureNext = pass == 1;
            require(c.begin(), "a frame");
            w.host.draw(c, w.document.widget(), w.area(), w.document.resolver());
            c.end();
        }
    }

    void draw()
    {
        if (!canvas) {
            const Rect a = shown().area();
            canvas = std::make_unique<ooidget_ui::Canvas>();
            app->prepare(*canvas);
            require(canvas->initialiseOffscreen((unsigned)(a.w * scale), (unsigned)(a.h * scale), 96 * scale), "an offscreen canvas");
        }
        drawOn(*canvas);
    }

    static void write(const ooidget_ui::Canvas& c, const std::string& path)
    {
        const std::string png = ooidget_app::encodePng(c.captured, c.capturedW, c.capturedH);
        std::ofstream out(fromUtf8(path), std::ios::binary);
        out.write(png.data(), (std::streamsize)png.size());
        if (!out.flush()) throw std::runtime_error("cannot write " + path);
    }

    void settle(const std::string& member)
    {
        json value;
        for (int frame = 0; frame < 40; ++frame) {
            draw();
            const json now = shown().state().value(member, json());
            if (frame && now == value) return;
            value = now;
        }
    }

    void drawOnCard(const json& step)
    {
        last["onCard"] = false;
#if defined(__linux__)
        offscreen::OffscreenWindow probe(8, 8);
        if (!std::unique_ptr<d2dshim::gpu::Target>(d2dshim::gpu::create(&probe, 8, 8))) return;
        const Rect a = shown().area();
        const float scale = step.at("scale");
        offscreen::OffscreenWindow surface((unsigned)(a.w * scale), (unsigned)(a.h * scale));
        ooidget_ui::Canvas gpu;
        app->prepare(gpu);
        gpu.forcedDpi = 96 * scale;
        require(gpu.initialise(&surface), "the card's canvas");
        drawOn(gpu);
        write(gpu, step.at("png"));
        last["onCard"] = true;
#else
        (void)step;
#endif
    }

    void pointer(const json& at, std::initializer_list<UINT> messages, WPARAM keys = 0)   // (keys: the MK_ bits held)
    {
        HWND hwnd = shown().hwnd;
        const float s = GetDpiForWindow(hwnd) / 96.f;
        const LPARAM lp = MAKELPARAM((int)std::lround(at.at(0).get<float>() * s), (int)std::lround(at.at(1).get<float>() * s));
        for (const UINT m : messages) SendMessageW(hwnd, m, keys, lp);
    }

    void key(std::string name)
    {
        static const std::map<std::string, int> kKeys = {
            { "Tab", VK_TAB },   { "Enter", VK_RETURN }, { "Escape", VK_ESCAPE }, { "Backspace", VK_BACK }, { "Home", VK_HOME }, { "End", VK_END },
            { "Left", VK_LEFT }, { "Right", VK_RIGHT },  { "Up", VK_UP },         { "Down", VK_DOWN },      { "F2", VK_F2 },     { "Menu", 0x5D }
        };   // (VK_APPS: the context menu key)
        const auto held = [&name](std::string_view modifier) {
            const bool is = name.starts_with(modifier);
            if (is) name.erase(0, modifier.size());
            return is;
        };
        const bool ctrl = held("Ctrl+"), shift = held("Shift+");
        const auto named = kKeys.find(name);
        if (named == kKeys.end() && name.size() != 1) throw std::runtime_error("unknown key " + name);
        const int code = named != kKeys.end() ? named->second : name[0];
        // (a message carries no modifiers, and a headless window can hold none: the host asked as the window asks it)
        OoWindow& w = shown();
        if (ctrl || shift) w.fromInput([&] { return w.host.key(code, shift, ctrl, false); });
        else SendMessageW(w.hwnd, WM_KEYDOWN, (WPARAM)code, 0);
    }

    std::string menu() const
    {
        const auto m = shown().host.contextMenuShown();
        std::string labels;
        if (!m.is_object()) return labels;
        for (const auto& item : m["items"]) labels += (labels.empty() ? "" : "|") + (item.value("separator", false) ? std::string("-") : item.value("label", std::string()));
        return labels;
    }

    json observation() const
    {
        OoWindow& w = shown();
        const LPCWSTR cursor = ooidget_app::cursorFor(w.host.cursor());
        MINMAXINFO limits{};
        SendMessageW(w.hwnd, WM_GETMINMAXINFO, 0, (LPARAM)&limits);
        json o = { { "root", w.document.root },
                   { "state", w.state() },
                   { "editing", w.host.editing() },
                   { "focused", w.host.focusState().set },
                   { "error", w.host.error },
                   { "menu", menu() },
                   { "commands", commands },
                   { "clipboard", clipboard },
                   { "cursor", cursor == IDC_IBEAM ? "ibeam" :
                               cursor == IDC_ARROW ? "arrow" :
                                                     "other" },
                   { "selection", json::parse(oo_window_selection(&w)) },
                   { "boxes", w.host.boxes() },
                   { "minTrackSize", { limits.ptMinTrackSize.x, limits.ptMinTrackSize.y } },
                   { "scale", GetDpiForWindow(w.hwnd) / 96.f } };
        if (!switched.is_null()) o["switched"] = switched;
        o.update(last);
        return o;
    }

    void step(const std::string& verb, const json& value)
    {
        using Step = std::function<void(Driver&, const json&)>;
        static const std::map<std::string, Step> kSteps = {
            { "open", [](Driver& d, const json& v) { d.open(v); } },
            { "set", [](Driver& d, const json& v) { require(oo_window_set_state(&d.shown(), v.dump().c_str()), "the window's state"); } },
            { "draw",
              [](Driver& d, const json& v) {
                  d.draw();
                  if (v.is_string()) write(*d.canvas, v);
              } },
            { "canvasScale",
              [](Driver& d, const json& v) {
                  d.scale = v;
                  d.canvas.reset();
              } },
            { "settle", [](Driver& d, const json& v) { d.settle(v); } },
            { "dropCanvas", [](Driver& d, const json&) { d.canvas.reset(); } },
            { "drawOnCard", [](Driver& d, const json& v) { d.drawOnCard(v); } },
            { "click", [](Driver& d, const json& v) { d.pointer(v, { WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP }); } },
            { "shiftClick", [](Driver& d, const json& v) { d.pointer(v, { WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP }, MK_SHIFT); } },
            { "rightClick", [](Driver& d, const json& v) { d.pointer(v, { WM_MOUSEMOVE, WM_RBUTTONUP }); } },
            { "down", [](Driver& d, const json& v) { d.pointer(v, { WM_LBUTTONDOWN }); } },
            { "move", [](Driver& d, const json& v) { d.pointer(v, { WM_MOUSEMOVE }); } },
            { "up", [](Driver& d, const json& v) { d.pointer(v, { WM_LBUTTONUP }); } },
            { "wheel", [](Driver& d, const json& v) { d.shown().host.wheel(v.at(0), v.at(1), v.at(2)); } },
            { "key", [](Driver& d, const json& v) { d.key(v); } },
            { "type",
              [](Driver& d, const json& v) {
                  for (const char c : v.get<std::string>()) SendMessageW(d.shown().hwnd, WM_CHAR, (WPARAM)(unsigned char)c, 0);
              } },
            { "onCommand", [](Driver& d, const json& v) { d.onCommand = v; } },
            { "refuseClipboard", [](Driver& d, const json& v) { d.refuses = v; } },
            { "copy", [](Driver& d, const json& v) { d.last["copied"] = oo_window_copy_text(&d.shown(), v.get<std::string>().c_str()) != 0; } },
            { "select", [](Driver& d, const json& v) { require(oo_window_select(&d.shown(), v.dump().c_str()), "the selection"); } },
            { "loop", [](Driver& d, const json&) { d.app->runPosted(); } },
            { "wait", [](Driver&, const json& v) { std::this_thread::sleep_for(std::chrono::milliseconds(v.get<int>())); } },
            { "observe", [](Driver& d, const json& v) { d.observed[v.get<std::string>()] = d.observation(); } },
        };
        const auto found = kSteps.find(verb);
        if (found == kSteps.end()) throw std::runtime_error("unknown step " + verb);
        found->second(*this, value);
    }
};

json run(const json& script)
{
    Driver d;
    const std::string uiFont = script.value("uiFont", std::string());
    d.app = oo_app_new("drive", uiFont.empty() ? nullptr : uiFont.c_str());
    require(d.app != nullptr, "an app");
    for (const auto& font : script.value("fonts", json::array())) require(oo_app_add_font_face(d.app, font.at(0).get<std::string>().c_str(), font.at(1).get<std::string>().c_str()), "a font");
    const json& bundle = script.at("bundle");
    d.bundle = bundle.is_string() ? readText(bundle) : bundle.dump();
    for (const auto& step : script.at("steps")) {
        if (!step.is_object() || step.size() != 1) throw std::runtime_error("a step is an object of one member: " + step.dump());
        d.step(step.begin().key(), step.begin().value());
    }
    d.canvas.reset();
    oo_app_free(d.app);   // (frees the window)
    return d.observed;
}

}

int main(int argc, char** argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <script.json>\n", argv[0]);
        return 2;
    }
    try {
        const std::string out = run(json::parse(readText(argv[1]))).dump(-1, ' ', false, json::error_handler_t::replace);
        std::fwrite(out.data(), 1, out.size(), stdout);
        std::fputc('\n', stdout);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", argv[0], e.what());
        return 1;
    }
}
