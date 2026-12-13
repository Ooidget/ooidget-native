// win32ui.h's windows on Linux (Wayland): Win32 windows and their message loop as xdg-shell toplevels and popups (or
// wlr-layer-shell surfaces, win32ui_wayland.h), the pointer and keyboard (xkbcommon) as Win32's messages, an input
// method's text (text-input-v3: the desktop's Emoji & Symbols) as typed characters, the clipboard and dropped files
// (wl_data_device); EDIT controls as data. kernel32 and the shell: win32ui_linux.cpp.
//
// Coordinates are as a per-monitor-DPI-aware Win32 program sees them: a window's client area in device pixels (surface
// units times its scale). Wayland gives a window no place on the screen: each keeps the one the program gave it (where
// it was made or moved to), and screen coordinates are those - its client area's origin there.
// Messages: input and posted ones in one queue, read by GetMessageW / PeekMessageW; WM_PAINT for an invalidated window
// and WM_TIMER for a timer due when nothing else waits (Windows' order); SendMessageW calls the procedure directly.
// A window's frames: each present() a shared-memory buffer (two or three in turn), only what changed damaged; the next
// WM_PAINT once the compositor has shown the last (its frame callback) - the display's pace, nothing drawn unseen. Frames
// drawn on the graphics card (d2dshim_gl.cpp) go through a wl_egl_window instead, EGL's swap committing them, paced alike.
#include "win32ui_linux.h"
#include "WheelDeltas.h"
#include "KeysymVk.h"
#include "PipeWriter.h"
#include "win32ui_appmenu.h"
#include "win32/win32ui_wayland.h"
#include "wayland/KwinShadow.h"
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon.h>
#include "xdg-shell-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "fractional-scale-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#include "cursor-shape-v1-client-protocol.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "kde-shadow-client-protocol.h"
#define namespace namespace_   // (an argument's name there, C's: a keyword in C++)
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "alpha-modifier-v1-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#if OOIDGET_UI_WINDOW_ICONS   // (wayland-protocols 1.37 and later: CMakeLists.txt)
#include "xdg-toplevel-icon-v1-client-protocol.h"
#endif
#undef namespace
#include "wayland/ShmBuffer.h"
#if OOIDGET_UI_GL
#include <wayland-egl.h>   // (the GPU path's frames: d2dshim_gl.cpp's EGL surface on the window's)
#endif
#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <poll.h>
#include <set>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <thread>
#include <unistd.h>
#include <utility>

using win32ui::fromUtf8;
using win32ui::Global;
using win32ui::utf8;

namespace {
// ---- the queue, the windows' registry -------------------------------------------------------------------------------
struct Window;
std::recursive_mutex gLock;   // (the queue: PostMessageW from any thread)
std::deque<MSG> gQueue;
std::map<std::wstring, WNDCLASSEXW> gClasses;
std::set<Window*> gWindows;
HWND gCapture = nullptr, gFocus = nullptr;
int gCursorShown = 0;
std::set<int> gKeysDown;   // (VK codes held, as key events told)
using Clock = std::chrono::steady_clock;
struct Timer {
    HWND h;
    UINT_PTR id;
    Clock::time_point next;
    Clock::duration every;
    bool due = false;
    TIMERPROC proc = nullptr;
};
std::vector<Timer> gTimers;
// the program's own fds (win32ui::watchFd): each a message posted when it can be read - not watched again until that
// message is dispatched (read then)
struct FdWatch {
    int fd;
    HWND h;
    UINT msg;
    bool posted = false;
};
std::vector<FdWatch> gFdWatches;
bool gQuit = false;
int gQuitCode = 0;
bool gUnaware = false;   // (DPI_AWARENESS_CONTEXT_UNAWARE: every scale 1)
const std::thread::id gMainThread = std::this_thread::get_id();   // (the program's first: its UI thread)
int gWake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);   // (another thread's PostMessageW: the loop woken)

DWORD now() { return (DWORD)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }
void wake()
{
    const uint64_t one = 1;
    if (write(gWake, &one, sizeof one) < 0) return;   // (full: woken already)
}

// ---- the display ----------------------------------------------------------------------------------------------------
struct Output {
    wl_output* output = nullptr;
    uint32_t name = 0;
    int scale = 1, w = 0, h = 0;   // (its current mode, pixels)
};
struct Display {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wl_seat* seat = nullptr;
    xdg_wm_base* wm = nullptr;
    zxdg_decoration_manager_v1* decorations = nullptr;
    org_kde_kwin_shadow_manager* shadows = nullptr;   // (KWin's: it draws the shadows given it)
    wp_fractional_scale_manager_v1* fractional = nullptr;
    wp_viewporter* viewporter = nullptr;
    wp_cursor_shape_manager_v1* cursorShapes = nullptr;
    zwlr_layer_shell_v1* layerShell = nullptr;
    xdg_activation_v1* activation = nullptr;
    wp_alpha_modifier_v1* alphaModifier = nullptr;   // (a surface drawn at a share of its opacity: the whole window fading)
#if OOIDGET_UI_WINDOW_ICONS
    xdg_toplevel_icon_manager_v1* icons = nullptr;   // (a toplevel's icon from its own pixels)
#endif
    wl_data_device_manager* dataManager = nullptr;
    zwp_pointer_constraints_v1* constraints = nullptr;
    zwp_relative_pointer_manager_v1* relative = nullptr;
    zwp_text_input_manager_v3* textInputs = nullptr;
    std::vector<std::unique_ptr<Output>> outputs;
    // the seat's
    wl_pointer* pointer = nullptr;
    wl_keyboard* keyboard = nullptr;
    wl_data_device* dataDevice = nullptr;
    wp_cursor_shape_device_v1* cursorShape = nullptr;
    zwp_relative_pointer_v1* relativePointer = nullptr;
    zwp_text_input_v3* textInput = nullptr;   // (the seat's: text an input method puts in)
    Window* textOver = nullptr;   // (the window it entered: the text's when no keyboard is - the seat's last one gone)
    std::string committed;   // (its text, until the input method says it is done)
    wl_cursor_theme* cursorTheme = nullptr;
    int cursorThemeScale = 0;
    wl_surface* cursorSurface = nullptr;
    xkb_context* xkb = nullptr;
    xkb_keymap* keymap = nullptr;
    xkb_state* state = nullptr;
    int32_t repeatRate = 25, repeatDelay = 600;
    uint32_t serial = 0, pointerSerial = 0, pressSerial = 0, keyboardSerial = 0;   // (the last input's - a key, a button - the pointer's entry's, its last press's)
    Window* pointerOver = nullptr;
    Window* keyboardOver = nullptr;
    double px = 0, py = 0;   // (where the pointer is on pointerOver, surface units)
    WPARAM buttons = 0;   // (MK_ bits held)
    std::string appId;
};
Display gWl;

int outputScale()   // (the largest of the outputs': a window's first guess at its own)
{
    int s = 1;
    for (auto& o : gWl.outputs) s = std::max(s, o->scale);
    return s;
}

// ---- windows ----------------------------------------------------------------------------------------------------------
struct Buffer {   // a frame's shared memory
    Window* owner = nullptr;
    wl_buffer* buffer = nullptr;
    uint32_t* px = nullptr;
    size_t bytes = 0;
    unsigned w = 0, h = 0;
    bool alpha = false;   // (ARGB8888: premultiplied, as the frames are; else XRGB8888)
    bool busy = false, stale = false;   // (with the compositor; of another size or kind, gone once released)
    ~Buffer()
    {
        if (buffer) wl_buffer_destroy(buffer);
        if (px) munmap(px, bytes);
    }
};
struct Window final : HWND__ {
    std::wstring cls, text;
    WNDPROC proc = nullptr;
    LONG_PTR userdata = 0;
    DWORD style = 0, exStyle = 0;
    HWND parent = nullptr;
    int id = 0;
    bool edit = false;   // (an EDIT: its text and selection, as data - no native field drawn)
    bool messageOnly = false;   // (HWND_MESSAGE's: its procedure, messages and timers - never shown)
    int selFrom = 0, selTo = 0;
    // its surface and role (made as it is shown, gone as it is hidden)
    wl_surface* surface = nullptr;
    xdg_surface* xdg = nullptr;
    xdg_toplevel* toplevel = nullptr;
    xdg_popup* popup = nullptr;
    zxdg_toplevel_decoration_v1* decoration = nullptr;
    zwlr_layer_surface_v1* layer = nullptr;
    wp_fractional_scale_v1* fractional = nullptr;
    wp_viewport* viewport = nullptr;
    wp_alpha_modifier_surface_v1* alpha = nullptr;
    double opacity = 1;   // (what setOpacity last asked: applied as the surface is made)
    float smokeAmount = 0;
    wl_callback* frame = nullptr;   // (the compositor showing the last frame: none painted till it has)
    zwp_locked_pointer_v1* locked = nullptr;
    std::optional<win32ui::Layer> layerAs;
    std::optional<std::vector<win32ui::InputRect>> inputRegion;   // (win32ui::setInputRegion's: a layer's)
    bool keyboardAtPress = false;   // (a layer taking the keyboard on demand, not yet asked for: at its first press)
    std::set<Output*> on;   // (the outputs it is on)
    double x = 100, y = 100;   // (where its client area is on the screen as the program sees it: pixels)
    double w = 1, h = 1;   // (its size: surface units)
    double normalW = 0, normalH = 0;   // (its size when last neither maximised, full screen nor tiled: what restoring gives back)
    int bufferScale = 1, scale120 = 0;   // (the compositor's preferred scale: whole, or fractional - 120ths)
    int minW = 0, minH = 0, boundsW = 0, boundsH = 0;   // (its smallest size; the compositor's bounds for it - surface units)
    bool configured = false, mapped = false, visible = false, dirty = true, maximized = false, fullscreen = false, activated = false, trackLeave = false, dblclks = false;
    bool wantMaximized = false, ncDefault = false;
    bool ownFrame = false, compositorFrame = false;   // (it draws its frame - translucent frames; the compositor draws one anyway)
    unsigned tiled = 0;   // (XDG_TOPLEVEL_STATE_TILED_*'s: 1 left, 2 right, 4 top, 8 bottom)
    win32ui::FrameInsets insets;
    bool reframed = false;   // (its insets, shape or state changed: the next frame committed with them, its pixels changed or not)
    win32ui::FrameShape shape;   // (win32ui::setFrameShape's)
    win32ui::SurfaceShadow shadow;   // (the one the compositor draws now)
    // a configure's state, applied as it is acknowledged
    double pendingW = 0, pendingH = 0;
    bool pendingMaximized = false, pendingFullscreen = false, pendingActivated = false;
    unsigned pendingTiled = 0;
    std::vector<std::unique_ptr<Buffer>> buffers;
    std::vector<uint32_t> shownPx;   // (the last frame presented: what the next changes)
    unsigned shownW = 0, shownH = 0;
    HFONT font = nullptr;
    HMENU menu = nullptr;   // (its menu bar, win32ui::setMenu's: on the desktop's global menu bar while it is active)
    std::string appId;   // (win32ui::setAppId's - its desktop entry's name; empty: the program's)
    const std::string& app() const { return appId.empty() ? gWl.appId : appId; }
    std::vector<uint32_t> icon;   // (win32ui::setIcon's, iconSide square; none: its desktop entry's)
    unsigned iconSide = 0;
    IDropTarget* drop = nullptr;
    HCURSOR cursor = nullptr;
    double lockX = 0, lockY = 0;   // (a locked pointer's place: whole pixels, as at() gave its press)
    double relX = 0, relY = 0;   // (its motion's fractions of a pixel, not posted yet: carried to the next)
    UINT lastDown = 0;   // (the last press: its message, time and place - a double click is a second one close by)
    DWORD lastDownAt = 0;
    double lastDownX = 0, lastDownY = 0;

    double scale() const { return gUnaware ? 1 : scale120 ? scale120 / 120.0 : bufferScale; }
    // HWND__: the canvas's swap chain on the window's surface
    unsigned pixelWidth() const override { return (unsigned)std::max(1L, std::lround(w * scale())); }
    unsigned pixelHeight() const override { return (unsigned)std::max(1L, std::lround(h * scale())); }
    float dpi() const override { return 96 * (float)scale(); }
    bool shown() const override { return visible && mapped; }
    // (its own frame, floating: the shape's corners and shadow are its)
    // (whether the compositor draws its frame. Full screen there is none to draw, but KWin answers a window that draws its
    //  own with server side then: its own it stays, its title bar and buttons with it)
    bool framedByCompositor() const { return compositorFrame && !(ownFrame && fullscreen); }
    bool shaped() const { return toplevel && ownFrame && !framedByCompositor() && !maximized && !fullscreen && !tiled; }
    float cornerRadius() const override { return shaped() ? shape.radius * (float)scale() : 0; }
    void askFrame();   // (the compositor's callback, with the surface's next commit)
    void reshape();   // (the next frame committed whole, its shape's corners and shadow as they are now)
    void reshapeForPending();   // (reshape, when the configure taken now changes what its shape depends on)
    void present(const uint32_t* px, unsigned bw, unsigned bh, size_t stride) override;
#if OOIDGET_UI_GL
    wl_egl_window* egl = nullptr;   // (the GPU path's: made as its frames first go there, gone with its surface)
    unsigned eglSerial = 0;
    void* waylandDisplay() const override { return gWl.display; }
    void* eglWindow(bool& alpha, unsigned& serial) override;
    float smoke() const override { return smokeAmount; }
    bool presenting(unsigned bw, unsigned bh, bool changed) override;
    void presentFailed() override;
#endif
    Buffer* freeBuffer(unsigned bw, unsigned bh);
    void placeBuffer(unsigned bw, unsigned bh);
    void placeFrame();
    void committing(unsigned bw, unsigned bh);
    void dropFrames();
    bool translucent() const { return ownFrame || layer || popup; }   // (its frames' alpha kept: an own frame's corners and shadow, a layer's)
};
Window* W(HWND h)
{
    auto* w = static_cast<Window*>(h);
    return w && gWindows.count(w) ? w : nullptr;
}
Window* windowOf(wl_surface* s)
{
    auto* w = s ? (Window*)wl_surface_get_user_data(s) : nullptr;
    return w && gWindows.count(w) ? w : nullptr;
}

void post(HWND h, UINT m, WPARAM w, LPARAM l)
{
    MSG msg;
    msg.hwnd = h;
    msg.message = m;
    msg.wParam = w;
    msg.lParam = l;
    msg.time = now();
    if (Window* o = gWl.pointerOver) msg.pt = { (LONG)(o->x + gWl.px * o->scale()), (LONG)(o->y + gWl.py * o->scale()) };
    std::lock_guard l2(gLock);
    gQueue.push_back(msg);
}
LRESULT send(HWND h, UINT m, WPARAM w, LPARAM l)
{
    Window* win = W(h);
    return win && win->proc ? win->proc(h, m, w, l) : DefWindowProcW(h, m, w, l);
}
// (as the compositor last told it - held as the keyboard came to a window too, with no key event here -, and none while no
// window of ours has the keyboard: it tells no changes then)
bool modifier(const char* name) { return gWl.keyboardOver && gWl.state && xkb_state_mod_name_is_active(gWl.state, name, XKB_STATE_MODS_EFFECTIVE) > 0; }
WPARAM mouseKeys()   // (a pointer message's MK_ bits)
{
    WPARAM k = gWl.buttons;
    if (modifier(XKB_MOD_NAME_SHIFT)) k |= MK_SHIFT;
    if (modifier(XKB_MOD_NAME_CTRL)) k |= MK_CONTROL;
    return k;
}
LPARAM at(Window* w)   // (the pointer in its client area, pixels)
{ return MAKELPARAM((int)std::floor(gWl.px * w->scale()), (int)std::floor(gWl.py * w->scale())); }
LPARAM screenAt(Window* w) { return MAKELPARAM((int)(w->x + std::floor(gWl.px * w->scale())), (int)(w->y + std::floor(gWl.py * w->scale()))); }
// its size or scale changed: WM_SIZE (pixels), a paint
void sized(Window* w)
{
    w->dirty = true;
    send(w, WM_SIZE, w->maximized ? SIZE_MAXIMIZED : SIZE_RESTORED, MAKELPARAM(w->pixelWidth(), w->pixelHeight()));
}
void rescaled(Window* w, int bufferScale, int scale120)
{
    if (w->bufferScale == bufferScale && w->scale120 == scale120) return;
    w->bufferScale = bufferScale;
    w->scale120 = scale120;
    RECT r;
    GetWindowRect(w, &r);
    send(w, WM_DPICHANGED, MAKEWPARAM((WORD)w->dpi(), (WORD)w->dpi()), (LPARAM)&r);
    sized(w);
}

