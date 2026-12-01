// win32ui.h on macOS (AppKit): Win32 windows and their message loop, EDIT controls as NSTextFields, the shell's
// dialogs, clipboard and drag and drop, and kernel32's settings files, processes and pipes (Unix sockets).
//
// Coordinates are as a per-monitor-DPI-aware Win32 program sees them: a window's client area in device pixels (points
// times the backing scale), the screen in device pixels from the main screen's top left.
// Messages: input and posted ones in one queue, read by GetMessageW / PeekMessageW; WM_PAINT for an invalidated window
// and WM_TIMER for a timer due when nothing else waits (Windows' order); SendMessageW calls the procedure directly.
#include "win32/win32ui.h"
#include "kit/TilePicker.h"
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include <atomic>
#include <cmath>
#include <thread>
#import <Metal/Metal.h>
#include "d2dshim_gpu.h"
#import <Carbon/Carbon.h>
#import <CoreText/CoreText.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <cerrno>
#include <fcntl.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <mach/mach.h>
#include <dlfcn.h>
#include "win32/psapi.h"

extern char** environ;

namespace {
// ---- strings -------------------------------------------------------------------------------------------------------
NSString* ns(std::wstring_view w)
{
    std::vector<unichar> u;
    u.reserve(w.size());
    for (wchar_t c : w) {
        const uint32_t v = (uint32_t)c;
        if (v >= 0x10000) {
            const uint32_t x = v - 0x10000;
            u.push_back((unichar)(0xd800 + (x >> 10)));
            u.push_back((unichar)(0xdc00 + (x & 0x3ff)));
        } else u.push_back((unichar)v);
    }
    return [NSString stringWithCharacters:u.data() length:u.size()];
}
std::wstring wstr(NSString* s)
{
    std::wstring w;
    if (!s) return w;
    const NSUInteger n = s.length;
    std::vector<unichar> u(n);
    [s getCharacters:u.data() range:NSMakeRange(0, n)];
    for (size_t i = 0; i < u.size(); ++i) {
        uint32_t c = u[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < u.size()) {
            c = 0x10000 + ((c - 0xd800) << 10) + (u[i + 1] - 0xdc00);
            ++i;
        }
        w += (wchar_t)c;
    }
    return w;
}
std::string utf8(std::wstring_view w) { return [ns(w) UTF8String] ?: ""; }
std::wstring fromUtf8(const char* s) { return s ? wstr([NSString stringWithUTF8String:s]) : std::wstring(); }

// ---- windows -------------------------------------------------------------------------------------------------------
struct Window;
std::recursive_mutex gLock;   // (the queue: PostMessageW from any thread)
std::atomic<bool> gWaiting{ false };   // (the UI thread blocked in AppKit's event wait: the only time a wake is posted)
std::deque<MSG> gQueue;
std::map<std::wstring, WNDCLASSEXW> gClasses;
std::set<Window*> gWindows;
HWND gCapture = nullptr, gFocus = nullptr;
DWORD gLastError = 0;
int gCursorShown = 0;
std::set<int> gKeysDown;   // (VK codes held, as key events told)
struct Timer {
    HWND h;
    UINT_PTR id;
    NSTimer* timer;
    bool due = false;
    TIMERPROC proc = nullptr;
};
std::vector<Timer> gTimers;
bool gQuit = false;
int gQuitCode = 0;
bool gUnaware = false;   // (DPI_AWARENESS_CONTEXT_UNAWARE: every scale 1)
}

@interface W32View : NSView <NSDraggingDestination>
@property(nonatomic, assign) Window* win;
- (IDataObject*)dataOf:(id<NSDraggingInfo>)info;
@end
@interface W32Window : NSWindow
@property(nonatomic, assign) Window* win;
@end
@interface W32Field : NSTextField <NSTextFieldDelegate>
@property(nonatomic, assign) Window* win;
@end
@interface W32Delegate : NSObject <NSWindowDelegate>
@property(nonatomic, assign) Window* win;
@end

namespace {
struct TileBounds { CGFloat left, top, right, bottom; };

struct Window final : HWND__ {
    std::wstring cls, text;
    WNDPROC proc = nullptr;
    LONG_PTR userdata = 0;
    DWORD style = 0, exStyle = 0;
    HWND parent = nullptr;
    int id = 0;
    W32Window* nswin = nil;
    W32View* view = nil;
    W32Delegate* delegate = nil;
    W32Field* field = nil;
    std::optional<ooidget_ui::kit::TileFrames<TileBounds>> tileFrames;
    bool dirty = true, visible = false, maximized = false, trackLeave = false, dblclks = false;
    HFONT font = nullptr;
    IDropTarget* drop = nullptr;
    HCURSOR cursor = nullptr;
    NSRect restoreFrame{};
    bool lights = false;
    bool messageOnly = false;   // (HWND_MESSAGE's: its procedure, messages and timers - never shown)
    RECT place{};   // a message-only window's screen place and client size, in pixels: kept as Windows keeps them
    float lightsX = 0, lightsY = 0;   // macOS's own buttons shown, the first at x, centred on y (DIPs)
    void placeLights();
    CGFloat scale() const
    {
        if (gUnaware) return 1;
        NSWindow* w = nswin ? nswin : parent ? ((Window*)parent)->nswin : nil;
        return w ? w.backingScaleFactor : NSScreen.mainScreen ? NSScreen.mainScreen.backingScaleFactor : 1;
    }
    // HWND__: the canvas's swap chain on the window's view
    unsigned pixelWidth() const override
    {
        if (messageOnly) return (unsigned)(place.right - place.left);
        NSView* v = view ? (NSView*)view : (NSView*)field;
        return v ? (unsigned)std::lround(v.bounds.size.width * scale()) : 0;
    }
    unsigned pixelHeight() const override
    {
        if (messageOnly) return (unsigned)(place.bottom - place.top);
        NSView* v = view ? (NSView*)view : (NSView*)field;
        return v ? (unsigned)std::lround(v.bounds.size.height * scale()) : 0;
    }
    float dpi() const override { return 96 * (float)scale(); }
    void* metalLayer() override { return view && [view.layer isKindOfClass:CAMetalLayer.class] ? (void*)view.layer : nullptr; }   // (its frames on the graphics card)
    bool shown() const override { return nswin && visible && nswin.isVisible && (nswin.occlusionState & NSWindowOcclusionStateVisible); }
    void present(const uint32_t* px, unsigned w, unsigned h, size_t stride) override
    {
        if (!view) return;
        CFDataRef data = CFDataCreate(nullptr, (const UInt8*)px, (CFIndex)(stride * h));
        CGDataProviderRef prov = CGDataProviderCreateWithCFData(data);
        static CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGImageRef img = CGImageCreate(w, h, 8, 32, stride, srgb, kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little, prov, nullptr, false, kCGRenderingIntentDefault);
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        view.layer.contentsScale = scale();
        view.layer.contents = (::id)img;
        [CATransaction commit];
        CGImageRelease(img);
        CGDataProviderRelease(prov);
        CFRelease(data);
    }
};
Window* W(HWND h)
{
    auto* w = static_cast<Window*>(h);
    return w && gWindows.count(w) ? w : nullptr;
}

// NSApplication on any thread: the host's UI thread is whichever made the app (a test runner's need not be the main one).
// Its menu, Dock icon and launch only on the main thread, where AppKit allows them (it throws elsewhere), once they ran.
void ensureApp()
{
    static bool launched = false;
    if (launched) return;
    [NSApplication sharedApplication];
    if (!pthread_main_np()) return;
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    // the app menu: Quit (as closing the window: the app's own WM_CLOSE asks about unsaved work), and Edit's keys for fields
    NSMenu* bar = [[NSMenu alloc] init];
    NSMenuItem* appItem = [[NSMenuItem alloc] init];
    [bar addItem:appItem];
    NSMenu* appMenu = [[NSMenu alloc] init];
    NSString* name = NSProcessInfo.processInfo.processName;
    [appMenu addItemWithTitle:[@"Hide " stringByAppendingString:name] action:@selector(hide:) keyEquivalent:@"h"];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(performClose:) keyEquivalent:@"q"];
    appItem.submenu = appMenu;
    NSMenuItem* editItem = [[NSMenuItem alloc] init];
    [bar addItem:editItem];
    NSMenu* edit = [[NSMenu alloc] initWithTitle:@"Edit"];
    [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    editItem.submenu = edit;
    NSApp.mainMenu = bar;
    [NSApp finishLaunching];
    launched = true;
}
// A timer lives on the main run loop, and NSTimer is stopped only from the thread it was added on.
void stopTimer(NSTimer* timer)
{
    if (pthread_main_np()) [timer invalidate];
    else dispatch_async(dispatch_get_main_queue(), ^{ [timer invalidate]; });
}
// AppKit's wait ended by an event, posted when the UI thread waits there. With no one waiting, from another thread, the
// post stops the main thread's run loop instead (and a Swift program's async main then exits). (A wait ending just as a
// post is decided still lets that one through: the next pump drops it.)
void wake()
{
    if (!gWaiting) return;
    NSEvent* e = [NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0];
    [NSApp postEvent:e atStart:NO];
}
DWORD now() { return (DWORD)(NSProcessInfo.processInfo.systemUptime * 1000); }
CGFloat mainHeight() { return NSScreen.screens.count ? NSScreen.screens[0].frame.size.height : 0; }
CGFloat mainScale() { return gUnaware ? 1 : NSScreen.mainScreen ? NSScreen.mainScreen.backingScaleFactor : 1; }
// the screen in pixels from the main screen's top left, and AppKit's global points (bottom left)
NSPoint toScreenPx(NSPoint p)
{
    const CGFloat s = mainScale();
    return NSMakePoint(p.x * s, (mainHeight() - p.y) * s);
}
NSPoint fromScreenPx(CGFloat x, CGFloat y)
{
    const CGFloat s = mainScale();
    return NSMakePoint(x / s, mainHeight() - y / s);
}
void post(HWND h, UINT m, WPARAM w, LPARAM l)
{
    MSG msg;
    msg.hwnd = h;
    msg.message = m;
    msg.wParam = w;
    msg.lParam = l;
    msg.time = now();
    const NSPoint p = toScreenPx(NSEvent.mouseLocation);
    msg.pt = { (LONG)p.x, (LONG)p.y };
    {
        std::lock_guard l2(gLock);
        gQueue.push_back(msg);
    }
}
LRESULT send(HWND h, UINT m, WPARAM w, LPARAM l)
{
    Window* win = W(h);
    return win && win->proc ? win->proc(h, m, w, l) : DefWindowProcW(h, m, w, l);
}
WPARAM mouseKeys()
{
    WPARAM k = 0;
    const NSUInteger b = NSEvent.pressedMouseButtons;
    const NSEventModifierFlags f = NSEvent.modifierFlags;
    if (b & 1) k |= MK_LBUTTON;
    if (b & 2) k |= MK_RBUTTON;
    if (b & 4) k |= MK_MBUTTON;
    if (f & NSEventModifierFlagShift) k |= MK_SHIFT;
    if (f & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) k |= MK_CONTROL;
    return k;
}
void applyEditLook(Window* e)   // its colours from its parent (WM_CTLCOLOREDIT), its font
{
    if (!e || !e->field) return;
    HDC__ dc;
    dc.window = e;
    HBRUSH b = (HBRUSH)send(e->parent, WM_CTLCOLOREDIT, (WPARAM)&dc, (LPARAM)(HWND)e);
    auto col = [](COLORREF c) { return [NSColor colorWithSRGBRed:GetRValue(c) / 255.0 green:GetGValue(c) / 255.0 blue:GetBValue(c) / 255.0 alpha:1]; };
    e->field.textColor = col(dc.text);
    if (b) {
        e->field.drawsBackground = YES;
        e->field.backgroundColor = col(b->colour);
    } else {
        e->field.drawsBackground = YES;
        e->field.backgroundColor = col(dc.back);
    }
    if (e->font && e->font->font) e->field.font = (NSFont*)e->font->font;
}
int vkOf(NSEvent* e)
{
    switch (e.keyCode) {
    case kVK_Return:
    case kVK_ANSI_KeypadEnter: return VK_RETURN;
    case kVK_Escape: return VK_ESCAPE;
    case kVK_Delete: return VK_BACK;
    case kVK_ForwardDelete: return VK_DELETE;
    case kVK_Tab: return VK_TAB;
    case kVK_Space: return VK_SPACE;
    case kVK_LeftArrow: return VK_LEFT;
    case kVK_RightArrow: return VK_RIGHT;
    case kVK_UpArrow: return VK_UP;
    case kVK_DownArrow: return VK_DOWN;
    case kVK_Home: return VK_HOME;
    case kVK_End: return VK_END;
    case kVK_PageUp: return VK_PRIOR;
    case kVK_PageDown: return VK_NEXT;
    case kVK_Help: return VK_INSERT;
    case kVK_F1: return VK_F1;
    case kVK_F2: return VK_F2;
    case kVK_F3: return VK_F3;
    case kVK_F4: return VK_F4;
    case kVK_F5: return VK_F5;
    case kVK_F6: return VK_F6;
    case kVK_F7: return VK_F7;
    case kVK_F8: return VK_F8;
    case kVK_F9: return VK_F9;
    case kVK_F10: return VK_F10;
    case kVK_F11: return VK_F11;
    case kVK_F12: return VK_F12;
    case kVK_ANSI_Minus: return VK_OEM_MINUS;
    case kVK_ANSI_Equal: return VK_OEM_PLUS;
    case kVK_ANSI_Comma: return VK_OEM_COMMA;
    case kVK_ANSI_Period: return VK_OEM_PERIOD;
    }
    NSString* s = e.charactersIgnoringModifiers;
    if (s.length == 1) {
        const unichar c = [s.uppercaseString characterAtIndex:0];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    return 0;
}
void keyEvent(Window* w, NSEvent* e, bool down)
{
    const int vk = vkOf(e);
    if (!vk) return;
    if (down) gKeysDown.insert(vk);
    else gKeysDown.erase(vk);
    const bool alt = (e.modifierFlags & NSEventModifierFlagOption) && !(e.modifierFlags & NSEventModifierFlagCommand);
    const LPARAM l = 1 | ((LPARAM)e.keyCode << 16) | (down ? 0 : (3LL << 30)) | (e.isARepeat ? (1LL << 30) : 0);
    post(w, down ? (alt || vk == VK_F10 ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt ? WM_SYSKEYUP : WM_KEYUP), (WPARAM)vk, l);
    if (!down || (e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl))) return;
    // the characters (TranslateMessage's WM_CHAR): typed text, and Return / Backspace / Escape / Tab as Windows gives them
    if (vk == VK_RETURN) post(w, WM_CHAR, L'\r', l);
    else if (vk == VK_BACK) post(w, WM_CHAR, L'\b', l);
    else if (vk == VK_ESCAPE) post(w, WM_CHAR, 0x1b, l);
    else if (vk == VK_TAB) post(w, WM_CHAR, L'\t', l);
    else
        for (wchar_t c : wstr(e.characters))
            if (c >= 0x20 && c != 0x7f && (c < 0xf700 || c > 0xf8ff)) post(w, WM_CHAR, (WPARAM)c, l);
}
}

