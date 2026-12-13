// The app and its windows behind ooidget_app.h.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "Canvas.h"
#include "DesktopFrame.h"
#include "Document.h"
#include "FileDialogs.h"
#include "Reveal.h"
#include "Focus.h"
#include "Modules.h"
#include "OoidgetHost.h"
#include "Platform.h"
#include "PostQueue.h"
#include "RenderValues.h"
#include "Slots.h"
#include "Timers.h"
#include "TooltipRest.h"
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using ooidget::Rect;

namespace ooidget_app {
void setError(const std::string& what);
inline constexpr const wchar_t* kWindowClass = L"OoidgetAppWindow";
inline constexpr UINT_PTR kFrameTimer = 1;   // (a motion running, or a caret blinking: frames on a timer)
inline constexpr UINT_PTR kAnimTimer = 3;   // (oo_window_animate: its window's opacity and size eased, a frame each tick)
inline constexpr UINT_PTR kTooltipTimer = 2;   // (the pointer resting on a part with a tooltip)
// the system cursor for a part's "cursor" (the core's: "text" over selectable text and fields, "pointer", the resizes);
// anything else, or none, the arrow
LPCWSTR cursorFor(const std::string& name);
// the text a window's components copy to and paste from (a selection's Copy, an editor's Ctrl+C, X, V): UTF-8
struct TextClipboard {
    std::function<std::string()> get;
    std::function<bool(const std::string&)> set;   // (false: not put there)
};
TextClipboard platformClipboard(HWND owner);   // (the system's, for that window: Clipboard.h)
}

struct OoApp;

struct OoWindow {
    using json = nlohmann::json;
    OoApp* app = nullptr;
    HWND hwnd = nullptr;
    ooidget_app::Document document;
    ooidget_ui::Canvas canvas;
    ooidget_ui::OoidgetHost host;
    bool ready = false;
    bool layered = false;   // (it was opened as a layer surface: oo_app_use_layer)
    UINT timerMs = 0;
    ooidget_app::TooltipRest tooltip;
    json seen = json::object();   // (the root's state as the app last heard it)
    void (*onCommand)(void*, const char*, const char*) = nullptr;
    void* onCommandContext = nullptr;
    void (*onChange)(void*, const char*) = nullptr;
    void* onChangeContext = nullptr;
    void (*onResize)(void*, float, float) = nullptr;
    void* onResizeContext = nullptr;
    void (*onRoot)(void*, const char*) = nullptr;
    void* onRootContext = nullptr;
    void (*onFocus)(void*, const char*) = nullptr;   // (the focus moved: the focused node as JSON, or "null")
    void* onFocusContext = nullptr;
    const char* (*onEditKey)(void*, const char*) = nullptr;   // (a key in a multi-line input: the app's reply as JSON, or NULL)
    void* onEditKeyContext = nullptr;
    void (*onClose)(void*) = nullptr;
    void* onCloseContext = nullptr;
    int (*onCloseRequest)(void*) = nullptr;   // (a close asked from outside: 0, the app keeps the window)
    void* onCloseRequestContext = nullptr;
    void (*onSlots)(void*, const char*) = nullptr;
    void* onSlotsContext = nullptr;
    void (*onSlotCommand)(void*, const char*, const char*) = nullptr;   // (a nested document's commands: slot, command JSON)
    void* onSlotCommandContext = nullptr;
    // what the app filled the root's slots with - pixel buffers (any thread may fill one) or nested documents (the UI
    // thread's) -, how they are drawn, and the input that falls on them. drawSlot tries the buffer, then the document.
    ooidget_app::SlotFills slotFills;
    ooidget_app::SlotDrawer slotDrawer;
    ooidget_app::SlotInput slotInput{ host, slotFills };
    nlohmann::json slotsTold = nlohmann::json::object();   // (the slots' boxes as the app last heard them)
    std::atomic<bool> slotFrameAsked{ false };   // (a frame for a slot's new image is already posted)
    bool drawSlot(ooidget_ui::Canvas& c, const std::string& name, Rect at);   // (host.drawSlot: false - not filled)
    // a slot filled with, or cleared of, an image; any thread: the UI thread is asked for a frame, once while it has not run
    bool fillSlot(const std::string& name, const uint8_t* rgba, int w, int h, int stride, uint64_t version);
    bool clearSlot(const std::string& name);
    // a slot filled with a document, replacing what filled it; the UI thread's. Throws, saying why, when it is not good.
    void fillDocument(const std::string& name, const char* bundle, const char* root, const char* state);
    bool measures = false;   // (its canvas measures text: a shown window's, or a headless one's text-only canvas)
    bool sizeUntold = false;   // (resized since the app was last told: told at the next paint, once)
    // what its host's copy and paste reach: the system's clipboard for this window once it is made; a test's own
    ooidget_app::TextClipboard clipboard;
    // oo_window_animate's: the values it eases, from and to (opacity 0..1; sizes in design units), when it began and its
    // easing; stepAnimation runs on the window's timer
    struct Animation {
        bool on = false, opacity = false, width = false, height = false, smoke = false;
        double from[4] = { 1, 0, 0, 0 }, to[4] = { 1, 0, 0, 0 };   // (opacity, width, height, smoke)
        double began = 0, duration = 300, delay = 0;
        int order = 0;   // (0 together, 1 width first, 2 height first)
        std::function<double(double)> ease;
    } animation;
    bool painted = false;   // (shown: an animation asked for before its first frame begins with it)
    double opacityNow = 1;   // (what oo_window_set_opacity or an animation last gave it)
    bool animationTimer = false;
    void animate(const json& spec);
    void stepAnimation();
    void resizeTo(int w, int h);   // (oo_window_resize: its client area w x h design units, its place kept)
    // whether a key is down as the system has it, asked for what a message does not carry (Alt, and a key message's
    // modifiers); a test's own: a headless window can hold none
    std::function<bool(int vk)> keyDown = [](int vk) { return GetKeyState(vk) < 0; };
    // (alive while the window is: work posted for it later - a refused copy told - holds it weakly, and does nothing
    //  once the window is freed)
    std::shared_ptr<int> alive = std::make_shared<int>(0);

