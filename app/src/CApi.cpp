// ooidget_app.h's functions: each guarded, so nothing thrown crosses into C.
#define OOIDGET_APP_BUILD
#include "ooidget_app.h"
#include "App.h"
#include "InputRegion.h"
#include "AppIcon.h"
#include "ImageCache.h"
#include "ModuleCalls.h"
#include "Platform.h"
#include "Png.h"
#include "RenderValues.h"
#if defined(__linux__)
#include "win32ui_wayland.h"   // (a layer surface; the whole window's opacity)
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>
#include <string_view>

using json = nlohmann::json;
using namespace ooidget_app;

namespace ooidget_app {
namespace {
thread_local std::string lastError, answer;
const char* give(std::string s)
{
    answer = std::move(s);
    return answer.c_str();
}
std::string readFile(const char* path)   // (path: UTF-8, as the API's every path)
{
    std::ifstream in(pathFromUtf8(path), std::ios::binary);
    if (!in) throw std::runtime_error(std::string("cannot read ") + path);
    return std::string(std::istreambuf_iterator<char>(in), {});
}
std::vector<std::string> themesOf(const char* themesJson)
{
    const json t = parsed(themesJson);
    return t.is_array() ? t.get<std::vector<std::string>>() : std::vector<std::string>{};
}
}

void setError(const std::string& what) { lastError = what; }

// f's result; failed, the reason kept, when it throws
template <class R, class F> R guarded(R failed, F&& f) noexcept
{
    try {
        return f();
    } catch (const std::exception& e) {
        lastError = e.what();
    } catch (...) {
        lastError = "unknown error";
    }
    return failed;
}

namespace {
constexpr DWORD kShownStyle = WS_OVERLAPPEDWINDOW;   // (the system's frame: its title bar, buttons and edges)
// A headless window has a shown one's style on Windows, whose frame its size (windowSize) and smallest size
// (OoWindow::minimumSize) allow for: with style 0 Windows gave it a frame of its own (WS_CAPTION), and its client came
// out other than the one asked for. The stand-ins have no frame to allow for.
#if defined(_WIN32)
constexpr DWORD kHeadlessStyle = kShownStyle;
#else
constexpr DWORD kHeadlessStyle = 0;
#endif

// a window's size in the system's pixels for a client area w x h design units: made at the system's DPI, the scale a
// new window has (one moved to a display of another scale is told WM_DPICHANGED). Windows sizes a window with its frame;
// the stand-ins (macOS, Wayland) size its client area. An own frame's has no title bar above its client.
ClientPixels windowSize(int w, int h, bool ownFrame, UINT dpi, DWORD style = kShownStyle)
{
    const ClientPixels client = clientPixels(w, h, dpi);
#if defined(_WIN32)
    RECT r{ 0, 0, client.w, client.h };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    if (ownFrame) r.top = 0;
    return { (int)(r.right - r.left), (int)(r.bottom - r.top) };
#else
    (void)ownFrame;
    return client;
#endif
}

// what a window's host asks of it: its commands, the app's fills of the root's slots, and the clipboard
void hookHost(OoWindow& window)
{
    window.host.onCommand = [raw = &window](const json& cmd) { raw->command(cmd); };
    // (an app's fills of the root's slots; a slot it has not filled keeps the host's placeholder)
    window.host.drawSlot = [raw = &window](ooidget_ui::Canvas& c, const std::string& name, Rect at) { return raw->drawSlot(c, name, at); };
    // (the host's copy and paste through the window's clipboard: the system's, set once makeWindow has made the window)
    window.host.clipboardGet = [raw = &window] { return raw->clipboard.get ? raw->clipboard.get() : std::string(); };
    // (a copy the clipboard did not take - a selection's Ctrl+C, the menu's Copy - told to the app as clipboardFailed:
    //  from the UI loop once the host has returned, never from inside it - the app's handler may show another root or
    //  close the window -; to a window still there)
    window.host.clipboardSet = [raw = &window](const std::string& text) {
        if (raw->clipboard.set && raw->clipboard.set(text)) return;
        const std::weak_ptr<int> alive = raw->alive;
        const bool posted = raw->app->post([raw, alive] {
            if (!alive.expired()) raw->command(json{ { "method", "clipboardFailed" } });
        });
        if (!posted) std::fprintf(stderr, "ooidget_app: a refused copy could not be told to the app\n");
    };
}

#if defined(__linux__)
// a layer surface: placed by the compositor at the edges it is anchored to
void placeOnLayer(const OoApp& app, HWND hwnd, const json& root)
{
    constexpr unsigned kEdges = 15, kOverEverything = 16;   // (oo_app_use_layer's anchors)
    const auto anchors = (unsigned)app.layerAnchors;
    win32ui::Layer layer;
    layer.layer = anchors & kOverEverything ? win32ui::Layer::Overlay : win32ui::Layer::Top;
    layer.exclusiveZone = anchors & kOverEverything ? -1 : 0;   // (-1: the output's own edges, not those its panels leave)
    layer.anchors = anchors & kEdges;
    layer.marginTop = app.layerMargins[0];
    layer.marginRight = app.layerMargins[1];
    layer.marginBottom = app.layerMargins[2];
    layer.marginLeft = app.layerMargins[3];
    layer.keyboard = app.layerKeyboard == 1 ? win32ui::Layer::Exclusive : app.layerKeyboard == 2 ? win32ui::Layer::OnDemand : win32ui::Layer::None;
    layer.name = app.name;
    win32ui::setLayer(hwnd, layer);   // (false: no layer shell here: an ordinary window)
    // (nowhere until its first frame says where its parts are: no press is caught before anything is seen)
    if (ooidget_app::takesPointerInChildren(root)) win32ui::setInputRegion(hwnd, std::vector<win32ui::InputRect>());
}
#endif
}

// A window of root; shown, or headless (a message-only window: its state, commands, text measures and lifetime, nothing
// on screen). Once its system window exists, the window system owns it: WM_NCDESTROY hands it to the app to free.
OoWindow* makeWindow(OoApp* app, const char* title, int w, int h, const char* bundleJson, const char* root, bool headless)
{
    auto window = std::make_unique<OoWindow>(app, Document(bundleJson, root, app->imageRoot));
    window->host.fillArea = true;
    window->document.adopt(window->host);
    app->prepare(window->canvas);
    hookHost(*window);
    const std::wstring wide = ooidget::render::wide(title ? title : app->name);
    // (a window the user may not resize has no sizing border and no maximise button)
    const DWORD shownStyle = app->resizable ? kShownStyle : (kShownStyle & ~static_cast<DWORD>(WS_THICKFRAME | WS_MAXIMIZEBOX));
    const ClientPixels size = windowSize(w, h, app->ownTitleBar > 0, GetDpiForSystem(), shownStyle);
    const HWND hwnd = CreateWindowExW(0, kWindowClass, wide.c_str(), headless ? kHeadlessStyle : shownStyle, CW_USEDEFAULT, CW_USEDEFAULT, size.w, size.h, headless ? HWND_MESSAGE : nullptr, nullptr,
                                      nullptr, window.get());
    if (!hwnd) throw std::runtime_error("the window could not be made");
#if defined(__linux__)
    if (app->useLayer) placeOnLayer(*app, hwnd, window->document.widget());
#endif
    OoWindow* const raw = window.release();   // (the window system's now)
#if defined(_WIN32)
    // (a headless window at the size asked for: Windows made it no larger than the screen, as it could not yet answer
    //  WM_GETMINMAXINFO - OoWindow::minimumSize - while it was being made)
    if (headless) SetWindowPos(hwnd, nullptr, 0, 0, size.w, size.h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
#endif
    raw->clipboard = platformClipboard(hwnd);
    raw->ready = !headless && raw->canvas.initialise(hwnd);
    raw->measures = raw->ready || (headless && raw->canvas.initialiseText());
    if (!raw->measures) {
        DestroyWindow(hwnd);   // (frees it)
        throw std::runtime_error("the window's canvas could not be made");
    }
    raw->startState();
    raw->dressFrame();
    raw->showIcon();
    if (!headless) ShowWindow(hwnd, SW_SHOW);
    raw->refreshEnvironment();   // (shown: whether its frame is the system's is known)
    return raw;
}

OoWindow* openWindow(OoApp* app, const char* title, int w, int h, const char* bundleJson, const char* root, bool headless)
{
    if (!app) throw std::invalid_argument("no app");
    if (!bundleJson || !root) throw std::invalid_argument("no bundle or root");
    OoWindow* window = makeWindow(app, title, w, h, bundleJson, root, headless);
    app->opened(window);
    return window;
}

// a key as a snapshot presses it: its virtual key, and Shift and Ctrl held or not
struct Key {
    int vk;
    bool shift, ctrl;
};
// "Tab", "Shift+Tab", "Ctrl+Home": the keys oo_snapshot_png_input names
Key keyNamed(std::string_view name)
{
    constexpr int kMenuKey = 0x5D;   // (VK_APPS, the context menu key: Win32's value, which the compat layer does not name)
    static constexpr std::pair<std::string_view, int> kKeys[] = { { "Tab", VK_TAB },     { "Enter", VK_RETURN }, { "Escape", VK_ESCAPE }, { "Home", VK_HOME }, { "End", VK_END },   { "Left", VK_LEFT },
                                                                  { "Right", VK_RIGHT }, { "Up", VK_UP },        { "Down", VK_DOWN },     { "F2", VK_F2 },     { "Menu", kMenuKey } };
    Key k{ 0, false, false };
    const std::string whole(name);
    for (;;) {
        if (name.starts_with("Shift+")) k.shift = true, name.remove_prefix(6);
        else if (name.starts_with("Ctrl+")) k.ctrl = true, name.remove_prefix(5);
        else break;
    }
    for (const auto& [n, vk] : kKeys)
        if (n == name) k.vk = vk;
    if (!k.vk) throw std::invalid_argument("a snapshot's key '" + whole + "' is none of Tab, Enter, Escape, Home, End, Left, Right, Up, Down, F2, Menu (with Shift+ or Ctrl+)");
    return k;
}

// a step of a snapshot's input: a key, or the pointer at a point (design units), or text typed, or a text selection
struct Step {
    enum class Kind { key, menu, move, click, type, select, rest } kind = Kind::key;
    Key key{ 0, false, false };
    float x = 0, y = 0;
    std::wstring text;
    json selection;
};
// a pointer step - { "menu" | "move" | "click": [x, y] } - or none (s an object without one of them)
std::optional<Step> pointerStep(const json& s)
{
    static constexpr std::pair<const char*, Step::Kind> kPointer[] = { { "menu", Step::Kind::menu }, { "move", Step::Kind::move }, { "click", Step::Kind::click } };
    for (const auto& [name, kind] : kPointer)
        if (const auto p = s.find(name); p != s.end()) {
            if (!p->is_array() || p->size() != 2 || !(*p)[0].is_number() || !(*p)[1].is_number()) throw std::invalid_argument("a snapshot's point is [x, y]: " + s.dump());
            return Step{ kind, {}, (*p)[0].get<float>(), (*p)[1].get<float>() };
        }
    return std::nullopt;
}
Step stepOf(const json& s)
{
    if (s.is_string()) return { Step::Kind::key, keyNamed(s.get_ref<const std::string&>()) };
    if (!s.is_object()) throw std::invalid_argument("a snapshot's input step is a key name or an object: " + s.dump());
    if (auto pointer = pointerStep(s)) return *pointer;
    if (s.contains("rest")) return { Step::Kind::rest };
    if (const auto t = s.find("type"); t != s.end() && t->is_string()) return { Step::Kind::type, {}, 0, 0, ooidget::render::wide(t->get<std::string>()) };
    if (const auto r = s.find("select"); r != s.end()) {
        if (!r->is_object() && !r->is_null()) throw std::invalid_argument("a snapshot's selection is { anchor, focus } or null: " + s.dump());
        return { Step::Kind::select, {}, 0, 0, {}, *r };
    }
    throw std::invalid_argument("a snapshot's input step is a key name, menu, move, click, type, select or rest: " + s.dump());
}
std::vector<Step> inputOf(const char* inputJson)
{
    const json steps = parsed(inputJson);
    if (!steps.is_array()) throw std::invalid_argument("a snapshot's input must be an array");
    std::vector<Step> out;
    for (const auto& s : steps) out.push_back(stepOf(s));
    return out;
}
// a step given to the host, as a window's input gives it
void applyStep(ooidget_ui::OoidgetHost& host, const Step& s)
{
    switch (s.kind) {
    case Step::Kind::key:
        host.key(s.key.vk, s.key.shift, s.key.ctrl);
        host.keyUp(s.key.vk, s.key.shift, s.key.ctrl);
        break;
    case Step::Kind::menu:
        host.mouseMove(s.x, s.y);
        host.contextMenu(s.x, s.y);
        break;
    case Step::Kind::move: host.mouseMove(s.x, s.y); break;
    case Step::Kind::click:
        host.mouseMove(s.x, s.y);
        host.mouseDown(s.x, s.y);
        host.mouseUp(s.x, s.y);
        break;
    case Step::Kind::type:
        for (const wchar_t ch : s.text) host.character(ch);
        break;
    case Step::Kind::select: host.select(s.selection); break;
    case Step::Kind::rest: break;   // (the tooltip's: followTooltip's)
    }
}

// (the tooltip as a window would have it after a step: a rest shows it, a press or key ends it)
void followTooltip(TooltipRest& tooltip, const ooidget_ui::OoidgetHost& host, const Step& s)
{
    if (s.kind == Step::Kind::rest) return tooltip.rested();
    tooltip.follow(host, s.kind != Step::Kind::move && s.kind != Step::Kind::select);
}

bool snapshot(OoApp* app, const char* bundleJson, const char* root, const char* stateJson, const char* themesJson, int w, int h, float scale, const std::vector<Step>& input, const char* path)
{
    Document document(bundleJson, root, app ? app->imageRoot : std::filesystem::path{});
    document.themes = themesOf(themesJson);
    ooidget_ui::OoidgetHost host;
    host.fillArea = true;
    json env = app ? app->environment : systemEnvironment();
    env["themes"] = document.activeThemes();
    giveEnvironment(host, std::move(env));
    document.adopt(host);
    if (json state = parsed(stateJson); state.is_object()) {
        if (const auto boxes = state.find("#boxes"); boxes != state.end()) {   // (the window's drawings, as set state takes them)
            host.setBoxes(*boxes);
            state.erase(boxes);
        }
        host.state = std::move(state);
    }
    ooidget_ui::Canvas canvas;
    if (app) app->prepare(canvas);
    const unsigned pw = (unsigned)(w * scale), ph = (unsigned)(h * scale);
    if (!canvas.initialiseOffscreen(pw, ph, 96 * scale)) throw std::runtime_error("no offscreen canvas");
    // (twice: the first frame lays out and measures, the second draws what settled - as a window's first frames do; each
    //  input step goes after a frame, on what it laid out, and is followed by one)
    TooltipRest tooltip;
    for (size_t pass = 0; pass < input.size() + 2; ++pass) {
        canvas.captureNext = true;
        canvas.begin();
        const Rect area{ 0, 0, (float)w, (float)h };
        host.draw(canvas, document.widget(), area, document.resolver());
        if (tooltip.shown()) host.drawThemedTooltip(canvas, area);
        if (!canvas.end()) throw std::runtime_error("the frame could not be drawn");
        if (pass >= input.size()) continue;
        applyStep(host, input[pass]);
        followTooltip(tooltip, host, input[pass]);
    }
    std::ofstream out(path, std::ios::binary);
    out << encodePng(canvas.captured, canvas.capturedW, canvas.capturedH);
    if (!out) throw std::runtime_error(std::string("cannot write ") + path);
    return true;
}
}

extern "C" {
OO_APP_API const char* oo_app_last_error(void) { return lastError.c_str(); }

OO_APP_API OoApp* oo_app_new(const char* name, const char* uiFont)
{
    return guarded((OoApp*)nullptr, [&] { return new OoApp(name ? name : "app", uiFont ? readFile(uiFont) : std::string()); });
}
OO_APP_API void oo_app_free(OoApp* app)
{
    if (OoApp::current == app) OoApp::current = nullptr;
    if (app) {
        app->shutdown();
        app->sweep();
        app->runPosted();   // (work posted that no window ran: run now, so none is lost or leaked - see oo_app_post)
    }
    delete app;
}
OO_APP_API int oo_app_add_font_file(OoApp* app, const char* path)
{
    return guarded(0, [&] {
        if (!app || !path) throw std::invalid_argument("no app or path");
        app->addFontFile(ooidget::render::wide(path));
        return 1;
    });
}
OO_APP_API int oo_app_add_font_face(OoApp* app, const char* family, const char* path)
{
    return guarded(0, [&] {
        if (!app || !family || !*family || !path || !*path) throw std::invalid_argument("a font face needs an app, family and path");
        app->addFontFace(family, path);
        return 1;
    });
}
OO_APP_API int oo_app_set_image_root(OoApp* app, const char* directory)
{
    return guarded(0, [&] {
        if (!app || !directory || !*directory) throw std::invalid_argument("an image root needs an app and directory");
        const auto root = std::filesystem::canonical(pathFromUtf8(directory));
        if (!std::filesystem::is_directory(root)) throw std::invalid_argument("the image root is not a directory");
        app->imageRoot = root;
        return 1;
    });
}
OO_APP_API int oo_app_set_icon(OoApp* app, const char* path)
{
    return guarded(0, [&]() -> int {   // (int: where windows take no icon, it only throws)
        if (!app || !path || !*path) throw std::invalid_argument("an icon needs an app and an image file");
#if defined(__linux__) && OOIDGET_UI_WINDOW_ICONS
        app->icon = readIcon(pathFromUtf8(path));
        for (OoWindow* window : app->windows) window->showIcon();
        return 1;
#elif defined(__linux__)
        throw std::runtime_error("this build gives windows no icon of their own (wayland-protocols older than 1.37): their desktop entry's shows");
#else
        throw std::runtime_error("windows show the program's own icon here (its icon resource, its bundle's), not a file's");
#endif
    });
}
OO_APP_API int oo_app_image_in_root(OoApp* app, const char* path)
{
    return guarded(0, [&] {
        if (!app || !path) throw std::invalid_argument("an image check needs an app and a path");
        std::string why;
        if (ImageCache::servable(app->imageRoot, pathFromUtf8(path), why).empty()) throw std::invalid_argument(why);
        return 1;
    });
}
OO_APP_API int oo_app_set_environment(OoApp* app, const char* envJson)
{
    return guarded(0, [&] {
        if (!app) throw std::invalid_argument("no app");
        const json patch = parsed(envJson);
        if (!patch.is_object()) throw std::invalid_argument("an environment is a JSON object");
        app->addOverrides(patch);
        return 1;
    });
}
OO_APP_API int oo_app_use_own_frame(OoApp* app, float titlebar)
{
    return guarded(0, [&] {
        if (!app) throw std::invalid_argument("no app");
        app->useOwnFrame(titlebar);
        return 1;
    });
}
OO_APP_API int oo_app_add_modules(OoApp* app, const char* bundleJson)
{
    return guarded(0, [&] {
        if (!app || !bundleJson) throw std::invalid_argument("modules need an app and a bundle");
        app->useModules(std::make_shared<Modules>(bundleJson));
        return 1;
    });
}
OO_APP_API const char* oo_app_call(OoApp* app, const char* module, const char* fn, const char* argumentJson)
{
    return guarded((const char*)nullptr, [&] {
        if (!app || !module || !fn || !argumentJson) throw std::invalid_argument("a call needs an app, a module, a function and its argument");
        const auto modules = app->modules();
        if (!modules) throw std::invalid_argument("no modules: oo_app_add_modules comes first");
        return give(modules->call(module, fn, argumentJson));
    });
}
OO_APP_API const char* oo_check_module(const char* name, const char* source)
{
    // (a check that could not be made must not read as a module that compiles: never NULL then, the reason also kept)
    constexpr const char* kUnchecked = R"({"message":"the module could not be checked"})";
    return guarded(kUnchecked, [&] {
        if (!name || !source) throw std::invalid_argument("a check needs a module's name and its source");
        const auto problem = ooidget::checkModule(name, source);
        if (!problem) return static_cast<const char*>(nullptr);
        json out = { { "message", problem->message } };
        if (problem->line) {
            out["line"] = problem->line;
            out["column"] = problem->column;
        }
        return give(out.dump(-1, ' ', false, json::error_handler_t::replace));   // (a message may quote bytes that are no UTF-8)
    });
}
OO_APP_API int oo_app_run(OoApp* app)
{
    if (!app || app->windows.empty()) return 0;
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        app->sweep();   // (between messages: no window's procedure is on the stack)
    }
    app->sweep();
    return 1;
}
OO_APP_API void oo_app_quit(OoApp*) { PostQuitMessage(0); }
OO_APP_API int oo_app_request_quit(OoApp* app)
{
    return guarded(0, [&] {
        if (!app) throw std::invalid_argument("no app");
        if (app->post([app] { app->quitAsked(); })) return 1;
        if (!app->windows.empty()) throw std::runtime_error("the quit could not be posted");
        PostQuitMessage(0);
        return 1;
    });
}
OO_APP_API int oo_app_post(OoApp* app, void (*fn)(void*), void* ctx)
{
    return guarded(0, [&] { return app && fn && app->post([fn, ctx] { fn(ctx); }) ? 1 : 0; });
}

OO_APP_API unsigned long long oo_app_timer_start(OoApp* app, unsigned ms, int repeat, void (*fn)(void*), void* ctx)
{
    return guarded(0ull, [&]() -> unsigned long long {
        if (!app || !fn || ms == 0) throw std::invalid_argument("a timer needs an app, a function and a time above 0");
        const unsigned long long id = app->timers.start(ms, repeat != 0, [fn, ctx] { fn(ctx); });
        if (!id) throw std::runtime_error("the timer could not be started: the app is closing");
        return id;
    });
}
OO_APP_API int oo_app_timer_stop(OoApp* app, unsigned long long id)
{
    return guarded(0, [&] { return app && app->timers.stop(id) ? 1 : 0; });
}

OO_APP_API void oo_app_set_file_dialog_responder(OoApp* app, const char* (*fn)(void*, const char*), void* ctx)
{
    guarded(0, [&] {
        if (!app) return 0;
        FileDialogs::Responder responder;
        if (fn) {
            responder = [fn, ctx](const std::string& request) {
                const char* answer = fn(ctx, request.c_str());
                return std::string(answer ? answer : "");
            };
        }
        app->dialogs.setResponder(std::move(responder));
        return 0;
    });
}
OO_APP_API int oo_app_file_dialog(OoApp* app, const char* requestJson, void (*done)(void*, const char*), void* ctx)
{
    return guarded(0, [&] {
        if (!app || !done) throw std::invalid_argument("a file dialog needs an app and a function to tell");
        const json request = parsed(requestJson);
        parseFileDialogRequest(request);   // (a bad request is refused here, not answered later)
        const bool posted = app->post([app, request, done, ctx] {
            const json answer = app->closing() ? json{ { "status", "unavailable" }, { "reason", "the app is closing" } } : app->dialogs.run(request, app->anyShown());
            done(ctx, answer.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
        });
        if (!posted) throw std::runtime_error("no window to run the dialog on");
        return 1;
    });
}

OO_APP_API void oo_app_set_reveal_responder(OoApp* app, const char* (*fn)(void*, const char*), void* ctx)
{
    guarded(0, [&] {
        if (!app) return 0;
        Reveals::Responder responder;
        if (fn) {
            responder = [fn, ctx](const std::string& request) {
                const char* answer = fn(ctx, request.c_str());
                return std::string(answer ? answer : "");
            };
        }
        app->reveals.setResponder(std::move(responder));
        return 0;
    });
}
OO_APP_API int oo_app_reveal(OoApp* app, const char* requestJson, void (*done)(void*, const char*), void* ctx)
{
    return guarded(0, [&] {
        if (!app || !done) throw std::invalid_argument("a reveal needs an app and a function to tell");
        const json request = parsed(requestJson);
        parseRevealRequest(request);   // (a bad request is refused here, not answered later)
        const bool posted = app->post([app, request, done, ctx] {
            const json answer = app->closing() ? json{ { "status", "unavailable" }, { "reason", "the app is closing" } } : app->reveals.run(request, app->anyShown());
            done(ctx, answer.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
        });
        if (!posted) throw std::runtime_error("no window to run the reveal on");
        return 1;
    });
}

OO_APP_API OoWindow* oo_window_new(OoApp* app, const char* title, int w, int h, const char* bundleJson, const char* root)
{
    return guarded((OoWindow*)nullptr, [&] { return openWindow(app, title, w, h, bundleJson, root, false); });
}
OO_APP_API OoWindow* oo_window_new_headless(OoApp* app, int w, int h, const char* bundleJson, const char* root)
{
    return guarded((OoWindow*)nullptr, [&] { return openWindow(app, nullptr, w, h, bundleJson, root, true); });
}
OO_APP_API void oo_window_on_close(OoWindow* window, void (*fn)(void*), void* ctx)
{
    if (!window) return;
    window->onClose = fn;
    window->onCloseContext = ctx;
}
OO_APP_API void oo_window_on_close_request(OoWindow* window, int (*fn)(void*), void* ctx)
{
    if (!window) return;
    window->onCloseRequest = fn;
    window->onCloseRequestContext = ctx;
}
OO_APP_API int oo_window_request_close(OoWindow* window)
{
    return guarded(0, [&] {
        if (!window || !window->hwnd) throw std::invalid_argument("no window");
        if (!PostMessageW(window->hwnd, WM_CLOSE, 0, 0)) throw std::runtime_error("the close could not be posted");
        return 1;
    });
}
OO_APP_API void oo_window_close(OoWindow* window)
{
    guarded(0, [&] {
        if (window) window->close();
        return 0;
    });
}
OO_APP_API int oo_window_resize(OoWindow* window, int w, int h)
{
    return guarded(0, [&] {
        if (!window || !window->hwnd) throw std::invalid_argument("no window");
        if (w <= 0 || h <= 0) throw std::invalid_argument("a window's size is more than nothing");
        window->resizeTo(w, h);
        return 1;
    });
}
OO_APP_API int oo_app_set_resizable(OoApp* app, int resizable)
{
    return guarded(0, [&]() -> int {
        if (!app) throw std::invalid_argument("no app");
        if (!app->windows.empty()) throw std::logic_error("resizing is set before the first window is opened");
        app->resizable = resizable != 0;
        return 1;
    });
}
OO_APP_API int oo_app_use_layer(OoApp* app, int anchors, int marginTop, int marginRight, int marginBottom, int marginLeft, int keyboard)
{
    return guarded(0, [&]() -> int {   // (its type said: elsewhere no path returns)
        if (!app) throw std::invalid_argument("no app");
        if (!app->windows.empty()) throw std::logic_error("a layer is asked for before the first window is opened");
#if defined(__linux__)
        app->useLayer = true;
        app->layerAnchors = anchors;
        app->layerMargins[0] = marginTop;
        app->layerMargins[1] = marginRight;
        app->layerMargins[2] = marginBottom;
        app->layerMargins[3] = marginLeft;
        app->layerKeyboard = keyboard;
        return 1;
#else
        (void)anchors; (void)marginTop; (void)marginRight; (void)marginBottom; (void)marginLeft; (void)keyboard;
        throw std::runtime_error("this system places its windows");
#endif
    });
}
OO_APP_API const char* oo_window_activation_token(OoWindow* window)
{
    return guarded((const char*)"", [&]() -> const char* {
        if (!window || !window->hwnd) throw std::invalid_argument("no window");
#if defined(__linux__)
        return give(win32ui::activationToken(window->hwnd));
#else
        return give({});
#endif
    });
}
OO_APP_API int oo_window_activate(OoWindow* window, const char* token)
{
    return guarded(0, [&] {
        if (!window || !window->hwnd || !token) throw std::invalid_argument("no window or no token");
#if defined(__linux__)
        return win32ui::activate(window->hwnd, token) ? 1 : 0;
#else
        return SetForegroundWindow(window->hwnd) ? 1 : 0;
#endif
    });
}
OO_APP_API int oo_app_screen_size(OoApp* app, float* width, float* height)
{
    return guarded(0, [&] {
        if (!app || !width || !height) throw std::invalid_argument("no app or nowhere to put its screen's size");
        const float scale = (float)GetDpiForSystem() / 96.f;
        *width = (float)GetSystemMetrics(SM_CXSCREEN) / scale;
        *height = (float)GetSystemMetrics(SM_CYSCREEN) / scale;
        return 1;
    });
}
OO_APP_API int oo_window_set_opacity(OoWindow* window, float alpha)
{
    return guarded(0, [&]() -> int {
        if (!window || !window->hwnd) throw std::invalid_argument("no window");
        window->opacityNow = std::clamp((double)alpha, 0.0, 1.0);
#if defined(__linux__)
        if (win32ui::setOpacity(window->hwnd, window->opacityNow)) return 1;
        throw std::runtime_error("the compositor has no alpha modifier");
#else
        throw std::runtime_error("this system cannot fade a whole window");
#endif
    });
}
OO_APP_API int oo_window_animate(OoWindow* window, const char* specJson)
{
    return guarded(0, [&] {
        if (!window || !window->hwnd) throw std::invalid_argument("no window");
        const json spec = parsed(specJson);
        if (!spec.is_object()) throw std::invalid_argument("an animation is a JSON object");
        window->animate(spec);
        return 1;
    });
}
OO_APP_API void oo_window_set_title(OoWindow* window, const char* title)
{
    if (window && window->hwnd && title) SetWindowTextW(window->hwnd, ooidget::render::wide(title).c_str());
}
OO_APP_API int oo_window_set_state(OoWindow* window, const char* patchJson)
{
    return guarded(0, [&] {
        if (!window) throw std::invalid_argument("no window");
        const json patch = parsed(patchJson);
        if (!patch.is_object()) throw std::invalid_argument("a state patch is a JSON object");
        window->merge(patch);
        if (window->hwnd) InvalidateRect(window->hwnd, nullptr, FALSE);
        return 1;
    });
}
OO_APP_API const char* oo_window_state(OoWindow* window)
{
    return guarded("{}", [&] { return give(window ? window->state().dump(-1, ' ', false, json::error_handler_t::replace) : "{}"); });
}
OO_APP_API int oo_window_set_themes(OoWindow* window, const char* themesJson)
{
    return guarded(0, [&] {
        if (!window) throw std::invalid_argument("no window");
        window->useThemes(themesOf(themesJson));
        return 1;
    });
}
OO_APP_API int oo_window_set_root(OoWindow* window, const char* root, const char* stateJson)
{
    return guarded(0, [&] {
        if (!window || !root || !*root) throw std::invalid_argument("a root needs a window and a name");
        const json state = parsed(stateJson);
        if (!state.is_null() && !state.is_object()) throw std::invalid_argument("a root's state is a JSON object");
        window->show(root, state);
        return 1;
    });
}
OO_APP_API void oo_window_on_command(OoWindow* window, void (*fn)(void*, const char*, const char*), void* ctx)
{
    if (!window) return;
    window->onCommand = fn;
    window->onCommandContext = ctx;
}
OO_APP_API void oo_window_on_change(OoWindow* window, void (*fn)(void*, const char*), void* ctx)
{
    if (!window) return;
    window->onChange = fn;
    window->onChangeContext = ctx;
}
OO_APP_API void oo_window_on_resize(OoWindow* window, void (*fn)(void*, float, float), void* ctx)
{
    if (!window) return;
    window->onResize = fn;
    window->onResizeContext = ctx;
}
OO_APP_API void oo_window_on_slots(OoWindow* window, void (*fn)(void*, const char*), void* ctx)
{
    if (!window) return;
    window->onSlots = fn;
    window->onSlotsContext = ctx;
}
OO_APP_API const char* oo_window_slots(OoWindow* window)
{
    return guarded<const char*>(nullptr, [&] {
        if (!window) throw std::invalid_argument("no window");
        return give(window->host.slots().dump(-1, ' ', false, json::error_handler_t::replace));
    });
}
OO_APP_API void oo_window_on_slot_input(OoWindow* window, void (*fn)(void*, const char*, const char*), void* ctx)
{
    if (window) window->slotInput.listen(fn, ctx);
}
OO_APP_API int oo_window_slot_pixels(OoWindow* window, const char* slot, const uint8_t* rgba, int w, int h, int stride, uint64_t version)
{
    return guarded(0, [&] {
        if (!window || !window->hwnd) throw std::invalid_argument("no window");
        if (!slot || !*slot) throw std::invalid_argument("a slot has a name");
        return window->fillSlot(slot, rgba, w, h, stride, version) ? 1 : 0;
    });
}
OO_APP_API int oo_window_slot_clear(OoWindow* window, const char* slot)
{
    return guarded(0, [&] {
        if (!window || !window->hwnd) throw std::invalid_argument("no window");
        if (!slot || !*slot) throw std::invalid_argument("a slot has a name");
        return window->clearSlot(slot) ? 1 : 0;
    });
}
OO_APP_API int oo_window_slot_document(OoWindow* window, const char* slot, const char* bundleJson, const char* root, const char* stateJson)
{
    return guarded(0, [&] {
        if (!window || !window->hwnd) throw std::invalid_argument("no window");
        if (!slot || !*slot) throw std::invalid_argument("a slot has a name");
        if (!bundleJson || !root) throw std::invalid_argument("no bundle or root");
        window->fillDocument(slot, bundleJson, root, stateJson);
        return 1;
    });
}
namespace {
// the document filling a slot (thrown when none does)
std::shared_ptr<ooidget_app::NestedSlot> documentOf(OoWindow* window, const char* slot)
{
    if (!window || !window->hwnd) throw std::invalid_argument("no window");
    auto document = slot ? window->slotFills.findDocument(slot) : nullptr;
    if (!document) throw std::invalid_argument("the slot is not filled with a document");
    return document;
}
}
OO_APP_API int oo_window_slot_view(OoWindow* window, const char* slot, float zoom, float panX, float panY)
{
    return guarded(0, [&] {
        documentOf(window, slot)->view(zoom, panX, panY);
        InvalidateRect(window->hwnd, nullptr, FALSE);
        return 1;
    });
}
OO_APP_API int oo_window_slot_mode(OoWindow* window, const char* slot, int mode)
{
    return guarded(0, [&] {
        if (mode != 0 && mode != 1) throw std::invalid_argument("a slot's mode is 0 (the document's input) or 1 (the app's)");
        documentOf(window, slot)->mode = mode;
        return 1;
    });
}
OO_APP_API int oo_window_slot_set_state(OoWindow* window, const char* slot, const char* patchJson)
{
    return guarded(0, [&] {
        const auto document = documentOf(window, slot);
        const json patch = parsed(patchJson);
        if (!patch.is_object()) throw std::invalid_argument("a state patch is a JSON object");
        document->merge(patch);
        InvalidateRect(window->hwnd, nullptr, FALSE);
        return 1;
    });
}
OO_APP_API const char* oo_window_slot_get(OoWindow* window, const char* slot, int what)
{
    return guarded<const char*>(nullptr, [&] {
        const auto document = documentOf(window, slot);
        switch (what) {
        case 0: return give(document->state().dump(-1, ' ', false, json::error_handler_t::replace));
        case 3: return give(document->boxes().dump(-1, ' ', false, json::error_handler_t::replace));
        case 4: return give(document->error());
        case 5: return give(document->size().dump());
        default: throw std::invalid_argument("a slot document's what is 0 (state), 3 (boxes), 4 (error) or 5 (size)");
        }
    });
}
OO_APP_API const char* oo_window_slot_pick(OoWindow* window, const char* slot, float x, float y)
{
    return guarded<const char*>(nullptr, [&] { return give(documentOf(window, slot)->pick(x, y).dump(-1, ' ', false, json::error_handler_t::replace)); });
}
OO_APP_API void oo_window_on_slot_command(OoWindow* window, void (*fn)(void*, const char*, const char*), void* ctx)
{
    if (!window) return;
    window->onSlotCommand = fn;
    window->onSlotCommandContext = ctx;
}
OO_APP_API void oo_window_on_root(OoWindow* window, void (*fn)(void*, const char*), void* ctx)
{
    if (!window) return;
    window->onRoot = fn;
    window->onRootContext = ctx;
}
OO_APP_API int oo_window_size(OoWindow* window, float* width, float* height)
{
    return guarded(0, [&] {
        if (!window || !window->hwnd || !width || !height) throw std::invalid_argument("no window or nowhere to put its size");
        const Rect a = window->area();
        *width = a.w;
        *height = a.h;
        return 1;
    });
}
OO_APP_API float oo_window_text_height(OoWindow* window, const char* font, float size, float width, const char* text)
{
    return guarded(0.f, [&] {
        if (!window || !window->measures) throw std::invalid_argument("no window");
        const FaceScope face(window->canvas, font);
        return window->canvas.paragraphHeight(ooidget::render::wide(text ? text : ""), width, size);
    });
}
OO_APP_API float oo_window_text_width(OoWindow* window, const char* family, float size, const char* text) { return oo_window_text_width_weight(window, family, size, 0, text); }
OO_APP_API float oo_window_text_width_weight(OoWindow* window, const char* family, float size, int weight, const char* text)
{
    return guarded(0.f, [&] {
        if (!window || !window->measures) throw std::invalid_argument("no window");
        return scriptMeasure(window->canvas, family, size, text, weight);
    });
}
OO_APP_API float oo_app_text_width(OoApp* app, const char* family, float size, const char* text) { return oo_app_text_width_weight(app, family, size, 0, text); }
OO_APP_API float oo_app_text_width_weight(OoApp* app, const char* family, float size, int weight, const char* text)
{
    return guarded(0.f, [&] {
        if (!app) throw std::invalid_argument("no app");
        return scriptMeasure(app->textCanvas(), family, size, text, weight);
    });
}
OO_APP_API const char* oo_app_environment(OoApp* app)
{
    return guarded("{}", [&] { return give(app ? app->environment.dump(-1, ' ', false, json::error_handler_t::replace) : "{}"); });
}
OO_APP_API void oo_app_on_environment(OoApp* app, void (*fn)(void*, const char*), void* ctx)
{
    if (!app) return;
    app->onEnvironment = fn;
    app->onEnvironmentContext = ctx;
}
OO_APP_API int oo_snapshot_png(OoApp* app, const char* bundleJson, const char* root, const char* stateJson, const char* themesJson, int w, int h, float scale, const char* path)
{ return oo_snapshot_png_input(app, bundleJson, root, stateJson, themesJson, w, h, scale, "[]", path); }
OO_APP_API int oo_snapshot_png_input(OoApp* app, const char* bundleJson, const char* root, const char* stateJson, const char* themesJson, int w, int h, float scale, const char* inputJson,
                                     const char* path)
{
    return guarded(0, [&] {
        if (!bundleJson || !root || !path) throw std::invalid_argument("a snapshot needs a bundle, a root and a path");
        if (w <= 0 || h <= 0 || !(scale > 0)) throw std::invalid_argument("a snapshot's size and scale must be positive");
        return snapshot(app, bundleJson, root, stateJson, themesJson, w, h, scale, inputOf(inputJson ? inputJson : "[]"), path) ? 1 : 0;
    });
}
OO_APP_API const char* oo_window_selection(OoWindow* window)
{
    return guarded("null", [&] {
        if (!window) throw std::invalid_argument("no window");
        json out = window->host.selection();
        if (out.is_object()) out["text"] = window->host.selectionText();
        return give(out.dump(-1, ' ', false, json::error_handler_t::replace));
    });
}
OO_APP_API int oo_window_select(OoWindow* window, const char* selectionJson)
{
    return guarded(0, [&] {
        if (!window) throw std::invalid_argument("no window");
        window->host.select(parsed(selectionJson));
        if (window->hwnd) InvalidateRect(window->hwnd, nullptr, FALSE);
        return 1;
    });
}
OO_APP_API int oo_window_focus(OoWindow* window, const char* targetJson)
{
    return guarded(0, [&] {
        if (!window || !targetJson) throw std::invalid_argument("a focus needs a window and a target");
        window->focus(parsed(targetJson));
        return 1;
    });
}
OO_APP_API const char* oo_window_focused(OoWindow* window)
{
    return guarded("null", [&] {
        if (!window) throw std::invalid_argument("no window");
        return give(window->focused().dump(-1, ' ', false, json::error_handler_t::replace));
    });
}
OO_APP_API void oo_window_on_focus(OoWindow* window, void (*fn)(void*, const char*), void* ctx)
{
    if (!window) return;
    window->onFocus = fn;
    window->onFocusContext = ctx;
}
OO_APP_API void oo_window_on_edit_key(OoWindow* window, const char* (*fn)(void*, const char*), void* ctx)
{
    if (window) window->listenEditKey(fn, ctx);
}
OO_APP_API const char* oo_window_edit_state(OoWindow* window)
{
    return guarded("null", [&] {
        if (!window) throw std::invalid_argument("no window");
        return give(window->editState().dump(-1, ' ', false, json::error_handler_t::replace));
    });
}
OO_APP_API int oo_window_copy_text(OoWindow* window, const char* text)
{
    return guarded(0, [&] {
        if (!window || !text) throw std::invalid_argument("a copy needs a window and its text");
        if (!window->clipboard.set || !window->clipboard.set(text)) throw std::runtime_error("the clipboard did not take the text");
        return 1;
    });
}
}

void OoWindow::resizeTo(int w, int h)
{
    if (IsZoomed(hwnd)) return;   // (the system's size)
    // (its client area w x h design units at its own DPI, which may differ from the system's; its place kept)
    const ooidget_app::ClientPixels size = ooidget_app::windowSize(w, h, app->ownTitleBar > 0, dpi());
    SetWindowPos(hwnd, nullptr, 0, 0, size.w, size.h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
