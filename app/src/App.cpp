// ooidget_app.h: an app's windows of Ooidget components. Each window is a Win32 window - Windows' own, or ooidget-native's
// stand-in for it on macOS and Linux - drawn by an OoidgetHost on a Canvas.
#define OOIDGET_APP_BUILD
#include "ooidget_app.h"
#include "App.h"
#include "InputRegion.h"
#include "Motion.h"
#include <chrono>
#include "Clipboard.h"
#include "Kit.h"
#include "Platform.h"
#include "RenderValues.h"
#include <windowsx.h>
#include <algorithm>
#if defined(__linux__)
#include "win32ui_wayland.h"   // (whether the compositor draws the window's frame; an own frame's shape)
#endif

namespace ooidget_app {
namespace {
constexpr UINT kPosted = WM_APP + 1;   // (oo_app_post's work waiting: run it)
constexpr UINT kFrameMs = 16, kBlinkMs = 500;

OoWindow* windowOf(HWND w) { return reinterpret_cast<OoWindow*>(GetWindowLongPtrW(w, GWLP_USERDATA)); }
POINT pointAt(HWND w, LPARAM lp, bool screen)
{
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    if (screen) ScreenToClient(w, &p);
    return p;
}
// (the cursor resizing the edge a hit names, null for any other part)
LPCWSTR edgeCursor(LRESULT hit)
{
    if (hit == HTLEFT || hit == HTRIGHT) return IDC_SIZEWE;
    if (hit == HTTOP || hit == HTBOTTOM) return IDC_SIZENS;
    if (hit == HTTOPLEFT || hit == HTBOTTOMRIGHT) return IDC_SIZENWSE;
    if (hit == HTTOPRIGHT || hit == HTBOTTOMLEFT) return IDC_SIZENESW;
    return nullptr;
}
// (env.windowFrame for an app that asked for its own: macOS's system buttons stay, over the root)
#if defined(__APPLE__)
constexpr const char* kOwnFrame = "overlay";
#else
constexpr const char* kOwnFrame = "app";
#endif
}

LPCWSTR cursorFor(const std::string& name)
{
    if (name == "pointer") return IDC_HAND;
    if (name == "text") return IDC_IBEAM;
    if (name == "grab" || name == "grabbing" || name == "move") return IDC_SIZEALL;
    if (name == "ew-resize" || name == "col-resize") return IDC_SIZEWE;
    if (name == "ns-resize" || name == "row-resize") return IDC_SIZENS;
    return IDC_ARROW;
}

TextClipboard platformClipboard(HWND owner)
{
    return { [owner] { return ooidget_ui::clipboard::text(owner); }, [owner](const std::string& text) { return ooidget_ui::clipboard::setText(owner, text); } };
}
}

using namespace ooidget_app;

// --- a window's frame and input --------------------------------------------------------------------------------------

Rect OoWindow::client() const
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    const float s = scale();
    return { 0, 0, rc.right / s, rc.bottom / s };
}

Rect OoWindow::area() const
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    const auto units = ooidget_app::coveringUnits({ (int)rc.right, (int)rc.bottom }, dpi());
    return { 0, 0, (float)units.w, (float)units.h };
}

bool OoWindow::compositorFrame() const
{
#if defined(__linux__)
    return win32ui::windowState(hwnd).compositorFrame;
#else
    return false;
#endif
}

bool OoWindow::bareFrame() const
{
#if defined(__linux__)
    return (ready || app->ownTitleBar > 0) && !compositorFrame();
#else
    return false;
#endif
}

void OoWindow::refreshEnvironment()
{
    json env = app->environment;
    env["themes"] = document.activeThemes();
    if (app->ownTitleBar > 0) {
        if (compositorFrame()) env["windowFrame"] = "system";
        env["windowActive"] = active;
        env["windowMaximised"] = IsZoomed(hwnd) != FALSE;
    } else if (bareFrame()) env["windowFrame"] = "app";
    ooidget_app::giveEnvironment(host, std::move(env));
}

// (Linux: the compositor's, over the desktop entry's; Windows and macOS show the program's own - its icon resource, its
// bundle's)
void OoWindow::showIcon()
{
#if defined(__linux__)
    if (!app->icon.pixels.empty()) win32ui::setIcon(hwnd, app->icon.width, app->icon.pixels);   // (false: the compositor's own)
#endif
}

void OoWindow::dressFrame()
{
#if defined(__linux__)
    if (app->ownTitleBar > 0) win32ui::setFrameShape(hwnd, app->frameShape);
#elif defined(__APPLE__)
    if (app->ownTitleBar > 0) win32ui_overlayTitleBar(hwnd, app->ownTitleBar);
#elif defined(_WIN32)
    // (the frame worked out again, without its title bar: WM_NCCALCSIZE's answer at creation is not taken as asked)
    if (app->ownTitleBar > 0) SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
#endif
}

void OoWindow::environmentChanged()
{
    dressFrame();
    refreshEnvironment();
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
}

void OoWindow::show(const std::string& root, const json& state)
{
    if (!document.bundle->widget(root)) throw std::invalid_argument("the bundle has no component " + root);
    const json given = state.is_object() ? state : json::object();
    pending = Pending{ root, given };
    if (!inHost) afterInput(false);
}

void OoWindow::useThemes(std::vector<std::string> themes)
{
    pendingThemes = std::move(themes);
    if (!inHost) afterInput(false);
}

void OoWindow::close()
{
    if (!hwnd) return;
    // (from inside the host with nothing under way to lose - the app closing as it hears an edit's commit among them -:
    //  at once)
    if (inHost && host.editing()) {
        closeAsked = true;
        return;
    }
    if (!inHost) leaveRoot();
    if (hwnd) DestroyWindow(hwnd);   // (the app may have closed it as it heard the root's last)
}

void OoWindow::commitEdit()
{
    if (!host.editing()) return;
    intoHost([&] {
        const json at = host.focusedNode();
        host.focusOut();   // (the core's only commit from outside: the focus goes with it, and is put back)
        if (at.is_object()) host.focusPath(at.value("path", std::string()));
        reportChanges();
        return true;
    });
    afterInput(true);
}