    OoWindow(OoApp* owner, ooidget_app::Document doc) : app(owner), document(std::move(doc)) {}
    static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp);
    // its DPI (96: a pixel a design unit); a test's own: a headless window has only the system's
    std::function<UINT()> dpi = [this] { return GetDpiForWindow(hwnd); };
    float scale() const { return dpi() / 96.f; }   // (pixels a design unit)
    Rect client() const;   // (the client, in DIPs: a fraction of one at its far edges, at a fractional scale)
    Rect area() const;   // (its root's: the client in whole DIPs, covering it - coveringUnits)
    void drawFrame(ooidget_ui::Canvas& c);   // (a frame of its root over its area, on a canvas begun)
    void command(const json& cmd);
    // the keyboard focus moved as oo_window_focus's target says (throws, saying why, when no shown node is there), and where it
    // is - a document's slot when one has the keys, else the root's node; null for none
    void focus(const json& target);
    json focused() const;
    // the focus the app is told of (onFocus) once it differs from what it last heard; a new hook is called as the edit asks
    void listenEditKey(const char* (*fn)(void*, const char*), void* ctx);
    json editState() const;   // (the free-text edit under way, as oo_window_edit_state gives it)
    // an input given to the host by call: what it asks of the window meanwhile waits, then the window follows it (a root
    // or themes put on, redrawn when call says something changed, the app told what was written)
    void fromInput(const std::function<bool()>& call);
    void afterInput(bool changed);
    // another root of the same bundle in this window, with its state (null: its own defaults) - the last one left first
    // (leaveRoot), what it had laid out, focused or pressed let go of. Asked from inside the host (a command's handler,
    // during an input or a frame), it waits until the host returns: the host is never left holding a tree it was let go
    // of mid-call.
    void show(const std::string& root, const json& state);
    // the window closed, no one asked - what the app does, and a request it let through -, its root left first
    // (leaveRoot). Asked from inside the host while an edit is under way, it waits until the host returns, as a switch.
    void close();
    // whether the window may go, someone other than the app asking - its close button, a window.close command, a quit:
    // the app's answer (onCloseRequest), its root's edit committed first; yes where it has no say
    bool mayClose();
    // the bundle's themes on, the root drawn again, a press or key held let go of, an edit under way going on. Asked
    // from inside the host it waits too: the tree the host is in the middle of reads the tokens this replaces.
    void useThemes(std::vector<std::string> themes);
    // members into the root's state - the waiting root's, while one waits -, checked against its props: all of them, or
    // none (throws, saying why)
    void merge(const json& patch);
    void startState();   // (the shown root's initial members in its state from now, as the app's own: none told to it)
    const json& state() const;   // (the root's state - the waiting root's, while one waits)
    void environmentChanged();   // (the app's environment changed: its host's env with it, a paint)
    // (its host's env: the app's, its windowFrame as this window's frame turned out, and what an own frame's root reads
    //  of the window: windowActive, windowMaximised)
    void refreshEnvironment();
    void dressFrame();   // (its own frame: Linux's given the desktop's corners and shadow, macOS's title bar its content)
    void showIcon();   // (the app's icon, oo_app_set_icon's, given the window: Linux's compositor)

