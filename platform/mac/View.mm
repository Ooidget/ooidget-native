// platform::View on macOS: a layer-backed NSView whose layer shows the canvas's frames (each present() a CGImage of the
// swap chain's pixels), and its mouse, wheel and keys passed on as the Win32 code had them.
#include "../View.h"
#include <atomic>
#include <cstdio>
#include <unistd.h>
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <Metal/Metal.h>
#import <CoreVideo/CoreVideo.h>
#import <Carbon/Carbon.h>   // (kVK_ key codes)

namespace ooidget_ui::platform { class MacView; }

@interface OoidgetView : NSView
@property(nonatomic, assign) ooidget_ui::platform::MacView* owner;
@end

namespace ooidget_ui::platform {
class MacView final : public View, public HWND__ {
public:
    explicit MacView(ViewEvents e) : events(std::move(e))
    {
        view = [[OoidgetView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)];
        view.owner = this;
        view.wantsLayer = YES;   // (its layer: makeBackingLayer's - a Metal one where there is a card, as the application's window)
        view.layerContentsRedrawPolicy = NSViewLayerContentsRedrawOnSetNeedsDisplay;
        view.layer.contentsGravity = kCAGravityTopLeft;   // (a frame a size behind while resizing: pinned, not stretched)
        view.layer.opaque = YES;
    }
    ~MacView() override
    {
        animate(false);
        lockPointer(false);
        view.owner = nullptr;
        [view removeFromSuperview];
        [view release];
    }
    // every refresh of the display: a CVDisplayLink (its own thread) asking the main loop for a paint - not a timer, which
    // macOS slows for a process in the background (a host's AU helper) - and the process kept out of App Nap meanwhile
    void animate(bool on) override
    {
        if (on == (link != nullptr)) return;
        if (on) {
            if (CVDisplayLinkCreateWithActiveCGDisplays(&link) != kCVReturnSuccess) {
                link = nullptr;
                return;
            }
            CVDisplayLinkSetOutputCallback(
                link,
                [](CVDisplayLinkRef, const CVTimeStamp*, const CVTimeStamp*, CVOptionFlags, CVOptionFlags*, void* me) -> CVReturn {
                    auto* self = (MacView*)me;
                    if (self->tickQueued.exchange(true)) return kCVReturnSuccess;   // (the last one not painted yet: skipped)
                    OoidgetView* v = self->view;
                    [v retain];
                    dispatch_async(dispatch_get_main_queue(), ^{
                      if (v.owner == self) {
                          self->tickQueued = false;
                          if (CACurrentMediaTime() >= self->restUntil) self->paintTimed();
                      }
                      [v release];
                    });
                    return kCVReturnSuccess;
                },
                this);
            CVDisplayLinkStart(link);
            activity = [[[NSProcessInfo processInfo] beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical reason:@"ooidget-ui: animating"] retain];
        } else {
            CVDisplayLinkStop(link);
            CVDisplayLinkRelease(link);
            link = nullptr;
            if (activity) {
                [[NSProcessInfo processInfo] endActivity:activity];
                [activity release];
                activity = nil;
            }
        }
    }
    // View
    HWND window() override { return this; }
    void* native() override { return (__bridge void*)view; }
    void invalidate() override
    {
        if (!metalLayer()) {
            [view setNeedsDisplay:YES];
            return;
        }
        // (a Metal layer: AppKit asks no updateLayer of it - a paint queued on the main loop instead, one at a time)
        if (paintQueued) return;
        paintQueued = true;
        OoidgetView* v = view;
        dispatch_async(dispatch_get_main_queue(), ^{
          if (v.owner != this) return;
          paintQueued = false;
          paintTimed();
        });   // (flushed: a host's loop may commit none until the next event - the frame unseen till then)
    }
    unsigned pixelWidth() const override { return (unsigned)std::lround(view.bounds.size.width * scale()); }
    unsigned pixelHeight() const override { return (unsigned)std::lround(view.bounds.size.height * scale()); }
    float dpi() const override { return 96 * (float)scale(); }
    void lockPointer(bool on) override
    {
        if (on == locked) return;
        locked = on;
        if (on) {
            CGAssociateMouseAndMouseCursorPosition(false);
            [NSCursor hide];
        } else {
            CGAssociateMouseAndMouseCursorPosition(true);
            [NSCursor unhide];
        }
    }
    bool pointerOver() const override
    {
        if (!view.window) return false;
        const NSPoint p = [view convertPoint:[view.window mouseLocationOutsideOfEventStream] fromView:nil];
        return NSPointInRect(p, view.bounds);
    }
    // HWND__ (the canvas's swap chain): on the graphics card when the view's layer is a Metal one, else its CGImages
    void* metalLayer() override { return [view.layer isKindOfClass:[CAMetalLayer class]] ? (__bridge void*)view.layer : nullptr; }
    bool shown() const override { return view.window != nil && !view.hiddenOrHasHiddenAncestor; }
    void present(const uint32_t* px, unsigned w, unsigned h, size_t stride) override
    {
        CFDataRef data = CFDataCreate(nullptr, (const UInt8*)px, (CFIndex)(stride * h));
        CGDataProviderRef prov = CGDataProviderCreateWithCFData(data);
        static CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGImageRef img = CGImageCreate(w, h, 8, 32, stride, srgb, kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little, prov, nullptr, false, kCGRenderingIntentDefault);
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        view.layer.contentsScale = scale();
        view.layer.contents = (__bridge id)img;
        [CATransaction commit];
        CGImageRelease(img);
        CGDataProviderRelease(prov);
        CFRelease(data);
    }
    // a paint, flushed to the screen (a host's loop may commit nothing until its next event), and every 5 s a line in the
    // log, if /tmp/ooidget-ui-view.log exists: how it draws (Metal or the CPU), how often and how long
    void paintTimed()
    {
        const double t0 = CACurrentMediaTime();
        if (events.paint) events.paint();
        [CATransaction flush];
        const double t1 = CACurrentMediaTime();
        ++frames;
        paintSec += t1 - t0;
        // (a slow paint - over 12 ms: a slow machine, or a host under Rosetta running the translated build - and the display's
        //  refreshes rest as long as it took: at most half the host's main thread, frames dropped instead of its own events
        //  queuing behind them; a fast one paints every refresh)
        restUntil = t1 - t0 > .012 ? t1 + (t1 - t0) : 0;
        if (statsAt == 0) statsAt = t1;
        static const bool logging = access("/tmp/ooidget-ui-view.log", F_OK) == 0;   // (only when asked for: that file there)
        if (logging && t1 - statsAt >= 5) {
            NSString* line = [NSString stringWithFormat:@"ooidget-ui view: %s, %.0f frames/s, paint %.1f ms, display link %s, window layer-backed %s", metalLayer() ? "Metal" : "CPU",
                                                        frames / (t1 - statsAt), 1000 * paintSec / std::max(1, frames), link ? "on" : "off", view.window.contentView.wantsLayer ? "yes" : "no"];
            if (FILE* f = std::fopen("/tmp/ooidget-ui-view.log", "a")) {
                std::fprintf(f, "%s %s\n", [[[NSDate date] description] UTF8String], line.UTF8String);
                std::fclose(f);
            }   // (a host may not pass its log on)
            frames = 0;
            paintSec = 0;
            statsAt = t1;
        }
    }
    int frames = 0;
    double paintSec = 0, statsAt = 0, restUntil = 0;
    // the view's (OoidgetView calls these)
    CGFloat scale() const { return view.window ? view.window.backingScaleFactor : NSScreen.mainScreen ? NSScreen.mainScreen.backingScaleFactor : 1; }
    NSPoint pixels(NSEvent* e) const
    {
        const NSPoint p = [view convertPoint:e.locationInWindow fromView:nil];
        return NSMakePoint(p.x * scale(), p.y * scale());
    }
    ViewEvents events;
    OoidgetView* view = nil;
    bool locked = false, paintQueued = false;
    CVDisplayLinkRef link = nullptr;
    id activity = nil;
    std::atomic<bool> tickQueued{ false };
    NSPoint anchor{};
};

std::unique_ptr<View> View::create(ViewEvents events) { return std::make_unique<MacView>(std::move(events)); }

static int vkOf(NSEvent* e)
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
    }
    NSString* s = e.charactersIgnoringModifiers;
    if (s.length == 1) {
        const unichar c = [s.uppercaseString characterAtIndex:0];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    return 0;
}
}