bool OoWindow::mayClose()
{
    if (!onCloseRequest) return true;
    if (askingToClose) return false;   // (asked again from inside the answer: the first asking decides)
    if (inHost) {   // (a loop run from inside the host: the app cannot be asked with the host's tree in use)
        closeRequestWaits = true;
        return false;
    }
    struct Asking {
        bool& on;
        ~Asking() { on = false; }
    } asking{ askingToClose = true };
    commitEdit();
    // (gone already: the app closed it as it heard the commit)
    return !hwnd || !onCloseRequest || onCloseRequest(onCloseRequestContext) != 0;
}

void OoWindow::replaceThemes(std::vector<std::string> themes)
{
    // (a press or key held released first, on the tree as it is, its handlers' commands and what they wrote the app's to
    // hear - from inside the host, as any: after a frame no input follows to tell them. The tree stays, and an edit under
    // way with it: the next frame builds it in the new tokens)
    intoHost([&] {
        host.tokensChanging();
        reportChanges();
        return true;
    });
    document.themes = std::move(themes);
    document.adopt(host);
    refreshEnvironment();
}

void OoWindow::leaveRoot()
{
    intoHost([&] {
        slotInput.release();   // (its slots go with it: a press on one is over)
        host.focusOut();
        reportChanges();
        return true;
    });
}

bool OoWindow::showPending()
{
    // (a message sent from inside the host - a callback's call that sends one, a focus lost on Windows - ends here too: the
    // host it is inside of still reads what this replaces)
    if (inHost) return false;
    bool any = false;
    // (each taken before it is put on: what is asked meanwhile - by the handler of a press themes let go of, by the app as
    // it hears a leaving root - waits, and is put on after it; a close, before the next step)
    while (hwnd && (closeAsked || pendingThemes || pending)) {
        any = true;
        const bool switching = pending.has_value();
        if (switching && !closeAsked) leaveRoot();   // (the old root left as it was, before any themes)
        if (pendingThemes && !closeAsked) replaceThemes(std::move(*std::exchange(pendingThemes, std::nullopt)));
        if (switching && !closeAsked) showWaitingRoot();
        if (closeAsked) close();
    }
    return any;
}

void OoWindow::showWaitingRoot()
{
    // (what the old root still holds - a press begun as it was left - let go of first, from inside the host as any: what
    // the app asks as it hears that waits too, a root in place of the one waiting)
    intoHost([&] {
        host.forget();
        return true;
    });
    if (!hwnd) return;   // (the app closed the window as it heard it)
    const Pending next = std::move(*std::exchange(pending, std::nullopt));
    document.root = next.root;
    tooltip = {};
    host.state = next.state;
    startState();
    if (onRoot) onRoot(onRootContext, next.root.c_str());
}

void OoWindow::startState()
{
    host.startState(document.widget(), document.resolver());
    seen = host.state;   // (the app's own and the component's: none of it told back)
}

void OoWindow::merge(const json& patch) { document.mergeState(host, pending ? pending->root : document.root, pending ? pending->state : host.state, patch, pending ? nullptr : &seen); }

const json& OoWindow::state() const { return pending ? pending->state : host.state; }

bool OoWindow::intoHost(const std::function<bool()>& call)
{
    ++inHost;
    struct Out {
        int& depth;
        ~Out() { --depth; }
    } out{ inHost };
    return call();
}

// A drag resizes the window many times a frame (a Wayland compositor's configures, Windows' sizing loop): the app hears
// the size once a frame, the latest, just before the frame that shows it - so an app that paginates does so once for it, not once
// a size passing by, and the frame never shows a state laid out for another size. (Before BeginPaint: the state the
// app pushes back invalidates the window, and that is this paint's, not another frame's.)
void OoWindow::tellSize()
{
    if (!sizeUntold) return;
    sizeUntold = false;
    if (!onResize) return;
    const Rect a = area();
    onResize(onResizeContext, a.w, a.h);
}