private:
    // its frame bare, its edges its own to resize: on a Wayland compositor that draws none - it lacks xdg-decoration
    // (GNOME's), or the app asked for its own; everywhere else the system draws the window's edges
    bool bareFrame() const;
    bool compositorFrame() const;   // (Linux: the compositor draws it a frame, asked to or insisting)
    bool resizeCursor();   // (the pointer on an edge of a bare frame: the cursor that resizes it set)
    std::optional<LRESULT> ownFrameMessage(UINT m, WPARAM wp, LPARAM lp);   // (an own frame's; nullopt: not one)
#if defined(_WIN32)
    int topBorder() const;   // (the resizing frame's height, pixels)
    LRESULT withoutTitleBar(WPARAM wp, LPARAM lp);   // (WM_NCCALCSIZE)
    LRESULT ownHit(WPARAM wp, LPARAM lp);   // (WM_NCHITTEST)
    LRESULT maximisePointer(UINT m, WPARAM wp, LPARAM lp);   // (the pointer on the root's "maximise" region)
#endif
    bool active = true;   // (the active window, as WM_ACTIVATE last told)
    LRESULT message(UINT m, WPARAM wp, LPARAM lp);
    void destroyed();   // (WM_DESTROY: the app told, then no callback reaches it again)
    LRESULT frameMessage(UINT m, WPARAM wp, LPARAM lp);
    LRESULT frameHit(WPARAM wp, LPARAM lp);   // (WM_NCHITTEST: what of the window is at that point)
    LRESULT activation(WPARAM wp, LPARAM lp);   // (WM_ACTIVATE: left, its modifiers let go)
    void minimumSize(MINMAXINFO& limits) const;   // (WM_GETMINMAXINFO: no smaller than its root's minSize)
    void tellSize();   // (the app told the window's size, when it changed since: once a frame)
    void afterFrame();   // (paint's end: once the frame is on the screen)
    void tellSlots();   // (the app told the slots' boxes, when they changed since: once a frame, after it)
    void placeInputRegion();   // (a layer's, after a frame: where its root says it takes the pointer - InputRegion.h)
    void askSlotFrame();
    void disposeLater(ooidget_app::SlotFills::Document doomed);   // (a document an image replaced, from any thread: let go of on the UI thread)
    void paint();
    void keepFrames();   // (frames on a timer while something moves, slower while a caret blinks, none otherwise)
    void followTooltip(bool pressed);   // (the tooltip after an input: waited for, shown or gone)
    void reportChanges();
    void reportFocus();   // (onFocus, when the focus is not what the app last heard)
    std::optional<ooidget::EditKeyReply> askEditKey(const ooidget::EditKeyOffer& offer);
    json focusTold;   // (the focus as the app last heard it)
    bool pointer(UINT m, WPARAM wp, LPARAM lp);   // (the modifiers held with it given first, then its event)
    bool pointerEvent(UINT m, LPARAM lp);
    bool holding(bool shiftDown, bool controlDown, bool altDown);   // (the modifiers held, the host's: true when they changed)
    bool holdingWith(WORD keys);   // (a pointer message's: its MK_ bits, and Alt as the system has it)
    bool keyboard(UINT m, WPARAM wp);
    bool keyChanged(UINT m, WPARAM wp);   // (a key down or up: true when it or its modifiers changed anything)
    bool input(UINT m, WPARAM wp, LPARAM lp);   // (a pointer, wheel, key or focus message handled; false: not one)
    bool inputMessage(UINT m, WPARAM wp, LPARAM lp);   // (input's: given to the host)
    void timer(UINT_PTR which);   // (WM_TIMER: a frame's, or the tooltip's rest over)
    struct Pending {
        std::string root;
        json state;
    };
    std::optional<Pending> pending;   // (a root shown from inside the host: shown once it returns)
    std::optional<std::vector<std::string>> pendingThemes;   // (themes set from inside the host: on once it returns)
    bool closeAsked = false;   // (closed from inside the host mid-edit: closed once it returns)
    bool askingToClose = false;   // (the app is being asked whether the window may go)
    bool closeRequestWaits = false;   // (asked to close while inside the host: put to the app once it returns)
    void commitEdit();   // (the edit under way committed, what it sends told, the focus left on its node)
    int inHost = 0;   // (calls into the host under way: an input's, a frame's)
    bool intoHost(const std::function<bool()>& call);   // (call, into the host: a root or themes set meanwhile wait)
    // the shown root let go of with nothing of it lost, before another takes its place: its edit under way committed,
    // and that commit's command and what was written and not yet told, told to the app - the window's root still this
    // one. What the app asks as it hears them waits, as from any call into the host: set state and state are the waiting
    // root's, a root asked for is the one shown instead.
    void leaveRoot();
    bool showPending();   // (what waited for the host done - the close, or the themes and root put on: true when any)
    void showWaitingRoot();   // (the root waiting, its predecessor left, in its place - and the app told it is shown)
    void replaceThemes(std::vector<std::string> themes);
    bool wheel(WPARAM wp, LPARAM lp);
    bool wheelAcross(WPARAM wp, LPARAM lp);
};

