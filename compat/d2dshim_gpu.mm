// d2dshim_gpu.h on Metal through NanoVG (compat/nanovg: its tessellation and anti-aliasing, MetalNanoVG's backend).
// A frame is drawn into an offscreen texture (the frame), a layer into one of its own (composited through its mask as it
// is popped), and the frame copied to the window's drawable as it is presented - so it can be read back (UI tests).
// Gradients of any number of stops are ramps (a 256 x 1 texture, sampled along the gradient or by the distance from its
// centre); the canvas's bitmaps are textures, uploaded once a version.
#include "d2dshim_gpu.h"
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <ImageIO/ImageIO.h>
#include "nanovg/nanovg.h"
#include "nanovg/nanovg_mtl.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include <chrono>
double d2dshim_presentMs = 0, d2dshim_endMs = 0;   // (the last frame's end and present, ms: an app's frame log)
namespace d2dshim::gpu {
namespace {
struct Image {
    int id = 0;
    uint64_t version = ~0ull;
    UINT w = 0, h = 0;
};
struct Ramp { int linear = 0, radial = 0; };
struct Layer {
    MNVGframebuffer* fb = nullptr;
    CGPathRef mask = nullptr;
    CGRect bounds = CGRectNull;
    float opacity = 1;
    int x = 0, y = 0, w = 1, h = 1;
};   // (x, y, w, h: the part of the frame it covers - its texture as big)
}
struct Target {
    CAMetalLayer* layer = nil;
    NVGcontext* vg = nullptr;
    MNVGframebuffer* frame = nullptr;
    unsigned w = 0, h = 0;
    struct Clip {
        CGRect r;
        float radius;
    };
    std::vector<Clip> clips;
    std::vector<Layer> layers;
    std::unordered_map<uint64_t, std::vector<MNVGframebuffer*>> pool;   // (layers' textures, by their size)
    bool inFrame = false;
    Target* resumes = nullptr;   // (the target whose frame this one's began in the middle of: drawn on again at its end)
    Target* drawing = nullptr;   // (a window's: the target drawing in its context now - itself or a bitmap target)
    int queued = 0;
    std::vector<int> dead;   // (textures of bitmaps gone: deleted once the calls queued with them are drawn - NanoVG flushes at a frame's end)
    std::unordered_map<uint64_t, Image> images;   // (a bitmap's, by its address and the flags it is sampled with)
    std::unordered_map<const ID2D1GradientStopCollection*, Ramp> ramps;
    int ss = 1;   // (supersampling: a bitmap target's texture this many times its size - see createSub)
    Target* parent = nullptr;   // (a bitmap target's: the window it draws in - its context, images and ramps theirs)
    std::vector<MNVGframebuffer*> deadFbs;
    std::set<Target*> subs;   // (a window's bitmap targets: cut loose when it goes)   // (bitmap targets' textures gone: deleted once the calls queued with them are drawn)
};
namespace {
std::set<Target*> gTargets;
Target* root(Target* t) { return t && t->parent ? t->parent : t; }

MNVGframebuffer* currentFb(Target* t) { return t->layers.empty() ? t->frame : t->layers.back().fb; }
void flush(Target* t)   // what is queued, drawn; then the textures no call can use any more
{
    nvgEndFrame(t->vg);
    for (int id : t->dead) nvgDeleteImage(t->vg, id);
    t->dead.clear();
    for (auto* fb : t->deadFbs) mnvgDeleteFramebuffer(fb);
    t->deadFbs.clear();
}
void segment(Target* t)   // drawing into the current framebuffer from here (a frame of NanoVG's)
{
    if (std::getenv("OOIDGET_UI_GPU_SEGMENTS")) {
        static int n = 0, frames = 0;
        ++n;
        if (t->layers.empty() && !t->queued) {
            if (++frames % 120 == 0) {
                std::fprintf(stderr, "ooidget-ui: %.1f passes a frame\n", n / 120.0);
                n = 0;
            }
        }
    }
    root(t)->drawing = t;
    mnvgBindFramebuffer(currentFb(t));
    const float k = (float)t->ss;   // (its texture's pixels: setup scales the target's into them)
    if (t->layers.empty()) nvgBeginFrame(t->vg, (float)t->w * k, (float)t->h * k, 1);
    else nvgBeginFrame(t->vg, (float)t->layers.back().w * k, (float)t->layers.back().h * k, 1);
    t->queued = 0;
}
CGRect clipRect(Target* t)
{
    CGRect r = CGRectMake(0, 0, t->w, t->h);
    for (auto& c : t->clips) r = CGRectIntersection(r, c.r);
    return CGRectIsNull(r) ? CGRectZero : r;
}
// the state for a call: its clip (a scissor, in the frame's pixels), then its transform, its antialiasing and blending
void setup(Target* t, Xf xf, bool aa, int blend)
{
    NVGcontext* vg = t->vg;
    nvgResetTransform(vg);
    nvgResetScissor(vg);
    const float ox = t->layers.empty() ? 0.f : (float)t->layers.back().x, oy = t->layers.empty() ? 0.f : (float)t->layers.back().y;   // (in a layer: its own texture's pixels)
    const float s = (float)t->ss;   // (a supersampled target: its pixels s times its texture's - the clips as well)
    if (!t->clips.empty()) {
        const CGRect c = clipRect(t);
        nvgScissor(vg, s * ((float)c.origin.x - ox), s * ((float)c.origin.y - oy), s * (float)c.size.width, s * (float)c.size.height);
        for (auto& k : t->clips)
            if (k.radius > 0) nvgScissorRound(vg, s * ((float)k.r.origin.x - ox), s * ((float)k.r.origin.y - oy), s * (float)k.r.size.width, s * (float)k.r.size.height, s * k.radius);
    }
    if (s != 1) nvgScale(vg, s, s);
    nvgTranslate(vg, -ox, -oy);
    nvgTransform(vg, xf.a, xf.b, xf.c, xf.d, xf.tx, xf.ty);
    nvgShapeAntiAlias(vg, aa ? 1 : 0);
    if (blend == 1) nvgGlobalCompositeBlendFunc(vg, NVG_ONE, NVG_ONE);
    else if (blend == 2) nvgGlobalCompositeOperation(vg, NVG_COPY);
    else nvgGlobalCompositeOperation(vg, NVG_SOURCE_OVER);
    ++t->queued;
}
int subpaths(CGPathRef p)
{
    __block int n = 0;
    CGPathApplyWithBlock(p, ^(const CGPathElement* e) {
      if (e->type == kCGPathElementMoveToPoint) ++n;
    });
    return n;
}
void path(NVGcontext* vg, CGPathRef p, bool forFill)
{
    nvgBeginPath(vg);
    const bool one = forFill && subpaths(p) == 1;   // (one figure: solid - its anti-aliased fringe outward, whichever way it was drawn)
    CGPathApplyWithBlock(p, ^(const CGPathElement* e) {
      const CGPoint* q = e->points;
      switch (e->type) {
      case kCGPathElementMoveToPoint:
          nvgMoveTo(vg, (float)q[0].x, (float)q[0].y);
          if (one) nvgPathWinding(vg, NVG_SOLID);
          break;
      case kCGPathElementAddLineToPoint: nvgLineTo(vg, (float)q[0].x, (float)q[0].y); break;
      case kCGPathElementAddQuadCurveToPoint: nvgQuadTo(vg, (float)q[0].x, (float)q[0].y, (float)q[1].x, (float)q[1].y); break;
      case kCGPathElementAddCurveToPoint: nvgBezierTo(vg, (float)q[0].x, (float)q[0].y, (float)q[1].x, (float)q[1].y, (float)q[2].x, (float)q[2].y); break;
      case kCGPathElementCloseSubpath: nvgClosePath(vg); break;
      }
    });
}
// a bitmap's texture: made, or updated when it was drawn to since
int imageOf(Target* t, ID2D1Bitmap1* b, int flags)
{
    if (!b || !b->w || !b->h) return 0;
    if (auto* sub = (Target*)b->gpu; sub && sub->parent && sub->vg == t->vg && sub->frame) return sub->frame->image;   // (drawn on the card: its texture)
    t = root(t);
    const uint64_t key = (uint64_t)(uintptr_t)b ^ ((uint64_t)flags << 56);
    auto& im = t->images[key];
    if (im.id && im.version == b->version && im.w == b->w && im.h == b->h) return im.id;
    const uint32_t* px = b->px.data();
    std::vector<uint32_t> opaque;
    if (b->alpha == D2D1_ALPHA_MODE_IGNORE) {
        opaque = b->px;
        for (auto& p : opaque) p |= 0xff000000u;
        px = opaque.data();
    }   // (its alpha means nothing: opaque)
    if (im.id && im.w == b->w && im.h == b->h) nvgUpdateImage(t->vg, im.id, (const unsigned char*)px);
    else {
        if (im.id) nvgDeleteImage(t->vg, im.id);
        im.id = nvgCreateImageRGBA(t->vg, (int)b->w, (int)b->h, flags | NVG_IMAGE_BGRA | NVG_IMAGE_PREMULTIPLIED, (const unsigned char*)px);
    }
    im.version = b->version;
    im.w = b->w;
    im.h = b->h;
    return im.id;
}
// a gradient's ramp: its stops at 256 places, premultiplied (interpolated as Direct2D does: straight colours, then
// premultiplied), one texture for linear use, one for radial
int rampOf(Target* t, ID2D1GradientStopCollection* s, bool radial)
{
    if (!s || s->stops.empty()) return 0;
    t = root(t);
    auto& r = t->ramps[s];
    int& id = radial ? r.radial : r.linear;
    if (id) return id;
    uint32_t px[256];
    const auto& st = s->stops;
    for (int i = 0; i < 256; ++i) {
        const float u = i / 255.f;
        D2D1_COLOR_F c = st.front().color;
        if (u >= st.back().position) c = st.back().color;
        else
            for (size_t k = 0; k + 1 < st.size(); ++k)
                if (u >= st[k].position && u <= st[k + 1].position) {
                    const float span = st[k + 1].position - st[k].position, f = span > 0 ? (u - st[k].position) / span : 0;
                    const auto& a = st[k].color;
                    const auto& b = st[k + 1].color;
                    c = { a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, a.a + (b.a - a.a) * f };
                    break;
                }
        auto q = [](float v) { return (uint32_t)std::lround(std::clamp(v, 0.f, 1.f) * 255); };
        px[i] = (q(c.a) << 24) | (q(c.r * c.a) << 16) | (q(c.g * c.a) << 8) | q(c.b * c.a);
    }
    id = nvgCreateImageRGBA(t->vg, 256, 1, NVG_IMAGE_BGRA | NVG_IMAGE_PREMULTIPLIED | (radial ? NVG_IMAGE_RADIAL : 0), (const unsigned char*)px);
    return id;
}
void toFloats(CGAffineTransform m, float* out)
{
    out[0] = (float)m.a;
    out[1] = (float)m.b;
    out[2] = (float)m.c;
    out[3] = (float)m.d;
    out[4] = (float)m.tx;
    out[5] = (float)m.ty;
}
CGAffineTransform cg(Xf x) { return CGAffineTransformMake(x.a, x.b, x.c, x.d, x.tx, x.ty); }
// a brush as NanoVG's paint (in the units the call's transform takes: its own transform within)
bool paintOf(Target* t, const Brush& b, NVGpaint& p)
{
    std::memset(&p, 0, sizeof p);
    const CGAffineTransform bt = cg(b.transform);
    const float alpha = std::clamp(b.opacity, 0.f, 1.f);
    p.innerColor = p.outerColor = nvgRGBAf(1, 1, 1, alpha);
    p.extent[0] = p.extent[1] = 1;
    if (b.kind == Brush::Linear) {   // the ramp along from -> to (its unit square: u along, v across)
        p.image = rampOf(t, b.stops, false);
        if (!p.image) return false;
        float dx = b.to.x - b.from.x, dy = b.to.y - b.from.y;
        if (dx == 0 && dy == 0) dx = 1e-4f;
        toFloats(CGAffineTransformConcat(CGAffineTransformMake(dx, dy, -dy, dx, b.from.x, b.from.y), bt), p.xform);
    } else if (b.kind == Brush::Radial) {   // the ramp from the centre (the gradient origin's offset not taken)
        p.image = rampOf(t, b.stops, true);
        if (!p.image) return false;
        toFloats(CGAffineTransformConcat(CGAffineTransformMake(std::max(1e-4f, b.rx), 0, 0, std::max(1e-4f, b.ry), b.centre.x, b.centre.y), bt), p.xform);
    } else if (b.kind == Brush::Bitmap) {   // the bitmap at its DIP size (its pixels over its DPI)
        p.image = imageOf(t, b.bitmap, (b.wrap ? NVG_IMAGE_REPEATX | NVG_IMAGE_REPEATY : 0) | (b.nearest ? NVG_IMAGE_NEAREST : 0));
        if (!p.image) return false;
        const float k = 96.f / b.bitmap->dpiX, kk = 96.f / b.bitmap->dpiY;
        p.extent[0] = (float)b.bitmap->w;
        p.extent[1] = (float)b.bitmap->h;
        toFloats(CGAffineTransformConcat(CGAffineTransformMakeScale(k, kk), bt), p.xform);
    } else {
        const auto& c = b.colour;
        p.innerColor = p.outerColor = nvgRGBAf(c.r, c.g, c.b, c.a * alpha);
        p.xform[0] = p.xform[3] = 1;
        p.feather = 1;
    }
    return true;
}
}

bool enabled()
{
    static const bool on = [] {
        const char* v = std::getenv("OOIDGET_UI_GPU");
        return !(v && v[0] == '0');
    }();
    return on;
}
Target* create(void* metalLayer, unsigned w, unsigned h)
{
    if (!enabled() || !metalLayer) return nullptr;
    CAMetalLayer* layer = (__bridge CAMetalLayer*)metalLayer;
    if (!layer.device) layer.device = MTLCreateSystemDefaultDevice();
    if (!layer.device) return nullptr;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    auto* t = new Target;
    t->layer = layer;
    t->vg = nvgCreateMTL((__bridge void*)layer, NVG_ANTIALIAS | NVG_TRIPLE_BUFFER);
    if (!t->vg) {
        delete t;
        return nullptr;
    }
    gTargets.insert(t);
    resize(t, w, h);
    return t;
}
// its frame over (ended, or it gone): no longer the one drawing, and the target it interrupted goes on where it was - not
// the parent: a group's frame can be the one interrupted
static void handBack(Target* t)
{
    root(t)->drawing = nullptr;
    Target* interrupted = std::exchange(t->resumes, nullptr);
    if (!interrupted || !interrupted->inFrame) return;
    const int q = interrupted->queued;
    segment(interrupted);
    interrupted->queued = q;
}
// a target going: no longer the one drawing in its window
static void leaveFrames(Target* t)
{
    // A frame begun inside this one's, still open: at its end it resumes the one this frame would have (spliced out of the
    // chain of open frames - its end would otherwise read this one, freed).
    for (Target* open = root(t)->drawing; open; open = open->resumes)
        if (open->resumes == t) open->resumes = t->resumes;
    if (root(t)->drawing == t) {   // (the one drawing: what it queued, drawn into its framebuffer - still there - then handed back)
        if (t->inFrame && t->vg) flush(t);
        handBack(t);
    }
}
void destroy(Target* t)
{
    if (!t) return;
    leaveFrames(t);
    if (Target* p = t->parent) {   // a bitmap target: its texture goes once what was queued with it is drawn
        std::vector<MNVGframebuffer*> fbs;
        if (t->frame) fbs.push_back(t->frame);
        for (auto& [k, v] : t->pool)
            for (auto* fb : v) fbs.push_back(fb);
        for (auto& l : t->layers) {
            fbs.push_back(l.fb);
            if (l.mask) CGPathRelease(l.mask);
        }
        for (auto* fb : fbs) {
            if (p->inFrame) p->deadFbs.push_back(fb);
            else mnvgDeleteFramebuffer(fb);
        }
        p->subs.erase(t);
        delete t;
        return;
    }
    if (!t->vg) {
        delete t;
        return;
    }   // (one cut loose from its window: nothing of its own)
    for (Target* s : t->subs) {
        s->parent = nullptr;
        s->vg = nullptr;
        s->frame = nullptr;
    }   // (their textures go with the context)
    for (auto& [k, v] : t->pool)
        for (auto* fb : v) mnvgDeleteFramebuffer(fb);
    for (auto& l : t->layers) {
        mnvgDeleteFramebuffer(l.fb);
        if (l.mask) CGPathRelease(l.mask);
    }
    if (t->frame) mnvgDeleteFramebuffer(t->frame);
    nvgDeleteMTL(t->vg);
    gTargets.erase(t);
    delete t;
}
void resize(Target* t, unsigned w, unsigned h)
{
    if (!t || !w || !h || (w == t->w && h == t->h && t->frame)) return;
    if (t->frame) mnvgDeleteFramebuffer(t->frame);
    for (auto& [k, v] : t->pool)
        for (auto* fb : v) mnvgDeleteFramebuffer(fb);
    t->pool.clear();
    t->w = w;
    t->h = h;
    t->frame = mnvgCreateFramebuffer(t->vg, (int)w, (int)h, NVG_IMAGE_BGRA | NVG_IMAGE_PREMULTIPLIED);
    t->layer.drawableSize = CGSizeMake(w, h);
}
Target* createSub(Target* w, unsigned width, unsigned height)
{
    if (!w || !w->vg || w->parent || !width || !height) return nullptr;
    // Drawn at twice its size, then drawn from with the texture's filter (2x2 samples a pixel): NanoVG's anti-aliasing is a
    // fringe along each edge, and on a waveform's thousands of spikes the fringes overlapped into a haze between them -
    // supersampled, its coverage is close to Direct2D's (and CoreGraphics') exact one.
    auto* t = new Target;
    t->parent = w;
    t->vg = w->vg;
    t->w = width;
    t->h = height;
    t->ss = 2;
    t->frame = mnvgCreateFramebuffer(w->vg, (int)width * t->ss, (int)height * t->ss, NVG_IMAGE_BGRA | NVG_IMAGE_PREMULTIPLIED);
    if (!t->frame) {
        delete t;
        return nullptr;
    }
    w->subs.insert(t);
    return t;
}
bool alive(Target* t) { return t && gTargets.count(t) > 0; }
bool isSub(Target* t) { return t && t->parent; }
void beginFrame(Target* t)
{
    if (!t || t->inFrame || !t->vg) return;
    // Begun in the middle of another target's frame - the window's, or a bitmap target's (an icon's raster inside a group):
    // what that one queued so far, drawn first, and its frame resumed at this one's end. The one drawing, not the window:
    // resuming the window's left a group's drawing after its icon in the window's framebuffer, in the group's pixels.
    if (Target* drawing = root(t)->drawing; drawing && drawing != t && drawing->inFrame) {
        flush(drawing);
        t->resumes = drawing;
    }
    if (!t->parent) mnvgBatch(t->vg, 1);
    t->inFrame = true;
    t->clips.clear();
    segment(t);
}
void endFrame(Target* t)
{
    struct Timed {
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~Timed() { ::d2dshim_endMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    } timed;
    if (!t || !t->inFrame) return;
    while (!t->layers.empty()) popLayer(t);
    flush(t);
    t->inFrame = false;
    handBack(t);
    if (!t->parent) mnvgBatch(t->vg, 0);
}
bool present(Target* t)
{
    struct Timed {
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~Timed() { ::d2dshim_presentMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    } timed;
    if (!t || !t->frame) return false;
    if (t->layer.drawableSize.width != t->w || t->layer.drawableSize.height != t->h) t->layer.drawableSize = CGSizeMake(t->w, t->h);   // (the frame's size: AppKit may set another as the view resizes)
    if (std::getenv("OOIDGET_UI_GPU_LOG")) {
        static int n = 0;
        if (n++ < 5)
            std::fprintf(stderr, "ooidget-ui: present %ux%u drawable %.0fx%.0f layer %.0fx%.0f scale %.1f\n", t->w, t->h, t->layer.drawableSize.width, t->layer.drawableSize.height,
                         t->layer.bounds.size.width, t->layer.bounds.size.height, t->layer.contentsScale);
    }
    if (const char* shot = std::getenv("OOIDGET_UI_GPU_SHOT")) {   // (debugging: the 3rd frame as drawn, saved - before the copy to the screen)
        static int n = 0;
        static const int at = std::getenv("OOIDGET_UI_GPU_SHOT_FRAME") ? std::atoi(std::getenv("OOIDGET_UI_GPU_SHOT_FRAME")) : 3;   // (which: the 3rd by default)
        if (++n == at || at < 0) {   // (negative: every frame, the file the latest - a test reading what shows now)
            std::vector<uint32_t> px((size_t)t->w * t->h);
            read(t, px.data());
            CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
            CGContextRef c = CGBitmapContextCreate(px.data(), t->w, t->h, 8, (size_t)t->w * 4, cs, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
            CGImageRef img = CGBitmapContextCreateImage(c);
            CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8*)shot, (CFIndex)std::strlen(shot), false);
            if (CGImageDestinationRef d = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, nullptr)) {
                CGImageDestinationAddImage(d, img, nullptr);
                CGImageDestinationFinalize(d);
                CFRelease(d);
            }
            CFRelease(url);
            CGImageRelease(img);
            CGContextRelease(c);
            CGColorSpaceRelease(cs);
        }
    }
    if (std::getenv("OOIDGET_UI_GPU_FPS")) {
        static int n = 0;
        static double t0 = CACurrentMediaTime();
        ++n;
        const double now = CACurrentMediaTime();
        if (now - t0 >= 1) {
            std::fprintf(stderr, "ooidget-ui: %d frames/s\n", n);
            n = 0;
            t0 = now;
        }
    }
    mnvgBindFramebuffer(nullptr);   // (the drawable: MetalNanoVG's frame end presents it)
    // the frame over the whole drawable, whatever their sizes (a window moved to a screen of another scale: stretched for
    // the frame or two until the next is made at the new size, not drawn into a corner)
    const CGSize ds = t->layer.drawableSize;
    const float dw = ds.width > 0 ? (float)ds.width : (float)t->w, dh = ds.height > 0 ? (float)ds.height : (float)t->h;
    nvgBeginFrame(t->vg, dw, dh, 1);
    NVGpaint p = nvgImagePattern(t->vg, 0, 0, dw, dh, 0, t->frame->image, 1);
    nvgBeginPath(t->vg);
    nvgRect(t->vg, 0, 0, dw, dh);
    nvgFillPaint(t->vg, p);
    nvgGlobalCompositeOperation(t->vg, NVG_COPY);
    nvgFill(t->vg);
    nvgEndFrame(t->vg);
    return true;
}
void read(Target* t, uint32_t* out)
{
    if (!t || !t->frame || !out) return;
    if (root(t)->inFrame) {
        mnvgBatch(t->vg, 0);
        mnvgBatch(t->vg, 1);
    }   // (the frame's batch so far sent: its draws are what is read)
    mnvgWaitUntilCompleted(t->vg);
    id<MTLTexture> tex = (__bridge id<MTLTexture>)mnvgImageHandle(t->vg, t->frame->image);
    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)mnvgCommandQueue(t->vg);
    if (!tex || !queue) return;
    const unsigned tw = t->w * t->ss, th = t->h * t->ss;   // (its texture's size)
    const NSUInteger row = (NSUInteger)tw * 4, bytes = row * th;
    id<MTLBuffer> buf = [queue.device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> cb = [queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    [blit copyFromTexture:tex
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(tw, th, 1)
                        toBuffer:buf
               destinationOffset:0
          destinationBytesPerRow:row
        destinationBytesPerImage:bytes];
    [blit endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    if (t->ss == 1) {
        std::memcpy(out, buf.contents, bytes);
        return;
    }
    // supersampled: each pixel the mean of its ss x ss (premultiplied: averaged as they are)
    const auto* in = (const uint8_t*)buf.contents;
    const unsigned k = t->ss, n = k * k;
    for (unsigned y = 0; y < t->h; ++y)
        for (unsigned x = 0; x < t->w; ++x) {
            unsigned sum[4] = {};
            for (unsigned j = 0; j < k; ++j)
                for (unsigned i = 0; i < k; ++i) {
                    const uint8_t* p = in + ((size_t)(y * k + j) * tw + (x * k + i)) * 4;
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                }
            uint8_t* o = (uint8_t*)&out[(size_t)y * t->w + x];
            for (int c = 0; c < 4; ++c) o[c] = (uint8_t)((sum[c] + n / 2) / n);
        }
}
void clear(Target* t, const D2D1_COLOR_F& c)
{
    if (!t->queued && t->clips.empty()) {
        mnvgClearWithColor(t->vg, nvgRGBAf(c.r, c.g, c.b, c.a));
        return;
    }   // (the target's first call: its clear)
    setup(t, {}, false, 2);
    nvgBeginPath(t->vg);
    nvgRect(t->vg, 0, 0, (float)t->w, (float)t->h);
    nvgFillColor(t->vg, nvgRGBAf(c.r, c.g, c.b, c.a));
    nvgFill(t->vg);
}
namespace {
void shape(NVGcontext* vg, const Shape& s, bool forFill)
{
    nvgBeginPath(vg);
    switch (s.kind) {
    case Shape::Rect: nvgRect(vg, s.x, s.y, s.w, s.h); break;
    case Shape::RoundedRect: nvgRoundedRect(vg, s.x, s.y, s.w, s.h, s.r); break;
    case Shape::Ellipse: nvgEllipse(vg, s.x + s.w / 2, s.y + s.h / 2, s.w / 2, s.h / 2); break;
    case Shape::Line:
        nvgMoveTo(vg, s.x, s.y);
        nvgLineTo(vg, s.w, s.h);
        break;
    }
    if (forFill) nvgPathWinding(vg, NVG_SOLID);
}
void strokeStyle(NVGcontext* vg, float width, CGLineCap cap, CGLineJoin join, float miter)
{
    nvgStrokeWidth(vg, width);
    nvgMiterLimit(vg, miter);
    nvgLineCap(vg, cap == kCGLineCapRound ? NVG_ROUND : cap == kCGLineCapSquare ? NVG_SQUARE : NVG_BUTT);
    nvgLineJoin(vg, join == kCGLineJoinRound ? NVG_ROUND : join == kCGLineJoinBevel ? NVG_BEVEL : NVG_MITER);
}
}
void fill(Target* t, const Shape& s, const Brush& b, Xf xf, bool aa, int blend)
{
    NVGpaint paint;
    if (!paintOf(t, b, paint)) return;
    setup(t, xf, aa, blend);
    shape(t->vg, s, true);
    if (b.kind == Brush::Solid) nvgFillColor(t->vg, paint.innerColor);
    else nvgFillPaint(t->vg, paint);
    nvgFill(t->vg);
}
void stroke(Target* t, const Shape& s, float width, CGLineCap cap, CGLineJoin join, float miter, const Brush& b, Xf xf, bool aa, int blend)
{
    NVGpaint paint;
    if (!paintOf(t, b, paint)) return;
    setup(t, xf, aa, blend);
    shape(t->vg, s, false);
    strokeStyle(t->vg, width, cap, join, miter);
    if (b.kind == Brush::Solid) nvgStrokeColor(t->vg, paint.innerColor);
    else nvgStrokePaint(t->vg, paint);
    nvgStroke(t->vg);
}
void fill(Target* t, CGPathRef p, const Brush& b, Xf xf, bool aa, int blend)
{
    NVGpaint paint;
    if (!paintOf(t, b, paint)) return;
    setup(t, xf, aa, blend);
    path(t->vg, p, true);
    if (b.kind == Brush::Solid) nvgFillColor(t->vg, paint.innerColor);
    else nvgFillPaint(t->vg, paint);
    nvgFill(t->vg);
}
void stroke(Target* t, CGPathRef p, float width, CGLineCap cap, CGLineJoin join, float miter, const Brush& b, Xf xf, bool aa, int blend)
{
    NVGpaint paint;
    if (!paintOf(t, b, paint)) return;
    setup(t, xf, aa, blend);
    path(t->vg, p, false);
    nvgStrokeWidth(t->vg, width);
    nvgMiterLimit(t->vg, miter);
    nvgLineCap(t->vg, cap == kCGLineCapRound ? NVG_ROUND : cap == kCGLineCapSquare ? NVG_SQUARE : NVG_BUTT);
    nvgLineJoin(t->vg, join == kCGLineJoinRound ? NVG_ROUND : join == kCGLineJoinBevel ? NVG_BEVEL : NVG_MITER);
    if (b.kind == Brush::Solid) nvgStrokeColor(t->vg, paint.innerColor);
    else nvgStrokePaint(t->vg, paint);
    nvgStroke(t->vg);
}
void image(Target* t, ID2D1Bitmap1* bmp, CGRect dest, const CGRect* src, float opacity, bool nearest, Xf xf, int blend, const D2D1_COLOR_F* tint)
{
    const int id = imageOf(t, bmp, nearest ? NVG_IMAGE_NEAREST : 0);
    if (!id) return;
    const CGRect s = src ? *src : CGRectMake(0, 0, bmp->w, bmp->h);
    if (s.size.width <= 0 || s.size.height <= 0 || dest.size.width <= 0 || dest.size.height <= 0) return;
    setup(t, xf, true, blend);
    NVGpaint p;
    std::memset(&p, 0, sizeof p);
    const float kx = (float)(dest.size.width / s.size.width), ky = (float)(dest.size.height / s.size.height);
    p.xform[0] = kx;
    p.xform[3] = ky;
    p.xform[4] = (float)(dest.origin.x - s.origin.x * kx);
    p.xform[5] = (float)(dest.origin.y - s.origin.y * ky);
    p.extent[0] = (float)bmp->w;
    p.extent[1] = (float)bmp->h;
    p.image = id;
    const float a = std::clamp(opacity, 0.f, 1.f);
    p.innerColor = p.outerColor = tint ? nvgRGBAf(tint->r, tint->g, tint->b, tint->a * a) : nvgRGBAf(1, 1, 1, a);
    nvgBeginPath(t->vg);
    nvgRect(t->vg, (float)dest.origin.x, (float)dest.origin.y, (float)dest.size.width, (float)dest.size.height);
    nvgFillPaint(t->vg, p);
    nvgFill(t->vg);
}
void sprites(Target* t, ID2D1Bitmap1* bmp, const std::vector<Sprite>& s, bool nearest, int blend)
{
    if (s.empty()) return;
    const int id = imageOf(t, bmp, nearest ? NVG_IMAGE_NEAREST : 0);
    if (!id) return;
    setup(t, {}, false, blend);
    std::vector<NVGvertex> v;
    v.reserve(s.size() * 6);
    std::vector<float> c;
    c.reserve(s.size() * 24);
    const float iw = 1.f / (float)bmp->w, ih = 1.f / (float)bmp->h;
    for (auto& k : s) {
        if (k.colour.a <= 0) continue;
        const float x0 = (float)k.dest.origin.x, y0 = (float)k.dest.origin.y, x1 = x0 + (float)k.dest.size.width, y1 = y0 + (float)k.dest.size.height;
        const float u0 = (float)k.src.origin.x * iw, v0 = (float)k.src.origin.y * ih, u1 = (float)(k.src.origin.x + k.src.size.width) * iw, v1 = (float)(k.src.origin.y + k.src.size.height) * ih;
        // (each corner on a pixel's edge by Direct2D's rule - a pixel is the sprite's when its centre is inside: its batches are
        //  aliased, and a supersampled target would otherwise give the grains soft edges, a pixel wider than on Windows)
        auto edge = [](float p) { return std::ceil(p - .5f); };
        auto at = [&](float x, float y, float u, float w) {
            v.push_back({ edge(k.xf.a * x + k.xf.c * y + k.xf.tx), edge(k.xf.b * x + k.xf.d * y + k.xf.ty), u, w });
            c.insert(c.end(), { k.colour.r * k.colour.a, k.colour.g * k.colour.a, k.colour.b * k.colour.a, k.colour.a });
        };
        at(x0, y0, u0, v0);
        at(x1, y0, u1, v0);
        at(x1, y1, u1, v1);
        at(x0, y0, u0, v0);
        at(x1, y1, u1, v1);
        at(x0, y1, u0, v1);
    }
    nvgSprites(t->vg, id, v.data(), c.data(), (int)v.size());
}
void pushClip(Target* t, CGRect r, float radius) { t->clips.push_back({ r, radius }); }
bool roundClipped(Target* t)
{
    for (auto& c : t->clips)
        if (c.radius > 0) return true;
    return false;
}
void popClip(Target* t)
{
    if (!t->clips.empty()) t->clips.pop_back();
}
CGRect clipBounds(Target* t) { return clipRect(t); }
void pushLayer(Target* t, CGPathRef mask, CGRect bounds, float opacity)
{
    flush(t);   // (what was drawn so far, into the target below)
    Layer l;
    l.mask = mask ? CGPathRetain(mask) : nullptr;
    l.bounds = bounds;
    l.opacity = std::clamp(opacity, 0.f, 1.f);
    // its texture as big as what it can show: the clips, the mask's and the bounds' boxes
    CGRect area = clipRect(t);
    if (mask) area = CGRectIntersection(area, CGPathGetPathBoundingBox(mask));
    if (!CGRectIsNull(bounds)) area = CGRectIntersection(area, bounds);
    area = CGRectIsNull(area) || area.size.width < 1 || area.size.height < 1 ? CGRectMake(0, 0, 1, 1) : CGRectIntegral(area);
    l.x = (int)area.origin.x;
    l.y = (int)area.origin.y;
    l.w = std::max(1, (int)area.size.width);
    l.h = std::max(1, (int)area.size.height);
    auto& free = t->pool[((uint64_t)l.w << 32) | (uint64_t)l.h];
    if (!free.empty()) {
        l.fb = free.back();
        free.pop_back();
    } else l.fb = mnvgCreateFramebuffer(t->vg, l.w * t->ss, l.h * t->ss, NVG_IMAGE_BGRA | NVG_IMAGE_PREMULTIPLIED);   // (supersampled with its target)
    t->layers.push_back(l);
    segment(t);
    mnvgClearWithColor(t->vg, nvgRGBAf(0, 0, 0, 0));
}
void popLayer(Target* t)
{
    if (t->layers.empty()) return;
    flush(t);
    Layer l = t->layers.back();
    t->layers.pop_back();
    segment(t);
    // the layer onto the one below: through its mask (anti-aliased), within its bounds and the clips, at its opacity
    setup(t, {}, true, 0);
    NVGpaint p = nvgImagePattern(t->vg, (float)l.x, (float)l.y, (float)l.w, (float)l.h, 0, l.fb->image, l.opacity);
    if (!CGRectIsNull(l.bounds)) nvgIntersectScissor(t->vg, (float)l.bounds.origin.x, (float)l.bounds.origin.y, (float)l.bounds.size.width, (float)l.bounds.size.height);
    if (l.mask) path(t->vg, l.mask, true);
    else {
        nvgBeginPath(t->vg);
        nvgRect(t->vg, (float)l.x, (float)l.y, (float)l.w, (float)l.h);
    }
    nvgFillPaint(t->vg, p);
    nvgFill(t->vg);
    // (its texture back to the pool once this is drawn: flushed now)
    flush(t);
    segment(t);
    t->pool[((uint64_t)l.w << 32) | (uint64_t)l.h].push_back(l.fb);
    if (l.mask) CGPathRelease(l.mask);
}
void bitmapGone(ID2D1Bitmap1* b)   // (its key: its address in the low 56 bits - a user-space one fits - the flags above)
{
    if (auto* sub = (Target*)b->gpu; sub && (sub->parent || !sub->vg) && !gTargets.count(sub)) {
        destroy(sub);
        b->gpu = nullptr;
    }   // (a bitmap target's own)
    for (Target* t : gTargets)
        for (auto it = t->images.begin(); it != t->images.end();)
            if ((it->first & 0x00ffffffffffffffull) == (uint64_t)(uintptr_t)b) {
                if (t->inFrame) t->dead.push_back(it->second.id);
                else nvgDeleteImage(t->vg, it->second.id);
                it = t->images.erase(it);
            } else ++it;
}
void rampGone(const ID2D1GradientStopCollection* s)
{
    for (Target* t : gTargets)
        if (auto it = t->ramps.find(s); it != t->ramps.end()) {
            for (int id : { it->second.linear, it->second.radial })
                if (id) {
                    if (t->inFrame) t->dead.push_back(id);
                    else nvgDeleteImage(t->vg, id);
                }
            t->ramps.erase(it);
        }
}
}