// After a frame: the app hears the slots' boxes (host.slots(), design units) when the set or a box is not what it last heard.
void OoWindow::tellSlots()
{
    if (!onSlots) return;
    const json now = host.slots();
    if (now == slotsTold) return;
    slotsTold = now;
    onSlots(onSlotsContext, now.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
}

void OoWindow::placeInputRegion()
{
#if defined(__linux__)
    if (!app->useLayer || !ooidget_app::takesPointerInChildren(document.widget())) return;
    std::vector<win32ui::InputRect> region;
    for (const Rect& r : ooidget_app::childrenTakingPointer(document.widget(), host.boxes(), area(), host.zoom())) {
        // (rounded outwards: a part's edge is the part's)
        const int l = (int)std::floor(r.x), t = (int)std::floor(r.y);
        region.push_back({ l, t, (int)std::ceil(r.x + r.w) - l, (int)std::ceil(r.y + r.h) - t });
    }
    win32ui::setInputRegion(hwnd, std::move(region));
#endif
}

bool OoWindow::drawSlot(ooidget_ui::Canvas& c, const std::string& name, Rect at)
{
    if (slotDrawer.draw(c, slotFills, name, at)) return true;
    const auto document = slotFills.findDocument(name);   // (held here: the app may replace it as it hears a command)
    return document && document->draw(c, at, host.zoom() > 0 ? host.zoom() : 1, host.hostEnv);
}

void OoWindow::fillDocument(const std::string& name, const char* bundle, const char* root, const char* state)
{
    auto sink = [this, name](const std::string& command) {
        if (onSlotCommand) onSlotCommand(onSlotCommandContext, name.c_str(), command.c_str());
    };
    slotFills.putDocument(name, std::make_shared<ooidget_app::NestedSlot>(bundle, root, state, app->imageRoot, host, std::move(sink)));
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
}

// a nested host belongs to the UI thread (its scripts, its caches): one an image or a clear from another thread replaced is
// let go of there, with the work posted to it
void OoWindow::disposeLater(ooidget_app::SlotFills::Document doomed)
{
    if (doomed) app->post([doomed = std::move(doomed)] {});
}

// A fill from any thread wants a frame on the UI thread: a post that invalidates the window, one at a time - a render thread
// filling faster than frames come does not queue them. The window is held weakly: closed before it ran, it does nothing.
void OoWindow::askSlotFrame()
{
    if (slotFrameAsked.exchange(true)) return;
    const std::weak_ptr<int> still = alive;
    const bool posted = app->post([this, still] {
        if (still.expired()) return;
        slotFrameAsked = false;
        if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
    });
    if (!posted) slotFrameAsked = false;   // (no window to wake: none to draw on)
}

bool OoWindow::fillSlot(const std::string& name, const uint8_t* rgba, int w, int h, int stride, uint64_t version)
{
    // (an image of the version it has: the app says it is the same, nothing is copied or uploaded again)
    if (const auto have = slotFills.find(name); have && have->version == version) return true;
    disposeLater(slotFills.put(name, ooidget_app::makeSlotBuffer(rgba, w, h, stride, version)));
    askSlotFrame();
    return true;
}

bool OoWindow::clearSlot(const std::string& name)
{
    bool had = false;
    disposeLater(slotFills.erase(name, &had));
    if (had) askSlotFrame();
    return had;
}

void OoWindow::drawFrame(ooidget_ui::Canvas& c)
{
    // (an own frame's pixels keep their alpha: black under whatever the root leaves unpainted, as an opaque window's)
    // (a layer's is clear there: what the root leaves unpainted shows the desktop)
    if (app->useLayer) c.clearTransparent();
    else if (app->ownTitleBar > 0) c.clear(0);
    for (const auto& nested : slotFills.documents()) nested->shown = false;   // (drawn again below, if its slot is)
    intoHost([&] {
        host.draw(c, document.widget(), area(), document.resolver());
        if (tooltip.shown()) host.drawThemedTooltip(c, area());   // (last: over everything)
        return true;
    });
    slotDrawer.endFrame(c);
}

void OoWindow::followTooltip(bool pressed)
{
    if (!hwnd) return;
    const bool was = tooltip.shown();
    const auto timer = tooltip.follow(host, pressed);
    if (timer == TooltipRest::Timer::start) SetTimer(hwnd, kTooltipTimer, kTooltipMs, nullptr);
    else if (timer == TooltipRest::Timer::stop) KillTimer(hwnd, kTooltipTimer);
    if (was != tooltip.shown()) InvalidateRect(hwnd, nullptr, FALSE);
}

static double nowMs()
{
    using namespace std::chrono;
    return (double)duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count() / 1000.0;
}

// The pictures a window's frame decodes at most: several at once, coming into view together, would hold it up.
constexpr int kNewPictures = 1;

void OoWindow::paint()
{
    tellSize();
    if (!hwnd) return;   // (the app closed the window as it heard the size)
    // (an animation of the window's own - oo_window_animate - steps with each frame, not only on its timer: a frame is the
    //  moment its values are seen)
    if (!painted && animation.on) animation.began = nowMs();
    painted = true;
    if (animation.on) stepAnimation();
    if (!hwnd) return;
    PAINTSTRUCT ps;
    BeginPaint(hwnd, &ps);
    refreshEnvironment();   // (the compositor may settle on its frame, or none, after the window was made)
    canvas.newPictureBudget = kNewPictures;
    if (ready && canvas.begin()) {
        drawFrame(canvas);
        canvas.end();
    }
    EndPaint(hwnd, &ps);
    afterFrame();
}

// what follows a frame: the app told what it shows, a root or themes asked for put on, and the next frames asked for
void OoWindow::afterFrame()
{
    placeInputRegion();
    tellSlots();
    if (!hwnd) return;   // (the app closed the window as it heard the slots)
    reportFocus();   // (a focus that went with its node, or came back with the part that took it)
    if (!hwnd) return;
    if (showPending() && hwnd) InvalidateRect(hwnd, nullptr, FALSE);
    keepFrames();   // (a frame may start a motion with no input - a resize, a root shown: its frames must follow)
    if (hwnd && canvas.picturesPending()) InvalidateRect(hwnd, nullptr, FALSE);   // (the others: in the frames that follow)
#if defined(__linux__)
    // While anything moves, the next frame is asked for as this one is done: the compositor's frame callback releases it
    // when the display wants one, so the motion runs at the display's own rate - 500 Hz on a 500 Hz monitor - and not at
    // a timer's (the 16 ms of kFrameMs, a 10 ms floor of the timers). Nothing moving: no frame is asked for.
    if (hwnd && (host.animating() || slotFills.documentsMoving() || animation.on || canvas.picturesPending())) {
        win32ui::awaitFrame(hwnd);   // (a frame that changed no pixel was not shown, and would have nothing to wait for)
        InvalidateRect(hwnd, nullptr, FALSE);
    }
#endif
}

// after an input: redrawn when it changed, the app told what the UI wrote, frames kept coming while something moves
void OoWindow::afterInput(bool changed)
{
    if (!hwnd) return;   // (the input closed the window: nothing to draw or tell)
    changed |= showPending();   // (a root or themes asked for: now the host has returned)
    if (!hwnd) return;   // (the app closed the window as it heard the old root's last)
    if (!inHost && std::exchange(closeRequestWaits, false)) PostMessageW(hwnd, WM_CLOSE, 0, 0);
    if (changed) InvalidateRect(hwnd, nullptr, FALSE);
    reportChanges();
    reportFocus();
    keepFrames();
}

void OoWindow::keepFrames()
{
    if (!hwnd) return;
    const bool moving = host.animating() || slotFills.documentsMoving();   // (a nested document's, while its slot is drawn)
    const bool blinking = host.editing() || slotFills.documentsBlinking();
    const UINT every = moving ? kFrameMs : blinking ? kBlinkMs : 0;
    if (every == timerMs) return;
    if (every) SetTimer(hwnd, kFrameTimer, every, nullptr);
    else KillTimer(hwnd, kFrameTimer);
    timerMs = every;
}

// the root's members that differ from what the app last saw: told as one patch
void OoWindow::reportChanges()
{
    if (!onChange || !host.state.is_object()) return;
    json patch = json::object();
    for (const auto& [key, value] : host.state.items()) {
        if (key == "#children") continue;
        const auto was = seen.find(key);
        if (was == seen.end() || *was != value) patch[key] = value;
    }
    seen = host.state;
    if (!patch.empty()) onChange(onChangeContext, patch.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
}

void OoWindow::reportFocus()
{
    if (!onFocus) return;
    json now = focused();
    if (now == focusTold) return;
    focusTold = now;
    onFocus(onFocusContext, now.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
}

json OoWindow::focused() const
{
    json inSlot = slotInput.focused();
    return inSlot.is_null() ? host.focusedNode() : inSlot;
}

void OoWindow::focus(const json& target)
{
    const ooidget_app::FocusTarget to = ooidget_app::focusTargetOf(target);
    std::string failed;
    const bool changed = intoHost([&] {
        if (!to.slot.empty()) {
            try {
                slotInput.focus(to);
            } catch (const std::invalid_argument& e) {
                failed = e.what();
            }
            return failed.empty();
        }
        slotInput.focusRoot();
        if (ooidget_app::focusNode(host, to)) return true;
        failed = "no shown node " + target.dump() + " to focus";
        return false;
    });
    afterInput(changed);
    if (!failed.empty()) throw std::invalid_argument(failed);
}

void OoWindow::listenEditKey(const char* (*fn)(void*, const char*), void* ctx)
{
    onEditKey = fn;
    onEditKeyContext = ctx;
    host.editKeyHook = fn ? [this](const ooidget::EditKeyOffer& offer) { return askEditKey(offer); } : ooidget::EditKeyHook();
}

// the app asked what a key in a multi-line input is to do: its reply, or the edit's own key when it has none or says nothing sensible
std::optional<ooidget::EditKeyReply> OoWindow::askEditKey(const ooidget::EditKeyOffer& offer)
{
    if (!onEditKey) return std::nullopt;
    const std::string event = ooidget_app::editKeyEvent(offer, host.identityAt(offer.path)).dump(-1, ' ', false, json::error_handler_t::replace);
    const char* answer = onEditKey(onEditKeyContext, event.c_str());
    if (!answer) return std::nullopt;
    try {
        return ooidget_app::editKeyReply(json::parse(answer), offer.text);
    } catch (const std::exception& e) {
        ooidget_app::setError(std::string("edit key reply: ") + e.what());
        return std::nullopt;
    }
}

json OoWindow::editState() const
{
    const auto state = host.editState();
    return ooidget_app::editStateJson(state, state ? host.identityAt(state->path) : std::string());
}

void OoWindow::command(const json& cmd)
{
    if (ooidget_ui::kit::apply(hwnd, cmd)) return;
    if (!onCommand) return;
    const std::string method = cmd.value("method", std::string());
    const json params = cmd.value("params", json::object());
    onCommand(onCommandContext, method.c_str(), params.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
}

bool OoWindow::holding(bool shiftDown, bool controlDown, bool altDown)
{
    const bool changed = shiftDown != host.shiftHeld || controlDown != host.ctrlHeld || altDown != host.altHeld;
    host.setModifiers(shiftDown, controlDown, altDown);
    return changed;
}

bool OoWindow::holdingWith(WORD keys) { return holding(keys & MK_SHIFT, keys & MK_CONTROL, keyDown(VK_MENU)); }

bool OoWindow::pointer(UINT m, WPARAM wp, LPARAM lp)
{
    // (the pointer leaving says nothing of the keys: what was held stands)
    const bool held = m != WM_MOUSELEAVE && holdingWith(LOWORD(wp));
    const bool moved = pointerEvent(m, lp);
    return slotInput.takeDirty() || moved || held;
}

bool OoWindow::pointerEvent(UINT m, LPARAM lp)
{
    const POINT p = pointAt(hwnd, lp, m == WM_MOUSEWHEEL);
    const float s = scale(), x = p.x / s, y = p.y / s;
    switch (m) {
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&t);
        if (const auto slot = slotInput.move(x, y)) return *slot;
        return host.mouseMove(x, y);
    }
    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        if (const auto slot = slotInput.down(x, y)) return *slot;
        return host.mouseDown(x, y);
    case WM_LBUTTONUP:
        ReleaseCapture();
        if (const auto slot = slotInput.up(x, y)) return *slot;
        return host.mouseUp(x, y);
    case WM_RBUTTONUP:
        if (const auto slot = slotInput.context(x, y)) return *slot;
        return host.contextMenu(x, y);
    case WM_MBUTTONUP: return host.middleClick(x, y);
    case WM_MOUSELEAVE:
        if (const auto slot = slotInput.left()) return *slot;
        return host.mouseMove(-1e6f, -1e6f);
    default: return false;
    }
}

bool OoWindow::keyChanged(UINT m, WPARAM wp)
{
    const bool shiftDown = keyDown(VK_SHIFT), controlDown = keyDown(VK_CONTROL), altDown = keyDown(VK_MENU);
    const bool held = holding(shiftDown, controlDown, altDown);   // (what ui shows held: with a modifier's own key too)
    const bool down = m == WM_KEYDOWN || m == WM_SYSKEYDOWN;
    if (const auto slot = slotInput.key((int)wp, down)) return *slot || held;   // (the slot's: not the root's too)
    const bool used = down ? host.key((int)wp, shiftDown, controlDown, altDown) : host.keyUp((int)wp, shiftDown, controlDown, altDown);
    return used || held;
}

bool OoWindow::keyboard(UINT m, WPARAM wp)
{
    switch (m) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP: return keyChanged(m, wp);
    case WM_CHAR:   // (typed text: a control character is the key's, already given as WM_KEYDOWN - Return, Tab, Backspace)
        if (wp < 0x20 || wp == 0x7f) return false;
        if (const auto slot = slotInput.character((wchar_t)wp)) return *slot;
        return host.character((wchar_t)wp);
    default: return false;
    }
}

// (a bare frame's edges are the window's to report; else the frame is the system's - WM_NCCALCSIZE left to it, or an own
//  frame's side borders on Windows: its edges and title bar; a "drag" region moves it)
LRESULT OoWindow::frameHit(WPARAM wp, LPARAM lp)
{
    const POINT p = pointAt(hwnd, lp, true);
    const float s = scale(), x = p.x / s, y = p.y / s;
    if (bareFrame()) {
        const Rect c = client();   // (its edges where they are, not the area's)
        bool whole = IsZoomed(hwnd);
#if defined(__linux__)
        whole |= win32ui::windowState(hwnd).fullscreen;
#endif
        return ooidget_ui::kit::hitTest(host, x, y, c.w, c.h, whole);
    }
    const LRESULT hit = DefWindowProcW(hwnd, WM_NCHITTEST, wp, lp);
    return hit == HTCLIENT && host.regionAt(x, y) == "drag" ? HTCAPTION : hit;
}

bool OoWindow::resizeCursor()
{
    POINT at{};
    if (!bareFrame() || !GetCursorPos(&at)) return false;
    const LPCWSTR cursor = edgeCursor(frameHit(0, MAKELPARAM(at.x, at.y)));
    if (cursor) SetCursor(LoadCursorW(nullptr, cursor));
    return cursor != nullptr;
}

// An own frame's messages, those the system's frame would answer: nullopt, not one of them.
std::optional<LRESULT> OoWindow::ownFrameMessage(UINT m, WPARAM wp, LPARAM lp)
{
    if (app->ownTitleBar <= 0) return std::nullopt;
#if defined(__linux__)
    (void)wp;
    (void)lp;
    if (m == WM_NCCALCSIZE) return 0;   // (the whole window the client's: the compositor asked for no frame)
#elif defined(_WIN32)
    switch (m) {
    case WM_NCCALCSIZE:
        if (wp) return withoutTitleBar(wp, lp);
        break;
    case WM_NCHITTEST: return ownHit(wp, lp);
    case WM_NCMOUSEMOVE:
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (wp == HTMAXBUTTON) return maximisePointer(m, wp, lp);
        break;
    case WM_NCMOUSELEAVE:
        if (GetCapture() != hwnd) fromInput([&] { return host.mouseMove(-1e6f, -1e6f); });
        break;
    default: break;
    }
#else
    (void)m;
    (void)wp;
    (void)lp;
#endif
    return std::nullopt;
}

#if defined(_WIN32)
// An own frame on Windows: the title bar taken into the client area, the side and bottom borders left to the system - and
// with them its shadow and rounded corners -, the top edge still resizing; the root's "maximise" region reported as the
// maximise button, for the system's snap layouts, and its pointer given to the root as the client's.
int OoWindow::topBorder() const { return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi()) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi()); }