struct OoApp {
    static OoApp* current;   // (the process's one: the canvas's assets read its UI face)
    std::string name, uiFont;   // (uiFont: the face's bytes)
    std::vector<std::wstring> fontFiles;
    std::filesystem::path imageRoot;
    ooidget_ui::DecodedImage icon;   // (oo_app_set_icon's, square; none: the desktop entry's)
    // oo_app_use_layer's: its windows are layer surfaces (anchors, margins top / right / bottom / left, keyboard)
    bool useLayer = false;
    int layerAnchors = 0, layerMargins[4] = { 0, 0, 0, 0 }, layerKeyboard = 0;
    bool resizable = true;   // (oo_app_set_resizable's: whether the user can resize its windows)
    float ownTitleBar = 0;   // (oo_app_use_own_frame's: its windows draw their own frames; 0: the system's)
    win32ui::FrameShape frameShape;   // (an own frame's corners and shadow, the desktop's as last read: Linux)
    nlohmann::json environment;   // (the system's, with the app's overrides: each host's env)
    std::vector<OoWindow*> windows;   // (shown, the UI thread's; postsLock guards it against post)
    void (*onEnvironment)(void*, const char*) = nullptr;   // (the environment changed: told it, as JSON)
    void* onEnvironmentContext = nullptr;