// ---- frames ---------------------------------------------------------------------------------------------------------
const wl_buffer_listener kBuffer = { [](void* data, wl_buffer*) {
    auto* b = (Buffer*)data;
    b->busy = false;
    if (b->stale) std::erase_if(b->owner->buffers, [b](auto& x) { return x.get() == b; });
} };
Buffer* Window::freeBuffer(unsigned bw, unsigned bh)
{
    for (auto& b : buffers)
        if (b->w != bw || b->h != bh || b->alpha != translucent()) b->stale = true;
    std::erase_if(buffers, [](auto& b) { return b->stale && !b->busy; });
    for (auto& b : buffers)
        if (!b->busy && !b->stale) return b.get();
    auto b = std::make_unique<Buffer>();
    b->owner = this;
    b->w = bw;
    b->h = bh;
    b->alpha = translucent();
    b->bytes = (size_t)bw * bh * 4;
    const int fd = memfd_create("win32ui-frame", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)b->bytes) != 0) {
        if (fd >= 0) close(fd);
        return nullptr;
    }
    void* px = mmap(nullptr, b->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (px == MAP_FAILED) {
        close(fd);
        return nullptr;
    }
    b->px = (uint32_t*)px;
    wl_shm_pool* pool = wl_shm_create_pool(gWl.shm, fd, (int32_t)b->bytes);
    b->buffer = wl_shm_pool_create_buffer(pool, 0, (int32_t)bw, (int32_t)bh, (int32_t)bw * 4, b->alpha ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_buffer_add_listener(b->buffer, &kBuffer, b.get());
    buffers.push_back(std::move(b));
    return buffers.back().get();
}
// a buffer over the surface: its pixels at the window's scale - through the viewport (any scale, any buffer size: a
// frame a size behind while resizing stretched for that frame), else the buffer's own whole scale
void Window::placeBuffer(unsigned bw, unsigned bh)
{
    if (viewport) wp_viewport_set_destination(viewport, std::max(1, (int)std::lround(w)), std::max(1, (int)std::lround(h)));
    else {
        const int k = gUnaware ? 1 : bufferScale;
        wl_surface_set_buffer_scale(surface, bw % k || bh % k ? 1 : k);
    }
}
// an own frame's insets (pixels) as the compositor takes them (surface units): the visible frame its window geometry,
// the frame and its grip the input region - the shadow beyond passes the pointer through
void Window::placeFrame()
{
    if (!xdg || !toplevel || !ownFrame) return;
    const double s = scale();
    const win32ui::FrameInsets& f = insets;
    const int l = (int)std::lround(f.left / s), t = (int)std::lround(f.top / s), r = (int)std::lround(f.right / s), b = (int)std::lround(f.bottom / s), g = (int)std::lround(f.grip / s);
    const int sw = (int)std::lround(w), sh = (int)std::lround(h);
    xdg_surface_set_window_geometry(xdg, l, t, std::max(1, sw - l - r), std::max(1, sh - t - b));
    if (!l && !t && !r && !b) {
        wl_surface_set_input_region(surface, nullptr);   // (none: all of it)
        return;
    }
    wl_region* in = wl_compositor_create_region(gWl.compositor);
    wl_region_add(in, std::max(0, l - g), std::max(0, t - g), std::min(sw, sw - r + g) - std::max(0, l - g), std::min(sh, sh - b + g) - std::max(0, t - g));
    wl_surface_set_input_region(surface, in);
    wl_region_destroy(in);
}
const wl_callback_listener kFrame = { [](void* data, wl_callback* c, uint32_t) {
    auto* w = (Window*)data;
    wl_callback_destroy(c);
    if (gWindows.count(w) && w->frame == c) w->frame = nullptr;
} };
void Window::present(const uint32_t* px, unsigned bw, unsigned bh, size_t stride)
{
    if (!surface || !configured || !visible || !bw || !bh) return;
    // what changed since the frame before: the rows from the first changed to the last, the columns likewise
    const bool same = shownW == bw && shownH == bh;
    unsigned top = bh, bottom = 0, left = bw, right = 0;
    for (unsigned y = 0; y < bh; ++y) {
        const uint32_t* row = (const uint32_t*)((const BYTE*)px + y * stride);
        const uint32_t* was = same ? &shownPx[(size_t)y * bw] : nullptr;
        if (was && std::memcmp(row, was, (size_t)bw * 4) == 0) continue;
        top = std::min(top, y);
        bottom = y + 1;
        unsigned l = 0, r = bw;
        if (was) {
            while (l < bw && row[l] == was[l]) ++l;
            while (r > l && row[r - 1] == was[r - 1]) --r;
        }
        left = std::min(left, l);
        right = std::max(right, r);
    }
    if (same && mapped && top >= bottom && !reframed) return;   // (nothing new: no frame - the next paint not held for one)
    reframed = false;
    Buffer* b = freeBuffer(bw, bh);
    if (!b) return;
    shownPx.resize((size_t)bw * bh);
    for (unsigned y = 0; y < bh; ++y) {
        const auto* row = (const uint32_t*)((const BYTE*)px + y * stride);
        std::memcpy(&b->px[(size_t)y * bw], row, (size_t)bw * 4);
        std::memcpy(&shownPx[(size_t)y * bw], row, (size_t)bw * 4);
    }
    win32ui::cutCorners(b->px, bw, bh, cornerRadius());
    shownW = bw;
    shownH = bh;
    wl_surface_attach(surface, b->buffer, 0, 0);
    b->busy = true;
    if (same && mapped) wl_surface_damage_buffer(surface, (int32_t)left, (int32_t)top, (int32_t)(right - left), (int32_t)(bottom - top));
    else wl_surface_damage_buffer(surface, 0, 0, INT32_MAX, INT32_MAX);
    committing(bw, bh);
    wl_surface_commit(surface);
}
// the surface's state for a frame of bw x bh about to be committed: its buffer's place, its frame's, the compositor's
// callback once it shows it (the next paint's pace)
void Window::reshape()
{
    reframed = dirty = true;
    shownW = shownH = 0;   // (all of it damaged: its corners may differ with no pixel drawn differently)
}
void Window::reshapeForPending()
{
    if (ownFrame && (pendingMaximized != maximized || pendingFullscreen != fullscreen || pendingTiled != tiled || pendingActivated != activated)) reshape();
}
void Window::askFrame()
{
    if (frame) wl_callback_destroy(frame);
    frame = wl_surface_frame(surface);
    wl_callback_add_listener(frame, &kFrame, this);
}
void Window::committing(unsigned bw, unsigned bh)
{
    placeBuffer(bw, bh);
    placeFrame();
    shadow.show(gWl.shadows, gWl.shm, surface, shaped() ? (activated ? shape.active : shape.inactive) : nullptr);
    askFrame();
    mapped = true;
}
// its frames' buffers gone, before its surface: the shared-memory ones, and the GPU path's wl_egl_window (EGL's surface on
// it told it is gone - a new one made as it is shown again)
void Window::dropFrames()
{
    buffers.clear();
#if OOIDGET_UI_GL
    if (egl) wl_egl_window_destroy(egl);
    egl = nullptr;
#endif
}
#if OOIDGET_UI_GL
// The GPU path's frames (d2dshim_gl.cpp): drawn into a wl_egl_window on the surface and committed by EGL's swap (its
// damage EGL's too) - paced as present()'s are, by the frame callback set here before each
void* Window::eglWindow(bool& alpha, unsigned& serial)
{
    alpha = translucent();
    if (surface && !egl) {
        egl = wl_egl_window_create(surface, (int)pixelWidth(), (int)pixelHeight());
        ++eglSerial;
    }
    serial = eglSerial;
    return egl;
}
bool Window::presenting(unsigned bw, unsigned bh, bool changed)
{
    if (!surface || !egl || !configured || !visible || !bw || !bh) return false;
    if (mapped && !changed && !reframed) return false;   // (nothing new: no frame - the next paint not held for one)
    reframed = false;
    wl_egl_window_resize(egl, (int)bw, (int)bh, 0, 0);
    committing(bw, bh);
    return true;
}
// A failed swap commits nothing, so the frame callback committing() asked for would never come, and no window with one
// pending is painted: committed alone it comes, and the whole frame is drawn again then.
void Window::presentFailed()
{
    reshape();
    wl_surface_commit(surface);
}
#endif
// a window shown before it painted anything: its class's background, so it maps (as Windows shows an unpainted one)
void fillUnpainted(Window* w)
{
    if (!w->configured || w->mapped || !w->visible) return;
    auto it = gClasses.find(w->cls);
    const COLORREF c = it != gClasses.end() && it->second.hbrBackground ? it->second.hbrBackground->colour : 0;
    std::vector<uint32_t> px((size_t)w->pixelWidth() * w->pixelHeight(), 0xff000000u | (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c));
    w->present(px.data(), w->pixelWidth(), w->pixelHeight(), (size_t)w->pixelWidth() * 4);
}

// ---- cursors ----------------------------------------------------------------------------------------------------------
// HCURSOR: a cursor-shape-v1 shape; drawn from the cursor theme when the compositor has no shapes
struct Shape {
    uintptr_t id;   // (IDC_*)
    wp_cursor_shape_device_v1_shape shape;
    const char* name;   // (the theme's)
};
const Shape kShapes[] = { { 32512, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT, "default" },
                          { 32513, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT, "text" },
                          { 32514, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_WAIT, "wait" },
                          { 32515, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR, "crosshair" },
                          { 32642, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE, "nwse-resize" },
                          { 32643, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE, "nesw-resize" },
                          { 32644, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE, "ew-resize" },
                          { 32645, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE, "ns-resize" },
                          { 32646, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_MOVE, "move" },
                          { 32648, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NOT_ALLOWED, "not-allowed" },
                          { 32649, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER, "pointer" } };
HCURSOR gCursor = (HCURSOR)&kShapes[0];
void applyCursor()   // (the current one on the pointer, where it is over one of ours)
{
    Window* w = gWl.pointerOver;
    if (!w || !gWl.pointer) return;
    if (gCursorShown < 0 || w->locked) {
        wl_pointer_set_cursor(gWl.pointer, gWl.pointerSerial, nullptr, 0, 0);
        return;
    }
    const auto* s = (const Shape*)gCursor;
    if (gWl.cursorShape) {
        wp_cursor_shape_device_v1_set_shape(gWl.cursorShape, gWl.pointerSerial, s->shape);
        return;
    }
    const int k = std::max(1, (int)std::ceil(w->scale()));
    if (gWl.cursorThemeScale != k) {
        if (gWl.cursorTheme) wl_cursor_theme_destroy(gWl.cursorTheme);
        const char* size = std::getenv("XCURSOR_SIZE");
        gWl.cursorTheme = wl_cursor_theme_load(std::getenv("XCURSOR_THEME"), (size ? std::atoi(size) : 24) * k, gWl.shm);
        gWl.cursorThemeScale = k;
    }
    wl_cursor* c = gWl.cursorTheme ? wl_cursor_theme_get_cursor(gWl.cursorTheme, s->name) : nullptr;
    if (!c && gWl.cursorTheme) c = wl_cursor_theme_get_cursor(gWl.cursorTheme, "left_ptr");
    if (!c || !c->image_count) return;
    wl_cursor_image* img = c->images[0];
    if (!gWl.cursorSurface) gWl.cursorSurface = wl_compositor_create_surface(gWl.compositor);
    wl_surface_attach(gWl.cursorSurface, wl_cursor_image_get_buffer(img), 0, 0);
    wl_surface_set_buffer_scale(gWl.cursorSurface, k);
    wl_surface_damage_buffer(gWl.cursorSurface, 0, 0, (int32_t)img->width, (int32_t)img->height);
    wl_surface_commit(gWl.cursorSurface);
    wl_pointer_set_cursor(gWl.pointer, gWl.pointerSerial, gWl.cursorSurface, (int32_t)img->hotspot_x / k, (int32_t)img->hotspot_y / k);
}
void cursorUpdate(Window* w)
{
    if (!send(w, WM_SETCURSOR, (WPARAM)(HWND)w, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE))) SetCursor(LoadCursor(nullptr, IDC_ARROW));
}

// ---- keys -------------------------------------------------------------------------------------------------------------
int vkOf(xkb_keycode_t key)   // (by the key's unshifted symbol, as Windows' virtual keys name keys)
{
    const xkb_keysym_t* syms = nullptr;
    const xkb_layout_index_t layout = xkb_state_key_get_layout(gWl.state, key);
    const xkb_keysym_t s = xkb_keymap_key_get_syms_by_level(gWl.keymap, key, layout == XKB_LAYOUT_INVALID ? 0 : layout, 0, &syms) > 0 ? syms[0] : xkb_state_key_get_one_sym(gWl.state, key);
    return win32ui::vkOfKeysym(s);
}
void keyEvent(Window* w, xkb_keycode_t key, bool down, bool repeat)
{
    if (!gWl.state) return;
    const int vk = vkOf(key);
    if (vk && down) gKeysDown.insert(vk);
    else if (vk) gKeysDown.erase(vk);
    const bool ctrl = modifier(XKB_MOD_NAME_CTRL), alt = modifier(XKB_MOD_NAME_ALT) && !ctrl, command = modifier(XKB_MOD_NAME_LOGO);
    const LPARAM l = 1 | ((LPARAM)(key - 8) << 16) | (down ? 0 : (3LL << 30)) | (repeat ? (1LL << 30) : 0);
    if (vk) post(w, down ? (alt || vk == VK_F10 ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt ? WM_SYSKEYUP : WM_KEYUP), (WPARAM)vk, l);
    if (!down) return;
    // the characters (TranslateMessage's WM_CHAR): typed text, Return / Backspace / Escape / Tab and Ctrl+letter (its
    // control character: Ctrl+V 22 - what a text field pastes on) as Windows gives them
    if (ctrl) {
        if (vk >= 'A' && vk <= 'Z') post(w, WM_CHAR, (WPARAM)(vk - 'A' + 1), l);
    } else if (command) {
        // (Super - the Command key - held: a shortcut, nothing typed)
    } else if (vk == VK_RETURN) post(w, WM_CHAR, L'\r', l);
    else if (vk == VK_BACK) post(w, WM_CHAR, L'\b', l);
    else if (vk == VK_ESCAPE) post(w, WM_CHAR, 0x1b, l);
    else if (vk == VK_TAB) post(w, WM_CHAR, L'\t', l);
    else if (const uint32_t c = xkb_state_key_get_utf32(gWl.state, key); c >= 0x20 && c != 0x7f) post(w, alt ? WM_SYSCHAR : WM_CHAR, (WPARAM)c, l);
}
// a held key's repeats (the compositor's rate and delay)
xkb_keycode_t gRepeatKey = 0;
Clock::time_point gRepeatAt;
Window* keyTarget()   // (the focused window - an EDIT of the keyboard's window, or that one - else the keyboard's)
{
    Window* f = W(gFocus);
    return f && (f == gWl.keyboardOver || (f->edit && f->parent == gWl.keyboardOver)) ? f : gWl.keyboardOver;
}