LRESULT OoWindow::withoutTitleBar(WPARAM wp, LPARAM lp)
{
    RECT& client = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0];
    const LONG top = client.top;
    const LRESULT result = DefWindowProcW(hwnd, WM_NCCALCSIZE, wp, lp);
    client.top = top + (IsZoomed(hwnd) ? topBorder() : 0);   // (maximised: the frame hangs past the screen's edges)
    return result;
}

LRESULT OoWindow::ownHit(WPARAM wp, LPARAM lp)
{
    const LRESULT hit = DefWindowProcW(hwnd, WM_NCHITTEST, wp, lp);
    const POINT p = pointAt(hwnd, lp, true);
    const float s = scale();
    const int border = topBorder();
    // (the top edge is the client's now: it and its corners reported here - the system still answers for the side borders)
    if (p.y < border && !IsZoomed(hwnd) && (hit == HTCLIENT || hit == HTLEFT || hit == HTRIGHT)) {
        RECT client;
        GetClientRect(hwnd, &client);
        if (hit == HTLEFT || p.x < border) return HTTOPLEFT;
        if (hit == HTRIGHT || p.x >= client.right - border) return HTTOPRIGHT;
        return HTTOP;
    }
    if (hit != HTCLIENT) return hit;
    const std::string region = host.regionAt(p.x / s, p.y / s);
    return region == "maximise" ? HTMAXBUTTON : region == "drag" ? HTCAPTION : HTCLIENT;
}