using ooidget_ui::platform::MacView;

@implementation OoidgetView {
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
// the keyboard only for a view that takes keys (its key or text handler set): in a host, a plugin that took it on a click
// kept the host's own keys from it (Ableton's computer MIDI keyboard went silent once the application was clicked)
- (BOOL)acceptsFirstResponder
{
    return self.owner && (self.owner->events.key || self.owner->events.text);
}
- (BOOL)acceptsFirstMouse:(NSEvent*)e
{
    return YES;
}
- (BOOL)wantsUpdateLayer
{
    return YES;
}
- (CALayer*)makeBackingLayer
{
    const char* gpu = std::getenv("OOIDGET_UI_GPU");
    if (gpu && gpu[0] == '0') return [super makeBackingLayer];
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) return [super makeBackingLayer];
    CAMetalLayer* l = [CAMetalLayer layer];
    l.device = device;
    l.pixelFormat = MTLPixelFormatBGRA8Unorm;
    l.framebufferOnly = NO;
    l.opaque = YES;
    [device release];
    return l;
}
- (void)updateLayer
{
    if (self.owner && self.owner->events.paint) self.owner->events.paint();
}
- (void)updateTrackingAreas
{
    if (tracking) {
        [self removeTrackingArea:tracking];
        [tracking release];
    }
    tracking = [[NSTrackingArea alloc] initWithRect:self.bounds
                                            options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect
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
- (void)setFrameSize:(NSSize)s
{
    [super setFrameSize:s];
    if (self.owner && self.owner->events.resized) self.owner->events.resized();
    if (self.owner) self.owner->invalidate();
}
- (void)viewDidChangeBackingProperties
{
    self.layer.contentsScale = self.window ? self.window.backingScaleFactor : 1;
    if (self.owner && self.owner->events.resized) self.owner->events.resized();
    if (self.owner) self.owner->invalidate();
}
- (void)viewDidMoveToWindow
{
    // its window's views up to it layer-backed: in a window that isn't, AppKit shows a Metal layer's frames only as the
    // window itself redraws (a host's: a frame now and then)
    for (NSView* v = self.superview; v && self.window; v = v.superview)
        if (!v.wantsLayer) v.wantsLayer = YES;
    self.layer.contentsScale = self.window ? self.window.backingScaleFactor : 1;
    if (self.owner && self.owner->events.resized) self.owner->events.resized();
    if (self.owner) self.owner->invalidate();
}
// a locked pointer: where it was pressed, pushed by this event's movement (the Win32 code put it back there after each)
- (NSPoint)at:(NSEvent*)e
{
    MacView* o = self.owner;
    if (o->locked) {
        const CGFloat s = o->scale();
        return NSMakePoint(o->anchor.x + e.deltaX * s, o->anchor.y + e.deltaY * s);
    }
    return o->pixels(e);
}
- (void)mouseDown:(NSEvent*)e
{
    MacView* o = self.owner;
    if (!o) return;
    if (self.acceptsFirstResponder) [self.window makeFirstResponder:self];
    const NSPoint p = o->pixels(e);
    o->anchor = p;
    if (o->events.down) o->events.down(p.x, p.y, e.clickCount == 2);
}
- (void)mouseDragged:(NSEvent*)e
{
    MacView* o = self.owner;
    if (!o || !o->events.move) return;
    const NSPoint p = [self at:e];
    o->events.move(p.x, p.y, true);
}
- (void)mouseMoved:(NSEvent*)e
{
    MacView* o = self.owner;
    if (!o || !o->events.move) return;
    const NSPoint p = o->pixels(e);
    o->events.move(p.x, p.y, false);
}
- (void)mouseExited:(NSEvent*)e
{
    MacView* o = self.owner;
    if (o && o->events.leave && !(NSEvent.pressedMouseButtons & 1)) o->events.leave();
}
- (void)mouseUp:(NSEvent*)e
{
    MacView* o = self.owner;
    if (!o) return;
    const NSPoint p = o->locked ? o->anchor : o->pixels(e);
    if (o->events.up) o->events.up(p.x, p.y);
    o->lockPointer(false);
}
- (void)scrollWheel:(NSEvent*)e
{
    MacView* o = self.owner;
    if (!o || !o->events.wheel) return;
    const NSPoint p = o->pixels(e);
    const CGFloat notches = e.hasPreciseScrollingDeltas ? e.scrollingDeltaY / 40 : e.scrollingDeltaY;   // (a trackpad's points: ~40 a notch)
    if (notches != 0) o->events.wheel(p.x, p.y, (float)notches);
}
- (void)keyDown:(NSEvent*)e
{
    MacView* o = self.owner;
    if (!o) return;
    if (const int vk = ooidget_ui::platform::vkOf(e); vk && o->events.key) o->events.key(vk, true);
    if (o->events.text && e.characters.length && !(e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl))) {
        NSString* s = e.characters;
        std::wstring w;
        for (NSUInteger i = 0; i < s.length; ++i) {
            const unichar c = [s characterAtIndex:i];
            if (c >= 0x20 && c != 0x7f && (c < 0xf700 || c > 0xf8ff)) w += (wchar_t)c;
        }   // (no controls, no function keys)
        if (!w.empty()) o->events.text(w);
    }
}
- (void)keyUp:(NSEvent*)e
{
    MacView* o = self.owner;
    if (!o) return;
    if (const int vk = ooidget_ui::platform::vkOf(e); vk && o->events.key) o->events.key(vk, false);
}
@end

// The two Win32 calls the canvas itself makes (Canvas.cpp), for a program without the Win32 shell (compat/win32ui_mac.mm
// - a plugin's editor): weak, so an app's shell, which has its own (its DPI-unaware mode, its last error), is used instead.
#include "win32ui.h"
#include <sys/stat.h>
__attribute__((weak)) UINT GetDpiForSystem() { return (UINT)std::lround(96 * (NSScreen.mainScreen ? NSScreen.mainScreen.backingScaleFactor : 1)); }
__attribute__((weak)) DWORD GetFileAttributesW(LPCWSTR path)
{
    if (!path) return INVALID_FILE_ATTRIBUTES;
    std::string p;
    for (const wchar_t* c = path; *c; ++c) {   // (UTF-8)
        const uint32_t u = (uint32_t)*c;
        if (u < 0x80) p += (char)u;
        else if (u < 0x800) {
            p += (char)(0xC0 | (u >> 6));
            p += (char)(0x80 | (u & 63));
        } else if (u < 0x10000) {
            p += (char)(0xE0 | (u >> 12));
            p += (char)(0x80 | ((u >> 6) & 63));
            p += (char)(0x80 | (u & 63));
        } else {
            p += (char)(0xF0 | (u >> 18));
            p += (char)(0x80 | ((u >> 12) & 63));
            p += (char)(0x80 | ((u >> 6) & 63));
            p += (char)(0x80 | (u & 63));
        }
    }
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}