// ---- the window's view: input as messages ---------------------------------------------------------------------------
@implementation W32View {
    NSTrackingArea* tracking;
}
- (BOOL)isFlipped
{
    return YES;
}
- (BOOL)isOpaque
{
    return YES;
}
- (BOOL)mouseDownCanMoveWindow
{
    return NO;
}   // (its clicks are the app's, the title bar's strip too)
- (BOOL)acceptsFirstResponder
{
    return YES;
}
- (BOOL)acceptsFirstMouse:(NSEvent*)e
{
    return YES;
}
- (BOOL)wantsUpdateLayer
{
    return YES;
}
- (void)updateLayer
{
    if (self.win) self.win->dirty = true;
}   // (WM_PAINT: from the loop, once nothing else waits)
- (CALayer*)makeBackingLayer   // a Metal layer: the canvas's frames drawn on the graphics card (OOIDGET_UI_GPU=0: a plain one, CPU frames)
{
    if (!d2dshim::gpu::enabled()) return [super makeBackingLayer];
    CAMetalLayer* l = [CAMetalLayer layer];
    l.device = MTLCreateSystemDefaultDevice();
    l.pixelFormat = MTLPixelFormatBGRA8Unorm;
    l.opaque = YES;
    l.framebufferOnly = YES;
    l.presentsWithTransaction = NO;
    l.allowsNextDrawableTimeout = YES;
    return l.device ? l : [super makeBackingLayer];
}
- (void)viewDidChangeBackingProperties
{
    if ([self.layer isKindOfClass:CAMetalLayer.class] && self.win) self.layer.contentsScale = self.win->scale();
}   // (its frames' scale: the screen's, 1 when DPI-unaware - UI tests)
- (void)viewDidMoveToWindow
{
    if ([self.layer isKindOfClass:CAMetalLayer.class] && self.win) self.layer.contentsScale = self.win->scale();
}
- (void)updateTrackingAreas
{
    if (tracking) {
        [self removeTrackingArea:tracking];
        [tracking release];
    }
    tracking = [[NSTrackingArea alloc] initWithRect:self.bounds
                                            options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect | NSTrackingCursorUpdate
                                              owner:self
                                           userInfo:nil];
    [self addTrackingArea:tracking];
    [super updateTrackingAreas];
}
- (void)dealloc
{
    if (tracking) [tracking release];
    [super dealloc];
}
- (LPARAM)at:(NSEvent*)e
{
    const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    const CGFloat s = self.win->scale();
    return MAKELPARAM((int)std::floor(p.x * s), (int)std::floor(p.y * s));
}
- (LPARAM)screenAt:(NSEvent*)e
{
    const NSPoint p = toScreenPx([self.window convertPointToScreen:e.locationInWindow]);
    return MAKELPARAM((int)p.x, (int)p.y);
}
- (void)cursorUpdate:(NSEvent*)e
{
    if (self.win && !send(self.win, WM_SETCURSOR, (WPARAM)(HWND)self.win, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE))) [NSCursor.arrowCursor set];
}
- (void)button:(NSEvent*)e down:(UINT)downMsg dbl:(UINT)dblMsg
{
    Window* w = self.win;
    if (!w) return;
    if (downMsg == WM_LBUTTONDOWN && w->nswin && !(w->exStyle & WS_EX_NOACTIVATE)) {   // the frame's parts (the app's own: WM_NCHITTEST)
        const LRESULT hit = send(w, WM_NCHITTEST, 0, [self screenAt:e]);
        if (hit == HTCAPTION) {
            if (e.clickCount == 2) {
                ShowWindow(w, IsZoomed(w) ? SW_RESTORE : SW_MAXIMIZE);
            } else [w->nswin performWindowDragWithEvent:e];
            return;
        }
    }
    [self.window makeFirstResponder:self];
    gFocus = w;
    post(w, e.clickCount == 2 && w->dblclks ? dblMsg : downMsg, mouseKeys(), [self at:e]);
}
- (void)mouseDown:(NSEvent*)e
{
    [self button:e down:WM_LBUTTONDOWN dbl:WM_LBUTTONDBLCLK];
}
- (void)rightMouseDown:(NSEvent*)e
{
    [self button:e down:WM_RBUTTONDOWN dbl:WM_RBUTTONDBLCLK];
}
- (void)otherMouseDown:(NSEvent*)e
{
    [self button:e down:WM_MBUTTONDOWN dbl:WM_MBUTTONDBLCLK];
}
- (void)mouseUp:(NSEvent*)e
{
    if (self.win) post(self.win, WM_LBUTTONUP, mouseKeys(), [self at:e]);
}
- (void)rightMouseUp:(NSEvent*)e
{
    if (self.win) post(self.win, WM_RBUTTONUP, mouseKeys(), [self at:e]);
}
- (void)otherMouseUp:(NSEvent*)e
{
    if (self.win) post(self.win, WM_MBUTTONUP, mouseKeys(), [self at:e]);
}
- (void)mouseMoved:(NSEvent*)e
{
    if (self.win) {
        [self cursorUpdate:e];
        post(self.win, WM_MOUSEMOVE, mouseKeys(), [self at:e]);
    }
}
- (void)mouseDragged:(NSEvent*)e
{
    if (self.win) post(self.win, WM_MOUSEMOVE, mouseKeys(), [self at:e]);
}
- (void)rightMouseDragged:(NSEvent*)e
{
    [self mouseDragged:e];
}
- (void)otherMouseDragged:(NSEvent*)e
{
    [self mouseDragged:e];
}
- (void)mouseExited:(NSEvent*)e
{
    Window* w = self.win;
    if (w && w->trackLeave && !NSEvent.pressedMouseButtons) {
        w->trackLeave = false;
        post(w, WM_MOUSELEAVE, 0, 0);
    }
}
- (void)scrollWheel:(NSEvent*)e
{
    // two fingers on a trackpad (its points) or a wheel's notches, as Windows' wheel deltas (120 a notch): up and down
    // WM_MOUSEWHEEL, left and right WM_MOUSEHWHEEL (+: to the right) - the fractions kept for the next event (slow
    // strokes come in tiny steps)
    Window* w = self.win;
    if (!w) return;
    static double accY = 0, accX = 0;
    const double k = e.hasPreciseScrollingDeltas ? WHEEL_DELTA / 40.0 : WHEEL_DELTA;   // (a trackpad's ~40 points: a notch)
    accY += e.scrollingDeltaY * k;
    accX -= e.scrollingDeltaX * k;
    if (e.phase == NSEventPhaseBegan) {
        accY = e.scrollingDeltaY * k;
        accX = -e.scrollingDeltaX * k;
    }
    const int dy = (int)accY, dx = (int)accX;
    accY -= dy;
    accX -= dx;
    if (dy) post(w, WM_MOUSEWHEEL, MAKEWPARAM(mouseKeys(), (WORD)(short)dy), [self screenAt:e]);
    if (dx) post(w, WM_MOUSEHWHEEL, MAKEWPARAM(mouseKeys(), (WORD)(short)dx), [self screenAt:e]);
}
- (void)magnifyWithEvent:(NSEvent*)e   // a pinch: Ctrl+wheel, as Windows' precision touchpads give it - 480 a doubling
{
    Window* w = self.win;
    if (!w) return;
    static double acc = 0;
    if (e.phase == NSEventPhaseBegan) acc = 0;
    acc += 480 * std::log2(std::max(.01, 1 + e.magnification));
    const int d = (int)acc;
    acc -= d;
    if (d) post(w, WM_MOUSEWHEEL, MAKEWPARAM(mouseKeys() | MK_CONTROL, (WORD)(short)d), [self screenAt:e]);
}
- (void)keyDown:(NSEvent*)e
{
    if (self.win) keyEvent(self.win, e, true);
}
- (void)keyUp:(NSEvent*)e
{
    if (self.win) keyEvent(self.win, e, false);
}
- (void)flagsChanged:(NSEvent*)e
{
    Window* w = self.win;
    if (!w) return;
    struct {
        NSEventModifierFlags f;
        int vk;
    } mods[] = { { NSEventModifierFlagShift, VK_SHIFT }, { NSEventModifierFlagCommand, VK_CONTROL }, { NSEventModifierFlagControl, VK_CONTROL }, { NSEventModifierFlagOption, VK_MENU } };
    for (auto& m : mods) {
        const bool down = (e.modifierFlags & m.f) != 0, was = gKeysDown.count(m.vk) != 0;
        if (down != was) {
            if (down) gKeysDown.insert(m.vk);
            else gKeysDown.erase(m.vk);
            post(w, down ? WM_KEYDOWN : WM_KEYUP, (WPARAM)m.vk, 1);
        }
    }
}
- (BOOL)performKeyEquivalent:(NSEvent*)e   // Cmd+key: the app's Ctrl+key (its shortcuts), unless the menu bar has it
{
    if (!(e.modifierFlags & NSEventModifierFlagCommand) || self.window.firstResponder != self) return NO;
    if ([e.charactersIgnoringModifiers isEqualToString:@"q"] || [e.charactersIgnoringModifiers isEqualToString:@"h"]) return NO;
    [self keyDown:e];
    return YES;
}
// files dropped on it (IDropTarget)
- (NSDragOperation)drag:(id<NSDraggingInfo>)info enter:(BOOL)enter
{
    Window* w = self.win;
    if (!w || !w->drop) return NSDragOperationNone;
    DWORD effect = DROPEFFECT_COPY;
    const NSPoint p = toScreenPx([self.window convertPointToScreen:info.draggingLocation]);
    if (enter) {
        IDataObject* d = [self dataOf:info];
        w->drop->DragEnter(d, (DWORD)mouseKeys(), { (LONG)p.x, (LONG)p.y }, &effect);
        d->Release();
    } else w->drop->DragOver((DWORD)mouseKeys(), { (LONG)p.x, (LONG)p.y }, &effect);
    return effect & DROPEFFECT_COPY ? NSDragOperationCopy : effect ? NSDragOperationGeneric : NSDragOperationNone;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info
{
    return [self drag:info enter:YES];
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info
{
    return [self drag:info enter:NO];
}
- (void)draggingExited:(id<NSDraggingInfo>)info
{
    if (self.win && self.win->drop) self.win->drop->DragLeave();
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info
{
    Window* w = self.win;
    if (!w || !w->drop) return NO;
    DWORD effect = DROPEFFECT_COPY;
    const NSPoint p = toScreenPx([self.window convertPointToScreen:info.draggingLocation]);
    IDataObject* d = [self dataOf:info];
    w->drop->Drop(d, (DWORD)mouseKeys(), { (LONG)p.x, (LONG)p.y }, &effect);
    d->Release();
    return effect != DROPEFFECT_NONE;
}
@end

namespace {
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
}
@implementation W32View (Data)
- (IDataObject*)dataOf:(id<NSDraggingInfo>)info
{
    auto* d = new FilesObject;
    NSArray<NSURL*>* urls = [info.draggingPasteboard readObjectsForClasses:@[ NSURL.class ] options:@{ NSPasteboardURLReadingFileURLsOnlyKey : @YES }];
    for (NSURL* u in urls)
        if (u.fileURL) d->files.push_back(wstr(u.path));
    return d;
}
@end

@implementation W32Window
- (BOOL)canBecomeKeyWindow
{
    return !(self.win && (self.win->exStyle & WS_EX_NOACTIVATE));
}
- (BOOL)canBecomeMainWindow
{
    return [self canBecomeKeyWindow];
}
- (NSRect)constrainFrameRect:(NSRect)r toScreen:(NSScreen*)s   // (a frameless one where the app put it, as Windows leaves it: bigger than the screen too)
{
    return self.win && (self.win->style & WS_POPUP) ? r : [super constrainFrameRect:r toScreen:s];
}
- (void)performClose:(id)sender
{
    if (self.win) post(self.win, WM_CLOSE, 0, 0);
}   // (Cmd+Q, the menu: the app decides)
- (void)zoom:(id)sender
{
    if (self.win) ShowWindow(self.win, IsZoomed(self.win) ? SW_RESTORE : SW_MAXIMIZE);
}   // (the green button: maximised as ShowWindow does)
@end

@implementation W32Delegate
- (BOOL)windowShouldClose:(NSWindow*)w
{
    if (self.win) post(self.win, WM_CLOSE, 0, 0);
    return NO;
}
- (void)sized
{
    Window* w = self.win;
    if (!w) return;
    w->dirty = true;
    w->placeLights();
    if ([w->view.layer isKindOfClass:CAMetalLayer.class]) w->view.layer.contentsScale = w->scale();
    send(w, WM_SIZE, w->nswin.miniaturized ? SIZE_MINIMIZED : w->maximized ? SIZE_MAXIMIZED : SIZE_RESTORED, MAKELPARAM(w->pixelWidth(), w->pixelHeight()));
}
- (void)windowDidResize:(NSNotification*)n
{
    [self sized];
}
- (void)windowDidMiniaturize:(NSNotification*)n
{
    [self sized];
}
- (void)windowDidEnterFullScreen:(NSNotification*)n
{
    [self sized];
}
- (void)windowDidExitFullScreen:(NSNotification*)n
{
    [self sized];
}
// (a toolbar - win32ui_overlayTitleBar's, there for its height - goes with the menu bar in full screen, off the content)
- (NSApplicationPresentationOptions)window:(NSWindow*)window willUseFullScreenPresentationOptions:(NSApplicationPresentationOptions)proposed
{
    return window.toolbar ? proposed | NSApplicationPresentationAutoHideToolbar : proposed;
}
- (void)windowDidDeminiaturize:(NSNotification*)n
{
    [self sized];
}
- (void)windowDidChangeBackingProperties:(NSNotification*)n
{
    Window* w = self.win;
    if (!w) return;
    RECT r;
    GetWindowRect(w, &r);
    send(w, WM_DPICHANGED, MAKEWPARAM((WORD)w->dpi(), (WORD)w->dpi()), (LPARAM)&r);
    [self sized];
}
- (void)windowDidBecomeKey:(NSNotification*)n
{
    if (self.win) {
        send(self.win, WM_ACTIVATE, WA_ACTIVE, 0);
        send(self.win, WM_NCACTIVATE, TRUE, 0);
    }
}
- (void)windowDidResignKey:(NSNotification*)n
{
    if (self.win) {
        gKeysDown.clear();
        send(self.win, WM_ACTIVATE, WA_INACTIVE, 0);
        send(self.win, WM_NCACTIVATE, FALSE, 0);
        send(self.win, WM_KILLFOCUS, 0, 0);
    }
}
@end

@implementation W32Field
- (void)controlTextDidChange:(NSNotification*)n
{
    if (self.win) send(self.win->parent, WM_COMMAND, MAKEWPARAM(self.win->id, EN_CHANGE), (LPARAM)(HWND)self.win);
}
- (BOOL)becomeFirstResponder
{
    const BOOL ok = [super becomeFirstResponder];
    if (ok && self.win) {
        gFocus = self.win;
        send(self.win->parent, WM_COMMAND, MAKEWPARAM(self.win->id, EN_SETFOCUS), (LPARAM)(HWND)self.win);
    }
    return ok;
}
- (void)controlTextDidEndEditing:(NSNotification*)n
{
    if (self.win) {
        if (gFocus == self.win) gFocus = nullptr;
        send(self.win->parent, WM_COMMAND, MAKEWPARAM(self.win->id, EN_KILLFOCUS), (LPARAM)(HWND)self.win);
    }
}
// the keys a Win32 loop looks at before an EDIT has them (Escape, Return, Tab, the arrows up and down): queued as its
- (BOOL)control:(NSControl*)c textView:(NSTextView*)tv doCommandBySelector:(SEL)sel
{
    Window* w = self.win;
    if (!w) return NO;
    int vk = 0;
    if (sel == @selector(cancelOperation:)) vk = VK_ESCAPE;
    else if (sel == @selector(insertNewline:)) vk = VK_RETURN;
    else if (sel == @selector(insertTab:) || sel == @selector(insertBacktab:)) vk = VK_TAB;
    else if (sel == @selector(moveUp:)) vk = VK_UP;
    else if (sel == @selector(moveDown:)) vk = VK_DOWN;
    if (!vk) return NO;
    post(w, WM_KEYDOWN, (WPARAM)vk, 1);
    return YES;
}
@end

// ---- windows and messages ------------------------------------------------------------------------------------------
ATOM RegisterClassExW(const WNDCLASSEXW* wc)
{
    ensureApp();
    if (!wc || !wc->lpszClassName) return 0;
    gClasses[wc->lpszClassName] = *wc;
    return (ATOM)gClasses.size();
}
HWND CreateWindowExW(DWORD exStyle, LPCWSTR cls, LPCWSTR title, DWORD style, int x, int y, int w, int h, HWND parent, HMENU idOrMenu, HINSTANCE inst, void* param)
{
    if (parent != HWND_MESSAGE && !pthread_main_np()) throw std::logic_error("on macOS a shown window needs the main thread as the app's UI thread (a headless one does not)");
    ensureApp();
    auto* win = new Window;
    win->cls = cls ? cls : L"";
    win->text = title ? title : L"";
    win->style = style;
    win->exStyle = exStyle;
    win->parent = parent;
    win->id = (int)(intptr_t)idOrMenu;
    gWindows.insert(win);
    if (_wcsicmp(win->cls.c_str(), L"EDIT") == 0) {   // a text field, on its parent's view
        Window* p = W(parent);
        if (!p || !p->view) {
            gWindows.erase(win);
            delete win;
            return nullptr;
        }
        const CGFloat s = p->scale();
        win->field = [[W32Field alloc] initWithFrame:NSMakeRect(x / s, y / s, std::max(1, w) / s, std::max(1, h) / s)];
        win->field.win = win;
        win->field.delegate = win->field;
        win->field.stringValue = ns(win->text);
        win->field.bezeled = NO;
        win->field.bordered = NO;
        win->field.focusRingType = NSFocusRingTypeNone;
        win->field.usesSingleLineMode = YES;
        win->field.cell.scrollable = (style & ES_AUTOHSCROLL) != 0;
        win->field.cell.wraps = NO;
        win->field.alignment = style & ES_CENTER ? NSTextAlignmentCenter : style & ES_RIGHT ? NSTextAlignmentRight : NSTextAlignmentLeft;
        win->field.hidden = !(style & WS_VISIBLE);
        win->visible = (style & WS_VISIBLE) != 0;
        [p->view addSubview:win->field];
        applyEditLook(win);
        return win;
    }
    auto it = gClasses.find(win->cls);
    if (it == gClasses.end()) {
        gWindows.erase(win);
        delete win;
        gLastError = 1407;
        return nullptr;
    }
    win->proc = it->second.lpfnWndProc;
    win->dblclks = (it->second.style & CS_DBLCLKS) != 0;
    win->cursor = it->second.hCursor;
    if (parent == HWND_MESSAGE) {   // message-only: its procedure, messages and timers, nothing on screen (nor in the Dock, if the app has no other window)
        win->parent = nullptr;
        win->messageOnly = true;   // (its place kept, as Windows keeps a message-only window's: GetClientRect gives it)
        const LONG left = x == CW_USEDEFAULT ? 100 : x, top = y == CW_USEDEFAULT ? 100 : y;
        win->place = { left, top, left + std::max(1, w == CW_USEDEFAULT ? 800 : w), top + std::max(1, h == CW_USEDEFAULT ? 600 : h) };
        bool shown = false;
        for (Window* o : gWindows) shown |= o->nswin != nil;
        if (!shown && pthread_main_np()) [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];   // (off it: never launched, never in the Dock)
        CREATESTRUCTW cs;
        cs.lpCreateParams = param;
        cs.hInstance = inst;
        cs.cx = w;
        cs.cy = h;
        cs.style = (LONG)style;
        cs.lpszName = title;
        cs.lpszClass = cls;
        cs.dwExStyle = exStyle;
        if (send(win, WM_NCCREATE, 0, (LPARAM)&cs) == FALSE && win->proc) {
            DestroyWindow(win);
            return nullptr;
        }
        send(win, WM_CREATE, 0, (LPARAM)&cs);
        return win;
    }
    CREATESTRUCTW cs;
    cs.lpCreateParams = param;
    cs.hInstance = inst;
    cs.hwndParent = parent;
    cs.x = x;
    cs.y = y;
    cs.cx = w;
    cs.cy = h;
    cs.style = (LONG)style;
    cs.lpszName = title;
    cs.lpszClass = cls;
    cs.dwExStyle = exStyle;
    // the window: frameless as the app draws its frame (WS_POPUP), resizable, its corners the system's
    const CGFloat s = mainScale();
    // (a frameless one - WS_POPUP - is a titled window whose title bar is invisible and its view under it: the system's
    //  rounded corners, shadow, full screen and window buttons - those hidden until the app places them, win32ui_trafficLights)
    NSWindowStyleMask mask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;
    if (style & WS_THICKFRAME) mask |= NSWindowStyleMaskResizable;
    if (style & WS_POPUP) mask |= NSWindowStyleMaskFullSizeContentView;
    const NSPoint origin = fromScreenPx(x == (int)0x80000000 ? 100 : x, (y == (int)0x80000000 ? 100 : y) + h);
    win->nswin = [[W32Window alloc] initWithContentRect:NSMakeRect(origin.x, origin.y, std::max(1, w) / s, std::max(1, h) / s) styleMask:mask backing:NSBackingStoreBuffered defer:NO];
    win->nswin.win = win;
    win->nswin.releasedWhenClosed = NO;
    win->nswin.title = ns(win->text);
    win->nswin.acceptsMouseMovedEvents = YES;
    win->nswin.backgroundColor = NSColor.blackColor;
    win->nswin.hasShadow = YES;
    if (style & WS_POPUP) {
        win->nswin.titlebarAppearsTransparent = YES;
        win->nswin.titleVisibility = NSWindowTitleHidden;
        win->nswin.movable = NO;   // (it moves where the app says: WM_NCHITTEST's HTCAPTION)
        win->nswin.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
        for (NSWindowButton b : { NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton }) [win->nswin standardWindowButton:b].hidden = YES;
    }
    if (exStyle & WS_EX_TOOLWINDOW) win->nswin.hidesOnDeactivate = NO;
    if (exStyle & WS_EX_NOACTIVATE)
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];   // (a window never activated - a UI test's: the app neither, no Dock icon - the user's work stays in front)
    if (exStyle & WS_EX_NOACTIVATE) {   // (and never napping: behind the others, App Nap would coalesce its timers to a frame a second - its motions run as on Windows)
        static id busy = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
                                                                      reason:@"a background window drawing its frames"];
        (void)busy;
    }
    win->delegate = [[W32Delegate alloc] init];
    win->delegate.win = win;
    win->nswin.delegate = win->delegate;
    win->view = [[W32View alloc] initWithFrame:NSMakeRect(0, 0, std::max(1, w) / s, std::max(1, h) / s)];
    win->view.win = win;
    win->view.wantsLayer = YES;
    win->view.layerContentsRedrawPolicy = NSViewLayerContentsRedrawOnSetNeedsDisplay;
    win->view.layer.contentsGravity = kCAGravityTopLeft;
    win->view.layer.opaque = YES;
    if (it->second.hbrBackground) {
        const COLORREF c = it->second.hbrBackground->colour;
        win->view.layer.backgroundColor = CGColorCreateSRGB(GetRValue(c) / 255.0, GetGValue(c) / 255.0, GetBValue(c) / 255.0, 1);
    }
    win->nswin.contentView = win->view;
    if (send(win, WM_NCCREATE, 0, (LPARAM)&cs) == FALSE && win->proc) {
        DestroyWindow(win);
        return nullptr;
    }
    send(win, WM_CREATE, 0, (LPARAM)&cs);
    MINMAXINFO mm;
    mm.ptMinTrackSize = { 1, 1 };
    send(win, WM_GETMINMAXINFO, 0, (LPARAM)&mm);
    if (mm.ptMinTrackSize.x > 1) win->nswin.contentMinSize = NSMakeSize(mm.ptMinTrackSize.x / s, mm.ptMinTrackSize.y / s);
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
    std::lock_guard g(gLock);
    for (auto it = gTimers.begin(); it != gTimers.end();)
        if (it->h == h) {
            stopTimer(it->timer);
            it = gTimers.erase(it);
        } else ++it;
    if (w->field) {
        [w->field removeFromSuperview];
        w->field.win = nullptr;
        [w->field release];
    }
    if (w->nswin) {
        w->view.win = nullptr;
        w->nswin.win = nullptr;
        w->delegate.win = nullptr;
        [w->nswin orderOut:nil];
        w->nswin.delegate = nil;
        [w->nswin close];
        [w->view release];
        [w->delegate release];
        [w->nswin release];
    }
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
LRESULT DefWindowProcW(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    Window* w = W(h);
    switch (m) {
    case WM_NCCREATE: return TRUE;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(h, nullptr); return 0;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_SETCURSOR:
        if (w && w->cursor) SetCursor(w->cursor);
        else [NSCursor.arrowCursor set];
        return TRUE;
    case WM_SYSCOMMAND:
        switch (wp & 0xFFF0) {
        case SC_MINIMIZE: ShowWindow(h, SW_MINIMIZE); break;
        case SC_MAXIMIZE: ShowWindow(h, SW_MAXIMIZE); break;
        case SC_RESTORE: ShowWindow(h, SW_RESTORE); break;
        case SC_CLOSE: post(h, WM_CLOSE, 0, 0); break;
        }
        return 0;
    case WM_NCLBUTTONDOWN:
        if (wp == HTCAPTION && w && w->nswin && NSApp.currentEvent) [w->nswin performWindowDragWithEvent:NSApp.currentEvent];
        return 0;
    case WM_SETFONT:
        if (w) {
            w->font = (HFONT)wp;
            if (w->field && w->font && w->font->font) w->field.font = (NSFont*)w->font->font;
        }
        return 0;
    case WM_GETFONT: return w ? (LRESULT)w->font : 0;
    case WM_SETTEXT: SetWindowTextW(h, (LPCWSTR)lp); return TRUE;
    case WM_GETTEXT: return GetWindowTextW(h, (LPWSTR)lp, (int)wp);
    case WM_GETTEXTLENGTH: return GetWindowTextLengthW(h);
    case WM_CHAR:   // an EDIT's own: the character typed into it (over its selection), as a posted WM_CHAR types into Windows' edit
        if (w && w->field) {
            const wchar_t c = (wchar_t)wp;
            if (c != L'\b' && c < 0x20) return 0;
            NSText* ed = w->field.currentEditor;
            if (ed) {
                if (c == L'\b') {
                    if (ed.selectedRange.length == 0 && ed.selectedRange.location > 0) ed.selectedRange = NSMakeRange(ed.selectedRange.location - 1, 1);
                    [ed replaceCharactersInRange:ed.selectedRange withString:@""];
                } else [(NSTextView*)ed insertText:ns(std::wstring(1, c)) replacementRange:ed.selectedRange];
            } else {
                std::wstring t = wstr(w->field.stringValue);
                if (c == L'\b') {
                    if (!t.empty()) t.pop_back();
                } else t += c;
                w->field.stringValue = ns(t);
            }
            send(w->parent, WM_COMMAND, MAKEWPARAM(w->id, EN_CHANGE), (LPARAM)h);
        }
        return 0;
    case EM_SETSEL:
        if (w && w->field) {
            if (!w->field.currentEditor) [w->field.window makeFirstResponder:w->field];
            const NSInteger len = (NSInteger)w->field.stringValue.length, a = std::clamp<NSInteger>((NSInteger)(intptr_t)wp, 0, len),
                            b = (intptr_t)lp < 0 ? len : std::clamp<NSInteger>((NSInteger)lp, 0, len);
            w->field.currentEditor.selectedRange = NSMakeRange((NSUInteger)std::min(a, b), (NSUInteger)std::abs(b - a));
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
    {
        std::lock_guard g(gLock);
        gQueue.push_back(msg);
    }
    @autoreleasepool {
        wake();   // (from the UI thread itself a no-op: it is not waiting while it posts)
    }
    return TRUE;
}
void PostQuitMessage(int code)
{
    std::lock_guard g(gLock);
    gQuit = true;
    gQuitCode = code;
}
namespace {
double gPaintAt = 0;   // (DwmFlush: no WM_PAINT before the screen's next refresh - input still handled meanwhile)
bool anyDirty()
{
    for (Window* w : gWindows)
        if (w->dirty && w->nswin && w->visible) return true;
    return false;
}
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
    if (CACurrentMediaTime() >= gPaintAt)
        for (Window* w : gWindows)
            if (w->dirty && w->nswin && w->visible) {
                *msg = MSG();
                msg->hwnd = w;
                msg->message = WM_PAINT;
                msg->time = now();
                return true;
            }
    std::lock_guard g(gLock);   // (the timers: their blocks mark them due on the main thread)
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
// Whether anything was posted, quit or fell due since nextMessage looked: checked once the wait is announced (gWaiting),
// so a post in between, whose wake was skipped, is not slept through.
bool workArrived()
{
    MSG msg;
    return nextMessage(&msg, false);
}
void pump(bool wait)
{
    if (wait) {
        gWaiting = true;
        if (workArrived()) {
            gWaiting = false;
            return;
        }
    }
    @autoreleasepool {
        NSEvent* e = [NSApp nextEventMatchingMask:NSEventMaskAny
                                        untilDate:!wait                                         ? NSDate.distantPast :
                                                  anyDirty() && gPaintAt > CACurrentMediaTime() ? [NSDate dateWithTimeIntervalSinceNow:gPaintAt - CACurrentMediaTime()] :
                                                                                                  NSDate.distantFuture
                                           inMode:NSDefaultRunLoopMode
                                          dequeue:YES];
        gWaiting = false;
        if (e && e.type != NSEventTypeApplicationDefined) [NSApp sendEvent:e];
        // (a field's keys and the like: AppKit's own; layers flushed)
        [CATransaction flush];
    }
}
}
WINBOOL GetMessageW(MSG* msg, HWND, UINT, UINT)
{
    if (!pthread_main_np()) throw std::logic_error("on macOS the app's run loop needs the main thread as its UI thread (AppKit waits there)");
    ensureApp();
    for (;;) {
        pump(false);   // (what AppKit has ready: input becomes messages)
        if (nextMessage(msg, true)) return msg->message != WM_QUIT;
        pump(true);
    }
}
WINBOOL PeekMessageW(MSG* msg, HWND, UINT, UINT, UINT remove)
{
    ensureApp();
    pump(false);
    return nextMessage(msg, remove & PM_REMOVE) ? TRUE : FALSE;
}
WINBOOL TranslateMessage(const MSG*) { return FALSE; }   // (the characters were queued with their keys)
LRESULT DispatchMessageW(const MSG* msg)
{
    if (msg->message == WM_TIMER && msg->lParam) {
        ((TIMERPROC)msg->lParam)(msg->hwnd, WM_TIMER, msg->wParam, msg->time);
        return 0;
    }
    if (!msg->hwnd) return 0;
    if (msg->message == WM_PAINT) {
        Window* w = W(msg->hwnd);
        if (w) {
            w->dirty = false;
            return send(w, WM_PAINT, 0, 0);
        }
        return 0;
    }   // (validated first, as BeginPaint does: what the paint invalidates - a motion's next frame - stands)
    return send(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}
WINBOOL ShowWindow(HWND h, int cmd)
{
    Window* w = W(h);
    if (!w) return FALSE;
    const bool was = w->visible;
    if (w->messageOnly) {   // (never on screen: only its state)
        w->visible = cmd != SW_HIDE;
        return was;
    }
    if (w->field) {
        w->field.hidden = cmd == SW_HIDE;
        w->visible = cmd != SW_HIDE;
        if (w->visible) applyEditLook(w);
        return was;
    }
    NSWindow* n = w->nswin;
    switch (cmd) {
    case SW_HIDE:
        [n orderOut:nil];
        w->visible = false;
        break;
    case SW_MINIMIZE:
    case SW_SHOWMINIMIZED: [n miniaturize:nil]; break;
    case SW_SHOWMAXIMIZED:   // (the screen's usable area: as Windows maximises a frameless window)
        if (!w->maximized) w->restoreFrame = n.frame;
        w->maximized = true;
        [n setFrame:(n.screen ?: NSScreen.mainScreen).visibleFrame display:YES];
        [[fallthrough]];
    default:
        if (cmd == SW_RESTORE) {
            if (n.miniaturized) [n deminiaturize:nil];
            else if (w->maximized) {
                w->maximized = false;
                [n setFrame:w->restoreFrame display:YES];
            }
        }
        if (w->exStyle & WS_EX_NOACTIVATE) [n orderBack:nil];   // (behind every other window: shown, never in the way)
        else if (cmd == SW_SHOWNA || cmd == SW_SHOWNOACTIVATE) [n orderFront:nil];
        else {
            [n makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
        }
        w->visible = true;
        w->dirty = true;
        if (const char* shot = std::getenv("WIN32UI_WINDOW_SHOT");
            shot && !w->field) {   // (debugging: the window as shown, saved once 4 s on - drawn here: the canvas's frame, then its subviews - no screen-recording permission needed)
            const std::string path = shot;
            W32View* v = w->view;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
              const CGFloat k = v.window.backingScaleFactor;
              const NSSize sz = v.bounds.size;
              NSBitmapImageRep* rep = [[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                               pixelsWide:(NSInteger)(sz.width * k)
                                                                               pixelsHigh:(NSInteger)(sz.height * k)
                                                                            bitsPerSample:8
                                                                          samplesPerPixel:4
                                                                                 hasAlpha:YES
                                                                                 isPlanar:NO
                                                                           colorSpaceName:NSDeviceRGBColorSpace
                                                                              bytesPerRow:0
                                                                             bitsPerPixel:0] autorelease];
              rep.size = sz;
              [NSGraphicsContext saveGraphicsState];
              NSGraphicsContext* g = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
              NSGraphicsContext.currentContext = g;
              CGContextRef c = g.CGContext;
              if (CGImageRef frame = (CGImageRef)v.layer.contents) CGContextDrawImage(c, CGRectMake(0, 0, sz.width, sz.height), frame);
              for (NSView* sub in [v.subviews arrayByAddingObjectsFromArray:@[ [v.window standardWindowButton:NSWindowCloseButton].superview ?: v ]]) {
                  if (sub == v) continue;
                  if (sub.hidden) continue;
                  NSBitmapImageRep* r = [sub bitmapImageRepForCachingDisplayInRect:sub.bounds];
                  [sub cacheDisplayInRect:sub.bounds toBitmapImageRep:r];
                  NSRect f = sub.superview == v ? sub.frame : [sub convertRect:sub.bounds toView:nil];   // (a subview: flipped, y from the top; the title bar: the window's, from the bottom)
                  if (sub.superview == v) f.origin.y = sz.height - f.origin.y - f.size.height;
                  [r drawInRect:f];
              }
              [NSGraphicsContext restoreGraphicsState];
              [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES];
            });
        }
    }
    [w->delegate sized];
    return was;
}
WINBOOL UpdateWindow(HWND h)
{
    Window* w = W(h);
    if (w && w->dirty && w->visible) {
        w->dirty = false;
        send(w, WM_PAINT, 0, 0);
    }
    return TRUE;
}
// A message-only window's SetWindowPos: its kept place moved and sized, a new size told as a shown window's is.
static WINBOOL placeMessageOnly(HWND h, int x, int y, int cx, int cy, UINT flags)
{
    Window* w = W(h);
    RECT& r = w->place;
    if (!(flags & SWP_NOMOVE)) r = { x, y, x + (r.right - r.left), y + (r.bottom - r.top) };
    const LONG width = std::max(1, cx), height = std::max(1, cy);
    if (!(flags & SWP_NOSIZE) && (r.right - r.left != width || r.bottom - r.top != height)) {
        r.right = r.left + width;
        r.bottom = r.top + height;
        w->dirty = true;
        send(w, WM_SIZE, SIZE_RESTORED, MAKELPARAM(width, height));
    }
    if (flags & SWP_SHOWWINDOW) ShowWindow(h, SW_SHOWNA);
    if (flags & SWP_HIDEWINDOW) ShowWindow(h, SW_HIDE);
    return TRUE;
}
WINBOOL SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    Window* w = W(h);
    if (!w) return FALSE;
    if (w->messageOnly) return placeMessageOnly(h, x, y, cx, cy, flags);
    if (w->field) {   // in its parent's pixels
        Window* p = W(w->parent);
        const CGFloat s = p ? p->scale() : 1;
        NSRect f = w->field.frame;
        if (!(flags & SWP_NOMOVE)) f.origin = NSMakePoint(x / s, y / s);
        if (!(flags & SWP_NOSIZE)) f.size = NSMakeSize(std::max(0, cx) / s, std::max(0, cy) / s);
        w->field.frame = f;
        if (flags & SWP_SHOWWINDOW) ShowWindow(h, SW_SHOW);
        if (flags & SWP_HIDEWINDOW) ShowWindow(h, SW_HIDE);
        return TRUE;
    }
    NSWindow* n = w->nswin;
    const CGFloat s = w->scale();
    NSRect f = n.frame;
    if (!(flags & SWP_NOSIZE)) {
        const NSRect c = [n contentRectForFrameRect:f];
        f.size = [n frameRectForContentRect:NSMakeRect(0, 0, cx / s, cy / s)].size;
        f.origin.y += c.size.height - cy / s;
    }
    if (!(flags & SWP_NOMOVE)) {
        const NSPoint o = fromScreenPx(x, y);
        f.origin.x = o.x;
        f.origin.y = o.y - f.size.height;
    }
    if (!(flags & (SWP_NOSIZE | SWP_NOMOVE)) || !(flags & SWP_NOSIZE) || !(flags & SWP_NOMOVE)) {
        w->maximized = false;
        [n setFrame:f display:YES];
    }
    if (after == HWND_BOTTOM) [n orderBack:nil];
    if (flags & SWP_SHOWWINDOW) ShowWindow(h, flags & SWP_NOACTIVATE ? SW_SHOWNA : SW_SHOW);
    if (flags & SWP_HIDEWINDOW) ShowWindow(h, SW_HIDE);
    return TRUE;
}
@interface OoidgetTileChoice : NSObject
@property(nonatomic) NSUInteger choice;
- (void)pick:(NSMenuItem*)item;
@end

@implementation OoidgetTileChoice
- (void)pick:(NSMenuItem*)item
{
    self.choice = item.tag;
}
@end

namespace {
using namespace ooidget_ui::kit;

TileBounds tileBounds(NSRect frame) { return { NSMinX(frame), NSMinY(frame), NSMaxX(frame), NSMaxY(frame) }; }

unsigned trackTileMenu(NSWindow* window, bool canRestore)
{
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Tile window"];
    OoidgetTileChoice* selected = [[OoidgetTileChoice alloc] init];
    menu.autoenablesItems = NO;
    for (const auto& option : tileMenuItems(canRestore)) {
        NSMenuItem* item = [menu addItemWithTitle:ns(option.label) action:@selector(pick:) keyEquivalent:@""];
        item.target = selected;
        item.tag = option.choice;
        item.enabled = option.enabled;
    }
    NSView* content = window.contentView;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(NSMaxX(content.bounds), content.isFlipped ? NSMinY(content.bounds) : NSMaxY(content.bounds)) inView:content];
    const auto choice = (unsigned)selected.choice;
    [menu release];
    [selected release];
    return choice;
}

bool placeMacTile(Window& w, unsigned choice, std::optional<TileFrames<TileBounds>> saved)
{
    NSWindow* window = w.nswin;
    const auto read = [window] { return std::optional{ tileBounds(window.frame) }; };
    const auto move = [&](const TileBounds& box) {
        w.maximized = false;
        [window setFrame:NSMakeRect(box.left, box.top, box.right - box.left, box.bottom - box.top) display:YES];
        return true;
    };
    return placeTile(tileBounds(window.screen.visibleFrame), choice, *read(), saved, read, move, [&](const auto& frames) { w.tileFrames = frames; });
}
}

bool ooidget_ui::kit::showHostTilePicker(void* handle)
{
    Window* w = W((HWND)handle);
    NSWindow* window = w ? w->nswin : nil;
    if (!window || !window.screen || (window.styleMask & NSWindowStyleMaskFullScreen)) return false;
    const auto current = tileBounds(window.frame);
    auto saved = tileFramesAt(w->tileFrames, current);
    if (!saved && w->maximized) saved = TileFrames<TileBounds>{ tileBounds(w->restoreFrame), current };
    const auto choice = trackTileMenu(window, saved.has_value());
    return placeMacTile(*w, choice, saved);
}

WINBOOL MoveWindow(HWND h, int x, int y, int w, int hgt, WINBOOL) { return SetWindowPos(h, nullptr, x, y, w, hgt, SWP_NOZORDER); }
WINBOOL GetWindowRect(HWND h, RECT* r)
{
    Window* w = W(h);
    if (!w || !r) return FALSE;
    if (w->messageOnly) {
        *r = w->place;
        return TRUE;
    }
    NSRect f = w->nswin ? w->nswin.frame : [w->field convertRect:w->field.bounds toView:nil];
    if (!w->nswin && w->field.window) f = [w->field.window convertRectToScreen:f];
    const NSPoint tl = toScreenPx(NSMakePoint(f.origin.x, f.origin.y + f.size.height)), br = toScreenPx(NSMakePoint(f.origin.x + f.size.width, f.origin.y));
    r->left = (LONG)tl.x;
    r->top = (LONG)tl.y;
    r->right = (LONG)br.x;
    r->bottom = (LONG)br.y;
    return TRUE;
}
WINBOOL IsZoomed(HWND h)
{
    Window* w = W(h);
    return w && w->maximized;
}
WINBOOL IsIconic(HWND h)
{
    Window* w = W(h);
    return w && w->nswin && w->nswin.miniaturized;
}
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
    if (w->field) w->field.stringValue = ns(w->text);
    else if (w->nswin) w->nswin.title = ns(w->text);
    return TRUE;
}
int GetWindowTextW(HWND h, LPWSTR out, int max)
{
    Window* w = W(h);
    if (!w || !out || max <= 0) return 0;
    const std::wstring t = w->field ? wstr(w->field.stringValue) : w->text;
    const int n = std::min((int)t.size(), max - 1);
    std::wmemcpy(out, t.data(), (size_t)n);
    out[n] = 0;
    return n;
}
int GetWindowTextLengthW(HWND h)
{
    Window* w = W(h);
    if (!w) return 0;
    return (int)(w->field ? wstr(w->field.stringValue).size() : w->text.size());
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
        if ((old & WS_EX_NOACTIVATE) && !(v & WS_EX_NOACTIVATE)) [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];   // (an app's own window now: its Dock icon back)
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
    return i == GWL_EXSTYLE ? (LONG_PTR)w->exStyle : i == GWLP_USERDATA ? w->userdata : i == GWLP_WNDPROC ? (LONG_PTR)w->proc : i == GWLP_ID ? w->id : 0;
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
    @autoreleasepool {
        wake();
    }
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
    ensureApp();
    std::lock_guard g(gLock);
    for (auto it = gTimers.begin(); it != gTimers.end(); ++it)
        if (it->h == h && it->id == id) {
            stopTimer(it->timer);
            gTimers.erase(it);
            break;
        }
    Timer t;
    t.h = h;
    t.id = id ? id : (UINT_PTR)(gTimers.size() + 1000);
    t.proc = proc;
    const UINT_PTR tid = t.id;
    const HWND th = h;
    t.timer = [NSTimer timerWithTimeInterval:std::max<UINT>(ms, 10) / 1000.0
                                     repeats:YES
                                       block:^(NSTimer*) {
                                         std::lock_guard g(gLock);
                                         for (auto& x : gTimers)
                                             if (x.h == th && x.id == tid) x.due = true;
                                         wake();
                                       }];
    [[NSRunLoop mainRunLoop] addTimer:t.timer forMode:NSRunLoopCommonModes];
    gTimers.push_back(t);
    return t.id;
}
WINBOOL KillTimer(HWND h, UINT_PTR id)
{
    std::lock_guard g(gLock);
    for (auto it = gTimers.begin(); it != gTimers.end(); ++it)
        if (it->h == h && it->id == id) {
            stopTimer(it->timer);
            gTimers.erase(it);
            return TRUE;
        }
    return FALSE;
}
WINBOOL ClientToScreen(HWND h, POINT* p)
{
    Window* w = W(h);
    if (!w || !p) return FALSE;
    if (w->messageOnly) {
        p->x += w->place.left;
        p->y += w->place.top;
        return TRUE;
    }
    NSView* v = w->view ? (NSView*)w->view : (NSView*)w->field;
    if (!v.window) return FALSE;
    const CGFloat s = w->scale();
    const NSPoint sp = toScreenPx([v.window convertPointToScreen:[v convertPoint:NSMakePoint(p->x / s, p->y / s) toView:nil]]);
    p->x = (LONG)std::lround(sp.x);
    p->y = (LONG)std::lround(sp.y);
    return TRUE;
}
WINBOOL ScreenToClient(HWND h, POINT* p)
{
    Window* w = W(h);
    if (!w || !p) return FALSE;
    if (w->messageOnly) {
        p->x -= w->place.left;
        p->y -= w->place.top;
        return TRUE;
    }
    NSView* v = w->view ? (NSView*)w->view : (NSView*)w->field;
    if (!v.window) return FALSE;
    const CGFloat s = w->scale();
    const NSPoint c = [v convertPoint:[v.window convertPointFromScreen:fromScreenPx(p->x, p->y)] fromView:nil];
    p->x = (LONG)std::lround(c.x * s);
    p->y = (LONG)std::lround(c.y * s);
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
    const NSPoint s = toScreenPx(NSEvent.mouseLocation);
    p->x = (LONG)std::lround(s.x);
    p->y = (LONG)std::lround(s.y);
    return TRUE;
}
WINBOOL SetCursorPos(int x, int y)
{
    const CGFloat s = mainScale();
    CGWarpMouseCursorPosition(CGPointMake(x / s, y / s));
    CGAssociateMouseAndMouseCursorPosition(true);   // (no pause after the warp: the next moves count)
    return TRUE;
}
int ShowCursor(WINBOOL show)
{
    if (show) {
        if (++gCursorShown == 0) [NSCursor unhide];
    } else {
        if (gCursorShown-- == 0) [NSCursor hide];
    }
    return gCursorShown;
}
HCURSOR LoadCursor(HINSTANCE, LPCWSTR id)
{
    switch ((uintptr_t)id) {
    case 32513: return (HCURSOR)NSCursor.IBeamCursor;
    case 32515: return (HCURSOR)NSCursor.crosshairCursor;
    case 32644: return (HCURSOR)NSCursor.resizeLeftRightCursor;
    case 32645: return (HCURSOR)NSCursor.resizeUpDownCursor;
    case 32646: return (HCURSOR)NSCursor.openHandCursor;
    case 32648: return (HCURSOR)NSCursor.operationNotAllowedCursor;
    case 32649: return (HCURSOR)NSCursor.pointingHandCursor;
    }
    return (HCURSOR)NSCursor.arrowCursor;
}
HCURSOR SetCursor(HCURSOR c)
{
    if (c) [(NSCursor*)c set];
    return nullptr;
}
HWND SetCapture(HWND h)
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
    Window* w = W(h);
    if (!w) return old;
    if (w->field) [w->field.window makeFirstResponder:w->field];
    else if (w->view) [w->nswin makeFirstResponder:w->view];
    gFocus = h;
    return old;
}
HWND GetFocus() { return gFocus; }
HWND GetForegroundWindow()
{
    NSWindow* k = NSApp.keyWindow;
    return [k isKindOfClass:W32Window.class] ? (HWND)((W32Window*)k).win : nullptr;
}
WINBOOL SetForegroundWindow(HWND h)
{
    Window* w = W(h);
    if (!w || !w->nswin) return FALSE;
    [w->nswin makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    return TRUE;
}
SHORT GetKeyState(int vk)
{
    const NSEventModifierFlags f = NSEvent.modifierFlags;
    const NSUInteger b = NSEvent.pressedMouseButtons;
    bool down = false;
    switch (vk) {
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT: down = f & NSEventModifierFlagShift; break;
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL: down = f & (NSEventModifierFlagCommand | NSEventModifierFlagControl); break;   // (Cmd: the Mac's Ctrl)
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU: down = f & NSEventModifierFlagOption; break;
    case VK_LBUTTON: down = b & 1; break;
    case VK_RBUTTON: down = b & 2; break;
    case VK_MBUTTON: down = b & 4; break;
    case VK_CAPITAL: return (f & NSEventModifierFlagCapsLock) ? 1 : 0;
    default: down = gKeysDown.count(vk) != 0;
    }
    return down ? (SHORT)0x8000 : 0;
}
SHORT GetAsyncKeyState(int vk) { return GetKeyState(vk); }
UINT GetDoubleClickTime() { return (UINT)(NSEvent.doubleClickInterval * 1000); }
int GetSystemMetrics(int i)
{
    const NSRect f = NSScreen.mainScreen.frame;
    const CGFloat s = mainScale();
    switch (i) {
    case SM_CXSCREEN: return (int)(f.size.width * s);
    case SM_CYSCREEN: return (int)(f.size.height * s);
    case SM_CXICON:
    case SM_CYICON: return 32;
    case SM_CXSMICON:
    case SM_CYSMICON: return 16;
    case SM_CXDRAG:
    case SM_CYDRAG: return (int)(4 * s);
    }
    return 0;
}
WINBOOL SystemParametersInfoW(UINT what, UINT, void* out, UINT)
{
    if (what != SPI_GETWORKAREA || !out) return FALSE;
    const NSRect v = NSScreen.mainScreen.visibleFrame;
    const NSPoint tl = toScreenPx(NSMakePoint(v.origin.x, v.origin.y + v.size.height)), br = toScreenPx(NSMakePoint(v.origin.x + v.size.width, v.origin.y));
    auto* r = (RECT*)out;
    r->left = (LONG)tl.x;
    r->top = (LONG)tl.y;
    r->right = (LONG)br.x;
    r->bottom = (LONG)br.y;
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
UINT GetDpiForSystem() { return (UINT)std::lround(96 * mainScale()); }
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
    const NSRect f = NSScreen.mainScreen.frame;
    const NSPoint tl = toScreenPx(NSMakePoint(f.origin.x, f.origin.y + f.size.height)), br = toScreenPx(NSMakePoint(f.origin.x + f.size.width, f.origin.y));
    mi->rcMonitor = { (LONG)tl.x, (LONG)tl.y, (LONG)br.x, (LONG)br.y };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi->rcWork, 0);
    return TRUE;
}
HMONITOR MonitorFromWindow(HWND, DWORD) { return (HMONITOR)1; }
int MessageBoxW(HWND, LPCWSTR text, LPCWSTR caption, UINT type)
{
    ensureApp();
    @autoreleasepool {
        NSAlert* a = [[[NSAlert alloc] init] autorelease];
        a.messageText = ns(caption ? caption : L"");
        a.informativeText = ns(text ? text : L"");
        a.alertStyle = (type & 0xF0) == MB_ICONERROR ? NSAlertStyleCritical : (type & 0xF0) == MB_ICONWARNING ? NSAlertStyleWarning : NSAlertStyleInformational;
        const UINT kind = type & 0xF;
        std::vector<int> ids;
        if (kind == MB_YESNO || kind == MB_YESNOCANCEL) {
            [a addButtonWithTitle:@"Yes"];
            [a addButtonWithTitle:@"No"];
            ids = { IDYES, IDNO };
        } else {
            [a addButtonWithTitle:@"OK"];
            ids = { IDOK };
        }
        if (kind == MB_OKCANCEL || kind == MB_YESNOCANCEL) {
            [a addButtonWithTitle:@"Cancel"];
            ids.push_back(IDCANCEL);
        }
        const NSModalResponse r = [a runModal];
        const size_t i = (size_t)(r - NSAlertFirstButtonReturn);
        return i < ids.size() ? ids[i] : IDCANCEL;
    }
}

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
HFONT__::~HFONT__()
{
    if (font) CFRelease(font);
}
HFONT CreateFontW(int height, int, int, int, int weight, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCWSTR face)
{
    auto* f = new HFONT__;
    f->face = face ? face : L"";
    f->px = std::abs(height);
    f->weight = weight ? weight : FW_NORMAL;
    // the height in the main screen's pixels (as the app computes it, at the window's DPI): NSFont's size in points.
    // A negative height is the characters' (em) height, as LOGFONT's.
    const CGFloat pt = std::max<CGFloat>(1, f->px / mainScale());
    const NSFontWeight w = f->weight >= 700 ? NSFontWeightBold : f->weight >= 600 ? NSFontWeightSemibold : f->weight >= 500 ? NSFontWeightMedium : NSFontWeightRegular;
    NSFont* font = nil;
    if (!f->face.empty() && _wcsicmp(f->face.c_str(), L"Segoe UI") != 0) {
        NSFontDescriptor* d = [NSFontDescriptor fontDescriptorWithFontAttributes:@{NSFontFamilyAttribute : ns(f->face), NSFontTraitsAttribute : @{ NSFontWeightTrait : @(w) }}];
        font = [NSFont fontWithDescriptor:d size:pt];
        if (font && ![font.familyName.lowercaseString isEqualToString:ns(f->face).lowercaseString]) font = nil;
    }
    if (!font) font = [NSFont systemFontOfSize:pt weight:w];
    f->font = (void*)CFRetain((CFTypeRef)font);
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
    NSFont* font = (NSFont*)f->font;
    const CGFloat s = mainScale();
    *tm = TEXTMETRICW();
    tm->tmAscent = (LONG)std::ceil(font.ascender * s);
    tm->tmDescent = (LONG)std::ceil(-font.descender * s);
    tm->tmHeight = tm->tmAscent + tm->tmDescent;
    tm->tmExternalLeading = (LONG)std::lround(font.leading * s);
    tm->tmWeight = f->weight;
    tm->tmAveCharWidth = (LONG)std::lround(font.pointSize * .5 * s);
    return TRUE;
}
int GetTextFaceW(HDC dc, int n, LPWSTR out)
{
    auto* f = dc ? dynamic_cast<HFONT__*>(dc->selected) : nullptr;
    if (!f || !f->font || n <= 0) return 0;
    const std::wstring name = wstr(((NSFont*)f->font).familyName);
    const int k = std::min((int)name.size(), n - 1);
    std::wmemcpy(out, name.data(), (size_t)k);
    out[k] = 0;
    return k;
}
HANDLE AddFontMemResourceEx(void* data, DWORD size, void*, DWORD* fonts)
{
    CFDataRef d = CFDataCreate(nullptr, (const UInt8*)data, size);
    CGDataProviderRef p = CGDataProviderCreateWithCFData(d);
    CGFontRef font = CGFontCreateWithDataProvider(p);
    CFErrorRef err = nullptr;
    const bool ok = font && CTFontManagerRegisterGraphicsFont(font, &err);
    if (err) CFRelease(err);
    if (font) CGFontRelease(font);
    CGDataProviderRelease(p);
    CFRelease(d);
    if (fonts) *fonts = ok ? 1 : 0;
    return ok || err ? (HANDLE)1 : nullptr;   // (already registered: as good as added)
}
int FillRect(HDC dc, const RECT*, HBRUSH b)
{
    (void)dc;
    (void)b;
    return 1;
}   // (the window's own background: the layer's)