    OoApp(std::string appName, std::string font);
    void addOverrides(const nlohmann::json& patch);   // (oo_app_set_environment's members, over the system's from now on)
    void useOwnFrame(float titleBar);   // (oo_app_use_own_frame)
    // the system's settings changed (SettingsWatch's patch, on the UI thread): the environment again, and when that
    // changed it, every window's with it and redrawn, and the app told
    void systemChanged(const nlohmann::json& patch);
    void prepare(ooidget_ui::Canvas& canvas) const;   // (the app's faces on a new canvas)
    void addFontFile(std::wstring path);
    void addFontFace(const std::string& family, const std::string& path);
    ooidget_ui::Canvas& textCanvas();   // (text measured with the app's faces, no window: made on first use and after a face is added)
    void opened(OoWindow* window);
    void closed(OoWindow* window);
    void quitAsked();   // (a quit asked from outside: every window's say first, then all closed - or none)
    // a destroyed window (WM_NCDESTROY), freed by sweep: not at once, as code still on the stack (a click that closed
    // it) may touch it after DestroyWindow returns
    void bury(OoWindow* window);
    void sweep();   // (where no window's procedure is running: the run loop between messages, the app's end)
    bool post(std::function<void()> work);   // (any thread)
    void useModules(std::shared_ptr<ooidget_app::Modules> read);   // (oo_app_add_modules)
    std::shared_ptr<ooidget_app::Modules> modules();   // (any thread; null: none added)
    void runPosted();
    // (any thread) the app's timers: oo_app_timer_start's. Their ticks are posted, so they run where posted work does.
    ooidget_app::Timers timers{ [this](std::function<void()> tick) { return post(std::move(tick)); } };
    // oo_app_file_dialog's (the UI thread's): answered by the responder, the system's panel or "unavailable"
    ooidget_app::FileDialogs dialogs;
    // oo_app_reveal's (the UI thread's): answered by the responder, the desktop's file manager or "unavailable"
    ooidget_app::Reveals reveals;
    bool anyShown();   // (a window with a canvas on screen: a dialog has one to belong to)
    // the app is being freed: no timer ticks, and a dialog asked for is answered "unavailable" instead of shown
    void shutdown();
    bool closing() const { return closing_; }

private:
    std::atomic<bool> closing_{ false };
    nlohmann::json composed() const;   // (the environment: the system's, an own frame's windowFrame, the app's overrides)
    void readFrameShape();
    std::mutex modulesLock;   // (guards scripted against calls from other threads)
    std::shared_ptr<ooidget_app::Modules> scripted;
    std::mutex postsLock;   // (guards windows against post)
    ooidget_app::PostQueue posted;
    std::vector<std::pair<std::wstring, std::string>> fontAliases;
    std::vector<std::unique_ptr<OoWindow>> graveyard;
    std::unique_ptr<ooidget_ui::Canvas> measuring;
    nlohmann::json system, overrides = nlohmann::json::object();
    // (the last member: stopped first as the app goes, before the queue and windows its changes are posted to)
    std::unique_ptr<ooidget_app::SettingsWatch> watch;
};

namespace ooidget_app {
// a face (a CSS font list, UTF-8) set on a canvas for a scope, put back however the scope ends, so a throw from the
// canvas cannot leave the next measure in this face; null or "" leaves the canvas's face as it is
struct FaceScope {
    ooidget_ui::Canvas& canvas;
    const bool set;
    FaceScope(ooidget_ui::Canvas& c, const char* face) : canvas(c), set(face && *face)
    {
        if (set) canvas.face(ooidget::render::wide(face));
    }
    ~FaceScope()
    {
        if (set) canvas.face({});
    }
    FaceScope(const FaceScope&) = delete;
    FaceScope& operator=(const FaceScope&) = delete;
};

// a component script's measure(text, size, family, weight) on canvas c, as ooidget-core's Core gives it to scripts
// (Core.cpp, the Script's measure, over OoidgetHost's CanvasMeasure): the family and weight set (0: the regular), each
// character's advance summed in order, both put back
float scriptMeasure(ooidget_ui::Canvas& c, const char* family, float size, const char* text, int weight = 0);
}