// (a press captures the pointer: its release comes as the client's, wherever it is - a click on the button, else let go)
LRESULT OoWindow::maximisePointer(UINT m, WPARAM wp, LPARAM lp)
{
    const POINT p = pointAt(hwnd, lp, true);
    const float s = scale(), x = p.x / s, y = p.y / s;
    if (m == WM_NCMOUSEMOVE) {
        TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE | TME_NONCLIENT, hwnd, 0 };
        TrackMouseEvent(&t);
        fromInput([&] { return host.mouseMove(x, y); });
        return DefWindowProcW(hwnd, m, wp, lp);
    }
    SetCapture(hwnd);
    fromInput([&] { return host.mouseDown(x, y); });
    return 0;   // (the system's own button not drawn or pressed)
}
#endif

LRESULT OoWindow::frameMessage(UINT m, WPARAM wp, LPARAM lp)
{
    if (const auto own = ownFrameMessage(m, wp, lp)) return *own;
    switch (m) {
    case WM_NCHITTEST: return frameHit(wp, lp);
#if defined(_WIN32)
    case WM_NCRBUTTONDOWN:
    case WM_NCRBUTTONUP: {   // (a right click on a "drag" region inside the window: not the system's window menu - that is its title bar's)
        POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        RECT client;
        GetClientRect(hwnd, &client);
        ScreenToClient(hwnd, &p);
        if (wp == HTCAPTION && !bareFrame() && PtInRect(&client, p)) return 0;
        return DefWindowProcW(hwnd, m, wp, lp);
    }
    case WM_DPICHANGED: {   // (moved to a display of another scale: the size Windows suggests keeps its DIPs; the stand-ins keep them themselves)
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
#endif
    case WM_SIZE:   // (the app told at the next paint, the drawing or not: see tellSize)
        if (ready) canvas.resize(LOWORD(lp), HIWORD(lp));
        sizeUntold = true;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) != HTCLIENT) return DefWindowProcW(hwnd, m, wp, lp);
        if (resizeCursor()) return TRUE;
        SetCursor(LoadCursorW(nullptr, cursorFor(slotInput.cursor(host.cursor()))));
        return TRUE;
    default: return DefWindowProcW(hwnd, m, wp, lp);
    }
}