// ---- the clipboard and dropped files (wl_data_device) -----------------------------------------------------------------
struct Offer {   // (an offer made us: its types; a drag's, the actions its source allows)
    std::set<std::string> types;
    uint32_t actions = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
};
std::map<wl_data_offer*, Offer> gOffers;
wl_data_offer* gSelection = nullptr;   // (the clipboard's, another program's)
const char* const kTextTypes[] = { "text/plain;charset=utf-8", "UTF8_STRING", "text/plain" };
const char *const kUriList = "text/uri-list", *const kGnomeFiles = "x-special/gnome-copied-files";   // (files: GNOME's and KDE's file managers' "copy" or "cut" line first)
using Payload = std::map<std::string, std::string>;   // (one of our sources' bytes, by type: written to whoever asks)
// the clipboard as the program puts it - Win32's way: EmptyClipboard, a SetClipboardData a format, all of them offered
// as one source when CloseClipboard comes - its text, its files, whether they were cut (Explorer's "Preferred DropEffect")
struct Clip {
    std::optional<std::wstring> text;
    std::optional<std::vector<std::wstring>> files;
    DWORD effect = DROPEFFECT_COPY;
};
Clip gClip, gPending;   // (ours, offered while gSource holds the clipboard; the one being put)
bool gPutting = false;
wl_data_source* gSource = nullptr;
Payload gClipPayload;
HGLOBAL gClipboardText = nullptr, gClipboardEffect = nullptr;   // (the last GetClipboardData's: the clipboard's own, as Windows')
HDROP gClipboardFiles = nullptr;
constexpr UINT kDropEffectFormat = 0xC001;   // (RegisterClipboardFormatW(L"Preferred DropEffect")'s)
void dropOffer(wl_data_offer* o)
{
    if (!o) return;
    gOffers.erase(o);
    wl_data_offer_destroy(o);
}
// an offer's bytes of one type (another program writes them into a pipe: read until it closes, a second at most)
std::string received(wl_data_offer* offer, const char* type)
{
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return {};
    wl_data_offer_receive(offer, type, fds[1]);
    close(fds[1]);
    wl_display_flush(gWl.display);
    std::string out;
    char b[4096];
    pollfd p{ fds[0], POLLIN, 0 };
    const auto until = Clock::now() + std::chrono::seconds(1);
    while (Clock::now() < until && poll(&p, 1, 100) >= 0) {
        if (!(p.revents & (POLLIN | POLLHUP))) continue;
        const ssize_t n = read(fds[0], b, sizeof b);
        if (n <= 0) break;
        out.append(b, (size_t)n);
    }
    close(fds[0]);
    return out;
}
std::vector<std::wstring> filesOf(const std::string& uriList)   // (text/uri-list: its file:// lines, as paths)
{
    std::vector<std::wstring> files;
    std::string line;
    for (size_t i = 0; i <= uriList.size(); ++i) {
        if (i < uriList.size() && uriList[i] != '\n') {
            if (uriList[i] != '\r') line += uriList[i];
            continue;
        }
        if (line.rfind("file://", 0) == 0) {
            const size_t slash = line.find('/', 7);   // (after the host, if any)
            std::string path;
            for (size_t k = slash; k != std::string::npos && k < line.size(); ++k)
                if (line[k] == '%' && k + 2 < line.size()) {
                    path += (char)std::strtol(line.substr(k + 1, 2).c_str(), nullptr, 16);
                    k += 2;
                } else path += line[k];
            if (!path.empty()) files.push_back(fromUtf8(path));
        }
        line.clear();
    }
    return files;
}
std::string uriOf(const std::wstring& path)   // (a file:// URI: its bytes but the unreserved ones and '/' percent-encoded)
{
    std::string u = "file://";
    for (const unsigned char c : utf8(path)) {
        if (std::isalnum(c) || std::strchr("-._~/", c)) u += (char)c;
        else {
            char e[4];
            std::snprintf(e, sizeof e, "%%%02X", c);
            u += e;
        }
    }
    return u;
}
// a clipboard's or a drag's bytes, by type: text as itself; files as a text/uri-list (CRLF, RFC 2483), as GNOME's
// clipboard list (cut or copy first) and, with no text of their own, as their paths a line each
Payload payloadOf(const Clip& c)
{
    Payload p;
    std::string text = c.text ? utf8(*c.text) : std::string();
    if (c.files) {
        std::string uris, gnome = c.effect & DROPEFFECT_MOVE ? "cut" : "copy", paths;
        for (const auto& f : *c.files) {
            uris += uriOf(f) + "\r\n";
            gnome += "\n" + uriOf(f);
            paths += (paths.empty() ? "" : "\n") + utf8(f);
        }
        p[kUriList] = uris;
        p[kGnomeFiles] = gnome;
        if (!c.text) text = paths;
    }
    if (c.text || c.files)
        for (const char* t : kTextTypes) p[t] = text;
    return p;
}
const wl_data_source_listener* sourceListener(bool drag);
wl_data_source* sourceOf(Payload& p, bool drag)   // (a source of these bytes; a drag's tells its window how it went)
{
    wl_data_source* s = wl_data_device_manager_create_data_source(gWl.dataManager);
    wl_data_source_add_listener(s, sourceListener(drag), &p);
    for (const auto& [type, bytes] : p) wl_data_source_offer(s, type.c_str());
    return s;
}
struct FilesObject final : IDataObject {   // the dragged files, as CF_HDROP
    std::vector<std::wstring> files;
    HRESULT QueryGetData(FORMATETC* f) override { return f && f->cfFormat == CF_HDROP && !files.empty() ? S_OK : E_FAIL; }
    HRESULT GetData(FORMATETC* f, STGMEDIUM* m) override
    {
        if (QueryGetData(f) != S_OK) return E_FAIL;
        auto* d = new HDROP__;
        d->files = files;
        m->tymed = TYMED_HGLOBAL;
        m->hGlobal = (HGLOBAL)d;
        m->pUnkForRelease = nullptr;
        return S_OK;
    }
};
// a drag over one of ours: its offer, where, the window that takes it, the action agreed (the compositor's choice)
struct Drag {
    wl_data_offer* offer = nullptr;
    Window* over = nullptr;
    uint32_t serial = 0;
    double x = 0, y = 0;
    uint32_t action = 0;
} gDrag;
DWORD gDropEffect = DROPEFFECT_NONE;   // (the drop being delivered's: win32ui::dropEffect)
// DragEnter's / DragOver's answer to the compositor: the files taken or not, copied or moved - moved where its source
// allows it (Files' drags do, but with Ctrl), copied else
void dragged(DWORD effect)
{
    const bool takes = (effect & (DROPEFFECT_COPY | DROPEFFECT_MOVE)) != 0;
    wl_data_offer_accept(gDrag.offer, gDrag.serial, takes ? kUriList : nullptr);
    if (wl_data_offer_get_version(gDrag.offer) < 3) return;
    const uint32_t copy = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY, move = WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE;
    const uint32_t can = takes ? copy | (gOffers[gDrag.offer].actions & move) : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    wl_data_offer_set_actions(gDrag.offer, can, can & move ? move : can);
}
POINTL dragPoint() { return { (LONG)(gDrag.over->x + gDrag.x * gDrag.over->scale()), (LONG)(gDrag.over->y + gDrag.y * gDrag.over->scale()) }; }
IDataObject* dragData()
{
    auto* d = new FilesObject;
    d->files = filesOf(received(gDrag.offer, "text/uri-list"));
    return d;
}
const wl_data_offer_listener kOffer = {
    [](void*, wl_data_offer* o, const char* type) { gOffers[o].types.insert(type); },
    [](void*, wl_data_offer* o, uint32_t actions) { gOffers[o].actions = actions; },   // source_actions
    [](void*, wl_data_offer* o, uint32_t action) {   // action: the one agreed
        if (o == gDrag.offer) gDrag.action = action;
    },
};
const wl_data_device_listener kDataDevice = {
    [](void*, wl_data_device*, wl_data_offer* o) {   // (a new offer: its types follow)
        gOffers[o];
        wl_data_offer_add_listener(o, &kOffer, nullptr);
    },
    [](void*, wl_data_device*, uint32_t serial, wl_surface* s, wl_fixed_t x, wl_fixed_t y, wl_data_offer* o) {   // enter
        gDrag = { o, windowOf(s), serial, wl_fixed_to_double(x), wl_fixed_to_double(y) };
        if (!o || !gDrag.over || !gDrag.over->drop || !gOffers[o].types.count(kUriList)) {
            if (o) wl_data_offer_accept(o, serial, nullptr);
            gDrag.over = nullptr;
            return;
        }
        DWORD effect = DROPEFFECT_COPY;
        IDataObject* d = dragData();
        gDrag.over->drop->DragEnter(d, (DWORD)mouseKeys(), dragPoint(), &effect);
        d->Release();
        dragged(effect);
    },
    [](void*, wl_data_device*) {   // leave
        if (gDrag.over && gDrag.over->drop) gDrag.over->drop->DragLeave();
        if (gDrag.offer && gDrag.offer != gSelection) dropOffer(gDrag.offer);
        gDrag = {};
    },
    [](void*, wl_data_device*, uint32_t, wl_fixed_t x, wl_fixed_t y) {   // motion
        if (!gDrag.over || !W(gDrag.over) || !gDrag.over->drop) return;
        gDrag.x = wl_fixed_to_double(x);
        gDrag.y = wl_fixed_to_double(y);
        DWORD effect = DROPEFFECT_COPY;
        gDrag.over->drop->DragOver((DWORD)mouseKeys(), dragPoint(), &effect);
        dragged(effect);
    },
    [](void*, wl_data_device*) {   // drop
        if (!gDrag.over || !W(gDrag.over) || !gDrag.over->drop) return;
        gDropEffect = gDrag.action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE ? DROPEFFECT_MOVE : DROPEFFECT_COPY;   // (the target moves them: its source leaves them be)
        DWORD effect = gDropEffect;
        IDataObject* d = dragData();
        gDrag.over->drop->Drop(d, (DWORD)mouseKeys(), dragPoint(), &effect);
        d->Release();
        gDropEffect = DROPEFFECT_NONE;
        if (wl_data_offer_get_version(gDrag.offer) >= 3) wl_data_offer_finish(gDrag.offer);
        gDrag.over = nullptr;   // (the offer goes with the leave that follows)
    },
    [](void*, wl_data_device*, wl_data_offer* o) {   // selection: the clipboard's offer now (null: empty)
        if (gSelection && gSelection != gDrag.offer) dropOffer(gSelection);
        gSelection = o;
    },
};
// (another program reading one of our sources: its bytes of that type, written on a thread of their own - PipeWriter.h -
// so a slow reader never blocks this dispatch, and the window's messages with it. No thread for it: the fd closed, the
// reader given nothing and stderr told - writeDetached's; Wayland's request has no answer to give back.)
void sent(void* data, wl_data_source*, const char* type, int32_t fd)
{
    const auto& p = *(const Payload*)data;
    const auto it = p.find(type);
    (void)win32ui::pipes::writeDetached(fd, it != p.end() ? it->second : std::string());
}
const wl_data_source_listener kSource = {
    [](void*, wl_data_source*, const char*) {},
    sent,
    [](void*, wl_data_source* s) {   // cancelled: another's on the clipboard now
        wl_data_source_destroy(s);
        if (gSource == s) gSource = nullptr;
    },
    [](void*, wl_data_source*) {},
    [](void*, wl_data_source*) {},
    [](void*, wl_data_source*, uint32_t) {},
};
// our drag (win32ui::startDrag): its source, its bytes, its window, the action the compositor last chose; ended -
// dropped and finished, or cancelled - its window told how (WM_DRAGDONE)
struct DragOut {
    wl_data_source* source = nullptr;
    Payload payload;
    HWND from = nullptr;
    uint32_t action = 0;
} gDragOut;
void dragEnded(DWORD effect)
{
    if (W(gDragOut.from)) post(gDragOut.from, win32ui::WM_DRAGDONE, effect, 0);
    wl_data_source_destroy(gDragOut.source);
    gDragOut.source = nullptr;
    gDragOut.from = nullptr;
}
const wl_data_source_listener kDragSource = {
    [](void*, wl_data_source*, const char*) {},
    sent,
    [](void*, wl_data_source*) { dragEnded(DROPEFFECT_NONE); },   // cancelled: dropped where none took it, or let go of
    [](void*, wl_data_source*) {},   // (dnd_drop_performed: finished follows)
    [](void*, wl_data_source*) { dragEnded(gDragOut.action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE ? DROPEFFECT_MOVE : DROPEFFECT_COPY); },   // dnd_finished
    [](void*, wl_data_source*, uint32_t action) { gDragOut.action = action; },
};
const wl_data_source_listener* sourceListener(bool drag) { return drag ? &kDragSource : &kSource; }

// ---- the pointer ------------------------------------------------------------------------------------------------------
// the frame's parts its press is in (the app's own: WM_NCHITTEST) - a caption moves it, an edge resizes it
bool frameHit(Window* w)
{
    if (!w->toplevel || (w->exStyle & WS_EX_NOACTIVATE)) return false;
    const LRESULT hit = send(w, WM_NCHITTEST, 0, screenAt(w));
    if (hit == HTCAPTION) {
        const bool twice = w->lastDown == WM_NCLBUTTONDOWN && now() - w->lastDownAt <= GetDoubleClickTime();
        w->lastDown = twice ? 0 : WM_NCLBUTTONDOWN;
        w->lastDownAt = now();
        if (twice) ShowWindow(w, IsZoomed(w) ? SW_RESTORE : SW_MAXIMIZE);
        else xdg_toplevel_move(w->toplevel, gWl.seat, gWl.serial);
        return true;
    }
    static const std::pair<LRESULT, xdg_toplevel_resize_edge> edges[] = {
        { HTLEFT, XDG_TOPLEVEL_RESIZE_EDGE_LEFT },
        { HTRIGHT, XDG_TOPLEVEL_RESIZE_EDGE_RIGHT },
        { HTTOP, XDG_TOPLEVEL_RESIZE_EDGE_TOP },
        { HTBOTTOM, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM },
        { HTTOPLEFT, XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT },
        { HTTOPRIGHT, XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT },
        { HTBOTTOMLEFT, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT },
        { HTBOTTOMRIGHT, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT },
    };
    for (auto [h, edge] : edges)
        if (hit == h && !w->maximized) {
            xdg_toplevel_resize(w->toplevel, gWl.seat, gWl.serial, edge);
            return true;
        }
    return false;
}
void button(Window* w, uint32_t b, bool down)
{
    const WPARAM bit = b == BTN_LEFT ? MK_LBUTTON : b == BTN_RIGHT ? MK_RBUTTON : b == BTN_MIDDLE ? MK_MBUTTON : 0;
    if (!bit) return;
    if (down) gWl.buttons |= bit;
    else gWl.buttons &= ~bit;
    const UINT downMsg = bit == MK_LBUTTON ? WM_LBUTTONDOWN : bit == MK_RBUTTON ? WM_RBUTTONDOWN : WM_MBUTTONDOWN;
    if (!down) {
        post(w, downMsg + 1, mouseKeys(), at(w));   // (WM_?BUTTONUP: the message after its down)
        return;
    }
    if (bit == MK_LBUTTON && frameHit(w)) {
        gWl.buttons &= ~bit;   // (the compositor's move or resize has it now: no release comes)
        return;
    }
    // (a right click on the app's own caption: the compositor's window menu - only where the app draws the window's frame;
    // where the compositor draws it, its title bar has the menu and the app's header keeps its right click)
    if (bit == MK_RBUTTON && w->toplevel && !w->framedByCompositor() && send(w, WM_NCHITTEST, 0, screenAt(w)) == HTCAPTION) {
        gWl.buttons &= ~bit;
        xdg_toplevel_show_window_menu(w->toplevel, gWl.seat, gWl.serial, (int32_t)gWl.px, (int32_t)gWl.py);
        return;
    }
    gFocus = w;
    if (w->layer && w->keyboardAtPress) {
        w->keyboardAtPress = false;
        zwlr_layer_surface_v1_set_keyboard_interactivity(w->layer, 2);
        wl_surface_commit(w->surface);
    }
    // (a double click: a second press of the same button soon, close by - its class asking for them)
    const double px = gWl.px * w->scale(), py = gWl.py * w->scale(), slop = GetSystemMetrics(SM_CXDRAG);
    const bool twice = w->lastDown == downMsg && now() - w->lastDownAt <= GetDoubleClickTime() && std::abs(px - w->lastDownX) <= slop && std::abs(py - w->lastDownY) <= slop;
    w->lastDown = twice ? 0 : downMsg;
    w->lastDownAt = now();
    w->lastDownX = px;
    w->lastDownY = py;
    post(w, twice && w->dblclks ? downMsg + 2 : downMsg, mouseKeys(), at(w));   // (WM_?BUTTONDBLCLK: two after its down)
}
// the pointer frame's scroll as wheel messages (WheelDeltas.h): up and down WM_MOUSEWHEEL (+: up), left and right
// WM_MOUSEHWHEEL (+: to the right); a touchpad's scroll ended, WM_OOIDGET_SCROLLEND after its last (wParam: the axis)
win32ui::WheelDeltas gScroll[2];
void scrolled()
{
    Window* w = gWl.pointerOver;
    for (int a = 0; a < 2; ++a) {
        const bool vertical = a == WL_POINTER_AXIS_VERTICAL_SCROLL;
        const win32ui::WheelDeltas::Step s = gScroll[a].frame(vertical);
        if (!w) continue;
        if (s.delta) post(w, vertical ? WM_MOUSEWHEEL : WM_MOUSEHWHEEL, MAKEWPARAM(mouseKeys(), (WORD)(short)s.delta), screenAt(w));
        if (s.ended) post(w, WM_OOIDGET_SCROLLEND, vertical ? 0 : 1, screenAt(w));
    }
}
const wl_pointer_listener kPointer = {
    [](void*, wl_pointer*, uint32_t serial, wl_surface* s, wl_fixed_t x, wl_fixed_t y) {   // enter
        gWl.pointerSerial = serial;
        gWl.pointerOver = windowOf(s);
        gWl.px = wl_fixed_to_double(x);
        gWl.py = wl_fixed_to_double(y);
        if (Window* w = gWl.pointerOver) {
            cursorUpdate(w);
            applyCursor();
            post(w, WM_MOUSEMOVE, mouseKeys(), at(w));
        }
    },
    [](void*, wl_pointer*, uint32_t, wl_surface* s) {   // leave
        Window* w = windowOf(s);
        if (w && w->trackLeave && !gWl.buttons) {
            w->trackLeave = false;
            post(w, WM_MOUSELEAVE, 0, 0);
        }
        if (gWl.pointerOver == w) gWl.pointerOver = nullptr;
    },
    [](void*, wl_pointer*, uint32_t, wl_fixed_t x, wl_fixed_t y) {   // motion
        gWl.px = wl_fixed_to_double(x);
        gWl.py = wl_fixed_to_double(y);
        if (Window* w = gWl.pointerOver) {
            // (locked: its moves are the relative ones - until the compositor holds it, plain ones still come, and
            //  mixed in they would read as the whole way from the lock again)
            if (w->locked) return;
            if (!gWl.buttons) cursorUpdate(w);
            post(w, WM_MOUSEMOVE, mouseKeys(), at(w));
        }
    },
    [](void*, wl_pointer*, uint32_t serial, uint32_t, uint32_t b, uint32_t state) {   // button
        gWl.serial = serial;
        if (state == WL_POINTER_BUTTON_STATE_PRESSED) gWl.pressSerial = serial;   // (a drag's: the press it starts from)
        if (Window* w = gWl.pointerOver) button(w, b, state == WL_POINTER_BUTTON_STATE_PRESSED);
    },
    [](void*, wl_pointer*, uint32_t, uint32_t axis, wl_fixed_t v) {   // axis
        if (axis < 2) gScroll[axis].axis(wl_fixed_to_double(v));
    },
    [](void*, wl_pointer*) { scrolled(); },   // frame: the axes' events together
    [](void*, wl_pointer*, uint32_t) {},   // (axis_source: a stop comes from a touchpad's - or a continuous - scroll alone)
    [](void*, wl_pointer*, uint32_t, uint32_t axis) {   // axis_stop: the fingers lifted
        if (axis < 2) gScroll[axis].stop();
    },
    [](void*, wl_pointer*, uint32_t, int32_t) {},   // (axis_discrete: value120's, from version 8)
    [](void*, wl_pointer*, uint32_t axis, int32_t v) {   // axis_value120
        if (axis < 2) gScroll[axis].wheel(v);
    },
    [](void*, wl_pointer*, uint32_t, uint32_t) {},
};
const zwp_relative_pointer_v1_listener kRelative = { [](void*, zwp_relative_pointer_v1*, uint32_t, uint32_t, wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t, wl_fixed_t) {
    Window* w = gWl.pointerOver;   // (locked: where it was locked, moved by this motion)
    if (!w || !w->locked) return;
    // (whole pixels only, each motion's rest carried: a slow drag adds up, and one sideways moves nothing up or down)
    const double s = w->scale();
    w->relX += wl_fixed_to_double(dx) * s;
    w->relY += wl_fixed_to_double(dy) * s;
    const double mx = std::trunc(w->relX), my = std::trunc(w->relY);
    w->relX -= mx;
    w->relY -= my;
    post(w, WM_MOUSEMOVE, mouseKeys(), MAKELPARAM((int)(w->lockX + mx), (int)(w->lockY + my)));
} };