// ---- shell -----------------------------------------------------------------------------------------------------------
namespace {
std::vector<std::wstring> gArgs;
std::wstring gCommandLine;
}
void win32ui_setArgs(int argc, char** argv)
{
    gArgs.clear();
    gCommandLine.clear();
    for (int i = 0; i < argc; ++i) {
        // (macOS gives a Finder-launched app "-psn_..." once: not the app's)
        if (i > 0 && std::strncmp(argv[i], "-psn_", 5) == 0) continue;
        gArgs.push_back(fromUtf8(argv[i]));
        if (!gCommandLine.empty()) gCommandLine += L' ';
        gCommandLine += L'"' + gArgs.back() + L'"';
    }
}
LPCWSTR GetCommandLineW() { return gCommandLine.c_str(); }
LPWSTR* CommandLineToArgvW(LPCWSTR, int* argc)   // (main()'s own arguments, as given: no re-parsing of the line)
{
    *argc = (int)gArgs.size();
    size_t bytes = sizeof(LPWSTR) * (gArgs.size() + 1);
    for (auto& a : gArgs) bytes += (a.size() + 1) * sizeof(wchar_t);
    auto* block = (BYTE*)std::calloc(1, bytes);
    auto** argv = (LPWSTR*)block;
    auto* at = (wchar_t*)(block + sizeof(LPWSTR) * (gArgs.size() + 1));
    for (size_t i = 0; i < gArgs.size(); ++i) {
        argv[i] = at;
        std::wmemcpy(at, gArgs[i].c_str(), gArgs[i].size() + 1);
        at += gArgs[i].size() + 1;
    }
    return argv;
}
void Window::placeLights()   // (AppKit lays its title bar out again on resizes and full screen: placed again after each)
{
    if (!lights || !nswin) return;
    NSButton* close = [nswin standardWindowButton:NSWindowCloseButton];
    NSView* bar = close.superview;
    if (!bar) return;
    CGFloat at = lightsX;
    for (NSWindowButton b : { NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton }) {
        NSButton* v = [nswin standardWindowButton:b];
        v.hidden = NO;
        const NSRect f = v.frame;
        // (the title bar's view is not flipped: its y from the bottom, the window's top at its top)
        const CGFloat y = bar.isFlipped ? lightsY - f.size.height / 2 : bar.bounds.size.height - lightsY - f.size.height / 2;
        [v setFrameOrigin:NSMakePoint(at, y)];
        at += f.size.width + 6;
    }
}
void win32ui_trafficLights(HWND h, float x, float centreY)
{
    Window* w = W(h);
    if (!w || !w->nswin) return;
    w->lights = true;
    w->lightsX = x;
    w->lightsY = centreY;
    // (the title bar as tall as the buttons need, down to their centre: grown by an empty toolbar, as apps do)
    w->placeLights();
}
void win32ui_overlayTitleBar(HWND h, float height)
{
    Window* w = W(h);
    if (!w || !w->nswin) return;
    const NSSize content = [w->nswin contentRectForFrameRect:w->nswin.frame].size;
    w->nswin.styleMask |= NSWindowStyleMaskFullSizeContentView;
    w->nswin.titlebarAppearsTransparent = YES;
    w->nswin.titleVisibility = NSWindowTitleHidden;
    w->nswin.movable = NO;   // (it moves where the app says: WM_NCHITTEST's HTCAPTION)
    // (the system's title bar view is about 30 points tall, the buttons clipped below it: an empty toolbar grows it - 52
    //  points unified, about 38 compact)
    if (!w->nswin.toolbar) {
        w->nswin.toolbar = [[[NSToolbar alloc] initWithIdentifier:@"ooidget.titlebar"] autorelease];
        if (@available(macOS 11.0, *)) {
            w->nswin.toolbarStyle = height < 45 ? NSWindowToolbarStyleUnifiedCompact : NSWindowToolbarStyleUnified;
            w->nswin.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
        }
    }
    [w->nswin setContentSize:content];   // (the content as large as asked: the window no taller for a title bar it has none of)
    win32ui_trafficLights(h, 20, height / 2);
}
HLOCAL LocalFree(HLOCAL p)
{
    std::free(p);
    return nullptr;
}
HINSTANCE ShellExecuteW(HWND, LPCWSTR, LPCWSTR file, LPCWSTR params, LPCWSTR, int)
{
    if (!file) return nullptr;
    const std::wstring f = file;
    NSURL* url = f.find(L"://") != std::wstring::npos || f.rfind(L"mailto:", 0) == 0 ? [NSURL URLWithString:ns(f)] : [NSURL fileURLWithPath:ns(f)];
    if (params && *params && !url.fileURL) url = [NSURL URLWithString:ns(f + L" " + params)];
    return url && [NSWorkspace.sharedWorkspace openURL:url] ? (HINSTANCE)42 : nullptr;   // (> 32: done)
}
// clipboard: CF_UNICODETEXT (an HGLOBAL of wide characters) as the pasteboard's string
namespace {
struct Global { std::vector<BYTE> bytes; };
HGLOBAL gClipboardText = nullptr;
}
HGLOBAL GlobalAlloc(UINT flags, size_t n)
{
    auto* g = new Global;
    g->bytes.assign(n, 0);
    (void)flags;
    return g;
}
void* GlobalLock(HGLOBAL g) { return g ? ((Global*)g)->bytes.data() : nullptr; }
WINBOOL GlobalUnlock(HGLOBAL) { return TRUE; }
HGLOBAL GlobalFree(HGLOBAL g)
{
    delete (Global*)g;
    return nullptr;
}
size_t GlobalSize(HGLOBAL g) { return g ? ((Global*)g)->bytes.size() : 0; }
WINBOOL OpenClipboard(HWND) { return TRUE; }
WINBOOL CloseClipboard() { return TRUE; }
WINBOOL EmptyClipboard()
{
    [NSPasteboard.generalPasteboard clearContents];
    return TRUE;
}
HANDLE SetClipboardData(UINT format, HANDLE data)
{
    if (format != CF_UNICODETEXT || !data) return nullptr;
    auto* g = (Global*)data;
    std::wstring s;
    for (size_t i = 0; i + sizeof(wchar_t) <= g->bytes.size(); i += sizeof(wchar_t)) {
        wchar_t c;
        std::memcpy(&c, &g->bytes[i], sizeof c);
        if (!c) break;
        s += c;
    }
    [NSPasteboard.generalPasteboard clearContents];
    [NSPasteboard.generalPasteboard setString:ns(s) forType:NSPasteboardTypeString];
    delete g;   // (the clipboard owns it, as Windows')
    return data;
}
HANDLE GetClipboardData(UINT format)
{
    if (format != CF_UNICODETEXT) return nullptr;
    NSString* s = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    if (!s) return nullptr;
    const std::wstring w = wstr(s);
    if (gClipboardText) GlobalFree(gClipboardText);
    gClipboardText = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    std::memcpy(GlobalLock(gClipboardText), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
    return gClipboardText;
}
UINT DragQueryFileW(HDROP d, UINT i, LPWSTR out, UINT max)
{
    if (!d) return 0;
    if (i == 0xFFFFFFFF) return (UINT)d->files.size();
    if (i >= d->files.size()) return 0;
    const auto& f = d->files[i];
    if (!out) return (UINT)f.size();
    const UINT n = std::min<UINT>((UINT)f.size(), max ? max - 1 : 0);
    std::wmemcpy(out, f.data(), n);
    if (max) out[n] = 0;
    return n;
}
void DragFinish(HDROP d) { delete d; }
void ReleaseStgMedium(STGMEDIUM* m)
{
    if (m && m->tymed == TYMED_HGLOBAL && m->hGlobal) {
        delete (HDROP)m->hGlobal;
        m->hGlobal = nullptr;
    }
}
HRESULT RegisterDragDrop(HWND h, IDropTarget* t)
{
    Window* w = W(h);
    if (!w || !w->view) return E_INVALIDARG;
    w->drop = t;
    [w->view registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    return S_OK;
}
HRESULT RevokeDragDrop(HWND h)
{
    Window* w = W(h);
    if (!w || !w->view) return E_INVALIDARG;
    w->drop = nullptr;
    [w->view unregisterDraggedTypes];
    return S_OK;
}
void CoTaskMemFree(void* p) { std::free(p); }
// file dialogs
HRESULT IShellItem::GetDisplayName(SIGDN, LPWSTR* out)
{
    *out = (LPWSTR)std::malloc((path.size() + 1) * sizeof(wchar_t));
    std::wmemcpy(*out, path.c_str(), path.size() + 1);
    return S_OK;
}
HRESULT IShellItemArray::GetItemAt(DWORD i, IShellItem** out)
{
    if (i >= items.size()) return E_INVALIDARG;
    auto* s = new IShellItem;
    s->path = items[i];
    *out = s;
    return S_OK;
}
HRESULT IFileDialog::SetFileTypes(UINT n, const COMDLG_FILTERSPEC* specs)
{
    types.clear();
    for (UINT i = 0; i < n; ++i) types.push_back({ specs[i].pszName ? specs[i].pszName : L"", specs[i].pszSpec ? specs[i].pszSpec : L"" });
    return S_OK;
}
namespace {
std::vector<std::wstring> extensionsOf(const std::wstring& spec)   // "*.mp3;*.wav" -> mp3, wav ("*.*": none - anything)
{
    std::vector<std::wstring> out;
    std::wstringstream s(spec);
    std::wstring part;
    while (std::getline(s, part, L';')) {
        while (!part.empty() && part.front() == L' ') part.erase(0, 1);
        if (part.rfind(L"*.", 0) == 0 && part != L"*.*") out.push_back(part.substr(2));
    }
    return out;
}
}
HRESULT IFileDialog::Show(HWND)
{
    ensureApp();
    @autoreleasepool {
        NSSavePanel* panel = save ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
        NSMutableArray<UTType*>* allowed = [NSMutableArray array];
        auto addTypes = [&](const std::wstring& spec) {
            for (auto& e : extensionsOf(spec))
                if (UTType* t = [UTType typeWithFilenameExtension:ns(e)]) [allowed addObject:t];
        };
        if (save && typeIndex >= 1 && typeIndex <= types.size()) addTypes(types[typeIndex - 1].second);   // (the type picked: its extension)
        else
            for (auto& t : types) addTypes(t.second);
        if (allowed.count) panel.allowedContentTypes = allowed;
        if (save) panel.allowsOtherFileTypes = YES;
        if (!folder.empty()) panel.directoryURL = [NSURL fileURLWithPath:ns(folder) isDirectory:YES];
        if (!title.empty()) panel.title = ns(title);
        if (save) {
            std::wstring n = name;
            std::wstring ext = defExt;
            if (typeIndex >= 1 && typeIndex <= types.size()) {
                auto e = extensionsOf(types[typeIndex - 1].second);
                if (!e.empty()) ext = e[0];
            }
            if (!ext.empty() && !n.empty() && n.find(L'.') == std::wstring::npos) n += L"." + ext;
            panel.nameFieldStringValue = ns(n);
            panel.canCreateDirectories = YES;
        } else {
            auto* open = (NSOpenPanel*)panel;
            open.allowsMultipleSelection = (options & FOS_ALLOWMULTISELECT) != 0;
            open.canChooseDirectories = (options & FOS_PICKFOLDERS) != 0;
            open.canChooseFiles = !(options & FOS_PICKFOLDERS);
        }
        if ([panel runModal] != NSModalResponseOK) return (HRESULT)0x800704C7;   // (cancelled)
        picked.clear();
        if (save) picked.push_back(wstr(panel.URL.path));
        else
            for (NSURL* u in ((NSOpenPanel*)panel).URLs) picked.push_back(wstr(u.path));
        if (save && !picked.empty()) {   // the type, by the name's extension (1-based, as IFileDialog's)
            const auto dot = picked[0].find_last_of(L'.');
            const std::wstring e = dot == std::wstring::npos ? L"" : picked[0].substr(dot + 1);
            for (UINT i = 0; i < types.size(); ++i)
                for (auto& x : extensionsOf(types[i].second))
                    if (_wcsicmp(x.c_str(), e.c_str()) == 0) typeIndex = i + 1;
        }
        return S_OK;
    }
}
HRESULT IFileDialog::GetResult(IShellItem** out)
{
    if (picked.empty()) return E_FAIL;
    auto* s = new IShellItem;
    s->path = picked[0];
    *out = s;
    return S_OK;
}
HRESULT IFileOpenDialog::GetResults(IShellItemArray** out)
{
    auto* a = new IShellItemArray;
    a->items = picked;
    *out = a;
    return S_OK;
}
HRESULT CoCreateInstance(CLSID_FILEDIALOG which, void*, CLSCTX, IFileDialog** out)
{
    IFileDialog* d = which == CLSID_FileSaveDialog ? new IFileDialog : static_cast<IFileDialog*>(new IFileOpenDialog);
    d->save = which == CLSID_FileSaveDialog;
    *out = d;
    return S_OK;
}
HRESULT SHCreateItemFromParsingName(LPCWSTR path, void*, IShellItem** out)
{
    if (!path) return E_INVALIDARG;
    auto* s = new IShellItem;
    s->path = path;
    *out = s;
    return S_OK;
}
HRESULT SHGetKnownFolderPath(const KNOWNFOLDERID& id, DWORD, HANDLE, PWSTR* out)
{
    NSSearchPathDirectory d = NSApplicationSupportDirectory;
    switch (id) {
    case FOLDERID_Documents: d = NSDocumentDirectory; break;
    case FOLDERID_Music: d = NSMusicDirectory; break;
    case FOLDERID_Desktop: d = NSDesktopDirectory; break;
    default: break;
    }
    NSString* p = NSSearchPathForDirectoriesInDomains(d, NSUserDomainMask, YES).firstObject;
    if (!p) return E_FAIL;
    const std::wstring w = wstr(p);
    *out = (PWSTR)std::malloc((w.size() + 1) * sizeof(wchar_t));
    std::wmemcpy(*out, w.c_str(), w.size() + 1);
    return S_OK;
}

// ---- kernel32 --------------------------------------------------------------------------------------------------------
DWORD GetEnvironmentVariableW(LPCWSTR name, LPWSTR out, DWORD max)
{
    if (!name) return 0;
    const std::string n = utf8(name);
    std::wstring v;
    if (const char* e = std::getenv(n.c_str())) v = fromUtf8(e);
    else if (n == "APPDATA" || n == "LOCALAPPDATA")
        v = wstr(NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject);   // (the app's folders: ~/Library/Application Support)
    else if (n == "USERPROFILE") v = fromUtf8(std::getenv("HOME"));
    else if (n == "TEMP" || n == "TMP") {
        v = wstr(NSTemporaryDirectory());
        while (!v.empty() && v.back() == L'/') v.pop_back();
    }
    if (v.empty()) {
        gLastError = 203;
        return 0;
    }   // (ERROR_ENVVAR_NOT_FOUND)
    if (!out || v.size() + 1 > max) return (DWORD)v.size() + 1;
    std::wmemcpy(out, v.c_str(), v.size() + 1);
    return (DWORD)v.size();
}
WINBOOL SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value)
{
    if (!name) return FALSE;
    if (value) setenv(utf8(name).c_str(), utf8(value).c_str(), 1);
    else unsetenv(utf8(name).c_str());
    return TRUE;
}
// settings: INI files, read and written whole (small; as Windows' profile functions, one call at a time)
namespace {
std::mutex gIni;
struct Ini { std::vector<std::pair<std::wstring, std::vector<std::pair<std::wstring, std::wstring>>>> sections; };
Ini readIni(LPCWSTR file)
{
    Ini ini;
    std::ifstream in(utf8(file));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
        const std::wstring w = fromUtf8(line.c_str());
        if (w.size() >= 2 && w.front() == L'[' && w.back() == L']') {
            ini.sections.push_back({ w.substr(1, w.size() - 2), {} });
            continue;
        }
        const auto eq = w.find(L'=');
        if (eq == std::wstring::npos || ini.sections.empty()) continue;
        ini.sections.back().second.push_back({ w.substr(0, eq), w.substr(eq + 1) });
    }
    return ini;
}
}
DWORD GetPrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD max, LPCWSTR file)
{
    if (!out || !max) return 0;
    std::lock_guard l(gIni);
    std::wstring v = def ? def : L"";
    const Ini ini = readIni(file);
    for (auto& [s, kv] : ini.sections)
        if (_wcsicmp(s.c_str(), section) == 0)
            for (auto& [k, x] : kv)
                if (key && _wcsicmp(k.c_str(), key) == 0) v = x;
    const DWORD n = std::min<DWORD>((DWORD)v.size(), max - 1);
    std::wmemcpy(out, v.data(), n);
    out[n] = 0;
    return n;
}
UINT GetPrivateProfileIntW(LPCWSTR section, LPCWSTR key, int def, LPCWSTR file)
{
    wchar_t b[64];
    if (!GetPrivateProfileStringW(section, key, L"", b, 64, file)) return (UINT)def;
    wchar_t* end = nullptr;
    const long v = std::wcstol(b, &end, 10);
    return end == b ? (UINT)def : (UINT)v;
}
WINBOOL WritePrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file)
{
    if (!section || !file) return FALSE;
    std::lock_guard l(gIni);
    Ini ini = readIni(file);
    auto sec = std::find_if(ini.sections.begin(), ini.sections.end(), [&](auto& s) { return _wcsicmp(s.first.c_str(), section) == 0; });
    if (!key) {
        if (sec != ini.sections.end()) ini.sections.erase(sec);
    }   // (no key: the section goes)
    else {
        if (sec == ini.sections.end()) {
            if (!value) return TRUE;
            ini.sections.push_back({ section, {} });
            sec = ini.sections.end() - 1;
        }
        auto& kv = sec->second;
        auto it = std::find_if(kv.begin(), kv.end(), [&](auto& p) { return _wcsicmp(p.first.c_str(), key) == 0; });
        if (!value) {
            if (it != kv.end()) kv.erase(it);
        } else if (it != kv.end()) it->second = value;
        else kv.push_back({ key, value });
    }
    std::error_code e;
    std::filesystem::create_directories(std::filesystem::path(utf8(file)).parent_path(), e);
    std::ofstream o(utf8(file) + ".tmp", std::ios::binary);
    for (auto& [s, kv] : ini.sections) {
        o << "[" << utf8(s) << "]\n";
        for (auto& [k, v] : kv) o << utf8(k) << "=" << utf8(v) << "\n";
    }
    o.close();
    return std::rename((utf8(file) + ".tmp").c_str(), utf8(file).c_str()) == 0;
}
DWORD GetLastError() { return gLastError; }
void SetLastError(DWORD e) { gLastError = e; }
DWORD GetCurrentProcessId() { return (DWORD)getpid(); }
DWORD GetCurrentThreadId()
{
    uint64_t id = 0;
    pthread_threadid_np(nullptr, &id);
    return (DWORD)id;
}
// handles: files and sockets (a descriptor), processes (a pid)
namespace {
struct KHandle {
    enum Kind { Fd, Process, Self } kind = Fd;
    int fd = -1;
    pid_t pid = 0;
    bool child = false;
    int status = -1;
};
std::mutex gHandles;
std::set<KHandle*> gHandleSet;
KHandle* handle(KHandle::Kind k)
{
    auto* h = new KHandle;
    h->kind = k;
    std::lock_guard l(gHandles);
    gHandleSet.insert(h);
    return h;
}
KHandle* H(HANDLE h)
{
    std::lock_guard l(gHandles);
    auto* x = (KHandle*)h;
    return gHandleSet.count(x) ? x : nullptr;
}
}
HANDLE GetCurrentProcess()
{
    static KHandle* self = [] {
        auto* h = handle(KHandle::Self);
        h->pid = getpid();
        return h;
    }();
    return self;
}
HANDLE OpenProcess(DWORD, WINBOOL, DWORD pid)
{
    if (kill((pid_t)pid, 0) != 0 && errno != EPERM) {
        gLastError = 87;
        return nullptr;
    }
    auto* h = handle(KHandle::Process);
    h->pid = (pid_t)pid;
    return h;
}
WINBOOL QueryFullProcessImageNameW(HANDLE p, DWORD, LPWSTR out, DWORD* n)
{
    KHandle* h = H(p);
    if (!h || !n) return FALSE;
    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(h->pid, path, sizeof path) <= 0) return FALSE;
    const std::wstring w = fromUtf8(path);
    if (w.size() + 1 > *n) return FALSE;
    std::wmemcpy(out, w.c_str(), w.size() + 1);
    *n = (DWORD)w.size();
    return TRUE;
}
WINBOOL GetExitCodeProcess(HANDLE p, DWORD* code)
{
    KHandle* h = H(p);
    if (!h || !code) return FALSE;
    if (h->child) {
        if (h->status < 0) {
            int st = 0;
            if (waitpid(h->pid, &st, WNOHANG) == h->pid) h->status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
        }
        *code = h->status < 0 ? STILL_ACTIVE : (DWORD)h->status;
        return TRUE;
    }
    *code = kill(h->pid, 0) == 0 || errno == EPERM ? STILL_ACTIVE : 0;
    return TRUE;
}
WINBOOL TerminateProcess(HANDLE p, UINT)
{
    KHandle* h = H(p);
    return h && kill(h->pid, SIGKILL) == 0;
}
WINBOOL GetProcessTimes(HANDLE p, FILETIME* created, FILETIME* exited, FILETIME* kernel, FILETIME* user)
{
    KHandle* h = H(p);
    if (!h || h->kind != KHandle::Self) return FALSE;
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    auto ft = [](const timeval& t) {
        const uint64_t v = ((uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_usec) * 10;
        FILETIME f;
        f.dwLowDateTime = (DWORD)v;
        f.dwHighDateTime = (DWORD)(v >> 32);
        return f;
    };
    if (created) *created = {};
    if (exited) *exited = {};
    if (kernel) *kernel = ft(u.ru_stime);
    if (user) *user = ft(u.ru_utime);
    return TRUE;
}
HMODULE LoadLibraryW(LPCWSTR path) { return path ? dlopen(utf8(path).c_str(), RTLD_NOW | RTLD_LOCAL) : nullptr; }
void* GetProcAddress(HMODULE m, const char* name) { return m ? dlsym(m, name) : nullptr; }
WINBOOL FreeLibrary(HMODULE m) { return m && dlclose(m) == 0; }
int GetThreadPriority(HANDLE)
{
    qos_class_t q = QOS_CLASS_UNSPECIFIED;
    int rel = 0;
    pthread_get_qos_class_np(pthread_self(), &q, &rel);
    return q == QOS_CLASS_BACKGROUND       ? THREAD_PRIORITY_LOWEST :
           q == QOS_CLASS_UTILITY          ? THREAD_PRIORITY_BELOW_NORMAL :
           q == QOS_CLASS_USER_INTERACTIVE ? THREAD_PRIORITY_HIGHEST :
                                             THREAD_PRIORITY_NORMAL;
}
WINBOOL SetThreadPriority(HANDLE, int p)
{
    const qos_class_t q = p <= THREAD_PRIORITY_LOWEST ? QOS_CLASS_BACKGROUND : p < 0 ? QOS_CLASS_UTILITY : p > 0 ? QOS_CLASS_USER_INTERACTIVE : QOS_CLASS_USER_INITIATED;
    return pthread_set_qos_class_self_np(q, 0) == 0;
}
int _wdupenv_s(wchar_t** out, size_t* n, const wchar_t* name)
{
    *out = nullptr;
    if (n) *n = 0;
    std::string v;
    if (name && std::wstring(name) == L"APPDATA") {
        if (const char* h = getenv("HOME")) v = std::string(h) + "/Library/Application Support";
    } else if (const char* e = name ? getenv(utf8(name).c_str()) : nullptr) v = e;
    if (v.empty()) return 0;
    const std::wstring w = fromUtf8(v.c_str());
    *out = (wchar_t*)malloc((w.size() + 1) * sizeof(wchar_t));
    wcscpy(*out, w.c_str());
    if (n) *n = w.size() + 1;
    return 0;
}
WINBOOL GetProcessMemoryInfo(HANDLE p, PROCESS_MEMORY_COUNTERS* pmc, DWORD cb)
{
    KHandle* h = H(p);
    if (!h || h->kind != KHandle::Self || !pmc || cb < sizeof(PROCESS_MEMORY_COUNTERS)) return FALSE;
    task_vm_info_data_t vm{};
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &n) != KERN_SUCCESS) return FALSE;
    mach_task_basic_info_data_t b{};
    mach_msg_type_number_t bn = MACH_TASK_BASIC_INFO_COUNT;
    task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&b, &bn);
    pmc->WorkingSetSize = (size_t)vm.resident_size;
    pmc->PeakWorkingSetSize = (size_t)b.resident_size_max;
    pmc->PagefileUsage = (size_t)vm.phys_footprint;
    pmc->PeakPagefileUsage = (size_t)vm.ledger_phys_footprint_peak;
    if (cb >= sizeof(PROCESS_MEMORY_COUNTERS_EX)) ((PROCESS_MEMORY_COUNTERS_EX*)pmc)->PrivateUsage = (size_t)vm.phys_footprint;
    return TRUE;
}
WINBOOL CreateProcessW(LPCWSTR app, LPWSTR cmd, void*, void*, WINBOOL, DWORD, void*, LPCWSTR dir, STARTUPINFOW*, PROCESS_INFORMATION* pi)
{
    // the command line split as Windows' would be quoted ("a b" c); the program its first part, or app
    std::vector<std::string> args;
    if (cmd) {
        std::wstring c = cmd, cur;
        bool quoted = false, any = false;
        for (wchar_t ch : c) {
            if (ch == L'"') {
                quoted = !quoted;
                any = true;
            } else if (ch == L' ' && !quoted) {
                if (any || !cur.empty()) args.push_back(utf8(cur));
                cur.clear();
                any = false;
            } else cur += ch;
        }
        if (any || !cur.empty()) args.push_back(utf8(cur));
    }
    const std::string exe = app ? utf8(app) : args.empty() ? "" : args[0];
    if (exe.empty()) return FALSE;
    if (args.empty()) args.push_back(exe);
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (dir) posix_spawn_file_actions_addchdir_np(&fa, utf8(dir).c_str());
    pid_t pid = 0;
    const int r = posix_spawn(&pid, exe.c_str(), &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (r != 0) {
        gLastError = 2;
        return FALSE;
    }
    if (pi) {
        auto* h = handle(KHandle::Process);
        h->pid = pid;
        h->child = true;
        pi->hProcess = h;
        pi->hThread = nullptr;
        pi->dwProcessId = (DWORD)pid;
        pi->dwThreadId = 0;
    }
    return TRUE;
}
DWORD WaitForSingleObject(HANDLE p, DWORD ms)
{
    KHandle* h = H(p);
    if (!h || h->kind != KHandle::Process) return WAIT_FAILED;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms == INFINITE ? 1LL << 40 : ms);
    for (;;) {
        DWORD code = 0;
        GetExitCodeProcess(h, &code);
        if (code != STILL_ACTIVE) return WAIT_OBJECT_0;
        if (std::chrono::steady_clock::now() >= until) return WAIT_TIMEOUT;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
WINBOOL CloseHandle(HANDLE p)
{
    KHandle* h = H(p);
    if (!h) return FALSE;
    if (h->kind == KHandle::Self) return TRUE;
    if (h->kind == KHandle::Fd && h->fd > 2) ::close(h->fd);
    {
        std::lock_guard l(gHandles);
        gHandleSet.erase(h);
    }
    delete h;
    return TRUE;
}
DWORD GetModuleFileNameW(HMODULE, LPWSTR out, DWORD max)
{
    char path[4096];
    uint32_t n = sizeof path;
    if (_NSGetExecutablePath(path, &n) != 0) return 0;
    char real[PATH_MAX];
    const std::wstring w = fromUtf8(realpath(path, real) ? real : path);
    if (!out || !max) return 0;
    const DWORD k = std::min<DWORD>((DWORD)w.size(), max - 1);
    std::wmemcpy(out, w.c_str(), k);
    out[k] = 0;
    return k;
}
WINBOOL GetComputerNameW(LPWSTR out, DWORD* n)
{
    const std::wstring w = wstr(NSHost.currentHost.localizedName ?: NSProcessInfo.processInfo.hostName);
    if (!n || w.size() + 1 > *n) return FALSE;
    std::wmemcpy(out, w.c_str(), w.size() + 1);
    *n = (DWORD)w.size();
    return TRUE;
}
DWORD GetActiveProcessorCount(WORD) { return (DWORD)std::max(1u, std::thread::hardware_concurrency()); }
DWORD GetTickCount() { return (DWORD)GetTickCount64(); }
void GetLocalTime(SYSTEMTIME* t)
{
    timeval tv;
    gettimeofday(&tv, nullptr);
    std::tm tm{};
    const time_t s = tv.tv_sec;
    localtime_r(&s, &tm);
    t->wYear = (WORD)(tm.tm_year + 1900);
    t->wMonth = (WORD)(tm.tm_mon + 1);
    t->wDayOfWeek = (WORD)tm.tm_wday;
    t->wDay = (WORD)tm.tm_mday;
    t->wHour = (WORD)tm.tm_hour;
    t->wMinute = (WORD)tm.tm_min;
    t->wSecond = (WORD)tm.tm_sec;
    t->wMilliseconds = (WORD)(tv.tv_usec / 1000);
}
void GetSystemTimeAsFileTime(FILETIME* t)   // (100 ns since 1601)
{
    timeval tv;
    gettimeofday(&tv, nullptr);
    const uint64_t v = ((uint64_t)tv.tv_sec + 11644473600ull) * 10000000ull + (uint64_t)tv.tv_usec * 10;
    t->dwLowDateTime = (DWORD)v;
    t->dwHighDateTime = (DWORD)(v >> 32);
}
DWORD GetTempPathW(DWORD n, LPWSTR out)
{
    std::wstring w = wstr(NSTemporaryDirectory());
    if (w.empty() || w.back() != L'/') w += L'/';
    if (!out || w.size() + 1 > n) return (DWORD)w.size() + 1;
    std::wmemcpy(out, w.c_str(), w.size() + 1);
    return (DWORD)w.size();
}
DWORD GetFileAttributesW(LPCWSTR path)
{
    struct stat st;
    if (!path || stat(utf8(path).c_str(), &st) != 0) {
        gLastError = ERROR_FILE_NOT_FOUND;
        return INVALID_FILE_ATTRIBUTES;
    }
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}
WINBOOL CreateDirectoryW(LPCWSTR path, void*)
{
    if (!path) return FALSE;
    if (mkdir(utf8(path).c_str(), 0755) == 0) return TRUE;
    gLastError = errno == EEXIST ? ERROR_ALREADY_EXISTS : ERROR_ACCESS_DENIED;
    return FALSE;
}
std::string win32ui_pipePath(const wchar_t* pipeName)   // "\\.\pipe\app" -> <this user's temporary folder>/app.sock
{
    std::wstring n = pipeName ? pipeName : L"";
    if (auto s = n.find_last_of(L"\\/"); s != std::wstring::npos) n = n.substr(s + 1);
    std::string dir = [NSTemporaryDirectory() UTF8String] ?: "/tmp/";
    if (dir.empty() || dir.back() != '/') dir += '/';
    return dir + utf8(n) + ".sock";
}
HANDLE CreateFileW(LPCWSTR path, DWORD access, DWORD, void*, DWORD disposition, DWORD, HANDLE)
{
    if (!path) {
        gLastError = ERROR_FILE_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    const std::wstring p = path;
    if (p.rfind(L"\\\\.\\pipe\\", 0) == 0) {   // a named pipe's client end: the server's Unix socket
        const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) {
            gLastError = ERROR_ACCESS_DENIED;
            return INVALID_HANDLE_VALUE;
        }
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::strncpy(a.sun_path, win32ui_pipePath(path).c_str(), sizeof a.sun_path - 1);
        if (connect(fd, (sockaddr*)&a, sizeof a) != 0) {
            ::close(fd);
            gLastError = ERROR_FILE_NOT_FOUND;
            return INVALID_HANDLE_VALUE;
        }
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
        auto* h = handle(KHandle::Fd);
        h->fd = fd;
        return h;
    }
    int flags = (access & GENERIC_WRITE) ? ((access & GENERIC_READ) ? O_RDWR : O_WRONLY) : O_RDONLY;
    switch (disposition) {
    case CREATE_ALWAYS: flags |= O_CREAT | O_TRUNC; break;
    case CREATE_NEW: flags |= O_CREAT | O_EXCL; break;
    case OPEN_ALWAYS: flags |= O_CREAT; break;
    default: break;
    }
    const int fd = ::open(utf8(p).c_str(), flags | O_CLOEXEC, 0644);
    if (fd < 0) {
        gLastError = errno == ENOENT ? ERROR_FILE_NOT_FOUND : errno == EEXIST ? ERROR_ALREADY_EXISTS : ERROR_ACCESS_DENIED;
        return INVALID_HANDLE_VALUE;
    }
    auto* h = handle(KHandle::Fd);
    h->fd = fd;
    return h;
}
WINBOOL ReadFile(HANDLE f, void* buf, DWORD n, DWORD* got, void*)
{
    KHandle* h = H(f);
    if (!h || h->kind != KHandle::Fd) return FALSE;
    ssize_t r;
    do r = ::read(h->fd, buf, n);
    while (r < 0 && errno == EINTR);
    if (got) *got = r > 0 ? (DWORD)r : 0;
    return r >= 0;
}
WINBOOL WriteFile(HANDLE f, const void* buf, DWORD n, DWORD* wrote, void*)
{
    KHandle* h = H(f);
    if (!h || h->kind != KHandle::Fd) return FALSE;
    size_t done = 0;
    while (done < n) {
        const ssize_t r = ::write(h->fd, (const char*)buf + done, n - done);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        done += (size_t)r;
    }
    if (wrote) *wrote = (DWORD)done;
    return done == n;
}
WINBOOL FlushFileBuffers(HANDLE f)
{
    KHandle* h = H(f);
    return h && h->kind == KHandle::Fd && fsync(h->fd) == 0;
}
HANDLE GetStdHandle(DWORD which)
{
    static KHandle* std3[3] = { nullptr, nullptr, nullptr };
    const int i = which == STD_INPUT_HANDLE ? 0 : which == STD_OUTPUT_HANDLE ? 1 : 2;
    if (!std3[i]) {
        std3[i] = handle(KHandle::Fd);
        std3[i]->fd = i;
    }
    return std3[i];
}
int MultiByteToWideChar(UINT, DWORD, const char* s, int n, LPWSTR out, int max)
{
    if (!s) return 0;
    const std::string in = n < 0 ? std::string(s) : std::string(s, (size_t)n);
    std::wstring w = fromUtf8(in.c_str());
    if (n < 0) w.push_back(0);   // (-1: its terminator counted, as Windows')
    if (!out || !max) return (int)w.size();
    const int k = std::min((int)w.size(), max);
    std::wmemcpy(out, w.data(), (size_t)k);
    return k;
}
int WideCharToMultiByte(UINT, DWORD, LPCWSTR s, int n, char* out, int max, const char*, WINBOOL*)
{
    if (!s) return 0;
    std::string u = utf8(n < 0 ? std::wstring_view(s) : std::wstring_view(s, (size_t)n));
    if (n < 0) u.push_back(0);
    if (!out || !max) return (int)u.size();
    const int k = std::min((int)u.size(), max);
    std::memcpy(out, u.data(), (size_t)k);
    return k;
}

HRESULT DwmFlush()   // (not a wait: the next paint held until the screen's next refresh, the loop free for input meanwhile)
{
    static double period = 0;
    if (period == 0) {
        NSInteger fps = NSScreen.mainScreen.maximumFramesPerSecond;
        period = 1.0 / (fps > 0 ? fps : 60);
    }
    gPaintAt = (std::floor(CACurrentMediaTime() / period) + 1) * period;
    return S_OK;
}

// ---- resources: the program's, registered by its generated table (ooidget_ui_resources) ----
struct HRSRC__ {
    const void* data;
    size_t size;
};
namespace {
std::map<std::pair<int, int>, HRSRC__>& resources()
{
    static std::map<std::pair<int, int>, HRSRC__> r;
    return r;
}
}
void ooidget_ui::registerResource(int id, int type, const void* data, size_t size) { resources()[{ id, type }] = { data, size }; }
HRSRC FindResourceW(HMODULE, LPCWSTR name, LPCWSTR type)
{
    if ((uintptr_t)name > 0xffff || (uintptr_t)type > 0xffff) return nullptr;   // (by number only, as the .rc gives them)
    auto it = resources().find({ (int)(uintptr_t)name, (int)(uintptr_t)type });
    return it == resources().end() ? nullptr : &it->second;
}
const void* LockResource(HGLOBAL g) { return g ? ((HRSRC__*)g)->data : nullptr; }
DWORD SizeofResource(HMODULE, HRSRC r) { return r ? (DWORD)r->size : 0; }