bool OoWindow::wheel(WPARAM wp, LPARAM lp)
{
    const POINT p = pointAt(hwnd, lp, true);
    const float s = scale();
    // (a wheel message's keys are its notch's alone: a pinch comes as one with Control, which nothing holds - macOS's, and
    // Windows' precision touchpads')
    const bool shiftWas = host.shiftHeld, controlWas = host.ctrlHeld, altWas = host.altHeld;
    holdingWith(LOWORD(wp));
    const float notches = GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
    const auto slot = slotInput.wheel(p.x / s, p.y / s, 0, notches);
    const bool used = slot ? *slot : host.wheel(p.x / s, p.y / s, notches);
    holding(shiftWas, controlWas, altWas);
    return used;
}

// (WM_MOUSEHWHEEL: a horizontal wheel or a swipe, + to the right; the keys as a notch's)
bool OoWindow::wheelAcross(WPARAM wp, LPARAM lp)
{
    const POINT p = pointAt(hwnd, lp, true);
    const float s = scale();
    const bool shiftWas = host.shiftHeld, controlWas = host.ctrlHeld, altWas = host.altHeld;
    holdingWith(LOWORD(wp));
    const float notches = GET_WHEEL_DELTA_WPARAM(wp) / (float)WHEEL_DELTA;
    const auto slot = slotInput.wheel(p.x / s, p.y / s, notches, 0);
    const bool used = slot ? *slot : host.wheelAcross(p.x / s, p.y / s, notches);
    holding(shiftWas, controlWas, altWas);
    return used;
}

void OoWindow::fromInput(const std::function<bool()>& call) { afterInput(intoHost(call)); }

namespace {
// (an input that ends a tooltip: a button pressed or let go, a key pressed, the wheel, the focus lost)
bool dismissesTooltip(UINT m)
{
    return m == WM_LBUTTONDOWN || m == WM_LBUTTONUP || m == WM_RBUTTONUP || m == WM_MBUTTONUP || m == WM_MOUSEWHEEL || m == WM_MOUSEHWHEEL || m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_CHAR ||
           m == WM_KILLFOCUS;
}
}

bool OoWindow::input(UINT m, WPARAM wp, LPARAM lp)
{
    if (!inputMessage(m, wp, lp)) return false;
    followTooltip(dismissesTooltip(m));
    return true;
}

bool OoWindow::inputMessage(UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_MOUSEWHEEL: fromInput([&] { return wheel(wp, lp); }); return true;
    case WM_MOUSEHWHEEL: fromInput([&] { return wheelAcross(wp, lp); }); return true;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
    case WM_MOUSELEAVE: fromInput([&] { return pointer(m, wp, lp); }); return true;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
    case WM_CHAR: fromInput([&] { return keyboard(m, wp); }); return true;
    case WM_KILLFOCUS:
        fromInput([&] {
            holding(false, false, false);   // (nothing held that the window could know of, as it lets its inputs go)
            slotInput.release();
            host.focusOut();
            return true;
        });
        return true;
    default: return false;
    }
}

// The window held to the size its root can be laid out at (its minSize): smaller, the core shrinks the whole root to
// fit, chrome and all, in a letterboxed window. Windows asks again as the window is resized; the Wayland and macOS
// stand-ins ask once, as it is made, so the first root's minimum holds for them.
void OoWindow::minimumSize(MINMAXINFO& limits) const
{
#if defined(_WIN32)
    // A headless window is never shown, so it is held to no screen: Windows would make it no larger than the display
    // (800 tall in a VM, say), and a layout asked for at 900 would come out at 800.
    if (!ready) limits.ptMaxTrackSize = { 16384, 16384 };
#endif
    const json& least = document.widget().value("minSize", json::array());
    if (least.size() != 2) return;
    const ooidget_app::ClientPixels client = ooidget_app::clientPixels(least[0].get<int>(), least[1].get<int>(), dpi());
    RECT r{ 0, 0, client.w, client.h };
#if defined(_WIN32)
    AdjustWindowRectExForDpi(&r, (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE), FALSE, 0, dpi());
    if (app->ownTitleBar > 0) r.top = 0;   // (no title bar above the client)
#endif
    limits.ptMinTrackSize = { r.right - r.left, r.bottom - r.top };
}

// the window made the active one, or left: left, nothing is held that it can know of - the keys' releases go elsewhere
// (a window may be left active no more with the keyboard's focus still its own)
LRESULT OoWindow::activation(WPARAM wp, LPARAM lp)
{
    active = LOWORD(wp) != WA_INACTIVE;
    if (!active && holding(false, false, false)) InvalidateRect(hwnd, nullptr, FALSE);
    if (app->ownTitleBar > 0) {   // (its buttons grey while it is not)
        refreshEnvironment();
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return DefWindowProcW(hwnd, WM_ACTIVATE, wp, lp);
}

namespace {
// (a WM_CLOSE for a layer surface the compositor has closed already: nothing is left to keep)
bool surfaceGone([[maybe_unused]] WPARAM wp)
{
#if defined(__linux__)
    return wp == win32ui::kCloseSurfaceGone;
#else
    return false;
#endif
}
}

LRESULT OoWindow::message(UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_GETMINMAXINFO: minimumSize(*reinterpret_cast<MINMAXINFO*>(lp)); return 0;
    case WM_PAINT: paint(); return 0;
    case WM_TIMER: timer(wp); return 0;
    case kPosted: app->runPosted(); return 0;
    case WM_CLOSE:
        if (surfaceGone(wp) || mayClose()) close();
        return 0;
    case WM_DESTROY: destroyed(); return 0;
    case WM_ACTIVATE: return activation(wp, lp);
    default: return input(m, wp, lp) ? 0 : frameMessage(m, wp, lp);
    }
}

void OoWindow::timer(UINT_PTR which)
{
    if (which == kAnimTimer) return stepAnimation();
    if (which != kTooltipTimer) return afterInput(true);
    KillTimer(hwnd, kTooltipTimer);
    tooltip.rested();
    if (tooltip.shown()) InvalidateRect(hwnd, nullptr, FALSE);
}