// ---- the keyboard -----------------------------------------------------------------------------------------------------
const wl_keyboard_listener kKeyboard = {
    [](void*, wl_keyboard*, uint32_t format, int32_t fd, uint32_t size) {   // keymap
        if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
            if (void* text = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0); text != MAP_FAILED) {
                if (xkb_keymap* k = xkb_keymap_new_from_string(gWl.xkb, (const char*)text, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS)) {
                    if (gWl.state) xkb_state_unref(gWl.state);
                    if (gWl.keymap) xkb_keymap_unref(gWl.keymap);
                    gWl.keymap = k;
                    gWl.state = xkb_state_new(k);
                }
                munmap(text, size);
            }
        }
        close(fd);
    },
    [](void*, wl_keyboard*, uint32_t serial, wl_surface* s, wl_array*) {   // enter
        gWl.serial = serial;
        win32ui::keyboardMoved(windowOf(s));
    },
    [](void*, wl_keyboard*, uint32_t, wl_surface*) { win32ui::keyboardMoved(nullptr); },   // leave
    [](void*, wl_keyboard*, uint32_t serial, uint32_t, uint32_t key, uint32_t state) {   // key
        gWl.serial = gWl.keyboardSerial = serial;
        Window* w = keyTarget();
        if (!w) return;
        const bool down = state == WL_KEYBOARD_KEY_STATE_PRESSED;
        keyEvent(w, key + 8, down, false);
        if (down && gWl.keymap && xkb_keymap_key_repeats(gWl.keymap, key + 8) && gWl.repeatRate > 0) {
            gRepeatKey = key + 8;
            gRepeatAt = Clock::now() + std::chrono::milliseconds(gWl.repeatDelay);
        } else if (!down && gRepeatKey == key + 8) gRepeatKey = 0;
    },
    [](void*, wl_keyboard*, uint32_t, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {   // modifiers
        if (gWl.state) xkb_state_update_mask(gWl.state, depressed, latched, locked, 0, 0, group);
    },
    [](void*, wl_keyboard*, int32_t rate, int32_t delay) {   // repeat_info
        gWl.repeatRate = rate;
        gWl.repeatDelay = delay;
    },
};
// ---- text input (text-input-v3) ---------------------------------------------------------------------------------------
// Text an input method puts in - the desktop's Emoji & Symbols, an IME - comes as text-input-v3's commit_string: each of
// its characters posted as a WM_CHAR to the window the keys go to, as a typed key's character is, so whatever takes
// typing (an EDIT, a component's field, an app's own) takes it the same way. It is enabled whenever a window of the
// program has the keyboard: its fields are its own drawings, unknown here, so any may take text. No preedit is shown
// and no surrounding text told (an input method composing text in place gets its commits alone).
const zwp_text_input_v3_listener kTextInput = {
    [](void*, zwp_text_input_v3* t, wl_surface* s) {   // enter
        gWl.textOver = windowOf(s);
        zwp_text_input_v3_enable(t);
        zwp_text_input_v3_set_content_type(t, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
        zwp_text_input_v3_commit(t);
    },
    [](void*, zwp_text_input_v3* t, wl_surface*) {   // leave
        gWl.textOver = nullptr;
        zwp_text_input_v3_disable(t);
        zwp_text_input_v3_commit(t);
    },
    [](void*, zwp_text_input_v3*, const char*, int32_t, int32_t) {},   // preedit_string
    [](void*, zwp_text_input_v3*, const char* text) { gWl.committed = text ? text : ""; },   // commit_string
    [](void*, zwp_text_input_v3*, uint32_t, uint32_t) {},   // delete_surrounding_text
    [](void*, zwp_text_input_v3*, uint32_t) {   // done: the text committed typed in
        Window* w = keyTarget() ? keyTarget() : gWl.textOver;
        for (const wchar_t c : fromUtf8(std::exchange(gWl.committed, {})))
            if (w) post(w, WM_CHAR, (WPARAM)c, 1);
    },
};
// the seat's text input, once both the seat and the manager are known (the registry gives them in any order)
void startTextInput()
{
    if (gWl.textInput || !gWl.textInputs || !gWl.seat) return;
    gWl.textInput = zwp_text_input_manager_v3_get_text_input(gWl.textInputs, gWl.seat);
    zwp_text_input_v3_add_listener(gWl.textInput, &kTextInput, nullptr);
}

// the seat's pointer gone (its last mouse unplugged, a virtual one ended): released with what hangs on it, the
// pointer's state as if it left - a new one asked for when the seat has one again
void dropPointer()
{
    if (Window* w = gWl.pointerOver; w && w->trackLeave) {
        w->trackLeave = false;
        post(w, WM_MOUSELEAVE, 0, 0);
    }
    for (Window* w : gWindows)
        if (w->locked) {
            zwp_locked_pointer_v1_destroy(w->locked);
            w->locked = nullptr;
        }
    if (gWl.relativePointer) zwp_relative_pointer_v1_destroy(gWl.relativePointer);
    if (gWl.cursorShape) wp_cursor_shape_device_v1_destroy(gWl.cursorShape);
    if (wl_pointer_get_version(gWl.pointer) >= WL_POINTER_RELEASE_SINCE_VERSION) wl_pointer_release(gWl.pointer);
    else wl_pointer_destroy(gWl.pointer);
    gWl.pointer = nullptr;
    gWl.relativePointer = nullptr;
    gWl.cursorShape = nullptr;
    gWl.pointerOver = nullptr;
    gWl.buttons = 0;
    for (auto& s : gScroll) s = {};
}
// the seat's keyboard gone (a virtual one - wtype's - ended): released, nothing held, nothing repeating, its keymap
// and modifiers dropped - the next keyboard sends its own
void dropKeyboard()
{
    if (wl_keyboard_get_version(gWl.keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION) wl_keyboard_release(gWl.keyboard);
    else wl_keyboard_destroy(gWl.keyboard);
    gWl.keyboard = nullptr;
    win32ui::keyboardMoved(nullptr);
    if (gWl.state) xkb_state_unref(gWl.state);
    if (gWl.keymap) xkb_keymap_unref(gWl.keymap);
    gWl.state = nullptr;
    gWl.keymap = nullptr;
}
const wl_seat_listener kSeat = {
    [](void*, wl_seat* seat, uint32_t caps) {   // (devices come and go: each kind asked for as it comes, released as it goes)
        const bool pointer = caps & WL_SEAT_CAPABILITY_POINTER, keyboard = caps & WL_SEAT_CAPABILITY_KEYBOARD;
        if (pointer && !gWl.pointer) {
            gWl.pointer = wl_seat_get_pointer(seat);
            wl_pointer_add_listener(gWl.pointer, &kPointer, nullptr);
            if (gWl.cursorShapes) gWl.cursorShape = wp_cursor_shape_manager_v1_get_pointer(gWl.cursorShapes, gWl.pointer);
        } else if (!pointer && gWl.pointer) dropPointer();
        if (keyboard && !gWl.keyboard) {
            gWl.keyboard = wl_seat_get_keyboard(seat);
            wl_keyboard_add_listener(gWl.keyboard, &kKeyboard, nullptr);
        } else if (!keyboard && gWl.keyboard) dropKeyboard();
    },
    [](void*, wl_seat*, const char*) {},
};

// ---- the registry -------------------------------------------------------------------------------------------------------
const wl_output_listener kOutput = {
    [](void*, wl_output*, int32_t, int32_t, int32_t, int32_t, int32_t, const char*, const char*, int32_t) {},
    [](void* data, wl_output*, uint32_t flags, int32_t w, int32_t h, int32_t) {   // mode
        if (!(flags & WL_OUTPUT_MODE_CURRENT)) return;
        ((Output*)data)->w = w;
        ((Output*)data)->h = h;
    },
    [](void*, wl_output*) {},
    [](void* data, wl_output*, int32_t s) { ((Output*)data)->scale = std::max(1, s); },
    [](void*, wl_output*, const char*) {},
    [](void*, wl_output*, const char*) {},
};
const xdg_wm_base_listener kWm = { [](void*, xdg_wm_base* wm, uint32_t serial) { xdg_wm_base_pong(wm, serial); } };
template <class T> T* bind(wl_registry* r, uint32_t name, const wl_interface* i, uint32_t have, uint32_t want) { return (T*)wl_registry_bind(r, name, i, std::min(have, want)); }
const wl_registry_listener kRegistry = {
    [](void*, wl_registry* r, uint32_t name, const char* iface, uint32_t v) {
        const std::string_view i = iface;
        if (i == wl_compositor_interface.name) gWl.compositor = bind<wl_compositor>(r, name, &wl_compositor_interface, v, 6);
        else if (i == wl_shm_interface.name) gWl.shm = bind<wl_shm>(r, name, &wl_shm_interface, v, 1);
        else if (i == wl_seat_interface.name && !gWl.seat) {
            gWl.seat = bind<wl_seat>(r, name, &wl_seat_interface, v, 8);
            wl_seat_add_listener(gWl.seat, &kSeat, nullptr);
            startTextInput();
        } else if (i == zwp_text_input_manager_v3_interface.name) {
            gWl.textInputs = bind<zwp_text_input_manager_v3>(r, name, &zwp_text_input_manager_v3_interface, v, 1);
            startTextInput();
        } else if (i == xdg_wm_base_interface.name) {
            gWl.wm = bind<xdg_wm_base>(r, name, &xdg_wm_base_interface, v, 5);
            xdg_wm_base_add_listener(gWl.wm, &kWm, nullptr);
        } else if (i == zxdg_decoration_manager_v1_interface.name) gWl.decorations = bind<zxdg_decoration_manager_v1>(r, name, &zxdg_decoration_manager_v1_interface, v, 1);
        else if (i == org_kde_kwin_shadow_manager_interface.name) gWl.shadows = bind<org_kde_kwin_shadow_manager>(r, name, &org_kde_kwin_shadow_manager_interface, v, 2);
        else if (i == wp_fractional_scale_manager_v1_interface.name) gWl.fractional = bind<wp_fractional_scale_manager_v1>(r, name, &wp_fractional_scale_manager_v1_interface, v, 1);
        else if (i == wp_viewporter_interface.name) gWl.viewporter = bind<wp_viewporter>(r, name, &wp_viewporter_interface, v, 1);
        else if (i == wp_cursor_shape_manager_v1_interface.name) gWl.cursorShapes = bind<wp_cursor_shape_manager_v1>(r, name, &wp_cursor_shape_manager_v1_interface, v, 1);
        else if (i == xdg_activation_v1_interface.name) gWl.activation = bind<xdg_activation_v1>(r, name, &xdg_activation_v1_interface, v, 1);
        else if (i == wp_alpha_modifier_v1_interface.name) gWl.alphaModifier = bind<wp_alpha_modifier_v1>(r, name, &wp_alpha_modifier_v1_interface, v, 1);
#if OOIDGET_UI_WINDOW_ICONS
        else if (i == xdg_toplevel_icon_manager_v1_interface.name) gWl.icons = bind<xdg_toplevel_icon_manager_v1>(r, name, &xdg_toplevel_icon_manager_v1_interface, v, 1);
#endif
        else if (i == zwlr_layer_shell_v1_interface.name) gWl.layerShell = bind<zwlr_layer_shell_v1>(r, name, &zwlr_layer_shell_v1_interface, v, 4);
        else if (i == wl_data_device_manager_interface.name) gWl.dataManager = bind<wl_data_device_manager>(r, name, &wl_data_device_manager_interface, v, 3);
        else if (i == zwp_pointer_constraints_v1_interface.name) gWl.constraints = bind<zwp_pointer_constraints_v1>(r, name, &zwp_pointer_constraints_v1_interface, v, 1);
        else if (i == zwp_relative_pointer_manager_v1_interface.name) gWl.relative = bind<zwp_relative_pointer_manager_v1>(r, name, &zwp_relative_pointer_manager_v1_interface, v, 1);
        else if (i == wl_output_interface.name) {
            auto o = std::make_unique<Output>();
            o->name = name;
            o->output = bind<wl_output>(r, name, &wl_output_interface, v, 4);
            wl_output_add_listener(o->output, &kOutput, o.get());
            gWl.outputs.push_back(std::move(o));
        }
    },
    [](void*, wl_registry*, uint32_t name) {   // an output gone
        std::erase_if(gWl.outputs, [name](auto& o) {
            if (o->name != name) return false;
            for (Window* w : gWindows) w->on.erase(o.get());
            wl_output_destroy(o->output);
            return true;
        });
    },
};
// the display: connected once, as the first window or loop needs it (none: windows are not made; timers and posted
// messages still run - a program without a display, a test)
bool connected()
{
    static bool tried = false;
    if (tried) return gWl.display != nullptr;
    tried = true;
    gWl.display = wl_display_connect(nullptr);
    if (!gWl.display) return false;
    gWl.xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    gWl.registry = wl_display_get_registry(gWl.display);
    wl_registry_add_listener(gWl.registry, &kRegistry, nullptr);
    wl_display_roundtrip(gWl.display);   // (the globals)
    wl_display_roundtrip(gWl.display);   // (the seat's devices, the outputs' modes)
    if (gWl.seat && gWl.dataManager) {
        gWl.dataDevice = wl_data_device_manager_get_data_device(gWl.dataManager, gWl.seat);
        wl_data_device_add_listener(gWl.dataDevice, &kDataDevice, nullptr);
    }
    char exe[4096];
    const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    const std::string path = n > 0 ? std::string(exe, (size_t)n) : "win32ui";
    gWl.appId = path.substr(path.find_last_of('/') + 1);   // (the program's name: a desktop entry's)
    if (!gWl.compositor || !gWl.shm || !gWl.wm) {
        std::fprintf(stderr, "win32ui: the Wayland compositor lacks wl_compositor, wl_shm or xdg_wm_base - no windows\n");
        wl_display_disconnect(gWl.display);
        gWl.display = nullptr;
    }
    return gWl.display != nullptr;
}

// ---- a window's role: a toplevel, a popup or a layer surface ------------------------------------------------------------
// its surface's size for the size the compositor gives (a toplevel's: its window geometry - an own frame's visible frame,
// the insets' band around it added); true when that changed it
bool fitted(Window* w)
{
    if (w->pendingW <= 0 || w->pendingH <= 0) return false;
    const bool framed = w->toplevel && w->ownFrame;
    const double s = w->scale(), ew = framed ? (w->insets.left + w->insets.right) / s : 0, eh = framed ? (w->insets.top + w->insets.bottom) / s : 0;
    const double nw = std::max<double>(w->pendingW + ew, w->minW), nh = std::max<double>(w->pendingH + eh, w->minH);
    if (nw == w->w && nh == w->h) return false;
    w->w = nw;
    w->h = nh;
    return true;
}
// Its normal size (neither maximised, full screen nor tiled) kept: what restoring gives back
void keepNormalSize(Window* w)
{
    if (w->maximized || w->fullscreen || w->tiled) return;
    w->normalW = w->w;
    w->normalH = w->h;
}
// (the configure takes it out of maximised or full screen - read before its states are taken)
bool leavesFullSize(const Window* w) { return (w->maximized || w->fullscreen) && !w->pendingMaximized && !w->pendingFullscreen; }
// Restored with no size of the compositor's (none known for it: it opened maximised) - the size it had before, as Windows
// restores it; else it stayed the screen's size, its edges at the screen's, the bottom ones under a panel. True: resized.
bool restoreNormalSize(Window* w)
{
    if (w->pendingW > 0 || w->normalW <= 0 || (w->w == w->normalW && w->h == w->normalH)) return false;
    w->w = std::max<double>(w->normalW, w->minW);
    w->h = std::max<double>(w->normalH, w->minH);
    return true;
}
void configured(Window* w)   // (a configure acknowledged: its size and states taken)
{
    const bool first = !w->configured, states = w->pendingMaximized != w->maximized || w->pendingFullscreen != w->fullscreen || w->pendingTiled != w->tiled;
    const bool restored = leavesFullSize(w);
    w->reshapeForPending();
    w->maximized = w->pendingMaximized;
    w->fullscreen = w->pendingFullscreen;
    w->tiled = w->pendingTiled;
    bool resized = fitted(w);
    if (restored) resized = restoreNormalSize(w) || resized;
    keepNormalSize(w);
    w->configured = true;
    w->dirty = true;
    if (first || resized || states) {
        sized(w);
        if (fitted(w)) sized(w);   // (its insets changed as it took the size - none, maximised: fitted again)
    }
    if (w->pendingActivated != w->activated) {
        w->activated = w->pendingActivated;
        if (!w->activated) gKeysDown.clear();
        send(w, WM_ACTIVATE, w->activated ? WA_ACTIVE : WA_INACTIVE, 0);
        send(w, WM_NCACTIVATE, w->activated, 0);
        if (w->activated && w->menu) win32ui::appmenu::show(w, w->menu, w->app());   // (the app's menus are the active window's)
    }
}
const xdg_surface_listener kXdgSurface = { [](void* data, xdg_surface* s, uint32_t serial) {
    xdg_surface_ack_configure(s, serial);
    configured((Window*)data);
} };
const xdg_toplevel_listener kToplevel = {
    [](void* data, xdg_toplevel*, int32_t w, int32_t h, wl_array* states) {   // configure
        auto* win = (Window*)data;
        win->pendingW = w;
        win->pendingH = h;
        win->pendingMaximized = win->pendingFullscreen = win->pendingActivated = false;
        win->pendingTiled = 0;
        for (auto* s = (uint32_t*)states->data; (const char*)s < (const char*)states->data + states->size; ++s) {
            win->pendingMaximized |= *s == XDG_TOPLEVEL_STATE_MAXIMIZED;
            win->pendingFullscreen |= *s == XDG_TOPLEVEL_STATE_FULLSCREEN;
            win->pendingActivated |= *s == XDG_TOPLEVEL_STATE_ACTIVATED;
            if (*s >= XDG_TOPLEVEL_STATE_TILED_LEFT && *s <= XDG_TOPLEVEL_STATE_TILED_BOTTOM) win->pendingTiled |= 1u << (*s - XDG_TOPLEVEL_STATE_TILED_LEFT);
        }
    },
    [](void* data, xdg_toplevel*) { post((Window*)data, WM_CLOSE, 0, 0); },   // close: the app decides
    [](void* data, xdg_toplevel*, int32_t w, int32_t h) {   // configure_bounds: the work area
        ((Window*)data)->boundsW = w;
        ((Window*)data)->boundsH = h;
    },
    [](void*, xdg_toplevel*, wl_array*) {},
};
// xdg-shell requires child popups to be destroyed before their parent popup.
void hidePopupTree(Window* w)
{
    for (Window* child : gWindows)
        if (child->parent == w && child->popup) hidePopupTree(child);
    ShowWindow(w, SW_HIDE);
}

const xdg_popup_listener kPopup = {
    [](void* data, xdg_popup*, int32_t x, int32_t y, int32_t w, int32_t h) {   // configure: where it is, relative to its parent
        auto* win = (Window*)data;
        if (Window* p = W(win->parent)) {
            win->x = p->x + x * p->scale() + (p->toplevel && p->ownFrame ? p->insets.left : 0);
            win->y = p->y + y * p->scale() + (p->toplevel && p->ownFrame ? p->insets.top : 0);
        }
        win->pendingW = w;
        win->pendingH = h;
        win->pendingActivated = !(win->exStyle & WS_EX_NOACTIVATE);
    },
    [](void* data, xdg_popup*) {   // popup_done: dismissed (a click elsewhere) - hidden, and told it is no longer active
        auto* w = (Window*)data;
        hidePopupTree(w);
        send(w, WM_ACTIVATE, WA_INACTIVE, 0);
    },
    [](void*, xdg_popup*, uint32_t) {},
};
const zwlr_layer_surface_v1_listener kLayer = {
    [](void* data, zwlr_layer_surface_v1* l, uint32_t serial, uint32_t w, uint32_t h) {
        auto* win = (Window*)data;
        zwlr_layer_surface_v1_ack_configure(l, serial);
        win->pendingW = w ? w : win->w;
        win->pendingH = h ? h : win->h;
        win->pendingActivated = win->layerAs->keyboard != win32ui::Layer::None;
        configured(win);
    },
    [](void* data, zwlr_layer_surface_v1*) { post((Window*)data, WM_CLOSE, win32ui::kCloseSurfaceGone, 0); },   // closed: its output gone
};
// the frame the compositor settled on: its own over one the window asked to draw (a compositor that insists) - the
// window's chrome told by windowState, a paint
const zxdg_toplevel_decoration_v1_listener kDecoration = { [](void* data, zxdg_toplevel_decoration_v1*, uint32_t mode) {
    auto* w = (Window*)data;
    w->compositorFrame = mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
    if (w->ownFrame) w->reshape();
    w->dirty = true;
} };
bool drawsOwnFrame(Window* w);
void askFrame(Window* w)   // (its own frame, or the compositor's, as it draws one - xdg-decoration's mode asked for)
{
    w->ownFrame = drawsOwnFrame(w);
    w->compositorFrame = !w->ownFrame && w->decoration;
    if (w->decoration) zxdg_toplevel_decoration_v1_set_mode(w->decoration, w->ownFrame ? ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE : ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}
const wl_surface_listener kSurface = {
    [](void* data, wl_surface*, wl_output* o) {   // enter: an output's scale, unless the compositor tells its preference
        auto* w = (Window*)data;
        for (auto& out : gWl.outputs)
            if (out->output == o) w->on.insert(out.get());
        if (wl_compositor_get_version(gWl.compositor) >= 6 || w->fractional) return;
        int s = 1;
        for (Output* out : w->on) s = std::max(s, out->scale);
        rescaled(w, s, w->scale120);
    },
    [](void* data, wl_surface*, wl_output* o) {
        auto* w = (Window*)data;
        std::erase_if(w->on, [o](Output* out) { return out->output == o; });
    },
    [](void* data, wl_surface*, int32_t s) { rescaled((Window*)data, std::max(1, s), ((Window*)data)->scale120); },   // preferred_buffer_scale
    [](void*, wl_surface*, uint32_t) {},
};
const wp_fractional_scale_v1_listener kFractional = { [](void* data, wp_fractional_scale_v1*, uint32_t s) { rescaled((Window*)data, ((Window*)data)->bufferScale, (int)s); } };
// its frame: the app's own (a frameless WS_POPUP, or one whose WM_NCCALCSIZE takes the whole window as its client area,
// as a Win32 app removes Windows' frame) - else the compositor's
bool drawsOwnFrame(Window* w)
{
    if (w->style & WS_POPUP) return true;
    NCCALCSIZE_PARAMS p;
    p.rgrc[0] = { 0, 0, (LONG)w->pixelWidth(), (LONG)w->pixelHeight() };
    w->ncDefault = false;
    send(w, WM_NCCALCSIZE, TRUE, (LPARAM)&p);
    return !w->ncDefault;
}
xdg_positioner* positionerOf(Window* w, Window* parent)   // (a popup at its place on the screen, relative to its parent)
{
    xdg_positioner* p = xdg_wm_base_create_positioner(gWl.wm);
    const double s = parent->scale();
    xdg_positioner_set_size(p, std::max(1, (int)std::lround(w->w)), std::max(1, (int)std::lround(w->h)));
    const bool inset = parent->toplevel && parent->ownFrame;
    const int x = (int)std::lround((w->x - parent->x - (inset ? parent->insets.left : 0)) / s);
    const int y = (int)std::lround((w->y - parent->y - (inset ? parent->insets.top : 0)) / s);
    uint32_t constraints = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y;
    if (parent->popup) {
        // Anchor a submenu to the parent menu's width so horizontal flipping puts it on the opposite side.
        const int width = std::max(1, (int)std::lround(parent->w));
        const int row = std::clamp(y, 0, std::max(0, (int)parent->h - 1));
        const int edge = std::clamp(width - x, 0, (width - 1) / 2);
        xdg_positioner_set_anchor_rect(p, edge, row, width - 2 * edge, 1);
        xdg_positioner_set_anchor(p, XDG_POSITIONER_ANCHOR_TOP_RIGHT);
        xdg_positioner_set_offset(p, x - width + edge, y - row);
        constraints |= XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X;
    } else {
        xdg_positioner_set_anchor_rect(p, x, y, 1, 1);
        xdg_positioner_set_anchor(p, XDG_POSITIONER_ANCHOR_TOP_LEFT);
        constraints |= XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y;
    }
    xdg_positioner_set_gravity(p, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    xdg_positioner_set_constraint_adjustment(p, constraints);
    return p;
}
// (the surface's from its next commit)
void placeInputRegion(Window* w)
{
    if (!w->inputRegion) return wl_surface_set_input_region(w->surface, nullptr);   // (none: all of it)
    wl_region* in = wl_compositor_create_region(gWl.compositor);
    for (const win32ui::InputRect& r : *w->inputRegion) wl_region_add(in, r.x, r.y, r.w, r.h);
    wl_surface_set_input_region(w->surface, in);
    wl_region_destroy(in);
}
void makeLayer(Window* w)
{
    const win32ui::Layer& l = *w->layerAs;
    w->layer = zwlr_layer_shell_v1_get_layer_surface(gWl.layerShell, w->surface, nullptr, (uint32_t)l.layer, l.name.c_str());
    zwlr_layer_surface_v1_add_listener(w->layer, &kLayer, w);
    const bool spansX = (l.anchors & 12) == 12, spansY = (l.anchors & 3) == 3;   // (anchored left and right; top and bottom)
    zwlr_layer_surface_v1_set_size(w->layer, spansX ? 0 : (uint32_t)std::lround(w->w), spansY ? 0 : (uint32_t)std::lround(w->h));
    zwlr_layer_surface_v1_set_anchor(w->layer, l.anchors);
    zwlr_layer_surface_v1_set_exclusive_zone(w->layer, l.exclusiveZone);
    zwlr_layer_surface_v1_set_margin(w->layer, l.marginTop, l.marginRight, l.marginBottom, l.marginLeft);
    const bool onDemand = l.keyboard == win32ui::Layer::OnDemand && zwlr_layer_surface_v1_get_version(w->layer) >= 4;
    // (on demand: none until a press, where it is asked for - KWin gives a layer that takes the keyboard it as it maps,
    //  clicked or not, and again as one comes to take it: at the press, that is the click's)
    w->keyboardAtPress = onDemand;
    zwlr_layer_surface_v1_set_keyboard_interactivity(w->layer, l.keyboard == win32ui::Layer::Exclusive ? 1 : 0);
    if (w->inputRegion) placeInputRegion(w);
}
// (its icon - setIcon's - given the compositor for its toplevel, from its next commit. The icon object and its buffer go
// at once: the toplevel keeps the icon set, as xdg-toplevel-icon says, and needs neither. false: none given - no icon set,
// no toplevel yet, or its buffer or icon object could not be made)
bool giveIcon(Window* w)
{
#if OOIDGET_UI_WINDOW_ICONS
    if (!gWl.icons || !w->toplevel || !w->iconSide) return false;
    wl_buffer* buffer = win32ui::pixelBuffer(gWl.shm, w->icon.data(), (int)w->iconSide, (int)w->iconSide, "win32ui-icon");
    if (!buffer) return false;
    xdg_toplevel_icon_v1* icon = xdg_toplevel_icon_manager_v1_create_icon(gWl.icons);
    if (icon) {
        xdg_toplevel_icon_v1_add_buffer(icon, buffer, 1);
        xdg_toplevel_icon_manager_v1_set_icon(gWl.icons, w->toplevel, icon);
        xdg_toplevel_icon_v1_destroy(icon);
    }
    wl_buffer_destroy(buffer);
    return icon != nullptr;
#else
    (void)w;
    return false;
#endif
}
void makeXdg(Window* w)
{
    w->xdg = xdg_wm_base_get_xdg_surface(gWl.wm, w->surface);
    xdg_surface_add_listener(w->xdg, &kXdgSurface, w);
    Window* parent = W(w->parent);
    if ((w->style & WS_POPUP) && parent && (parent->xdg || parent->layer) && parent->configured) {   // owned by a shown window: a popup on it
        xdg_positioner* pos = positionerOf(w, parent);
        w->popup = xdg_surface_get_popup(w->xdg, parent->xdg, pos);
        xdg_positioner_destroy(pos);
        if (!parent->xdg) zwlr_layer_surface_v1_get_popup(parent->layer, w->popup);
        xdg_popup_add_listener(w->popup, &kPopup, w);
        if (!(w->exStyle & WS_EX_NOACTIVATE)) xdg_popup_grab(w->popup, gWl.seat, gWl.serial);   // (a menu: its clicks, a click elsewhere ends it)
        return;
    }
    w->toplevel = xdg_surface_get_toplevel(w->xdg);
    xdg_toplevel_add_listener(w->toplevel, &kToplevel, w);
    xdg_toplevel_set_title(w->toplevel, utf8(w->text).c_str());
    xdg_toplevel_set_app_id(w->toplevel, w->app().c_str());
    giveIcon(w);
    if (!(w->style & (WS_THICKFRAME | WS_POPUP))) {   // (not resizable: held at its size)
        xdg_toplevel_set_min_size(w->toplevel, (int)std::lround(w->w), (int)std::lround(w->h));
        xdg_toplevel_set_max_size(w->toplevel, (int)std::lround(w->w), (int)std::lround(w->h));
    } else if (w->minW > 1 || w->minH > 1) xdg_toplevel_set_min_size(w->toplevel, w->minW, w->minH);
    if (Window* owner = W(w->parent); owner && owner->toplevel) xdg_toplevel_set_parent(w->toplevel, owner->toplevel);
    if (gWl.decorations) {
        w->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(gWl.decorations, w->toplevel);
        zxdg_toplevel_decoration_v1_add_listener(w->decoration, &kDecoration, w);
    }
    askFrame(w);
    if (w->wantMaximized) xdg_toplevel_set_maximized(w->toplevel);
}
// shown: its surface and role made, committed bare - the compositor's configure (its size, its states) comes back, the
// first paint after it maps it
void map(Window* w)
{
    if (w->surface || !connected()) return;
    w->surface = wl_compositor_create_surface(gWl.compositor);
    wl_surface_set_user_data(w->surface, w);
    wl_surface_add_listener(w->surface, &kSurface, w);
    if (gWl.fractional) {
        w->fractional = wp_fractional_scale_manager_v1_get_fractional_scale(gWl.fractional, w->surface);
        wp_fractional_scale_v1_add_listener(w->fractional, &kFractional, w);
    }
    if (gWl.viewporter) w->viewport = wp_viewporter_get_viewport(gWl.viewporter, w->surface);
    if (gWl.alphaModifier) {
        w->alpha = wp_alpha_modifier_v1_get_surface(gWl.alphaModifier, w->surface);
        wp_alpha_modifier_surface_v1_set_multiplier(w->alpha, (uint32_t)std::lround(std::clamp(w->opacity, 0.0, 1.0) * 4294967295.0));
    }
    if (w->layerAs && gWl.layerShell) makeLayer(w);
    else makeXdg(w);
    w->configured = w->mapped = false;
    wl_surface_commit(w->surface);
}
// (a window no longer the one the pointer, the keyboard, the text input or a drag is over)
void forgetOver(const Window* w)
{
    for (Window** over : { &gWl.pointerOver, &gWl.keyboardOver, &gWl.textOver, &gDrag.over })
        if (*over == w) *over = nullptr;
}
void unmap(Window* w)   // (hidden: its role and surface gone, its frames with them)
{
    if (!w->surface) return;
    forgetOver(w);
    if (w->locked) zwp_locked_pointer_v1_destroy(w->locked);
    if (w->frame) wl_callback_destroy(w->frame);
    if (w->decoration) zxdg_toplevel_decoration_v1_destroy(w->decoration);
    if (w->toplevel) xdg_toplevel_destroy(w->toplevel);
    if (w->popup) xdg_popup_destroy(w->popup);
    if (w->xdg) xdg_surface_destroy(w->xdg);
    if (w->layer) zwlr_layer_surface_v1_destroy(w->layer);
    if (w->fractional) wp_fractional_scale_v1_destroy(w->fractional);
    if (w->alpha) wp_alpha_modifier_surface_v1_destroy(w->alpha);
    if (w->viewport) wp_viewport_destroy(w->viewport);
    w->dropFrames();
    w->shadow.forget();
    wl_surface_destroy(w->surface);
    w->surface = nullptr;
    w->locked = nullptr;
    w->frame = nullptr;
    w->decoration = nullptr;
    w->toplevel = nullptr;
    w->popup = nullptr;
    w->xdg = nullptr;
    w->layer = nullptr;
    w->fractional = nullptr;
    w->viewport = nullptr;
    w->alpha = nullptr;
    w->configured = w->mapped = false;
    w->shownW = w->shownH = 0;
    w->on.clear();
}
}

// ---- windows and messages ------------------------------------------------------------------------------------------
ATOM RegisterClassExW(const WNDCLASSEXW* wc)
{
    if (!wc || !wc->lpszClassName) return 0;
    gClasses[wc->lpszClassName] = *wc;
    return (ATOM)gClasses.size();
}
// Keep the initial client size in surface units as the window's scale changes.
static void setInitialBounds(Window* win, int x, int y, int w, int h)
{
    win->bufferScale = outputScale();
    if (const Window* owner = W(win->parent); (win->style & WS_POPUP) && owner) {
        win->bufferScale = owner->bufferScale;
        win->scale120 = owner->scale120;
    }
    win->x = x == CW_USEDEFAULT ? 100 : x;
    win->y = y == CW_USEDEFAULT ? 100 : y;
    win->w = win->normalW = std::max(1, w == CW_USEDEFAULT ? 800 : w) / win->scale();
    win->h = win->normalH = std::max(1, h == CW_USEDEFAULT ? 600 : h) / win->scale();
}

HWND CreateWindowExW(DWORD exStyle, LPCWSTR cls, LPCWSTR title, DWORD style, int x, int y, int w, int h, HWND parent, HMENU idOrMenu, HINSTANCE inst, void* param)
{
    auto* win = new Window;
    win->cls = cls ? cls : L"";
    win->text = title ? title : L"";
    win->style = style;
    win->exStyle = exStyle;
    win->parent = parent;
    win->id = (int)(intptr_t)idOrMenu;
    gWindows.insert(win);
    if (_wcsicmp(win->cls.c_str(), L"EDIT") == 0) {   // a text field: its text and selection kept, on its parent's client area
        Window* p = W(parent);
        if (!p) {
            gWindows.erase(win);
            delete win;
            return nullptr;
        }
        win->edit = true;
        win->x = x;
        win->y = y;
        win->w = std::max(1, w) / p->scale();
        win->h = std::max(1, h) / p->scale();
        win->bufferScale = p->bufferScale;
        win->scale120 = p->scale120;
        win->visible = (style & WS_VISIBLE) != 0;
        return win;
    }
    auto it = gClasses.find(win->cls);
    if (it == gClasses.end()) {
        gWindows.erase(win);
        delete win;
        SetLastError(1407);   // (ERROR_CANNOT_FIND_WND_CLASS)
        return nullptr;
    }
    win->proc = it->second.lpfnWndProc;
    win->dblclks = (it->second.style & CS_DBLCLKS) != 0;
    win->cursor = it->second.hCursor;
    CREATESTRUCTW cs;
    cs.lpCreateParams = param;
    cs.hInstance = inst;
    cs.cx = w;
    cs.cy = h;
    cs.style = (LONG)style;
    cs.lpszName = title;
    cs.lpszClass = cls;
    cs.dwExStyle = exStyle;
    if (parent == HWND_MESSAGE) {   // message-only: its procedure, messages and timers, nothing on screen
        win->parent = nullptr;
        win->messageOnly = true;
        setInitialBounds(win, x, y, w, h);   // (its size kept, as Windows keeps a message-only window's: GetClientRect gives it)
        if (send(win, WM_NCCREATE, 0, (LPARAM)&cs) == FALSE && win->proc) {
            DestroyWindow(win);
            return nullptr;
        }
        send(win, WM_CREATE, 0, (LPARAM)&cs);
        return win;
    }
    if (!connected()) {   // (no display: no window)
        gWindows.erase(win);
        delete win;
        SetLastError(1400);   // (ERROR_INVALID_WINDOW_HANDLE)
        return nullptr;
    }
    cs.hwndParent = parent;
    cs.x = x;
    cs.y = y;
    setInitialBounds(win, x, y, w, h);
    if (send(win, WM_NCCREATE, 0, (LPARAM)&cs) == FALSE && win->proc) {
        DestroyWindow(win);
        return nullptr;
    }
    send(win, WM_CREATE, 0, (LPARAM)&cs);
    MINMAXINFO mm;
    mm.ptMinTrackSize = { 1, 1 };
    send(win, WM_GETMINMAXINFO, 0, (LPARAM)&mm);
    win->minW = (int)std::ceil(mm.ptMinTrackSize.x / win->scale());
    win->minH = (int)std::ceil(mm.ptMinTrackSize.y / win->scale());
    if (style & WS_VISIBLE) ShowWindow(win, SW_SHOW);
    return win;
}
WINBOOL DestroyWindow(HWND h)
{
    Window* w = W(h);
    if (!w) return FALSE;
    for (Window* c : std::set<Window*>(gWindows))
        if (c->parent == h) DestroyWindow(c);
    send(w, WM_DESTROY, 0, 0);
    send(w, WM_NCDESTROY, 0, 0);
    std::erase_if(gTimers, [h](const Timer& t) { return t.h == h; });
    std::erase_if(gFdWatches, [h](const FdWatch& f) { return f.h == h; });
    win32ui::appmenu::forget(w);
    if (w->menu) DestroyMenu(w->menu);   // (as Win32's: a window's menu goes with it)
    unmap(w);
    if (gCapture == h) gCapture = nullptr;
    if (gFocus == h) gFocus = nullptr;
    gWindows.erase(w);
    {
        std::lock_guard l(gLock);
        for (auto& m : gQueue)
            if (m.hwnd == h) m.hwnd = nullptr, m.message = WM_NULL;
    }
    delete w;
    return TRUE;
}
namespace {
void editChanged(Window* e) { send(e->parent, WM_COMMAND, MAKEWPARAM(e->id, EN_CHANGE), (LPARAM)(HWND)e); }
void editTyped(Window* e, wchar_t c)   // (an EDIT's character: over its selection, Backspace the one before it)
{
    int a = std::clamp(std::min(e->selFrom, e->selTo), 0, (int)e->text.size()), b = std::clamp(std::max(e->selFrom, e->selTo), 0, (int)e->text.size());
    if (c == L'\b' && a == b && a > 0) --a;
    e->text.replace((size_t)a, (size_t)(b - a), c == L'\b' ? L"" : std::wstring(1, c));
    e->selFrom = e->selTo = c == L'\b' ? a : a + 1;
    editChanged(e);
}
}
LRESULT DefWindowProcW(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    Window* w = W(h);
    switch (m) {
    case WM_NCCREATE: return TRUE;
    case WM_NCCALCSIZE:   // (the system's frame kept: the compositor draws it)
        if (w) w->ncDefault = true;
        return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(h, nullptr); return 0;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_SETCURSOR: SetCursor(w && w->cursor ? w->cursor : LoadCursor(nullptr, IDC_ARROW)); return TRUE;
    case WM_SYSCOMMAND:
        switch (wp & 0xFFF0) {
        case SC_MINIMIZE: ShowWindow(h, SW_MINIMIZE); break;
        case SC_MAXIMIZE: ShowWindow(h, SW_MAXIMIZE); break;
        case SC_RESTORE: ShowWindow(h, SW_RESTORE); break;
        case SC_CLOSE: post(h, WM_CLOSE, 0, 0); break;
        }
        return 0;
    case WM_NCLBUTTONDOWN:
        if (wp == HTCAPTION && w && w->toplevel) xdg_toplevel_move(w->toplevel, gWl.seat, gWl.serial);
        return 0;
    case WM_SETFONT:
        if (w) w->font = (HFONT)wp;
        return 0;
    case WM_GETFONT: return w ? (LRESULT)w->font : 0;
    case WM_SETTEXT: SetWindowTextW(h, (LPCWSTR)lp); return TRUE;
    case WM_GETTEXT: return GetWindowTextW(h, (LPWSTR)lp, (int)wp);
    case WM_GETTEXTLENGTH: return GetWindowTextLengthW(h);
    case WM_CHAR:   // an EDIT's own: the character typed into it (over its selection), as a posted WM_CHAR types into Windows' edit
        if (w && w->edit && ((wchar_t)wp == L'\b' || (wchar_t)wp >= 0x20)) editTyped(w, (wchar_t)wp);
        return 0;
    case EM_SETSEL:
        if (w && w->edit) {
            const int len = (int)w->text.size();
            w->selFrom = std::clamp((int)(intptr_t)wp, 0, len);
            w->selTo = (intptr_t)lp < 0 ? len : std::clamp((int)lp, 0, len);
        }
        return 0;
    case EM_GETSEL:
        if (w && w->edit) {
            if (wp) *(DWORD*)wp = (DWORD)std::min(w->selFrom, w->selTo);
            if (lp) *(DWORD*)lp = (DWORD)std::max(w->selFrom, w->selTo);
            return MAKELPARAM(std::min(w->selFrom, w->selTo), std::max(w->selFrom, w->selTo));
        }
        return 0;
    }
    return 0;
}
LRESULT SendMessageW(HWND h, UINT m, WPARAM w, LPARAM l) { return send(h, m, w, l); }
WINBOOL PostMessageW(HWND h, UINT m, WPARAM w, LPARAM l)
{
    MSG msg;
    msg.hwnd = h;
    msg.message = m;
    msg.wParam = w;
    msg.lParam = l;
    msg.time = now();
    {
        std::lock_guard g(gLock);
        gQueue.push_back(msg);
    }
    if (std::this_thread::get_id() != gMainThread) wake();   // (on the UI thread: the loop sees it before it waits)
    return TRUE;
}
void PostQuitMessage(int code)
{
    std::lock_guard g(gLock);
    gQuit = true;
    gQuitCode = code;
}
namespace {
bool paintable(const Window* w) { return w->dirty && w->visible && w->configured && !w->frame && !w->edit; }
// the next message: the queue's, else a window to paint, else a timer due; false when none (and not waiting)
bool nextMessage(MSG* msg, bool remove)
{
    {
        std::lock_guard g(gLock);
        while (!gQueue.empty() && gQueue.front().message == WM_NULL && !gQueue.front().hwnd) gQueue.pop_front();
        if (!gQueue.empty()) {
            *msg = gQueue.front();
            if (remove) gQueue.pop_front();
            return true;
        }
        if (gQuit) {
            *msg = MSG();
            msg->message = WM_QUIT;
            msg->wParam = (WPARAM)gQuitCode;
            if (remove) gQuit = false;
            return true;
        }
    }
    for (Window* w : gWindows)
        if (paintable(w)) {
            *msg = MSG();
            msg->hwnd = w;
            msg->message = WM_PAINT;
            msg->time = now();
            return true;
        }
    for (auto& t : gTimers)
        if (t.due) {
            *msg = MSG();
            msg->hwnd = t.h;
            msg->message = WM_TIMER;
            msg->wParam = t.id;
            msg->lParam = (LPARAM)t.proc;
            msg->time = now();
            if (remove) t.due = false;
            return true;
        }
    return false;
}
int waitMs()   // (until the next timer or key repeat: -1, none)
{
    std::optional<Clock::time_point> next;
    for (auto& t : gTimers) next = next ? std::min(*next, t.next) : t.next;
    if (gRepeatKey) next = next ? std::min(*next, gRepeatAt) : gRepeatAt;
    if (!next) return -1;
    return (int)std::clamp<int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(*next - Clock::now()).count() + 1, 0, 1 << 30);
}
void ticked()   // (timers due, a held key repeated)
{
    const auto t = Clock::now();
    for (auto& x : gTimers)
        if (t >= x.next) {
            x.due = true;
            while (x.next <= t) x.next += x.every;
        }
    if (gRepeatKey && t >= gRepeatAt) {
        if (Window* w = keyTarget()) keyEvent(w, gRepeatKey, true, true);
        gRepeatAt += std::chrono::milliseconds(1000 / std::max(1, gWl.repeatRate));
    }
}
// the display's events read and handled (Wayland's: its input becomes messages), the session bus's (the global menu's,
// win32ui_appmenu.h), the program's fds, the wakeups drained - waiting, when asked, for any of them or the next timer
void pump(bool wait)
{
    wl_display* d = connected() ? gWl.display : nullptr;
    if (d) {
        while (wl_display_prepare_read(d) != 0) wl_display_dispatch_pending(d);
        wl_display_flush(d);
    }
    std::vector<pollfd> fds = { { gWake, POLLIN, 0 }, { d ? wl_display_get_fd(d) : -1, POLLIN, 0 } };   // (a negative fd: not polled)
    for (const auto& f : gFdWatches) fds.push_back({ f.posted ? -1 : f.fd, POLLIN, 0 });
    win32ui::appmenu::addPollFds(fds);
    poll(fds.data(), fds.size(), wait ? waitMs() : 0);
    for (size_t i = 0; i < gFdWatches.size(); ++i)
        if (fds[2 + i].revents & (POLLIN | POLLHUP | POLLERR)) {
            gFdWatches[i].posted = true;
            PostMessageW(gFdWatches[i].h, gFdWatches[i].msg, (WPARAM)gFdWatches[i].fd, 0);
        }
    win32ui::appmenu::handle(fds);
    if (d) {
        if (fds[1].revents & POLLIN) wl_display_read_events(d);
        else wl_display_cancel_read(d);
        if (wl_display_dispatch_pending(d) < 0) {   // (the connection lost - the compositor ended - or a protocol error: the program told to end)
            const int e = wl_display_get_error(d);
            std::fprintf(stderr, "win32ui: the Wayland connection ended: %s (%d)\n", e == EPROTO ? "a protocol error" : std::strerror(e), e);
            PostQuitMessage(1);
        }
    }
    if (fds[0].revents & POLLIN) {
        uint64_t n;
        if (read(gWake, &n, sizeof n) < 0) n = 0;
    }
    ticked();
}
}
WINBOOL GetMessageW(MSG* msg, HWND, UINT, UINT)
{
    for (;;) {
        pump(false);   // (what the display has ready: input becomes messages)
        if (nextMessage(msg, true)) return msg->message != WM_QUIT;
        pump(true);
    }
}
WINBOOL PeekMessageW(MSG* msg, HWND, UINT, UINT, UINT remove)
{
    pump(false);
    return nextMessage(msg, remove & PM_REMOVE) ? TRUE : FALSE;
}
static thread_local bool dispatchingKeyboard = false;

WINBOOL TranslateMessage(const MSG*) { return FALSE; }   // (the characters were queued with their keys)
LRESULT DispatchMessageW(const MSG* msg)
{
    if (msg->message == WM_TIMER && msg->lParam) {
        ((TIMERPROC)msg->lParam)(msg->hwnd, WM_TIMER, msg->wParam, msg->time);
        return 0;
    }
    if (!msg->hwnd) return 0;
    for (auto& f : gFdWatches)   // (a watched fd's message handled: watched again)
        if (f.posted && f.h == msg->hwnd && f.msg == msg->message && (WPARAM)f.fd == msg->wParam) f.posted = false;
    if (msg->message == WM_PAINT) {   // (validated first, as BeginPaint does: what the paint invalidates - a motion's next frame - stands)
        Window* w = W(msg->hwnd);
        if (!w) return 0;
        w->dirty = false;
        const LRESULT r = send(w, WM_PAINT, 0, 0);
        if (W(msg->hwnd)) fillUnpainted(w);
        return r;
    }
    struct RestoreInput {
        bool previous;
        ~RestoreInput() { dispatchingKeyboard = previous; }
    } restore{ std::exchange(dispatchingKeyboard, msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) };
    return send(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}
WINBOOL ShowWindow(HWND h, int cmd)
{
    Window* w = W(h);
    if (!w) return FALSE;
    const bool was = w->visible;
    if (w->edit || w->messageOnly) {
        w->visible = cmd != SW_HIDE;
        return was;
    }
    switch (cmd) {
    case SW_HIDE:
        unmap(w);
        w->visible = false;
        return was;
    case SW_MINIMIZE:
    case SW_SHOWMINIMIZED:
        if (w->toplevel) xdg_toplevel_set_minimized(w->toplevel);
        return was;
    case SW_SHOWMAXIMIZED:
        w->wantMaximized = true;
        if (w->toplevel) xdg_toplevel_set_maximized(w->toplevel);
        break;
    case SW_RESTORE:
        w->wantMaximized = false;
        if (w->toplevel && w->maximized) xdg_toplevel_unset_maximized(w->toplevel);
        if (w->toplevel && w->fullscreen) xdg_toplevel_unset_fullscreen(w->toplevel);
        break;
    default: break;
    }
    w->visible = true;
    w->dirty = true;
    map(w);
    return was;
}
WINBOOL UpdateWindow(HWND h)
{
    Window* w = W(h);
    if (w && paintable(w)) {
        w->dirty = false;
        send(w, WM_PAINT, 0, 0);
    }
    return TRUE;
}
WINBOOL SetWindowPos(HWND h, HWND, int x, int y, int cx, int cy, UINT flags)
{
    Window* w = W(h);
    if (!w) return FALSE;
    const double s = w->edit && W(w->parent) ? W(w->parent)->scale() : w->scale();
    if (!(flags & SWP_NOMOVE)) {
        w->x = x;
        w->y = y;
    }
    const bool resize = !(flags & SWP_NOSIZE) && (std::lround(w->w * s) != cx || std::lround(w->h * s) != cy);
    if (resize) {   // (the program sizes a window not maximized; the compositor takes the next frame's size)
        w->w = std::max<double>(std::max(1, cx) / s, w->minW);
        w->h = std::max<double>(std::max(1, cy) / s, w->minH);
        keepNormalSize(w);
        if (w->layer) {
            zwlr_layer_surface_v1_set_size(w->layer, (w->layerAs->anchors & 12) == 12 ? 0 : (uint32_t)std::lround(w->w), (w->layerAs->anchors & 3) == 3 ? 0 : (uint32_t)std::lround(w->h));
            wl_surface_commit(w->surface);
        }
        if (!w->edit) sized(w);
    }
    if (w->popup && (resize || !(flags & SWP_NOMOVE)) && xdg_popup_get_version(w->popup) >= 3)
        if (Window* p = W(w->parent)) {
            xdg_positioner* pos = positionerOf(w, p);
            xdg_popup_reposition(w->popup, pos, 0);
            xdg_positioner_destroy(pos);
        }
    if ((flags & SWP_FRAMECHANGED) && w->toplevel) {   // (the app's own frame now, or the compositor's)
        askFrame(w);
        w->dirty = true;
    }
    if (flags & SWP_SHOWWINDOW) ShowWindow(h, flags & SWP_NOACTIVATE ? SW_SHOWNA : SW_SHOW);
    if (flags & SWP_HIDEWINDOW) ShowWindow(h, SW_HIDE);
    return TRUE;
}
WINBOOL MoveWindow(HWND h, int x, int y, int w, int hgt, WINBOOL) { return SetWindowPos(h, nullptr, x, y, w, hgt, SWP_NOZORDER); }
WINBOOL GetWindowRect(HWND h, RECT* r)
{
    Window* w = W(h);
    if (!w || !r) return FALSE;
    POINT o{ 0, 0 };
    ClientToScreen(h, &o);
    const double s = w->edit && W(w->parent) ? W(w->parent)->scale() : w->scale();
    *r = { o.x, o.y, o.x + (LONG)std::lround(w->w * s), o.y + (LONG)std::lround(w->h * s) };
    return TRUE;
}
WINBOOL IsZoomed(HWND h)
{
    Window* w = W(h);
    return w && w->maximized;
}
WINBOOL IsIconic(HWND) { return FALSE; }   // (Wayland tells no window it is minimised)
WINBOOL IsWindowVisible(HWND h)
{
    Window* w = W(h);
    return w && w->visible;
}
WINBOOL SetWindowTextW(HWND h, LPCWSTR t)
{
    Window* w = W(h);
    if (!w) return FALSE;
    w->text = t ? t : L"";
    if (w->toplevel) xdg_toplevel_set_title(w->toplevel, utf8(w->text).c_str());
    return TRUE;
}
int GetWindowTextW(HWND h, LPWSTR out, int max)
{
    Window* w = W(h);
    if (!w || !out || max <= 0) return 0;
    const int n = std::min((int)w->text.size(), max - 1);
    std::wmemcpy(out, w->text.data(), (size_t)n);
    out[n] = 0;
    return n;
}
int GetWindowTextLengthW(HWND h)
{
    Window* w = W(h);
    return w ? (int)w->text.size() : 0;
}
int GetClassNameW(HWND h, LPWSTR out, int max)
{
    Window* w = W(h);
    if (!w || max <= 0) return 0;
    const int n = std::min((int)w->cls.size(), max - 1);
    std::wmemcpy(out, w->cls.data(), (size_t)n);
    out[n] = 0;
    return n;
}
int GetDlgCtrlID(HWND h)
{
    Window* w = W(h);
    return w ? w->id : 0;
}
LONG_PTR SetWindowLongPtrW(HWND h, int i, LONG_PTR v)
{
    Window* w = W(h);
    if (!w) return 0;
    LONG_PTR old = 0;
    if (i == GWL_EXSTYLE) {
        old = (LONG_PTR)w->exStyle;
        w->exStyle = (DWORD)v;
    } else if (i == GWL_STYLE) {
        old = (LONG_PTR)w->style;
        w->style = (DWORD)v;
    } else if (i == GWLP_USERDATA) {
        old = w->userdata;
        w->userdata = v;
    } else if (i == GWLP_WNDPROC) {
        old = (LONG_PTR)w->proc;
        w->proc = (WNDPROC)v;
    } else if (i == GWLP_ID) {
        old = w->id;
        w->id = (int)v;
    }
    return old;
}
LONG_PTR GetWindowLongPtrW(HWND h, int i)
{
    Window* w = W(h);
    if (!w) return 0;
    return i == GWL_EXSTYLE ? (LONG_PTR)w->exStyle : i == GWL_STYLE ? (LONG_PTR)w->style : i == GWLP_USERDATA ? w->userdata : i == GWLP_WNDPROC ? (LONG_PTR)w->proc : i == GWLP_ID ? w->id : 0;
}
WINBOOL InvalidateRect(HWND h, const RECT*, WINBOOL)
{
    if (!h) {
        for (Window* w : gWindows) w->dirty = true;
        return TRUE;
    }
    Window* w = W(h);
    if (!w) return FALSE;
    w->dirty = true;
    if (std::this_thread::get_id() != gMainThread) wake();
    return TRUE;
}
WINBOOL ValidateRect(HWND h, const RECT*)
{
    Window* w = W(h);
    if (w) w->dirty = false;
    return TRUE;
}
WINBOOL RedrawWindow(HWND h, const RECT* r, void*, UINT flags)
{
    InvalidateRect(h, r, FALSE);
    if (flags & RDW_UPDATENOW) UpdateWindow(h);
    return TRUE;
}
HDC BeginPaint(HWND h, PAINTSTRUCT* ps)
{
    Window* w = W(h);
    if (w) w->dirty = false;
    static HDC__ dc;
    dc.window = h;
    if (ps) {
        ps->hdc = &dc;
        GetClientRect(h, &ps->rcPaint);
    }
    return &dc;
}
WINBOOL EndPaint(HWND, const PAINTSTRUCT*) { return TRUE; }
UINT_PTR SetTimer(HWND h, UINT_PTR id, UINT ms, TIMERPROC proc)
{
    std::erase_if(gTimers, [h, id](const Timer& t) { return t.h == h && t.id == id; });
    Timer t;
    t.h = h;
    t.id = id ? id : (UINT_PTR)(gTimers.size() + 1000);
    t.proc = proc;
    t.every = std::chrono::milliseconds(std::max<UINT>(ms, 1));   // (a millisecond: an animation's tick on a fast display)
    t.next = Clock::now() + t.every;
    gTimers.push_back(t);
    return t.id;
}
WINBOOL KillTimer(HWND h, UINT_PTR id)
{
    return std::erase_if(gTimers, [h, id](const Timer& t) { return t.h == h && t.id == id; }) ? TRUE : FALSE;
}
WINBOOL ClientToScreen(HWND h, POINT* p)
{
    Window* w = W(h);
    if (!w || !p) return FALSE;
    const Window* top = w->edit && W(w->parent) ? W(w->parent) : nullptr;   // (an EDIT: within its parent's client area)
    p->x += (LONG)std::lround(w->x + (top ? top->x : 0));
    p->y += (LONG)std::lround(w->y + (top ? top->y : 0));
    return TRUE;
}
WINBOOL ScreenToClient(HWND h, POINT* p)
{
    Window* w = W(h);
    if (!w || !p) return FALSE;
    POINT o{ 0, 0 };
    ClientToScreen(h, &o);
    p->x -= o.x;
    p->y -= o.y;
    return TRUE;
}
int MapWindowPoints(HWND from, HWND to, POINT* pts, UINT n)
{
    for (UINT i = 0; i < n; ++i) {
        if (from) ClientToScreen(from, &pts[i]);
        if (to) ScreenToClient(to, &pts[i]);
    }
    return 0;
}
WINBOOL GetCursorPos(POINT* p)
{
    Window* w = gWl.pointerOver;
    p->x = w ? (LONG)std::lround(w->x + gWl.px * w->scale()) : 0;
    p->y = w ? (LONG)std::lround(w->y + gWl.py * w->scale()) : 0;
    return w != nullptr;
}
WINBOOL SetCursorPos(int, int) { return FALSE; }   // (a Wayland client cannot move the pointer: win32ui::lockPointer holds it instead)
int ShowCursor(WINBOOL show)
{
    gCursorShown += show ? 1 : -1;
    applyCursor();
    return gCursorShown;
}
HCURSOR LoadCursor(HINSTANCE, LPCWSTR id)
{
    for (auto& s : kShapes)
        if (s.id == (uintptr_t)id) return (HCURSOR)&s;
    return (HCURSOR)&kShapes[0];
}
HCURSOR SetCursor(HCURSOR c)
{
    const HCURSOR old = gCursor;
    if (c && c != gCursor) {
        gCursor = c;
        applyCursor();
    }
    return old;
}
HWND SetCapture(HWND h)   // (the compositor sends a held button's moves to the window it was pressed on: capture is bookkeeping)
{
    HWND old = gCapture;
    gCapture = h;
    return old;
}
WINBOOL ReleaseCapture()
{
    HWND old = gCapture;
    gCapture = nullptr;
    if (old) send(old, WM_CAPTURECHANGED, 0, 0);
    return TRUE;
}
HWND GetCapture() { return gCapture; }
HWND SetFocus(HWND h)
{
    HWND old = gFocus;
    if (W(h)) gFocus = h;
    return old;
}
HWND GetFocus() { return gFocus; }
HWND GetForegroundWindow()
{
    for (Window* w : gWindows)
        if (w->activated) return w;
    return nullptr;
}
WINBOOL SetForegroundWindow(HWND h)   // (a Wayland client cannot take the focus: true when it has it)
{
    Window* w = W(h);
    return w && w->activated;
}
SHORT GetKeyState(int vk)
{
    bool down = false;
    switch (vk) {
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT: down = modifier(XKB_MOD_NAME_SHIFT); break;
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL: down = modifier(XKB_MOD_NAME_CTRL); break;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU: down = modifier(XKB_MOD_NAME_ALT); break;
    case win32ui::vk::kLWin:
    case win32ui::vk::kRWin: down = modifier(XKB_MOD_NAME_LOGO); break;   // (Super: the Command key)
    case VK_LBUTTON: down = gWl.buttons & MK_LBUTTON; break;
    case VK_RBUTTON: down = gWl.buttons & MK_RBUTTON; break;
    case VK_MBUTTON: down = gWl.buttons & MK_MBUTTON; break;
    case VK_CAPITAL: return gWl.state && xkb_state_mod_name_is_active(gWl.state, XKB_MOD_NAME_CAPS, XKB_STATE_MODS_LOCKED) > 0 ? 1 : 0;
    default: down = gKeysDown.count(vk) != 0;
    }
    return down ? (SHORT)0x8000 : 0;
}
SHORT GetAsyncKeyState(int vk) { return GetKeyState(vk); }
UINT GetDoubleClickTime() { return 400; }   // (the desktop's own setting not given to Wayland clients: GTK's default)
namespace {
RECT monitorRect()   // (the first output's, pixels - DPI-unaware: its surface units - from the screen's origin)
{
    connected();
    const Output* o = gWl.outputs.empty() ? nullptr : gWl.outputs.front().get();
    const int k = !o ? 1 : gUnaware ? o->scale : 1;
    return { 0, 0, o ? o->w / k : 1920, o ? o->h / k : 1080 };
}
}
int GetSystemMetrics(int i)
{
    const RECT m = monitorRect();
    switch (i) {
    case SM_CXSCREEN: return m.right;
    case SM_CYSCREEN: return m.bottom;
    case SM_CXICON:
    case SM_CYICON: return 32;
    case SM_CXSMICON:
    case SM_CYSMICON: return 16;
    case SM_CXDRAG:
    case SM_CYDRAG: return (int)(4 * (gUnaware ? 1 : outputScale()));
    }
    return 0;
}
WINBOOL SystemParametersInfoW(UINT what, UINT, void* out, UINT)   // (the work area: the compositor's bounds for a window, if it gave any - its panels' room left out)
{
    if (what != SPI_GETWORKAREA || !out) return FALSE;
    RECT r = monitorRect();
    for (Window* w : gWindows)
        if (w->boundsW > 0 && w->boundsH > 0) r = { 0, 0, (LONG)std::lround(w->boundsW * w->scale()), (LONG)std::lround(w->boundsH * w->scale()) };
    *(RECT*)out = r;
    return TRUE;
}
void* SetProcessDpiAwarenessContext(void* c)
{
    gUnaware = c == DPI_AWARENESS_CONTEXT_UNAWARE;
    return nullptr;
}
void* SetThreadDpiAwarenessContext(void* c)
{
    gUnaware = c == DPI_AWARENESS_CONTEXT_UNAWARE;
    return nullptr;
}
// (the scale a new window is made at - setInitialBounds' - so the outputs are read first: asked before any window, a
//  program sizing its first one in pixels for this DPI would otherwise get 96 and a window a scale too small)
UINT GetDpiForSystem()
{
    connected();
    return (UINT)(96 * (gUnaware ? 1 : outputScale()));
}
WINBOOL TrackMouseEvent(TRACKMOUSEEVENT* t)
{
    if (Window* w = t ? W(t->hwndTrack) : nullptr) w->trackLeave = (t->dwFlags & TME_LEAVE) != 0;
    return TRUE;
}
DWORD GetWindowThreadProcessId(HWND, DWORD* pid)
{
    if (pid) *pid = (DWORD)getpid();
    return GetCurrentThreadId();
}
WINBOOL GetMonitorInfoW(HMONITOR, MONITORINFO* mi)
{
    if (!mi) return FALSE;
    mi->rcMonitor = monitorRect();
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi->rcWork, 0);
    return TRUE;
}
HMONITOR MonitorFromWindow(HWND, DWORD) { return (HMONITOR)1; }
// TODO(linux): a message box of its own (a small window drawn here) - until then the message goes to stderr and the
// answer is the cautious one: Cancel where there is one, else No, else OK
int MessageBoxW(HWND, LPCWSTR text, LPCWSTR caption, UINT type)
{
    std::fprintf(stderr, "win32ui: %s: %s\n", utf8(caption ? caption : L"").c_str(), utf8(text ? text : L"").c_str());
    const UINT kind = type & 0xF;
    return kind == MB_OKCANCEL || kind == MB_YESNOCANCEL ? IDCANCEL : kind == MB_YESNO ? IDNO : IDOK;
}
HRESULT DwmFlush() { return S_OK; }   // (the display's pace is each window's frame callbacks: WM_PAINT waits for them)
int FillRect(HDC, const RECT*, HBRUSH) { return 1; }   // (the window's own background: its class's, shown until it paints)

// ---- menus: data -----------------------------------------------------------------------------------------------------
struct HMENU__ {
    struct Item {
        UINT flags = 0;
        UINT_PTR id = 0;
        std::wstring text;
    };
    std::vector<Item> items;
};
HMENU CreatePopupMenu() { return new HMENU__; }
WINBOOL AppendMenuW(HMENU m, UINT flags, UINT_PTR id, LPCWSTR text)
{
    if (!m) return FALSE;
    m->items.push_back({ flags, id, (flags & MF_SEPARATOR) || !text ? L"" : text });
    return TRUE;
}
WINBOOL DestroyMenu(HMENU m)
{
    if (!m) return FALSE;
    for (auto& it : m->items)
        if (it.flags & MF_POPUP) DestroyMenu((HMENU)it.id);
    delete m;
    return TRUE;
}
int GetMenuItemCount(HMENU m) { return m ? (int)m->items.size() : -1; }
WINBOOL GetMenuItemInfoW(HMENU m, UINT i, WINBOOL byPosition, MENUITEMINFOW* mi)
{
    if (!m || !mi) return FALSE;
    const HMENU__::Item* it = nullptr;
    if (byPosition) {
        if (i < m->items.size()) it = &m->items[i];
    } else
        for (auto& x : m->items)
            if (!(x.flags & MF_POPUP) && x.id == i) it = &x;
    if (!it) return FALSE;
    if (mi->fMask & MIIM_FTYPE) mi->fType = it->flags & MF_SEPARATOR ? MFT_SEPARATOR : MFT_STRING;
    if (mi->fMask & MIIM_STATE) mi->fState = (it->flags & MF_CHECKED ? MFS_CHECKED : 0) | (it->flags & (MF_GRAYED | MF_DISABLED) ? MFS_DISABLED : 0);
    if (mi->fMask & MIIM_ID) mi->wID = it->flags & MF_POPUP ? 0 : (UINT)it->id;
    if (mi->fMask & MIIM_SUBMENU) mi->hSubMenu = it->flags & MF_POPUP ? (HMENU)it->id : nullptr;
    if (mi->fMask & MIIM_STRING) {
        if (mi->dwTypeData && mi->cch > 0) {
            const UINT n = std::min<UINT>((UINT)it->text.size(), mi->cch - 1);
            std::wmemcpy(mi->dwTypeData, it->text.data(), n);
            mi->dwTypeData[n] = 0;
            mi->cch = n;
        } else mi->cch = (UINT)it->text.size();
    }
    return TRUE;
}

// ---- GDI: fonts and colours for EDITs -------------------------------------------------------------------------------
namespace {
struct FontFace {   // (an HFONT's face, as fontconfig matched it, and its metrics at its size: pixels)
    std::wstring family;
    double ascent = 0, descent = 0, leading = 0;
};
}
HFONT__::~HFONT__() { delete (FontFace*)font; }
HFONT CreateFontW(int height, int, int, int, int weight, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCWSTR face)
{
    auto* f = new HFONT__;
    f->face = face ? face : L"";
    f->px = std::abs(height);   // (the em, as LOGFONT's negative height - pixels, at the window's DPI)
    f->weight = weight ? weight : FW_NORMAL;
    auto* m = new FontFace;
    f->font = m;
    FcPattern* want = FcPatternCreate();
    FcPatternAddString(want, FC_FAMILY, (const FcChar8*)(f->face.empty() || _wcsicmp(f->face.c_str(), L"Segoe UI") == 0 ? "sans-serif" : utf8(f->face).c_str()));
    FcPatternAddInteger(want, FC_WEIGHT, FcWeightFromOpenType(f->weight));
    FcConfigSubstitute(nullptr, want, FcMatchPattern);
    FcDefaultSubstitute(want);
    FcResult r;
    FcPattern* got = FcFontMatch(nullptr, want, &r);
    FcPatternDestroy(want);
    if (!got) return f;
    static FT_Library ft = [] {
        FT_Library l = nullptr;
        FT_Init_FreeType(&l);
        return l;
    }();
    FcChar8 *family = nullptr, *file = nullptr;
    int index = 0;
    FcPatternGetInteger(got, FC_INDEX, 0, &index);
    if (FcPatternGetString(got, FC_FAMILY, 0, &family) == FcResultMatch) m->family = fromUtf8((const char*)family);
    FT_Face matched = nullptr;
    if (FcPatternGetString(got, FC_FILE, 0, &file) == FcResultMatch && FT_New_Face(ft, (const char*)file, index & 0xffff, &matched) == 0) {   // (its horizontal header's metrics)
        const double k = (double)std::max(1, f->px) / matched->units_per_EM;
        m->ascent = matched->ascender * k;
        m->descent = -matched->descender * k;
        m->leading = std::max(0.0, (matched->height - matched->ascender + matched->descender) * k);
        FT_Done_Face(matched);
    }
    FcPatternDestroy(got);
    return f;
}
HBRUSH CreateSolidBrush(COLORREF c)
{
    auto* b = new HBRUSH__;
    b->colour = c;
    return b;
}
WINBOOL DeleteObject(HGDIOBJ o)
{
    delete o;
    return TRUE;
}
HDC GetDC(HWND h)
{
    auto* dc = new HDC__;
    dc->window = h;
    return dc;
}
int ReleaseDC(HWND, HDC dc)
{
    delete dc;
    return 1;
}
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o)
{
    if (!dc) return nullptr;
    HGDIOBJ old = dc->selected;
    dc->selected = o;
    return old;
}
COLORREF SetTextColor(HDC dc, COLORREF c)
{
    if (!dc) return 0;
    const COLORREF o = dc->text;
    dc->text = c;
    return o;
}
COLORREF SetBkColor(HDC dc, COLORREF c)
{
    if (!dc) return 0;
    const COLORREF o = dc->back;
    dc->back = c;
    return o;
}
WINBOOL GetTextMetricsW(HDC dc, TEXTMETRICW* tm)
{
    auto* f = dc ? dynamic_cast<HFONT__*>(dc->selected) : nullptr;
    if (!f || !f->font || !tm) return FALSE;
    const auto* m = (const FontFace*)f->font;
    *tm = TEXTMETRICW();
    tm->tmAscent = (LONG)std::ceil(m->ascent);
    tm->tmDescent = (LONG)std::ceil(m->descent);
    tm->tmHeight = tm->tmAscent + tm->tmDescent;
    tm->tmExternalLeading = (LONG)std::lround(m->leading);
    tm->tmWeight = f->weight;
    tm->tmAveCharWidth = (LONG)std::lround(f->px * .5);
    return TRUE;
}
int GetTextFaceW(HDC dc, int n, LPWSTR out)
{
    auto* f = dc ? dynamic_cast<HFONT__*>(dc->selected) : nullptr;
    if (!f || !f->font || n <= 0) return 0;
    const std::wstring& name = ((const FontFace*)f->font)->family;
    const int k = std::min((int)name.size(), n - 1);
    std::wmemcpy(out, name.data(), (size_t)k);
    out[k] = 0;
    return k;
}
HANDLE AddFontMemResourceEx(void* data, DWORD size, void*, DWORD* fonts)   // (the program's font for fontconfig: written out, added as its own)
{
    static int count = 0;
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    const std::string path = std::string(run && *run ? run : "/tmp") + "/win32ui-font-" + std::to_string(getpid()) + "-" + std::to_string(++count);
    FILE* f = std::fopen(path.c_str(), "wb");
    const bool written = f && std::fwrite(data, 1, size, f) == size;
    if (f) std::fclose(f);
    const bool ok = written && FcConfigAppFontAddFile(nullptr, (const FcChar8*)path.c_str());
    if (fonts) *fonts = ok ? 1 : 0;
    return ok ? (HANDLE)1 : nullptr;
}

// ---- the clipboard: the selection - CF_UNICODETEXT (an HGLOBAL of wide characters) its UTF-8 text, CF_HDROP (an HDROP:
// its files) its text/uri-list, "Preferred DropEffect" (an HGLOBAL DWORD: DROPEFFECT_MOVE for cut files) GNOME's cut line
WINBOOL OpenClipboard(HWND) { return connected() && gWl.dataDevice; }
WINBOOL EmptyClipboard()   // (the program the clipboard's: what it sets next offered as one when it closes it)
{
    gPending = {};
    gPutting = true;
    return TRUE;
}
WINBOOL CloseClipboard()
{
    if (!std::exchange(gPutting, false)) return TRUE;
    if (gSource) wl_data_source_destroy(gSource);
    gSource = nullptr;
    gClip = std::move(gPending);
    gClipPayload = payloadOf(gClip);
    if (!gClipPayload.empty()) gSource = sourceOf(gClipPayload, false);
    wl_data_device_set_selection(gWl.dataDevice, gSource, gWl.serial);   // (the last input's serial: the user's copy; none put: emptied)
    wl_display_flush(gWl.display);
    return TRUE;
}
HANDLE SetClipboardData(UINT format, HANDLE data)
{
    if (!data || !gWl.dataDevice) return nullptr;
    gPutting = true;   // (without EmptyClipboard too, as Windows takes it)
    if (format == CF_UNICODETEXT) {
        auto* g = (Global*)data;
        std::wstring s;
        for (size_t i = 0; i + sizeof(wchar_t) <= g->bytes.size(); i += sizeof(wchar_t)) {
            wchar_t c;
            std::memcpy(&c, &g->bytes[i], sizeof c);
            if (!c) break;
            s += c;
        }
        gPending.text = s;
        delete g;   // (the clipboard owns it, as Windows')
    } else if (format == CF_HDROP) {
        gPending.files = ((HDROP)data)->files;
        delete (HDROP)data;
    } else if (format == kDropEffectFormat) {
        auto* g = (Global*)data;
        if (g->bytes.size() >= sizeof(DWORD)) std::memcpy(&gPending.effect, g->bytes.data(), sizeof(DWORD));
        delete g;
    } else return nullptr;
    return data;
}
namespace {
std::optional<std::string> offered(const char* type)   // (the selection's bytes of that type, if it has them)
{
    if (!gSelection || !gOffers[gSelection].types.count(type)) return {};
    return received(gSelection, type);
}
std::optional<std::wstring> clipboardText()
{
    if (gSource) return gClip.text ? gClip.text : gClip.files ? std::optional(fromUtf8(gClipPayload[kTextTypes[0]])) : std::nullopt;
    for (const char* t : kTextTypes)
        if (auto s = offered(t)) return fromUtf8(*s);
    return {};
}
std::optional<std::vector<std::wstring>> clipboardFiles()   // (a uri-list's, else GNOME's list - its URIs after the cut or copy line)
{
    if (gSource) return gClip.files;
    if (auto s = offered(kUriList)) return filesOf(*s);
    if (auto s = offered(kGnomeFiles)) return filesOf(s->substr(std::min(s->size(), s->find('\n'))));
    return {};
}
DWORD clipboardEffect()
{
    if (gSource) return gClip.effect;
    const auto s = offered(kGnomeFiles);
    return s && s->rfind("cut", 0) == 0 ? DROPEFFECT_MOVE : DROPEFFECT_COPY;
}
}
HANDLE GetClipboardData(UINT format)
{
    if (!gWl.dataDevice) return nullptr;
    if (format == CF_UNICODETEXT) {
        const auto w = clipboardText();
        if (!w) return nullptr;
        if (gClipboardText) GlobalFree(gClipboardText);
        gClipboardText = GlobalAlloc(GMEM_MOVEABLE, (w->size() + 1) * sizeof(wchar_t));
        std::memcpy(GlobalLock(gClipboardText), w->c_str(), (w->size() + 1) * sizeof(wchar_t));
        return gClipboardText;
    }
    if (format == CF_HDROP) {
        auto files = clipboardFiles();
        if (!files || files->empty()) return nullptr;
        delete gClipboardFiles;
        gClipboardFiles = new HDROP__{ std::move(*files) };
        return gClipboardFiles;
    }
    if (format == kDropEffectFormat && clipboardFiles()) {
        if (!gClipboardEffect) gClipboardEffect = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
        const DWORD e = clipboardEffect();
        std::memcpy(GlobalLock(gClipboardEffect), &e, sizeof e);
        return gClipboardEffect;
    }
    return nullptr;
}
UINT RegisterClipboardFormatW(LPCWSTR name) { return name && std::wstring_view(name) == L"Preferred DropEffect" ? kDropEffectFormat : 0; }
HRESULT RegisterDragDrop(HWND h, IDropTarget* t)
{
    Window* w = W(h);
    if (!w || w->edit) return E_INVALIDARG;
    w->drop = t;
    return S_OK;
}
HRESULT RevokeDragDrop(HWND h)
{
    Window* w = W(h);
    if (!w) return E_INVALIDARG;
    w->drop = nullptr;
    return S_OK;
}

// ---- win32ui_wayland.h ----------------------------------------------------------------------------------------------
bool win32ui::setOpacity(HWND h, double alpha)
{
    Window* w = W(h);
    if (!w || w->edit || w->messageOnly || !connected()) return false;
    w->opacity = std::clamp(alpha, 0.0, 1.0);
    if (!gWl.alphaModifier) return false;
    if (w->alpha && w->surface) {   // (double-buffered: it takes effect with the surface's next commit)
        wp_alpha_modifier_surface_v1_set_multiplier(w->alpha, (uint32_t)std::lround(w->opacity * 4294967295.0));
        wl_surface_commit(w->surface);
    }
    return true;
}
void win32ui::setSmoke(HWND h, double amount)
{
    Window* w = W(h);
    if (!w || w->edit || w->messageOnly) return;
    w->smokeAmount = (float)std::clamp(amount, 0.0, 1.0);
    InvalidateRect(h, nullptr, FALSE);
}
void win32ui::awaitFrame(HWND h)
{
    Window* w = W(h);
    if (!w || !w->surface || !w->mapped || w->frame) return;
    w->askFrame();
    wl_surface_commit(w->surface);
}
std::string win32ui::activationToken(HWND h)
{
    Window* w = W(h);
    if (!w || !w->surface || !gWl.activation) return {};
    std::string token;
    // (on a queue of its own: the answer waited for here dispatches nothing else)
    wl_event_queue* queue = wl_display_create_queue(gWl.display);
    auto* manager = (xdg_activation_v1*)wl_proxy_create_wrapper(gWl.activation);
    wl_proxy_set_queue((wl_proxy*)manager, queue);
    xdg_activation_token_v1* t = xdg_activation_v1_get_activation_token(manager);
    static const xdg_activation_token_v1_listener listener = { [](void* to, xdg_activation_token_v1*, const char* s) { *(std::string*)to = s; } };
    xdg_activation_token_v1_add_listener(t, &listener, &token);
    if (gWl.seat) xdg_activation_token_v1_set_serial(t, gWl.serial, gWl.seat);
    xdg_activation_token_v1_set_surface(t, w->surface);
    xdg_activation_token_v1_commit(t);
    wl_display_roundtrip_queue(gWl.display, queue);
    xdg_activation_token_v1_destroy(t);
    wl_proxy_wrapper_destroy(manager);
    wl_event_queue_destroy(queue);
    return token;
}
bool win32ui::activate(HWND h, const std::string& token)
{
    Window* w = W(h);
    if (!w || !w->surface || !gWl.activation || token.empty()) return false;
    xdg_activation_v1_activate(gWl.activation, token.c_str(), w->surface);
    return true;
}
bool win32ui::setLayer(HWND h, const Layer& layer)
{
    Window* w = W(h);
    if (!w || w->edit || w->surface || !connected() || !gWl.layerShell) return false;
    w->layerAs = layer;
    return true;
}
void win32ui::setInputRegion(HWND h, std::optional<std::vector<InputRect>> region)
{
    Window* w = W(h);
    if (!w || !w->layerAs || w->inputRegion == region) return;
    w->inputRegion = std::move(region);
    if (!w->layer) return;   // (given as its surface is made)
    placeInputRegion(w);
    wl_surface_commit(w->surface);   // (now, not with a next frame: nothing drawn need have changed)
}
void win32ui::setMenu(HWND h, HMENU menu)
{
    Window* w = W(h);
    if (!w || w->edit || w->messageOnly) return;
    w->menu = menu;
    connected();   // (the program's app id: its display's)
    const HWND shown = appmenu::window();
    if (!menu) appmenu::forget(h);
    else if (w->activated || !shown || shown == h) appmenu::show(h, menu, w->app());
}
bool win32ui::startDrag(HWND h, const std::vector<std::wstring>& files, DWORD allowed)
{
    Window* w = W(h);
    if (!w || !w->surface || !gWl.dataDevice || !(gWl.buttons & MK_LBUTTON) || files.empty()) return false;
    if (gDragOut.source) dragEnded(DROPEFFECT_NONE);
    gDragOut.payload = payloadOf({ {}, files, DROPEFFECT_COPY });
    gDragOut.payload.erase(kGnomeFiles);   // (a clipboard's: a drag's action is the compositor's)
    gDragOut.source = sourceOf(gDragOut.payload, true);
    gDragOut.from = h;
    gDragOut.action = 0;
    if (wl_data_source_get_version(gDragOut.source) >= 3)
        wl_data_source_set_actions(gDragOut.source,
                                   (allowed & DROPEFFECT_COPY ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : 0) | (allowed & DROPEFFECT_MOVE ? WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE : 0));
    wl_data_device_start_drag(gWl.dataDevice, gDragOut.source, w->surface, nullptr, gWl.pressSerial);
    gWl.buttons &= ~MK_LBUTTON;   // (the compositor's drag has the button now: no release comes)
    wl_display_flush(gWl.display);
    return true;
}
DWORD win32ui::dropEffect() { return gDropEffect; }
void win32ui::watchFd(int fd, HWND h, UINT msg)
{
    unwatchFd(fd);
    if (fd >= 0 && W(h)) gFdWatches.push_back({ fd, h, msg });
}
void win32ui::unwatchFd(int fd)
{
    std::erase_if(gFdWatches, [fd](const FdWatch& f) { return f.fd == fd; });
}
void win32ui::setAppId(HWND h, const std::string& id)
{
    Window* w = W(h);
    if (!w || w->edit || w->messageOnly) return;
    w->appId = id;
    if (w->toplevel) xdg_toplevel_set_app_id(w->toplevel, w->app().c_str());   // (shown already: the compositor told now)
    if (w->menu && appmenu::window() == h) appmenu::show(h, w->menu, w->app());   // (its menu registered under it again)
}
bool win32ui::setIcon(HWND h, unsigned side, const std::vector<uint32_t>& pixels)
{
#if OOIDGET_UI_WINDOW_ICONS
    Window* w = W(h);
    if (!gWl.icons || !w || w->edit || w->messageOnly || !side || pixels.size() != (size_t)side * side) return false;
    w->icon = pixels;
    w->iconSide = side;
    if (!w->toplevel) return true;   // (given as it is shown: makeXdg)
    if (!giveIcon(w)) return false;
    w->reframed = w->dirty = true;   // (shown already: taken at its next commit, which a frame makes, its pixels changed or not)
    return true;
#else
    (void)h, (void)side, (void)pixels;
    return false;
#endif
}
void win32ui::setFrameInsets(HWND h, const FrameInsets& insets)
{
    Window* w = W(h);
    if (!w) return;
    w->insets = insets;
    w->reframed = w->dirty = true;   // (taken with its next frame: the geometry and its size together)
}
void win32ui::setFrameShape(HWND h, const FrameShape& shape)
{
    Window* w = W(h);
    if (!w) return;
    w->shape = shape;
    w->reshape();
}
void win32ui::showWindowMenu(HWND h, bool keyboard)
{
    Window* w = W(h);
    // App keyboard navigation can activate a control through a synthetic internal click.
    keyboard = keyboard || dispatchingKeyboard;
    // A desktop shell may reserve (-1, -1) for an explicitly keyboard-invoked window menu.
    if (w && w->toplevel && gWl.seat)
        xdg_toplevel_show_window_menu(w->toplevel, gWl.seat, keyboard ? gWl.keyboardSerial : gWl.serial, keyboard ? -1 : (int32_t)gWl.px, keyboard ? -1 : (int32_t)gWl.py);
}
void win32ui::setFullScreen(HWND h, bool on)
{
    Window* w = W(h);
    if (!w || !w->toplevel) return;
    if (on) xdg_toplevel_set_fullscreen(w->toplevel, nullptr);
    else xdg_toplevel_unset_fullscreen(w->toplevel);
}
win32ui::WindowState win32ui::windowState(HWND h)
{
    WindowState s;
    if (Window* w = W(h)) {
        s.maximized = w->maximized;
        s.fullscreen = w->fullscreen;
        s.activated = w->activated;
        s.tiledLeft = w->tiled & 1;
        s.tiledRight = w->tiled & 2;
        s.tiledTop = w->tiled & 4;
        s.tiledBottom = w->tiled & 8;
        s.ownFrame = w->ownFrame;
        s.compositorFrame = w->framedByCompositor();
    }
    return s;
}
void win32ui::keyboardMoved(HWND to)
{
    Window* const had = keyTarget();
    gWl.keyboardOver = W(to);
    if (Window* w = gWl.keyboardOver) {
        if (!(W(gFocus) && W(gFocus)->parent == w)) gFocus = w;
    } else {
        gKeysDown.clear();
        gRepeatKey = 0;
    }
    if (had && had != keyTarget()) send(had, WM_KILLFOCUS, 0, 0);
}
void win32ui::frameConfigured(HWND h, bool compositorFrame, bool fullscreen)
{
    Window* w = W(h);
    if (!w) return;
    w->ownFrame = drawsOwnFrame(w);
    w->compositorFrame = compositorFrame;
    w->fullscreen = fullscreen;
    w->reshape();
}
void* win32ui::waylandSurface(HWND h)
{
    Window* w = W(h);
    return w ? w->surface : nullptr;
}
bool win32ui::lockPointer(HWND h, bool locked)
{
    Window* w = W(h);
    if (!w || !w->surface || !gWl.pointer || !gWl.constraints || !gWl.relative) return false;
    if (locked == (w->locked != nullptr)) return true;
    if (locked) {
        w->locked = zwp_pointer_constraints_v1_lock_pointer(gWl.constraints, w->surface, gWl.pointer, nullptr, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
        w->lockX = std::floor(gWl.px * w->scale());
        w->lockY = std::floor(gWl.py * w->scale());
        w->relX = w->relY = 0;
        if (!gWl.relativePointer) {
            gWl.relativePointer = zwp_relative_pointer_manager_v1_get_relative_pointer(gWl.relative, gWl.pointer);
            zwp_relative_pointer_v1_add_listener(gWl.relativePointer, &kRelative, nullptr);
        }
    } else {
        zwp_locked_pointer_v1_destroy(w->locked);
        w->locked = nullptr;
    }
    applyCursor();
    return true;
}