void OoWindow::destroyed()
{
    KillTimer(hwnd, kTooltipTimer);
    if (animation.on) KillTimer(hwnd, kAnimTimer);
    animation.on = false;
    if (timerMs) KillTimer(hwnd, kFrameTimer);
    timerMs = 0;
    app->closed(this);
    const auto close = onClose;
    void* const context = onCloseContext;
    // (the app lets go of its side now: nothing it gave may be called after this)
    onCommand = nullptr;
    onChange = nullptr;
    onFocus = nullptr;
    onEditKey = nullptr;
    host.editKeyHook = nullptr;
    onResize = nullptr;
    onRoot = nullptr;
    onSlots = nullptr;
    onSlotCommand = nullptr;
    slotInput.listen(nullptr, nullptr);
    onClose = nullptr;
    onCloseRequest = nullptr;
    if (close) close(context);
}

LRESULT CALLBACK OoWindow::proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_NCCREATE) {
        auto* window = static_cast<OoWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        window->hwnd = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
    }
    OoWindow* window = windowOf(w);
    try {
        if (m == WM_NCDESTROY) {   // (its last message: no other reaches it, and it is freed at the next sweep)
            SetWindowLongPtrW(w, GWLP_USERDATA, 0);
            if (window) window->app->bury(window);
            return DefWindowProcW(w, m, wp, lp);
        }
        return window ? window->message(m, wp, lp) : DefWindowProcW(w, m, wp, lp);
    } catch (const std::exception& e) {   // (nothing thrown while handling a message may cross into the window system)
        setError(e.what());
        return 0;
    }
}

// --- the app ---------------------------------------------------------------------------------------------------------

OoApp* OoApp::current = nullptr;

OoApp::OoApp(std::string appName, std::string font) : name(std::move(appName)), uiFont(std::move(font))
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = OoWindow::proc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClass;
    RegisterClassW(&wc);
    system = environment = systemEnvironment();
    current = this;
    // (a change of the desktop's settings, on the watch's thread: brought to the UI thread - none while no window is open,
    //  as post has nowhere to wake then)
    watch = std::make_unique<SettingsWatch>([this](const json& patch) { post([this, patch] { systemChanged(patch); }); });
}

void OoApp::addOverrides(const json& patch)
{
    overrides.merge_patch(patch);
    environment.merge_patch(patch);
}

json OoApp::composed() const
{
    json env = system;
    if (ownTitleBar > 0) env["windowFrame"] = kOwnFrame;
    env.merge_patch(overrides);
    return env;
}

void OoApp::useOwnFrame(float titleBar)
{
    if (!(titleBar > 0)) throw std::invalid_argument("an own frame's title bar has a height above 0");
    if (!windows.empty()) throw std::logic_error("an own frame is asked for before the first window is opened");
    ownTitleBar = titleBar;
    if (!overrides.contains("windowFrame")) environment["windowFrame"] = kOwnFrame;
    readFrameShape();
}

void OoApp::readFrameShape()
{
#if defined(__linux__)
    if (ownTitleBar > 0) frameShape = ooidget_app::frameShape(desktopFrame(system.value("desktop", std::string())));
#endif
}

void OoApp::systemChanged(const json& patch)
{
    system.merge_patch(patch);
    json env = composed();
    if (env == environment) return;
    environment = std::move(env);
    readFrameShape();   // (dark or light: the desktop's colours changed with it)
    for (OoWindow* window : windows) window->environmentChanged();
    if (onEnvironment) onEnvironment(onEnvironmentContext, environment.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
}

void OoApp::opened(OoWindow* window)
{
    std::lock_guard lock(postsLock);
    windows.push_back(window);
}

void OoApp::closed(OoWindow* window)
{
    bool last;
    {
        std::lock_guard lock(postsLock);
        const auto at = std::find(windows.begin(), windows.end(), window);
        const bool was = at != windows.end();   // (one that failed while being made never was)
        const bool woke = was && at == windows.begin();   // (post wakes the first window: its wake-up goes with it)
        if (was) windows.erase(at);
        last = was && windows.empty();
        // (work still waiting: woken through the next window, so its message is not lost with this one; with none
        //  left, oo_app_free runs it)
        if (woke && !last && posted.size()) PostMessageW(windows.front()->hwnd, kPosted, 0, 0);
    }
    window->hwnd = nullptr;
    if (last) PostQuitMessage(0);
}

void OoApp::quitAsked()
{
    // (held weakly: an answer may close windows, and one closed is not asked or closed again)
    std::vector<std::pair<OoWindow*, std::weak_ptr<int>>> asked;
    for (OoWindow* window : windows) asked.emplace_back(window, window->alive);
    const auto open = [](const auto& entry) { return !entry.second.expired() && entry.first->hwnd; };
    for (const auto& entry : asked)
        if (open(entry) && !entry.first->mayClose()) return;
    for (const auto& entry : asked)
        if (open(entry)) entry.first->close();   // (the last one's going ends the run loop)
}

void OoApp::bury(OoWindow* window) { graveyard.emplace_back(window); }

void OoApp::sweep() { graveyard.clear(); }

void OoApp::useModules(std::shared_ptr<ooidget_app::Modules> read)
{
    const std::lock_guard<std::mutex> hold(modulesLock);
    scripted = std::move(read);
}

std::shared_ptr<ooidget_app::Modules> OoApp::modules()
{
    const std::lock_guard<std::mutex> hold(modulesLock);
    return scripted;
}

bool OoApp::post(std::function<void()> work)
{
    std::lock_guard lock(postsLock);
    if (windows.empty()) return false;
    const HWND to = windows.front()->hwnd;
    return posted.post(std::move(work), [to] { return PostMessageW(to, kPosted, 0, 0) != FALSE; });
}

bool OoApp::anyShown()
{
    return std::any_of(windows.begin(), windows.end(), [](const OoWindow* w) { return w->ready; });
}

void OoApp::shutdown()
{
    closing_ = true;
    timers.shutdown();   // (before the posted work runs: no tick of a timer is called once the app is being freed)
}

void OoApp::runPosted()
{
    for (auto& work : posted.take()) work();
}

namespace {
void loadFontAlias(ooidget_ui::Canvas& canvas, const std::wstring& family, const std::string& path)
{
    if (!canvas.addFontFile(ooidget::render::wide(path), family)) throw std::runtime_error("cannot load font file: " + path);
}
}

void OoApp::prepare(ooidget_ui::Canvas& canvas) const
{
    for (const auto& file : fontFiles) canvas.addFontFile(file);
    for (const auto& [family, path] : fontAliases) loadFontAlias(canvas, family, path);
}

void OoApp::addFontFile(std::wstring path)
{
    if (std::find(fontFiles.begin(), fontFiles.end(), path) != fontFiles.end()) return;
    fontFiles.push_back(std::move(path));
    measuring.reset();   // (made again with the new face when next asked)
}

void OoApp::addFontFace(const std::string& family, const std::string& path)
{
    auto name = ooidget::render::wide(family);
    loadFontAlias(textCanvas(), name, path);
    // (the windows open already too: a face an app loads only when it is first chosen)
    for (OoWindow* window : windows) {
        if (!window->measures) continue;
        loadFontAlias(window->canvas, name, path);
        InvalidateRect(window->hwnd, nullptr, FALSE);
    }
    fontAliases.emplace_back(std::move(name), path);
}

ooidget_ui::Canvas& OoApp::textCanvas()
{
    if (!measuring) {
        auto canvas = std::make_unique<ooidget_ui::Canvas>();
        prepare(*canvas);   // (the faces first, as a snapshot's canvas has them)
        if (!canvas->initialiseText()) throw std::runtime_error("no canvas to measure text on");
        measuring = std::move(canvas);
    }
    return *measuring;
}

float ooidget_app::scriptMeasure(ooidget_ui::Canvas& c, const char* family, float size, const char* text, int weight)
{
    const FaceScope scope(c, family);
    // (the weight as CanvasMeasure's style sets a run's - put back however this ends)
    struct WeightScope {
        ooidget_ui::Canvas& canvas;
        ~WeightScope() { canvas.weight(0); }
    } weighted{ c };
    c.weight(weight);
    // (the core's own steps: render::wide gives UTF-16 units on every platform - wchar_t 16 or 32 bits wide - so a
    //  character outside the BMP is measured as its two surrogates everywhere, exactly as the component's script is)
    float width = 0;
    for (const wchar_t ch : ooidget::render::wide(text ? text : "")) width += c.ink(std::wstring_view(&ch, 1), size, false).advance;
    return width;
}

// ---- oo_window_animate (its clock: nowMs, above paint) ----------------------------------------------------------------------------------------------
namespace {
constexpr UINT kAnimMs = 2;   // (a tick: a fallback where frames are not asked for as they are painted - the paint steps it too)
}

// a value of the running animation, `from` to `to` at progress u: the ease of it
static double lerp(double from, double to, double e) { return from + (to - from) * e; }

void OoWindow::animate(const json& spec)
{
    if (!hwnd) throw std::invalid_argument("no window");
    Animation next;
    next.duration = std::max(1.0, spec.value("duration", 300.0));
    next.delay = std::max(0.0, spec.value("delay", 0.0));
    next.ease = ooidget_ui::motion::easing(spec.value("easing", std::string("ease-out")));
    const std::string order = spec.value("order", std::string("together"));
    next.order = order == "width-first" ? 1 : order == "height-first" ? 2 : 0;
    float w = 0, h = 0;
    const Rect now = area();
    w = now.w;
    h = now.h;
    // the values now are where a new animation starts for any end it is not given, or one still going has not reached
    next.from[0] = opacityNow;
    next.from[1] = w;
    next.from[2] = h;
    next.to[0] = opacityNow;
    next.to[1] = w;
    next.to[2] = h;
    const auto pair = [&](const char* name, int slot, bool& flag) {
        if (!spec.contains(name) || !spec[name].is_array() || spec[name].size() != 2) return;
        flag = true;
        next.from[slot] = spec[name][0].get<double>();
        next.to[slot] = spec[name][1].get<double>();
    };
    pair("opacity", 0, next.opacity);
    pair("width", 1, next.width);
    pair("height", 2, next.height);
    pair("smoke", 3, next.smoke);
    next.began = nowMs();
    next.on = true;
    // (a first value applied at once, so that a fade-in begins from clear and not from a frame of the window whole)
    animation = next;
    stepAnimation();
}

// a size's progress: both over the whole duration together; else the one that goes first over its half, the other over the second
static double sizeProgress(int order, double u, bool width)
{
    constexpr int kTogether = 0, kWidthFirst = 1;
    if (order == kTogether) return u;
    const bool first = (order == kWidthFirst) == width;
    return std::clamp(first ? u * 2 : u * 2 - 1, 0.0, 1.0);
}

void OoWindow::stepAnimation()
{
    if (!hwnd || !animation.on) return;
    Animation& a = animation;
    const double elapsed = nowMs() - a.began - a.delay;
    const double u = std::clamp(elapsed / a.duration, 0.0, 1.0);
    const double uw = sizeProgress(a.order, u, true), uh = sizeProgress(a.order, u, false);
    if (a.opacity) {
        opacityNow = lerp(a.from[0], a.to[0], a.ease(u));
#if defined(__linux__)
        win32ui::setOpacity(hwnd, opacityNow);
#endif
    }
#if defined(__linux__)
    if (a.smoke) win32ui::setSmoke(hwnd, lerp(a.from[3], a.to[3], a.ease(u)));
#endif
    if (a.width || a.height) {
        const double w = a.width ? lerp(a.from[1], a.to[1], a.ease(uw)) : a.from[1];
        const double h = a.height ? lerp(a.from[2], a.to[2], a.ease(uh)) : a.from[2];
        resizeTo((int)std::lround(w), (int)std::lround(h));
    }
    if (u >= 1) {
        a.on = false;
        KillTimer(hwnd, kAnimTimer);
    } else if (!animationTimer) {
        SetTimer(hwnd, kAnimTimer, kAnimMs, nullptr);
    }
    animationTimer = a.on;
}
