// d2dshim.h drawn by CoreGraphics (shapes, gradients, images, clips, layers), CoreText (text), ImageIO (decoding),
// Accelerate (the blur and shadow effects) and nanosvg (SVG documents). macOS.
//
// Every surface is a premultiplied BGRA bitmap (CGBitmapContext, sRGB, top-left origin: the base CTM flips y once).
// A draw call is run with the context's state at the time (its transform, antialiasing, blend) - or, while a command
// list is the target, kept with that state and run again by DrawImage, under the transform there.
// Clips and geometry-mask layers clip (CoreGraphics clips are antialiased); a layer with opacity, or an opacity brush,
// draws into a bitmap of its own (sized to what it can cover) composited onto the one below as it is popped.
#include "win32/d2dshim.h"
#include "d2dshim_gpu.h"
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <Accelerate/Accelerate.h>
#include <algorithm>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <regex>
#include <unordered_map>
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#include "SvgUses.h"

using Microsoft::WRL::ComPtr;

// ---- Win32 basics --------------------------------------------------------------------------------------------------
WINBOOL QueryPerformanceCounter(LARGE_INTEGER* t)
{
    t->QuadPart = std::chrono::steady_clock::now().time_since_epoch().count();
    return TRUE;
}
WINBOOL QueryPerformanceFrequency(LARGE_INTEGER* f)
{
    f->QuadPart = (LONGLONG)(std::chrono::steady_clock::period::den / std::chrono::steady_clock::period::num);
    return TRUE;
}
static std::string utf8(std::wstring_view w)
{
    std::string s;
    s.reserve(w.size());
    for (wchar_t c : w) {
        const uint32_t u = (uint32_t)c;
        if (u < 0x80) s += (char)u;
        else if (u < 0x800) {
            s += (char)(0xc0 | (u >> 6));
            s += (char)(0x80 | (u & 63));
        } else if (u < 0x10000) {
            s += (char)(0xe0 | (u >> 12));
            s += (char)(0x80 | ((u >> 6) & 63));
            s += (char)(0x80 | (u & 63));
        } else {
            s += (char)(0xf0 | (u >> 18));
            s += (char)(0x80 | ((u >> 12) & 63));
            s += (char)(0x80 | ((u >> 6) & 63));
            s += (char)(0x80 | (u & 63));
        }
    }
    return s;
}
FILE* _wfopen(const wchar_t* path, const wchar_t* mode) { return std::fopen(utf8(path).c_str(), utf8(mode).c_str()); }
FILE* _wfopen(const char* path, const wchar_t* mode) { return std::fopen(path, utf8(mode).c_str()); }
IStream* SHCreateMemStream(const BYTE* data, UINT size)
{
    auto* s = new IStream;
    if (data && size) s->bytes.assign(data, data + size);
    return s;
}

int d2dshim_patchMisses = 0;   // (text / SVG patches drawn anew: a frame's count, for an app's frame log)
namespace d2dshim {
static CGColorSpaceRef srgb()
{
    static CGColorSpaceRef s = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    return s;
}
static CGColorSpaceRef gray()
{
    static CGColorSpaceRef s = CGColorSpaceCreateDeviceGray();
    return s;
}
static CGAffineTransform cg(const D2D1_MATRIX_3X2_F& m) { return { m._11, m._12, m._21, m._22, m._31, m._32 }; }
static CGRect rect(const D2D1_RECT_F& r) { return CGRectMake(r.left, r.top, r.right - r.left, r.bottom - r.top); }
static bool infinite(const D2D1_RECT_F& r) { return r.left <= -FLT_MAX / 2 || r.right >= FLT_MAX / 2; }
static CFStringRef cfString(std::wstring_view w)
{
    std::vector<UniChar> u;
    u.reserve(w.size());
    for (wchar_t c : w) {
        const uint32_t v = (uint32_t)c;
        if (v >= 0x10000) {
            const uint32_t x = v - 0x10000;
            u.push_back((UniChar)(0xd800 + (x >> 10)));
            u.push_back((UniChar)(0xdc00 + (x & 0x3ff)));
        } else u.push_back((UniChar)v);
    }
    return CFStringCreateWithCharacters(nullptr, u.data(), (CFIndex)u.size());
}
static std::wstring wide(CFStringRef s)
{
    std::wstring w;
    if (!s) return w;
    const CFIndex n = CFStringGetLength(s);
    std::vector<UniChar> u((size_t)n);
    CFStringGetCharacters(s, CFRangeMake(0, n), u.data());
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
static bool sameName(std::wstring_view a, std::wstring_view b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::towlower((wint_t)a[i]) != std::towlower((wint_t)b[i])) return false;
    return true;
}

// a drawing call, kept (a command list's): what it does, and the context's state it was made with
struct Op {
    std::function<void(ID2D1DeviceContext&, const D2D1_MATRIX_3X2_F&)> run;
    D2D1_MATRIX_3X2_F transform;
    D2D1_ANTIALIAS_MODE aa;
    D2D1_PRIMITIVE_BLEND blend;
};

// a brush as it was when used (the canvas reuses brushes, setting their colour or points for each call)
struct Paint {
    enum Kind { Solid, Linear, Radial, Bitmap } kind = Solid;
    D2D1_COLOR_F colour;
    float opacity = 1;
    D2D1_MATRIX_3X2_F transform;
    D2D1_POINT_2F from, to;
    D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES radial;
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1Bitmap1> bitmap;
    D2D1_BITMAP_BRUSH_PROPERTIES1 bitmapProps;
};
static Paint paintOf(ID2D1Brush* b)
{
    Paint p;
    if (!b) {
        p.colour = { 0, 0, 0, 0 };
        return p;
    }
    p.opacity = b->opacity;
    p.transform = b->transform;
    if (auto* s = dynamic_cast<ID2D1SolidColorBrush*>(b)) {
        p.kind = Paint::Solid;
        p.colour = s->colour;
    } else if (auto* l = dynamic_cast<ID2D1LinearGradientBrush*>(b)) {
        p.kind = Paint::Linear;
        p.from = l->from;
        p.to = l->to;
        p.stops = l->stops;
    } else if (auto* r = dynamic_cast<ID2D1RadialGradientBrush*>(b)) {
        p.kind = Paint::Radial;
        p.radial = r->props;
        p.stops = r->stops;
    } else if (auto* m = dynamic_cast<ID2D1BitmapBrush1*>(b)) {
        p.kind = Paint::Bitmap;
        p.bitmap = m->bitmap;
        p.bitmapProps = m->props;
    }
    return p;
}

struct Clip {
    CGPathRef path = nullptr;
    bool eo = false;
};
struct Surface {
    ComPtr<ID2D1Bitmap1> bmp;
    int ox = 0, oy = 0;   // its pixels, and where they are in the target's
    std::vector<Clip> clips;   // (in its own pixels)
    // The clips as last set on its context (CPU): applied once in a saved state of their own, the drawing calls' states
    // nested in it - set again for each call, a path clip (a glass, a rounded card) was rasterised hundreds of times a frame.
    unsigned clipsVersion = 0, clipsSetFor = ~0u;
    bool clipsSet = false;
    // a layer's: how it goes onto the one below
    float opacity = 1;
    std::vector<Clip> under;   // (the mask and bounds, in the one below's pixels)
    std::vector<uint8_t> mask;
    int mx = 0, my = 0;   // (an opacity brush's alpha, its pixels; at mx, my below)
};
struct Push {
    enum Kind { AxisClip, ClipLayer, Layer } kind;
    int count = 0;
};
struct Context {
    std::vector<Surface> surfaces;
    std::vector<Push> pushes;
};

static void release(std::vector<Clip>& clips)
{
    for (auto& c : clips) CGPathRelease(c.path);
    clips.clear();
}
static CGContextRef contextOf(ID2D1Bitmap1* b);
// its context's state back to before its clips (before anything else draws on it, or it goes)
static void settle(Surface& s)
{
    if (s.clipsSet) {
        if (CGContextRef c = s.bmp ? contextOf(s.bmp.Get()) : nullptr) CGContextRestoreGState(c);
        s.clipsSet = false;
    }
}

static CGContextRef contextOf(ID2D1Bitmap1* b)
{
    if (!b->cg && b->w && b->h) {
        b->cg = CGBitmapContextCreate(b->px.data(), b->w, b->h, 8, (size_t)b->w * 4, srgb(), kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
        if (b->cg) {
            auto* c = (CGContextRef)b->cg;
            CGContextTranslateCTM(c, 0, b->h);
            CGContextScaleCTM(c, 1, -1);
        }
    }
    return (CGContextRef)b->cg;
}

// ---- gradients -----------------------------------------------------------------------------------------------------
static CGGradientRef gradientOf(ID2D1GradientStopCollection* s)
{
    if (!s) return nullptr;
    if (!s->gradient) {
        std::vector<CGFloat> comps, locs;
        for (auto& st : s->stops) {
            comps.insert(comps.end(), { st.color.r, st.color.g, st.color.b, st.color.a });
            locs.push_back(std::clamp(st.position, 0.f, 1.f));
        }
        if (comps.empty()) return nullptr;
        s->gradient = CGGradientCreateWithColorComponents(srgb(), comps.data(), locs.data(), locs.size());
    }
    return (CGGradientRef)s->gradient;
}

// ---- drawing on the current surface --------------------------------------------------------------------------------
static Context& ctx(ID2D1DeviceContext& dc) { return *dc.impl; }
// the target's pixels to the current surface's, and DIPs (as the world transform leaves them) to the target's pixels
static CGAffineTransform deviceOf(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, const Surface& s)
{
    CGAffineTransform t = CGAffineTransformConcat(cg(world), CGAffineTransformMakeScale(dc.dpiX / 96, dc.dpiY / 96));
    return CGAffineTransformConcat(t, CGAffineTransformMakeTranslation(-s.ox, -s.oy));
}
// a call on a window's frame on the graphics card (d2dshim_gpu): its target, the transform, the brush
static gpu::Target* gpuOf(ID2D1DeviceContext& dc)
{
    auto& x = ctx(dc);
    return x.surfaces.empty() || !x.surfaces.front().bmp ? nullptr : (gpu::Target*)x.surfaces.front().bmp->gpu;
}
static gpu::Xf xfOf(CGAffineTransform t) { return { (float)t.a, (float)t.b, (float)t.c, (float)t.d, (float)t.tx, (float)t.ty }; }
static gpu::Xf gpuXf(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world) { return xfOf(deviceOf(dc, world, ctx(dc).surfaces.front())); }
static int blendOf(ID2D1DeviceContext& dc) { return dc.blend == D2D1_PRIMITIVE_BLEND_ADD ? 1 : dc.blend == D2D1_PRIMITIVE_BLEND_COPY ? 2 : 0; }
struct Paint;
static gpu::Brush brushOf(const Paint& p);
// what the graphics card doesn't draw here (text, SVG, an even-odd fill): drawn by CoreGraphics into a patch of the
// frame's pixels - bounds (DIPs, the call's) as they land, within the clips - and that patch drawn as an image
static void cpuPatch(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, CGRect bounds, const std::function<void(CGContextRef)>& draw, const void* what = nullptr, uint64_t extra = 0);
struct Drawing {
    CGContextRef c = nullptr;
    Surface* s = nullptr;
    Drawing(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, bool transformed = true)
    {
        auto& x = ctx(dc);
        if (x.surfaces.empty()) return;
        s = &x.surfaces.back();
        if (!s->bmp || !s->bmp->w || !s->bmp->h) {
            s = nullptr;
            return;
        }
        c = contextOf(s->bmp.Get());
        if (!c) return;
        if (!s->clipsSet || s->clipsSetFor != s->clipsVersion) {   // (the clips changed since: set again, once)
            settle(*s);
            CGContextSaveGState(c);
            for (auto& k : s->clips) {
                CGContextAddPath(c, k.path);
                if (k.eo) CGContextEOClip(c);
                else CGContextClip(c);
            }
            s->clipsSet = true;
            s->clipsSetFor = s->clipsVersion;
        }
        CGContextSaveGState(c);
        if (transformed) CGContextConcatCTM(c, deviceOf(dc, world, *s));
        CGContextSetShouldAntialias(c, dc.aa != D2D1_ANTIALIAS_MODE_ALIASED);
        CGContextSetBlendMode(c, dc.blend == D2D1_PRIMITIVE_BLEND_ADD ? kCGBlendModePlusLighter : dc.blend == D2D1_PRIMITIVE_BLEND_COPY ? kCGBlendModeCopy : kCGBlendModeNormal);
    }
    ~Drawing()
    {
        if (c) {
            CGContextRestoreGState(c);
            s->bmp->touched();
        }
    }
    explicit operator bool() const { return c != nullptr; }
};
static void drawImageAt(CGContextRef c, CGImageRef img, CGRect r)   // upright in the flipped (top-left) space
{
    CGContextSaveGState(c);
    CGContextTranslateCTM(c, r.origin.x, r.origin.y + r.size.height);
    CGContextScaleCTM(c, 1, -1);
    CGContextDrawImage(c, CGRectMake(0, 0, r.size.width, r.size.height), img);
    CGContextRestoreGState(c);
}
static CGInterpolationQuality quality(D2D1_INTERPOLATION_MODE m)
{
    return m == D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR                                         ? kCGInterpolationNone :
           m == D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC || m == D2D1_INTERPOLATION_MODE_CUBIC ? kCGInterpolationHigh :
                                                                                                   kCGInterpolationLow;
}
// fills what is clipped now with a non-solid paint (the path already set as the clip)
static void fillClipWith(CGContextRef c, const Paint& p)
{
    CGContextSetAlpha(c, std::clamp(p.opacity, 0.f, 1.f));
    CGContextConcatCTM(c, cg(p.transform));
    if (p.kind == Paint::Linear) {
        if (auto* g = gradientOf(p.stops.Get()))
            CGContextDrawLinearGradient(c, g, CGPointMake(p.from.x, p.from.y), CGPointMake(p.to.x, p.to.y), kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
    } else if (p.kind == Paint::Radial) {
        auto* g = gradientOf(p.stops.Get());
        const auto& r = p.radial;
        if (g && r.radiusX > 0 && r.radiusY > 0) {
            CGContextTranslateCTM(c, r.center.x, r.center.y);
            CGContextScaleCTM(c, r.radiusX, r.radiusY);
            CGContextDrawRadialGradient(c, g, CGPointMake(r.gradientOriginOffset.x / r.radiusX, r.gradientOriginOffset.y / r.radiusY), 0, CGPointZero, 1, kCGGradientDrawsAfterEndLocation);
        }
    } else if (p.kind == Paint::Bitmap && p.bitmap) {
        auto* img = (CGImageRef)p.bitmap->cgImage();
        if (!img) return;
        const float w = p.bitmap->w * 96 / p.bitmap->dpiX, h = p.bitmap->h * 96 / p.bitmap->dpiY;
        CGContextSetInterpolationQuality(c, quality(p.bitmapProps.interpolationMode));
        if (p.bitmapProps.extendModeX == D2D1_EXTEND_MODE_WRAP || p.bitmapProps.extendModeY == D2D1_EXTEND_MODE_WRAP) {
            CGContextTranslateCTM(c, 0, h);
            CGContextScaleCTM(c, 1, -1);   // (periodic: flipped as a whole, each tile upright)
            CGContextDrawTiledImage(c, CGRectMake(0, 0, w, h), img);
        } else drawImageAt(c, img, CGRectMake(0, 0, w, h));
    }
}
static void fillClipWith(CGContextRef c, const Paint& p);
static void fillPath(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, CGPathRef path, bool eo, const Paint& p)
{
    if (gpuOf(dc) && path) {
        if (eo) {
            __block int figures = 0;
            CGPathApplyWithBlock(path, ^(const CGPathElement* e) {
              if (e->type == kCGPathElementMoveToPoint) ++figures;
            });
            if (figures <= 1) eo = false;
        }   // (one figure: even-odd and non-zero fill the same)
        if (!eo) {
            gpu::fill(gpuOf(dc), path, brushOf(p), gpuXf(dc, world), dc.aa != D2D1_ANTIALIAS_MODE_ALIASED, blendOf(dc));
            return;
        }
        cpuPatch(dc, world, CGPathGetPathBoundingBox(path), [&](CGContextRef c) {   // (even-odd, several figures: on the CPU)
            CGContextAddPath(c, path);
            if (p.kind == Paint::Solid) {
                CGContextSetRGBFillColor(c, p.colour.r, p.colour.g, p.colour.b, p.colour.a * std::clamp(p.opacity, 0.f, 1.f));
                CGContextEOFillPath(c);
            } else {
                CGContextEOClip(c);
                fillClipWith(c, p);
            }
        });
        return;
    }
    Drawing d(dc, world);
    if (!d || !path) return;
    if (p.kind == Paint::Solid) {
        CGContextSetRGBFillColor(d.c, p.colour.r, p.colour.g, p.colour.b, p.colour.a * std::clamp(p.opacity, 0.f, 1.f));
        CGContextAddPath(d.c, path);
        if (eo) CGContextEOFillPath(d.c);
        else CGContextFillPath(d.c);
    } else {
        CGContextAddPath(d.c, path);
        if (eo) CGContextEOClip(d.c);
        else CGContextClip(d.c);
        fillClipWith(d.c, p);
    }
}
static void strokeSetup(CGContextRef c, float width, ID2D1StrokeStyle* s)
{
    CGContextSetLineWidth(c, width);
    CGLineCap cap = kCGLineCapButt;
    CGLineJoin join = kCGLineJoinMiter;
    float miter = 10;
    if (s) {
        cap = s->props.startCap == D2D1_CAP_STYLE_ROUND ? kCGLineCapRound : s->props.startCap == D2D1_CAP_STYLE_SQUARE ? kCGLineCapSquare : kCGLineCapButt;
        join = s->props.lineJoin == D2D1_LINE_JOIN_ROUND ? kCGLineJoinRound : s->props.lineJoin == D2D1_LINE_JOIN_BEVEL ? kCGLineJoinBevel : kCGLineJoinMiter;
        miter = s->props.miterLimit;
        if (s->props.dashStyle == D2D1_DASH_STYLE_CUSTOM && !s->dashes.empty()) {   // (in stroke widths, as Direct2D's)
            std::vector<CGFloat> d;
            for (float v : s->dashes) d.push_back(v * width);
            CGContextSetLineDash(c, s->props.dashOffset * width, d.data(), d.size());
        }
    }
    CGContextSetLineCap(c, cap);
    CGContextSetLineJoin(c, join);
    CGContextSetMiterLimit(c, miter);
}
static void strokePath(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, CGPathRef path, float width, ID2D1StrokeStyle* style, const Paint& p)
{
    if (gpu::Target* g = gpuOf(dc); g && path) {
        CGLineCap cap = kCGLineCapButt;
        CGLineJoin join = kCGLineJoinMiter;
        float miter = 10;
        CGPathRef dashed = nullptr;
        if (style) {
            cap = style->props.startCap == D2D1_CAP_STYLE_ROUND ? kCGLineCapRound : style->props.startCap == D2D1_CAP_STYLE_SQUARE ? kCGLineCapSquare : kCGLineCapButt;
            join = style->props.lineJoin == D2D1_LINE_JOIN_ROUND ? kCGLineJoinRound : style->props.lineJoin == D2D1_LINE_JOIN_BEVEL ? kCGLineJoinBevel : kCGLineJoinMiter;
            miter = style->props.miterLimit;
            if (style->props.dashStyle == D2D1_DASH_STYLE_CUSTOM && !style->dashes.empty()) {   // (dashes: the path cut into them here, each stroked)
                std::vector<CGFloat> d;
                for (float v : style->dashes) d.push_back(v * width);
                dashed = CGPathCreateCopyByDashingPath(path, nullptr, style->props.dashOffset * width, d.data(), d.size());
            }
        }
        gpu::stroke(g, dashed ? dashed : path, width, cap, join, miter, brushOf(p), gpuXf(dc, world), dc.aa != D2D1_ANTIALIAS_MODE_ALIASED, blendOf(dc));
        if (dashed) CGPathRelease(dashed);
        return;
    }
    Drawing d(dc, world);
    if (!d || !path) return;
    strokeSetup(d.c, width, style);
    CGContextAddPath(d.c, path);
    if (p.kind == Paint::Solid) {
        CGContextSetRGBStrokeColor(d.c, p.colour.r, p.colour.g, p.colour.b, p.colour.a * std::clamp(p.opacity, 0.f, 1.f));
        CGContextStrokePath(d.c);
    } else {
        CGContextReplacePathWithStrokedPath(d.c);
        CGContextClip(d.c);
        fillClipWith(d.c, p);
    }
}

static gpu::Brush brushOf(const Paint& p)
{
    gpu::Brush b;
    b.colour = p.colour;
    b.opacity = p.opacity;
    b.transform = xfOf(cg(p.transform));
    b.kind = p.kind == Paint::Linear ? gpu::Brush::Linear : p.kind == Paint::Radial ? gpu::Brush::Radial : p.kind == Paint::Bitmap ? gpu::Brush::Bitmap : gpu::Brush::Solid;
    b.from = p.from;
    b.to = p.to;
    b.centre = p.radial.center;
    b.offset = p.radial.gradientOriginOffset;
    b.rx = p.radial.radiusX;
    b.ry = p.radial.radiusY;
    b.stops = p.stops.Get();
    b.bitmap = p.bitmap.Get();
    b.wrap = p.bitmapProps.extendModeX == D2D1_EXTEND_MODE_WRAP || p.bitmapProps.extendModeY == D2D1_EXTEND_MODE_WRAP;
    b.nearest = p.bitmapProps.interpolationMode == D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
    return b;
}
// Patches kept from frame to frame, by what they show (a text layout, an SVG document) and how (its colour; the transform's
// scale and turn, and where within a pixel it lands): the same text drawn again is the same texture, moved.
struct PatchKey {
    const void* what;
    uint64_t extra;
    float a, b, c, d, fx, fy;
    bool operator==(const PatchKey& o) const { return std::memcmp(this, &o, sizeof *this) == 0; }
};
struct PatchHash {
    size_t operator()(const PatchKey& k) const
    {
        size_t h = 1469598103934665603ull;
        for (size_t i = 0; i < sizeof k; ++i) {
            h ^= reinterpret_cast<const unsigned char*>(&k)[i];
            h *= 1099511628211ull;
        }
        return h;
    }
};
struct KeptPatch {
    ComPtr<ID2D1Bitmap1> bmp;
    CGPoint at;
    uint64_t used = 0;
};
static auto& gPatches = *new std::unordered_map<PatchKey, KeptPatch, PatchHash>;
static uint64_t gPatchFrame = 0;   // (never destroyed: as svgCache)
static void forgetPatches(const void* what)
{
    for (auto it = gPatches.begin(); it != gPatches.end();) it = it->first.what == what ? gPatches.erase(it) : std::next(it);
}   // (what they showed is gone: its address may come again)
static const int kTextGroups = 0;   // (DrawTextLayouts' patches: their key's what, their version its extra)
// (a text group's patches together, at most: a paragraph rewrapped by each size of a drag leaves one a size, and a window
//  gone still prunes none. Over it the least lately used go, never one used since the last frame ended)
constexpr size_t kMostGroupBytes = 64u << 20;
static void trimTextGroups()
{
    std::vector<std::pair<uint64_t, PatchKey>> old;
    size_t bytes = 0;
    for (const auto& [key, kept] : gPatches) {
        if (key.what != &kTextGroups || !kept.bmp) continue;
        bytes += kept.bmp->px.size() * sizeof(uint32_t);
        if (kept.used != gPatchFrame) old.emplace_back(kept.used, key);
    }
    if (bytes <= kMostGroupBytes) return;
    std::sort(old.begin(), old.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [used, key] : old) {
        const auto it = gPatches.find(key);
        bytes -= it->second.bmp->px.size() * sizeof(uint32_t);
        gPatches.erase(it);
        if (bytes <= kMostGroupBytes) return;
    }
}
static void cpuPatch(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, CGRect bounds, const std::function<void(CGContextRef)>& draw, const void* what, uint64_t extra)
{
    gpu::Target* g = gpuOf(dc);
    if (!g) return;
    const CGAffineTransform dev = deviceOf(dc, world, ctx(dc).surfaces.front());
    const CGRect whole = CGRectIntegral(CGRectInset(CGRectApplyAffineTransform(bounds, dev), -2, -2));
    // a kept one: drawn whole (the clips cut it on the card), from its pixel's place; one over 4096 px a side is not kept,
    // and what is seen of it is drawn below
    if (what && whole.size.width <= 4096 && whole.size.height <= 4096) {
        PatchKey k;
        std::memset(&k, 0, sizeof k);
        k.what = what;
        k.extra = extra;
        k.a = (float)dev.a;
        k.b = (float)dev.b;
        k.c = (float)dev.c;
        k.d = (float)dev.d;
        k.fx = std::round((float)(dev.tx - std::floor(dev.tx)) * 16) / 16;
        k.fy = std::round((float)(dev.ty - std::floor(dev.ty)) * 16) / 16;
        if (whole.size.width < 1 || whole.size.height < 1) return;
        auto& kp = gPatches[k];
        const CGPoint origin = whole.origin;
        const bool made = !kp.bmp;
        if (made) {
            ++::d2dshim_patchMisses;
            kp.bmp.Attach(new ID2D1Bitmap1);
            kp.bmp->w = (UINT32)whole.size.width;
            kp.bmp->h = (UINT32)whole.size.height;
            kp.bmp->px.assign((size_t)kp.bmp->w * kp.bmp->h, 0);
            CGContextRef c = contextOf(kp.bmp.Get());
            if (!c) return;
            CGContextSaveGState(c);
            CGContextConcatCTM(c, CGAffineTransformConcat(dev, CGAffineTransformMakeTranslation(-origin.x, -origin.y)));
            CGContextSetShouldAntialias(c, dc.aa != D2D1_ANTIALIAS_MODE_ALIASED);
            draw(c);
            CGContextRestoreGState(c);
            kp.bmp->touched();
            kp.at = origin;
        }
        kp.used = gPatchFrame;
        if (made && what == &kTextGroups) trimTextGroups();   // (erasing others leaves kp where it is)
        // (where it lands now: its key fixes the transform but for whole pixels - moved by those)
        gpu::image(g, kp.bmp.Get(), CGRectMake(origin.x, origin.y, kp.bmp->w, kp.bmp->h), nullptr, 1, true, {}, blendOf(dc));
        return;
    }
    CGRect r = CGRectIntersection(whole, gpu::clipBounds(g));
    if (CGRectIsNull(r) || r.size.width < 1 || r.size.height < 1) return;
    ComPtr<ID2D1Bitmap1> patch;
    patch.Attach(new ID2D1Bitmap1);
    patch->w = (UINT32)r.size.width;
    patch->h = (UINT32)r.size.height;
    patch->px.assign((size_t)patch->w * patch->h, 0);
    CGContextRef c = contextOf(patch.Get());
    if (!c) return;
    CGContextSaveGState(c);
    CGContextConcatCTM(c, CGAffineTransformConcat(dev, CGAffineTransformMakeTranslation(-r.origin.x, -r.origin.y)));
    CGContextSetShouldAntialias(c, dc.aa != D2D1_ANTIALIAS_MODE_ALIASED);
    draw(c);
    CGContextRestoreGState(c);
    gpu::image(g, patch.Get(), r, nullptr, 1, true, {}, blendOf(dc));
}

// the call now, or kept in the command list being recorded
static void submit(ID2D1DeviceContext& dc, std::function<void(ID2D1DeviceContext&, const D2D1_MATRIX_3X2_F&)> f)
{
    if (auto* list = dynamic_cast<ID2D1CommandList*>(dc.target.Get())) {
        if (!list->closed) list->ops.push_back(std::make_shared<Op>(Op{ std::move(f), dc.transform, dc.aa, dc.blend }));
        return;
    }
    f(dc, dc.transform);
}

// ---- SVG -----------------------------------------------------------------------------------------------------------
static void forgetPatches(const void* what);
struct Svg {
    NSVGimage* image = nullptr;
    int onCard = -1;   // (drawn shape by shape on the graphics card: -1 not looked at yet)
    std::unordered_map<const NSVGgradient*, ComPtr<ID2D1GradientStopCollection>> ramps;   // (its gradients' stops, as the card's brushes take them)
    ~Svg()
    {
        forgetPatches(this);
        if (image) nsvgDelete(image);
    }
};
static std::string withRootAttribute(std::string text, const char* name, const std::string& value)
{
    if (value.empty()) return text;
    const size_t open = text.find("<svg");
    if (open == std::string::npos) return text;
    const size_t close = text.find('>', open);
    if (close == std::string::npos) return text;
    std::string tag = text.substr(open, close - open);
    const std::regex attr(std::string("\\s") + name + "\\s*=\\s*(\"[^\"]*\"|'[^']*')");
    tag = std::regex_replace(tag, attr, "");
    const bool selfClosing = !tag.empty() && tag.back() == '/';
    if (selfClosing) tag.pop_back();
    tag += std::string(" ") + name + "=\"" + value + "\"" + (selfClosing ? "/" : "");
    return text.substr(0, open) + tag + text.substr(close);
}
static std::shared_ptr<Svg> parse(const ID2D1SvgDocument& d)
{
    std::string text = ooidget::render::expandUses(withRootAttribute(withRootAttribute(d.text, "stroke", d.stroke), "fill", d.fill));   // (nanosvg draws no <use>)
    auto s = std::make_shared<Svg>();
    std::vector<char> buf(text.begin(), text.end());
    buf.push_back(0);
    s->image = nsvgParse(buf.data(), "px", 96);
    if (!s->image) return nullptr;
    return s;
}
// the parsed documents, per their text and attributes (an icon drawn in several colours: each parsed once)
static std::unordered_map<const ID2D1SvgDocument*, std::unordered_map<std::string, std::shared_ptr<Svg>>>& svgCache()
{
    // (never destroyed: documents a static canvas holds are released at exit, after statics like this one would be gone)
    static auto& cache = *new std::unordered_map<const ID2D1SvgDocument*, std::unordered_map<std::string, std::shared_ptr<Svg>>>;
    return cache;
}
static std::shared_ptr<Svg> parsedOf(ID2D1SvgDocument& d)
{
    auto& mine = svgCache()[&d];
    const std::string key = d.stroke + "|" + d.fill;
    if (auto it = mine.find(key); it != mine.end()) return it->second;
    if (mine.size() > 32) mine.clear();
    return mine[key] = parse(d);
}
// A clip's area as one path to fill non-zero (the shapes of the clipPath it refers to, nanosvg's clips, placed as it
// says, then by t): an even-odd shape's figures within an odd number of its others turned round - holes (a ring: two
// circles) - as non-zero takes them. Empty for no such clip.
static CGPathRef svgClipArea(NSVGimage* im, const char* number, size_t len, const CGAffineTransform* t)
{
    CGMutablePathRef area = CGPathCreateMutable();
    const NSVGclipRef* ref = nsvgClipRef(im, number, len);
    if (!ref) return area;
    const float* x = ref->xform;
    const CGAffineTransform own = CGAffineTransformMake(x[0], x[1], x[2], x[3], x[4], x[5]);
    const CGAffineTransform place = t ? CGAffineTransformConcat(own, *t) : own;
    auto figure = [](CGMutablePathRef to, NSVGpath* p, const CGAffineTransform* t, bool reversed) {
        const int n = (p->npts - 1) / 3;
        const float* q = p->pts;
        if (!reversed) {
            CGPathMoveToPoint(to, t, q[0], q[1]);
            for (int i = 0; i < n; ++i) {
                const float* c = &q[(1 + 3 * i) * 2];
                CGPathAddCurveToPoint(to, t, c[0], c[1], c[2], c[3], c[4], c[5]);
            }
        } else {
            CGPathMoveToPoint(to, t, q[6 * n], q[6 * n + 1]);
            for (int i = n - 1; i >= 0; --i) {
                const float* c = &q[(1 + 3 * i) * 2];
                CGPathAddCurveToPoint(to, t, c[2], c[3], c[0], c[1], c[-2], c[-1]);
            }
        }
        CGPathCloseSubpath(to);
    };
    for (NSVGshape* k = im->clips; k; k = k->next) {
        if (std::strcmp(k->clipOwner, ref->id) != 0) continue;
        std::vector<NSVGpath*> figs;
        for (NSVGpath* p = k->paths; p; p = p->next)
            if (p->npts >= 4) figs.push_back(p);
        std::vector<CGPathRef> alone;
        if (k->fillRule == NSVG_FILLRULE_EVENODD && figs.size() > 1)
            for (NSVGpath* p : figs) {
                CGMutablePathRef a = CGPathCreateMutable();
                figure(a, p, nullptr, false);
                alone.push_back(a);
            }
        for (size_t i = 0; i < figs.size(); ++i) {
            int depth = 0;
            if (!alone.empty())
                for (size_t j = 0; j < figs.size(); ++j)
                    if (j != i && CGPathContainsPoint(alone[j], nullptr, CGPointMake(figs[i]->pts[0], figs[i]->pts[1]), false)) ++depth;
            // (even-odd: the outer ones one way, those within the other; non-zero as they were drawn)
            auto positive = [](NSVGpath* p) {
                double sum = 0;
                for (int m = 0; m + 1 < p->npts; ++m) sum += (double)p->pts[m * 2] * p->pts[m * 2 + 3] - (double)p->pts[m * 2 + 2] * p->pts[m * 2 + 1];
                return sum >= 0;
            };
            figure(area, figs[i], &place, !alone.empty() && positive(figs[i]) != (depth % 2 == 0));
        }
        for (CGPathRef a : alone) CGPathRelease(a);
    }
    return area;
}
// a shape's clip chain ("outer inner ...", the clips' numbers): each one's start and length
static std::vector<std::pair<const char*, size_t>> svgClipIds(const char* chain)
{
    std::vector<std::pair<const char*, size_t>> ids;
    for (const char* a = chain; *a;) {
        while (*a == ' ') ++a;
        const char* e = a;
        while (*e && *e != ' ') ++e;
        if (e > a) ids.push_back({ a, (size_t)(e - a) });
        a = e;
    }
    return ids;
}

static void drawSvg(CGContextRef c, const Svg& svg, D2D1_SIZE_F viewport)
{
    NSVGimage* im = svg.image;
    if (!im || im->width <= 0 || im->height <= 0) return;
    const float k = std::min(viewport.width / im->width, viewport.height / im->height);   // (xMidYMid meet)
    CGContextTranslateCTM(c, (viewport.width - im->width * k) / 2, (viewport.height - im->height * k) / 2);
    CGContextScaleCTM(c, k, k);
    auto colourOf = [](unsigned v, float opacity, CGFloat out[4]) {
        out[0] = (v & 255) / 255.0;
        out[1] = ((v >> 8) & 255) / 255.0;
        out[2] = ((v >> 16) & 255) / 255.0;
        out[3] = ((v >> 24) & 255) / 255.0 * opacity;
    };
    auto gradient = [&](const NSVGpaint& paint, float opacity, bool linear) {
        NSVGgradient* g = paint.gradient;
        if (!g || g->nstops <= 0) return;
        std::vector<CGFloat> comps, locs;
        for (int i = 0; i < g->nstops; ++i) {
            CGFloat c4[4];
            colourOf(g->stops[i].color, opacity, c4);
            comps.insert(comps.end(), c4, c4 + 4);
            locs.push_back(g->stops[i].offset);
        }
        CGGradientRef cgg = CGGradientCreateWithColorComponents(srgb(), comps.data(), locs.data(), locs.size());
        // (nanosvg's xform takes a point to the gradient's own space: its inverse is the gradient's place)
        CGAffineTransform inv = CGAffineTransformInvert(CGAffineTransformMake(g->xform[0], g->xform[1], g->xform[2], g->xform[3], g->xform[4], g->xform[5]));
        CGContextConcatCTM(c, inv);
        if (linear) CGContextDrawLinearGradient(c, cgg, CGPointMake(0, 0), CGPointMake(0, 1), kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
        else CGContextDrawRadialGradient(c, cgg, CGPointMake(g->fx, g->fy), 0, CGPointZero, 1, kCGGradientDrawsAfterEndLocation);
        CGGradientRelease(cgg);
    };
    // its clip paths (clip-path="url(#id)", its groups' too): each cuts it (an empty or unknown one: nothing shows)
    auto clipTo = [&](const char* chain) {
        for (auto [id, n] : svgClipIds(chain)) {
            CGPathRef clip = svgClipArea(im, id, n, nullptr);
            if (!CGPathIsEmpty(clip)) {
                CGContextAddPath(c, clip);
                CGContextClip(c);
            } else CGContextClipToRect(c, CGRectZero);
            CGPathRelease(clip);
        }
    };
    for (NSVGshape* sh = im->shapes; sh; sh = sh->next) {
        if (!(sh->flags & NSVG_FLAGS_VISIBLE)) continue;
        const bool clipped = sh->clipPath[0] != 0;
        if (clipped) {
            CGContextSaveGState(c);
            clipTo(sh->clipPath);
        }
        CGMutablePathRef path = CGPathCreateMutable();
        for (NSVGpath* p = sh->paths; p; p = p->next) {
            if (p->npts < 1) continue;
            CGPathMoveToPoint(path, nullptr, p->pts[0], p->pts[1]);
            for (int i = 1; i + 2 < p->npts; i += 3) {
                const float* q = &p->pts[i * 2];
                CGPathAddCurveToPoint(path, nullptr, q[0], q[1], q[2], q[3], q[4], q[5]);
            }
            if (p->closed) CGPathCloseSubpath(path);
        }
        const bool eo = sh->fillRule == NSVG_FILLRULE_EVENODD;
        if (sh->fill.type != NSVG_PAINT_NONE) {
            CGContextSaveGState(c);
            CGContextAddPath(c, path);
            if (sh->fill.type == NSVG_PAINT_COLOR) {
                CGFloat c4[4];
                colourOf(sh->fill.color, sh->opacity, c4);
                CGContextSetFillColorSpace(c, srgb());
                CGContextSetFillColor(c, c4);
                if (eo) CGContextEOFillPath(c);
                else CGContextFillPath(c);
            } else {
                if (eo) CGContextEOClip(c);
                else CGContextClip(c);
                gradient(sh->fill, sh->opacity, sh->fill.type == NSVG_PAINT_LINEAR_GRADIENT);
            }
            CGContextRestoreGState(c);
        }
        if (sh->stroke.type != NSVG_PAINT_NONE && sh->strokeWidth > 0) {
            CGContextSaveGState(c);
            CGContextAddPath(c, path);
            CGContextSetLineWidth(c, sh->strokeWidth);
            CGContextSetLineCap(c, sh->strokeLineCap == NSVG_CAP_ROUND ? kCGLineCapRound : sh->strokeLineCap == NSVG_CAP_SQUARE ? kCGLineCapSquare : kCGLineCapButt);
            CGContextSetLineJoin(c, sh->strokeLineJoin == NSVG_JOIN_ROUND ? kCGLineJoinRound : sh->strokeLineJoin == NSVG_JOIN_BEVEL ? kCGLineJoinBevel : kCGLineJoinMiter);
            CGContextSetMiterLimit(c, sh->miterLimit);
            if (sh->strokeDashCount > 0) {
                std::vector<CGFloat> d(sh->strokeDashArray, sh->strokeDashArray + sh->strokeDashCount);
                CGContextSetLineDash(c, sh->strokeDashOffset, d.data(), d.size());
            }
            if (sh->stroke.type == NSVG_PAINT_COLOR) {
                CGFloat c4[4];
                colourOf(sh->stroke.color, sh->opacity, c4);
                CGContextSetStrokeColorSpace(c, srgb());
                CGContextSetStrokeColor(c, c4);
                CGContextStrokePath(c);
            } else {
                CGContextReplacePathWithStrokedPath(c);
                CGContextClip(c);
                gradient(sh->stroke, sh->opacity, sh->stroke.type == NSVG_PAINT_LINEAR_GRADIENT);
            }
            CGContextRestoreGState(c);
        }
        CGPathRelease(path);
        if (clipped) CGContextRestoreGState(c);
    }
}

// An SVG drawn shape by shape on the graphics card, as NanoVG paths with its ramps - no picture of it made on the CPU (one
// whose text changes every frame, an animated one, made again every frame: tens of ms). One with what the card's paths
// do not take (dashes, gradient strokes) is not: false, a patch instead. Clip paths: a layer through their shapes, for the
// shapes in a row cut by the same one; an even-odd fill of several figures: that shape alone a patch.
static bool svgOnCard(const Svg& svg)
{
    for (NSVGshape* sh = svg.image->shapes; sh; sh = sh->next) {
        if (!(sh->flags & NSVG_FLAGS_VISIBLE)) continue;
        if (sh->strokeDashCount > 0) return false;
        if (sh->stroke.type != NSVG_PAINT_NONE && sh->stroke.type != NSVG_PAINT_COLOR) return false;
    }
    return true;
}
static void drawSvgOnCard(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, Svg& svg, D2D1_SIZE_F viewport)
{
    NSVGimage* im = svg.image;
    gpu::Target* g = gpuOf(dc);
    const float k = std::min(viewport.width / im->width, viewport.height / im->height);   // (xMidYMid meet)
    const CGAffineTransform fit = CGAffineTransformMake(k, 0, 0, k, (viewport.width - im->width * k) / 2, (viewport.height - im->height * k) / 2);
    const gpu::Xf xf = xfOf(CGAffineTransformConcat(fit, deviceOf(dc, world, ctx(dc).surfaces.front())));
    const bool aa = dc.aa != D2D1_ANTIALIAS_MODE_ALIASED;
    const int blend = blendOf(dc);
    auto colourOf = [](unsigned v) { return D2D1_COLOR_F{ (v & 255) / 255.f, ((v >> 8) & 255) / 255.f, ((v >> 16) & 255) / 255.f, ((v >> 24) & 255) / 255.f }; };
    auto brush = [&](const NSVGpaint& paint, float opacity, gpu::Brush& b) {
        b.opacity = opacity;
        if (paint.type == NSVG_PAINT_COLOR) {
            b.kind = gpu::Brush::Solid;
            b.colour = colourOf(paint.color);
            return true;
        }
        NSVGgradient* gr = paint.gradient;
        if (!gr || gr->nstops <= 0) return false;
        auto& st = svg.ramps[gr];
        if (!st) {
            std::vector<D2D1_GRADIENT_STOP> stops;
            for (int i = 0; i < gr->nstops; ++i) stops.push_back({ gr->stops[i].offset, colourOf(gr->stops[i].color) });
            if (FAILED(dc.CreateGradientStopCollection(stops.data(), (UINT32)stops.size(), st.GetAddressOf()))) return false;
        }
        b.stops = st.Get();
        // (nanosvg's xform takes a point to the gradient's own space - (0,0) to (0,1) along, or a unit circle: its inverse the brush's)
        b.transform = xfOf(CGAffineTransformInvert(CGAffineTransformMake(gr->xform[0], gr->xform[1], gr->xform[2], gr->xform[3], gr->xform[4], gr->xform[5])));
        if (paint.type == NSVG_PAINT_LINEAR_GRADIENT) {
            b.kind = gpu::Brush::Linear;
            b.from = { 0, 0 };
            b.to = { 0, 1 };
        } else {
            b.kind = gpu::Brush::Radial;
            b.centre = { 0, 0 };
            b.rx = b.ry = 1;
        }
        return true;
    };
    auto addPaths = [](CGMutablePathRef to, NSVGpath* p, const CGAffineTransform* t, bool close) {
        for (; p; p = p->next) {
            if (p->npts < 1) continue;
            CGPathMoveToPoint(to, t, p->pts[0], p->pts[1]);
            for (int i = 1; i + 2 < p->npts; i += 3) {
                const float* q = &p->pts[i * 2];
                CGPathAddCurveToPoint(to, t, q[0], q[1], q[2], q[3], q[4], q[5]);
            }
            if (close || p->closed) CGPathCloseSubpath(to);
        }
    };
    const CGAffineTransform device = CGAffineTransformConcat(fit, deviceOf(dc, world, ctx(dc).surfaces.front()));
    // (the clips as layers, outermost first; a shape's chain against the one open: the shared outer ones kept - the bottle's
    // contents, laid in nine times, change only their innermost clip shape by shape - and the same clip twice taken once)
    std::vector<std::string> open;
    auto closeTo = [&](size_t keep) {
        while (open.size() > keep) {
            gpu::popLayer(g);
            open.pop_back();
        }
    };
    auto unclip = [&] { closeTo(0); };
    for (NSVGshape* sh = im->shapes; sh; sh = sh->next) {
        if (!(sh->flags & NSVG_FLAGS_VISIBLE)) continue;
        std::vector<std::string> chain;
        for (auto [id, n] : svgClipIds(sh->clipPath)) {
            std::string c(id, n);
            if (std::find(chain.begin(), chain.end(), c) == chain.end()) chain.push_back(std::move(c));
        }
        if (chain != open) {
            size_t same = 0;
            while (same < open.size() && same < chain.size() && open[same] == chain[same]) ++same;
            closeTo(same);
            for (size_t i = same; i < chain.size(); ++i) {   // (one in another: a layer each, the inner within the outer)
                CGPathRef mask = svgClipArea(im, chain[i].c_str(), chain[i].size(), &device);
                gpu::pushLayer(g, mask, CGRectNull, 1);
                CGPathRelease(mask);
                open.push_back(chain[i]);   // (an empty or unknown one: nothing shows)
            }
        }
        CGMutablePathRef path = CGPathCreateMutable();
        addPaths(path, sh->paths, nullptr, false);
        gpu::Brush b;
        if (sh->fill.type != NSVG_PAINT_NONE && sh->fillRule == NSVG_FILLRULE_EVENODD && sh->paths && sh->paths->next) {   // (the card's fills: non-zero)
            const CGRect box = CGPathGetPathBoundingBox(path);
            const D2D1_MATRIX_3X2_F at = D2D1::Matrix3x2F(fit.a, fit.b, fit.c, fit.d, fit.tx, fit.ty) * world;
            NSVGshape one = *sh;
            one.next = nullptr;
            one.stroke.type = NSVG_PAINT_NONE;
            one.clipPath[0] = 0;
            NSVGimage alone = *im;
            alone.shapes = &one;
            Svg part;
            part.image = &alone;
            cpuPatch(dc, at, box, [&](CGContextRef c) { drawSvg(c, part, { im->width, im->height }); });
            part.image = nullptr;
        } else if (sh->fill.type != NSVG_PAINT_NONE && brush(sh->fill, sh->opacity, b)) gpu::fill(g, path, b, xf, aa, blend);
        if (sh->stroke.type == NSVG_PAINT_COLOR && sh->strokeWidth > 0 && brush(sh->stroke, sh->opacity, b)) {
            const CGLineCap cap = sh->strokeLineCap == NSVG_CAP_ROUND ? kCGLineCapRound : sh->strokeLineCap == NSVG_CAP_SQUARE ? kCGLineCapSquare : kCGLineCapButt;
            const CGLineJoin join = sh->strokeLineJoin == NSVG_JOIN_ROUND ? kCGLineJoinRound : sh->strokeLineJoin == NSVG_JOIN_BEVEL ? kCGLineJoinBevel : kCGLineJoinMiter;
            gpu::stroke(g, path, sh->strokeWidth, cap, join, sh->miterLimit, b, xf, aa, blend);
        }
        CGPathRelease(path);
    }
    unclip();
}

// ---- text ----------------------------------------------------------------------------------------------------------
struct Line {
    CTLineRef line = nullptr;
    float width = 0, widthWithSpace = 0;
};
struct Lines {
    std::vector<Line> lines;
    float ascent = 0, descent = 0, leading = 0;
    ~Lines()
    {
        for (auto& l : lines)
            if (l.line) CFRelease(l.line);
    }
};
static float weightTrait(int w)   // (the system font's weight trait for a CSS / DirectWrite weight)
{
    static const std::pair<int, float> map[] = { { 100, -.8f }, { 200, -.6f }, { 300, -.4f }, { 400, 0 }, { 500, .23f }, { 600, .3f }, { 700, .4f }, { 800, .56f }, { 900, .62f } };
    for (auto& [k, v] : map)
        if (w <= k) return v;
    return .62f;
}
static CTFontRef fontFor(const std::wstring& family, IDWriteFontCollection* from, int weight, float size)
{
    CTFontRef f = nullptr;
    if (from && from->system) from = nullptr;   // (the system's: CoreText's own lookup below)
    if (from) {   // a built-in face: by its family, the weight on its axis (a variable face) or the nearest of its faces
        CTFontDescriptorRef best = nullptr;
        int bestDiff = 1 << 30;
        for (size_t i = 0; i < from->faces.size(); ++i) {
            if (!sameName(from->families[i], family)) continue;
            auto* d = (CTFontDescriptorRef)from->faces[i];
            int w = 400;
            if (auto traits = (CFDictionaryRef)CTFontDescriptorCopyAttribute(d, kCTFontTraitsAttribute)) {
                if (auto n = (CFNumberRef)CFDictionaryGetValue(traits, kCTFontWeightTrait)) {
                    double t = 0;
                    CFNumberGetValue(n, kCFNumberDoubleType, &t);
                    w = t >= .5 ? 800 : t >= .35 ? 700 : t >= .25 ? 600 : t >= .15 ? 500 : t > -.2 ? 400 : 300;
                }
                CFRelease(traits);
            }
            if (std::abs(w - weight) < bestDiff) {
                bestDiff = std::abs(w - weight);
                best = d;
            }
        }
        if (best) {
            f = CTFontCreateWithFontDescriptor(best, size, nullptr);
            if (CFArrayRef axes =
                    CTFontCopyVariationAxes(f)) {   // a variable face: its weight axis set; its optical size its default (the web's font-optical-sizing: none - CoreText would follow the point size)
                const uint32_t wght = 'wght', opsz = 'opsz';
                bool has = false, hasOpsz = false;
                double opszDefault = 0;
                for (CFIndex i = 0; i < CFArrayGetCount(axes); ++i) {
                    auto ax = (CFDictionaryRef)CFArrayGetValueAtIndex(axes, i);
                    if (auto id = (CFNumberRef)CFDictionaryGetValue(ax, kCTFontVariationAxisIdentifierKey)) {
                        long v = 0;
                        CFNumberGetValue(id, kCFNumberLongType, &v);
                        if ((uint32_t)v == wght) has = true;
                        if ((uint32_t)v == opsz)
                            if (auto d = (CFNumberRef)CFDictionaryGetValue(ax, kCTFontVariationAxisDefaultValueKey)) {
                                CFNumberGetValue(d, kCFNumberDoubleType, &opszDefault);
                                hasOpsz = true;
                            }
                    }
                }
                CFRelease(axes);
                if (has) {
                    double wv = weight;
                    CFNumberRef keys[2] = { CFNumberCreate(nullptr, kCFNumberSInt32Type, &wght), CFNumberCreate(nullptr, kCFNumberSInt32Type, &opsz) };
                    CFNumberRef vals[2] = { CFNumberCreate(nullptr, kCFNumberDoubleType, &wv), CFNumberCreate(nullptr, kCFNumberDoubleType, &opszDefault) };
                    CFDictionaryRef var = CFDictionaryCreate(nullptr, (const void**)keys, (const void**)vals, hasOpsz ? 2 : 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
                    CFNumberRef os = CFNumberCreate(nullptr, kCFNumberDoubleType, &opszDefault);   // (and CoreText's own optical sizing held there)
                    const void* ak[2] = { kCTFontVariationAttribute, kCTFontOpticalSizeAttribute };
                    const void* av[2] = { var, os };
                    CFDictionaryRef attrs = CFDictionaryCreate(nullptr, ak, av, hasOpsz ? 2 : 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
                    CFRelease(os);
                    CTFontDescriptorRef vd = CTFontDescriptorCreateCopyWithAttributes(best, attrs);
                    CFRelease(f);
                    f = CTFontCreateWithFontDescriptor(vd, size, nullptr);
                    CFRelease(vd);
                    CFRelease(attrs);
                    CFRelease(var);
                    for (int k = 0; k < 2; ++k) {
                        CFRelease(keys[k]);
                        CFRelease(vals[k]);
                    }
                }
            }
        }
    }
    if (!f && !family.empty() && !sameName(family, L"Segoe UI")) {   // a system face by name (a code font)
        CFStringRef name = cfString(family);
        CTFontRef g = CTFontCreateWithName(name, size, nullptr);
        CFStringRef got = CTFontCopyFamilyName(g);
        if (got && CFStringCompare(got, name, kCFCompareCaseInsensitive) == kCFCompareEqualTo) f = g;
        else CFRelease(g);
        if (got) CFRelease(got);
        CFRelease(name);
    }
    if (!f) {   // the UI's own: the system font at this weight (Segoe UI's place)
        CTFontRef base = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, size, nullptr);
        CFStringRef wk = kCTFontWeightTrait;
        const double wt = weightTrait(weight);
        CFNumberRef wn = CFNumberCreate(nullptr, kCFNumberDoubleType, &wt);
        CFDictionaryRef traits = CFDictionaryCreate(nullptr, (const void**)&wk, (const void**)&wn, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFStringRef tk = kCTFontTraitsAttribute;
        CFDictionaryRef attrs = CFDictionaryCreate(nullptr, (const void**)&tk, (const void**)&traits, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CTFontDescriptorRef d = CTFontDescriptorCreateCopyWithAttributes(CTFontCopyFontDescriptor(base), attrs);
        f = CTFontCreateWithFontDescriptor(d, size, nullptr);
        CFRelease(d);
        CFRelease(attrs);
        CFRelease(traits);
        CFRelease(wn);
        CFRelease(base);
    }
    return f;
}
static Line lineOf(CTLineRef l)
{
    Line out;
    out.line = l;
    CGFloat a, d, g;
    out.widthWithSpace = (float)CTLineGetTypographicBounds(l, &a, &d, &g);
    out.width = out.widthWithSpace - (float)CTLineGetTrailingWhitespaceWidth(l);
    return out;
}
}   // namespace d2dshim

using namespace d2dshim;

// ---- resources -----------------------------------------------------------------------------------------------------
ID2D1Geometry::~ID2D1Geometry()
{
    if (path) CGPathRelease((CGPathRef)path);
    if (filledPath) CGPathRelease((CGPathRef)filledPath);
}
HRESULT ID2D1PathGeometry::Open(ID2D1GeometrySink** out)
{
    if (!path) {
        path = CGPathCreateMutable();
        filledPath = CGPathCreateMutable();
    }
    auto* s = new ID2D1GeometrySink;
    s->into = this;
    AddRef();
    *out = s;
    return S_OK;
}
namespace { thread_local bool figureFilled = true; }
void ID2D1GeometrySink::SetFillMode(D2D1_FILL_MODE m) { into->fill = m; }
void ID2D1GeometrySink::BeginFigure(D2D1_POINT_2F p, D2D1_FIGURE_BEGIN b)
{
    figureFilled = b == D2D1_FIGURE_BEGIN_FILLED;
    into->hollow.push_back(!figureFilled);
    CGPathMoveToPoint((CGMutablePathRef)into->path, nullptr, p.x, p.y);
    if (figureFilled) CGPathMoveToPoint((CGMutablePathRef)into->filledPath, nullptr, p.x, p.y);
    at = p;
}
void ID2D1GeometrySink::AddLine(D2D1_POINT_2F p)
{
    CGPathAddLineToPoint((CGMutablePathRef)into->path, nullptr, p.x, p.y);
    if (!into->hollow.empty() && !into->hollow.back()) CGPathAddLineToPoint((CGMutablePathRef)into->filledPath, nullptr, p.x, p.y);
    at = p;
}
void ID2D1GeometrySink::AddBezier(const D2D1_BEZIER_SEGMENT& s)
{
    for (auto* p : { (CGMutablePathRef)into->path, (!into->hollow.empty() && !into->hollow.back()) ? (CGMutablePathRef)into->filledPath : nullptr })
        if (p) CGPathAddCurveToPoint(p, nullptr, s.point1.x, s.point1.y, s.point2.x, s.point2.y, s.point3.x, s.point3.y);
    at = s.point3;
}
void ID2D1GeometrySink::AddQuadraticBezier(const D2D1_QUADRATIC_BEZIER_SEGMENT& s)
{
    for (auto* p : { (CGMutablePathRef)into->path, (!into->hollow.empty() && !into->hollow.back()) ? (CGMutablePathRef)into->filledPath : nullptr })
        if (p) CGPathAddQuadCurveToPoint(p, nullptr, s.point1.x, s.point1.y, s.point2.x, s.point2.y);
    at = s.point2;
}
void ID2D1GeometrySink::AddArc(const D2D1_ARC_SEGMENT& s)
{
    // the endpoint arc (as SVG's) to its centre and angles (SVG 1.1 F.6.5); Direct2D's clockwise is SVG's sweep = 1
    const double x1 = at.x, y1 = at.y, x2 = s.point.x, y2 = s.point.y;
    double rx = std::abs(s.size.width), ry = std::abs(s.size.height);
    const double phi = s.rotationAngle * 3.14159265358979 / 180, cp = std::cos(phi), sp = std::sin(phi);
    auto line = [&] { AddLine(s.point); };
    if (rx < 1e-9 || ry < 1e-9 || (std::abs(x1 - x2) < 1e-9 && std::abs(y1 - y2) < 1e-9)) {
        line();
        return;
    }
    const double dx = (x1 - x2) / 2, dy = (y1 - y2) / 2, x1p = cp * dx + sp * dy, y1p = -sp * dx + cp * dy;
    const double lambda = x1p * x1p / (rx * rx) + y1p * y1p / (ry * ry);
    if (lambda > 1) {
        const double k = std::sqrt(lambda);
        rx *= k;
        ry *= k;
    }
    const bool large = s.arcSize == D2D1_ARC_SIZE_LARGE, sweep = s.sweepDirection == D2D1_SWEEP_DIRECTION_CLOCKWISE;
    double num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p;
    if (num < 0) num = 0;
    double coef = std::sqrt(num / (rx * rx * y1p * y1p + ry * ry * x1p * x1p));
    if (large == sweep) coef = -coef;
    const double cxp = coef * rx * y1p / ry, cyp = -coef * ry * x1p / rx;
    const double cx = cp * cxp - sp * cyp + (x1 + x2) / 2, cy = sp * cxp + cp * cyp + (y1 + y2) / 2;
    auto angle = [](double ux, double uy, double vx, double vy) { return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy); };
    const double t1 = angle(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry);
    double dt = angle((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry);
    if (!sweep && dt > 0) dt -= 2 * 3.14159265358979;
    else if (sweep && dt < 0) dt += 2 * 3.14159265358979;
    CGAffineTransform m = CGAffineTransformScale(CGAffineTransformRotate(CGAffineTransformMakeTranslation(cx, cy), phi), rx, ry);
    for (auto* p : { (CGMutablePathRef)into->path, (!into->hollow.empty() && !into->hollow.back()) ? (CGMutablePathRef)into->filledPath : nullptr })
        if (p) CGPathAddRelativeArc(p, &m, 0, 0, 1, t1, dt);
    at = s.point;
}
void ID2D1GeometrySink::EndFigure(D2D1_FIGURE_END e)
{
    if (e != D2D1_FIGURE_END_CLOSED) return;
    CGPathCloseSubpath((CGMutablePathRef)into->path);
    if (!into->hollow.empty() && !into->hollow.back()) CGPathCloseSubpath((CGMutablePathRef)into->filledPath);
}
HRESULT ID2D1GeometrySink::Close()
{
    if (into) {
        into->Release();
        into = nullptr;
    }
    return S_OK;
}

ID2D1Bitmap1::~ID2D1Bitmap1()
{
    gpu::bitmapGone(this);
    if (image) CGImageRelease((CGImageRef)image);
    if (cg) CGContextRelease((CGContextRef)cg);
}
void ID2D1Bitmap1::touched()
{
    ++version;
    if (image) {
        CGImageRelease((CGImageRef)image);
        image = nullptr;
    }
}
void* ID2D1Bitmap1::cgImage()
{
    if (gpu && gpu::isSub((gpu::Target*)gpu)) {   // (drawn on the card: its pixels back, each time - a CPU drawing of one is rare)
        gpu::read((gpu::Target*)gpu, px.data());
        if (image) {
            CGImageRelease((CGImageRef)image);
            image = nullptr;
        }
        if (cg) {
            CGContextRelease((CGContextRef)cg);
            cg = nullptr;
        }
    }
    if (image || !w || !h) return image;
    const CGBitmapInfo info = (alpha == D2D1_ALPHA_MODE_IGNORE ? kCGImageAlphaNoneSkipFirst : kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Little;
    if (cg && alpha != D2D1_ALPHA_MODE_IGNORE) image = CGBitmapContextCreateImage((CGContextRef)cg);   // (copy on write)
    else {
        CFDataRef data = CFDataCreate(nullptr, (const UInt8*)px.data(), (CFIndex)px.size() * 4);
        CGDataProviderRef prov = CGDataProviderCreateWithCFData(data);
        image = CGImageCreate(w, h, 8, 32, (size_t)w * 4, srgb(), info, prov, nullptr, false, kCGRenderingIntentDefault);
        CGDataProviderRelease(prov);
        CFRelease(data);
    }
    return image;
}
HRESULT ID2D1Bitmap1::CopyFromMemory(const D2D1_RECT_U* to, const void* src, UINT32 pitch)
{
    if (!src) return E_INVALIDARG;
    const D2D1_RECT_U r = to ? *to : D2D1::RectU(0, 0, w, h);
    for (UINT32 y = r.top; y < r.bottom && y < h; ++y) std::memcpy(&px[(size_t)y * w + r.left], (const BYTE*)src + (size_t)(y - r.top) * pitch, (size_t)(std::min(r.right, w) - r.left) * 4);
    touched();
    return S_OK;
}
HRESULT ID2D1Bitmap1::CopyFromBitmap(const D2D1_POINT_2U* to, ID2D1Bitmap1* from, const D2D1_RECT_U* src)
{
    if (!from) return E_INVALIDARG;
    if (from->gpu) gpu::read((gpu::Target*)from->gpu, from->px.data());   // (a frame on the graphics card: its pixels back first)
    const D2D1_RECT_U r = src ? *src : D2D1::RectU(0, 0, from->w, from->h);
    const D2D1_POINT_2U p = to ? *to : D2D1::Point2U();
    for (UINT32 y = r.top; y < r.bottom && y < from->h && p.y + y - r.top < h; ++y) {
        const UINT32 n = std::min({ r.right, from->w }) - r.left;
        if ((int)n <= 0) break;
        const UINT32 m = std::min(n, w - p.x);
        std::memcpy(&px[(size_t)(p.y + y - r.top) * w + p.x], &from->px[(size_t)y * from->w + r.left], (size_t)m * 4);
    }
    touched();
    return S_OK;
}
HRESULT ID2D1Bitmap1::Map(D2D1_MAP_OPTIONS, D2D1_MAPPED_RECT* out)
{
    if (gpu) gpu::read((gpu::Target*)gpu, px.data());
    out->pitch = w * 4;
    out->bits = (BYTE*)px.data();
    return S_OK;
}

HRESULT ID2D1Effect::SetValue(UINT prop, float v)
{
    if ((kind == CLSID_D2D1GaussianBlur && prop == D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION) || (kind == CLSID_D2D1Shadow && prop == D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION)) sigma = v;
    return S_OK;
}
HRESULT ID2D1Effect::SetValue(UINT prop, D2D1_VECTOR_4F v)
{
    if (kind == CLSID_D2D1Shadow && prop == D2D1_SHADOW_PROP_COLOR) colour = v;
    if (kind == CLSID_D2D1Crop && prop == D2D1_CROP_PROP_RECT) rect = v;
    return S_OK;
}
void ID2D1Effect::GetOutput(ID2D1Image** out)
{
    auto* in = dynamic_cast<ID2D1Bitmap1*>(input.Get());
    if (kind != CLSID_D2D1Crop || !in) {
        AddRef();
        *out = this;
        return;
    }
    if (in->gpu) gpu::read((gpu::Target*)in->gpu, in->px.data());   // (drawn on the card: its pixels back first)
    const UINT x0 = (UINT)std::clamp(rect.x, 0.f, (float)in->w), y0 = (UINT)std::clamp(rect.y, 0.f, (float)in->h);
    const UINT x1 = (UINT)std::clamp(rect.z, (float)x0, (float)in->w), y1 = (UINT)std::clamp(rect.w, (float)y0, (float)in->h);
    auto* b = new ID2D1Bitmap1;
    b->w = std::max(1u, x1 - x0);
    b->h = std::max(1u, y1 - y0);
    b->alpha = in->alpha;
    b->dpiX = in->dpiX;
    b->dpiY = in->dpiY;
    b->px.assign((size_t)b->w * b->h, 0);
    for (UINT y = y0; y < y1; ++y) std::memcpy(&b->px[(size_t)(y - y0) * b->w], &in->px[(size_t)y * in->w + x0], (size_t)(x1 - x0) * 4);
    *out = b;
}
HRESULT ID2D1Effect::SetValue(UINT prop, UINT v)
{
    if (kind == CLSID_D2D1GaussianBlur && prop == D2D1_GAUSSIANBLUR_PROP_BORDER_MODE) border = v;
    return S_OK;
}

ID2D1GradientStopCollection::~ID2D1GradientStopCollection()
{
    gpu::rampGone(this);
    if (gradient) CGGradientRelease((CGGradientRef)gradient);
}

HRESULT ID2D1SvgElement::SetAttributeValue(const wchar_t* name, D2D1_SVG_ATTRIBUTE_STRING_TYPE, const wchar_t* value)
{
    if (!doc) return E_FAIL;
    const std::wstring n = name;
    if (n == L"stroke") doc->stroke = utf8(value);
    else if (n == L"fill") doc->fill = utf8(value);
    else return E_NOTIMPL;
    return S_OK;
}
HRESULT ID2D1SvgDocument::GetRoot(ID2D1SvgElement** root)
{
    auto* e = new ID2D1SvgElement;
    e->doc = this;
    *root = e;
    return S_OK;
}   // (holds no reference: used while the document is)
ID2D1SvgDocument::~ID2D1SvgDocument() { svgCache().erase(this); }   // (its parses go with it: an address used again is another document)

HRESULT ID2D1SpriteBatch::AddSprites(UINT32 n, const D2D1_RECT_F* dest, const D2D1_RECT_U* src, const D2D1_COLOR_F* colours, const D2D1_MATRIX_3X2_F* transforms, UINT32 ds, UINT32 ss, UINT32 cs,
                                     UINT32 ts)
{
    for (UINT32 i = 0; i < n; ++i) {
        Sprite s;
        s.dest = *(const D2D1_RECT_F*)((const BYTE*)dest + (size_t)i * ds);
        if (src) {
            s.src = *(const D2D1_RECT_U*)((const BYTE*)src + (size_t)i * ss);
            s.hasSrc = true;
        }
        if (colours) s.colour = *(const D2D1_COLOR_F*)((const BYTE*)colours + (size_t)i * cs);
        if (transforms) s.transform = *(const D2D1_MATRIX_3X2_F*)((const BYTE*)transforms + (size_t)i * ts);
        sprites.push_back(s);
    }
    return S_OK;
}

// ---- DirectWrite ---------------------------------------------------------------------------------------------------
HRESULT DWriteCreateFactory(DWRITE_FACTORY_TYPE, int, IUnknown** out)
{
    *out = new IDWriteFactory;
    return S_OK;
}
HRESULT IDWriteInMemoryFontFileLoader::CreateInMemoryFontFileReference(IDWriteFactory*, const void* data, UINT32 size, IUnknown*, IDWriteFontFile** file)
{
    auto* f = new IDWriteFontFile;
    f->bytes.assign((const BYTE*)data, (const BYTE*)data + size);
    *file = f;
    return S_OK;
}
HRESULT IDWriteFontSetBuilder1::AddFontFile(IDWriteFontFile* f)
{
    files.push_back(f);
    return S_OK;
}
HRESULT IDWriteFontSetBuilder1::CreateFontSet(IDWriteFontSet** set)
{
    auto* s = new IDWriteFontSet;
    s->files = files;
    *set = s;
    return S_OK;
}
HRESULT IDWriteFactory::CreateFontSetBuilder(IDWriteFontSetBuilder1** out)
{
    *out = new IDWriteFontSetBuilder1;
    return S_OK;
}
HRESULT IDWriteFactory::CreateInMemoryFontFileLoader(IDWriteInMemoryFontFileLoader** out)
{
    *out = new IDWriteInMemoryFontFileLoader;
    return S_OK;
}
HRESULT IDWriteFactory::CreateFontCollectionFromFontSet(IDWriteFontSet* set, IDWriteFontCollection1** out)
{
    auto* c = new IDWriteFontCollection;
    for (auto& f : set->files) {
        CFDataRef data = CFDataCreate(nullptr, f->bytes.data(), (CFIndex)f->bytes.size());
        if (CFArrayRef ds = CTFontManagerCreateFontDescriptorsFromData(data)) {
            for (CFIndex i = 0; i < CFArrayGetCount(ds); ++i) {
                auto d = (CTFontDescriptorRef)CFArrayGetValueAtIndex(ds, i);
                CFRetain(d);
                auto fam = (CFStringRef)CTFontDescriptorCopyAttribute(d, kCTFontFamilyNameAttribute);
                c->faces.push_back((void*)d);
                c->families.push_back(d2dshim::wide(fam));
                if (fam) CFRelease(fam);
            }
            CFRelease(ds);
        }
        CFRelease(data);
    }
    *out = c;
    return S_OK;
}
IDWriteFontCollection::~IDWriteFontCollection()
{
    for (void* d : faces) CFRelease((CFTypeRef)d);
}
HRESULT IDWriteFontCollection::FindFamilyName(const wchar_t* name, UINT32* index, WINBOOL* exists)
{
    *exists = FALSE;
    if (system) {   // (installed: CoreText finds the family by that name)
        CFStringRef n = cfString(name ? std::wstring_view(name) : std::wstring_view());
        if (CTFontRef f = CTFontCreateWithName(n, 12, nullptr)) {
            if (auto fam = (CFStringRef)CTFontCopyFamilyName(f)) {
                *exists = sameName(d2dshim::wide(fam), name) ? TRUE : FALSE;
                CFRelease(fam);
            }
            CFRelease(f);
        }
        CFRelease(n);
        *index = 0;
        return S_OK;
    }
    for (size_t i = 0; i < families.size(); ++i)
        if (sameName(families[i], name)) {
            *index = (UINT32)i;
            *exists = TRUE;
            break;
        }
    return S_OK;
}
IDWriteTextFormat::~IDWriteTextFormat()
{
    if (font) CFRelease((CFTypeRef)font);
}
HRESULT IDWriteFactory::CreateTextFormat(const wchar_t* family, IDWriteFontCollection* from, DWRITE_FONT_WEIGHT w, DWRITE_FONT_STYLE, DWRITE_FONT_STRETCH, float size, const wchar_t*,
                                         IDWriteTextFormat** out)
{
    auto* f = new IDWriteTextFormat;
    f->family = family ? family : L"";
    f->size = size;
    f->weight = w;
    f->font = (void*)fontFor(f->family, from, (int)w, size);
    if (!f->font) {
        f->Release();
        return E_FAIL;
    }
    *out = f;
    return S_OK;
}
HRESULT IDWriteFactory::CreateTextLayout(const wchar_t* s, UINT32 n, IDWriteTextFormat* f, float maxW, float maxH, IDWriteTextLayout** out)
{
    if (!f) return E_INVALIDARG;
    auto* l = new IDWriteTextLayout;
    l->family = f->family;
    l->size = f->size;
    l->weight = f->weight;
    l->wrapping = f->wrapping;
    l->paragraph = f->paragraph;
    l->alignment = f->alignment;
    l->trimming = f->trimming;
    l->ellipsis = f->ellipsis;
    l->font = f->font;
    if (l->font) CFRetain((CFTypeRef)l->font);
    l->text.assign(s, n);
    l->maxW = maxW;
    l->maxH = maxH;
    *out = l;
    return S_OK;
}
HRESULT IDWriteFactory::CreateEllipsisTrimmingSign(IDWriteTextFormat*, IDWriteInlineObject** out)
{
    *out = new IDWriteInlineObject;
    return S_OK;
}
IDWriteTextLayout::~IDWriteTextLayout()
{
    forgetPatches(this);
    delete (Lines*)lines;
}
bool IDWriteTextLayout::faceMetrics(float* ascent, float* descent)
{
    layout();
    auto* L = (d2dshim::Lines*)lines;
    if (!L || !(L->ascent + L->descent > 0)) return false;
    *ascent = L->ascent;
    *descent = L->descent;
    return true;
}
void IDWriteTextLayout::layout()
{
    if (laidOut) return;
    laidOut = true;
    auto* L = new Lines;
    lines = L;
    auto* font = (CTFontRef)this->font;
    if (!font) return;
    L->ascent = (float)CTFontGetAscent(font);
    L->descent = (float)CTFontGetDescent(font);
    L->leading = (float)CTFontGetLeading(font);
    auto make = [&](std::wstring_view s) -> CFAttributedStringRef {
        CFStringRef str = cfString(s);
        CFStringRef keys[] = { kCTFontAttributeName, kCTForegroundColorFromContextAttributeName };
        CFTypeRef vals[] = { font, kCFBooleanTrue };
        CFDictionaryRef attrs = CFDictionaryCreate(nullptr, (const void**)keys, (const void**)vals, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFAttributedStringRef a = CFAttributedStringCreate(nullptr, str, attrs);
        CFRelease(attrs);
        CFRelease(str);
        return a;
    };
    std::vector<std::wstring_view> paras;
    {
        size_t at = 0;
        for (;;) {
            const size_t nl = text.find(L'\n', at);
            paras.push_back(std::wstring_view(text).substr(at, nl == std::wstring::npos ? std::wstring::npos : nl - at));
            if (nl == std::wstring::npos) break;
            at = nl + 1;
        }
    }
    for (auto para : paras) {
        CFAttributedStringRef a = make(para);
        if (wrapping == DWRITE_WORD_WRAPPING_WRAP && maxW > 0) {
            CTTypesetterRef ts = CTTypesetterCreateWithAttributedString(a);
            const CFIndex n = CFAttributedStringGetLength(a);
            CFIndex at = 0;
            if (!n) L->lines.push_back(lineOf(CTTypesetterCreateLine(ts, CFRangeMake(0, 0))));
            while (at < n) {
                CFIndex k = CTTypesetterSuggestLineBreak(ts, at, maxW);
                if (k <= 0) k = 1;
                L->lines.push_back(lineOf(CTTypesetterCreateLine(ts, CFRangeMake(at, k))));
                at += k;
            }
            CFRelease(ts);
        } else {
            Line ln = lineOf(CTLineCreateWithAttributedString(a));
            if (ellipsis && trimming.granularity != DWRITE_TRIMMING_GRANULARITY_NONE && ln.width > maxW + .01f) {   // trimmed to the box, with "…"
                CFAttributedStringRef e = make(L"\u2026");
                CTLineRef dots = CTLineCreateWithAttributedString(e);
                if (CTLineRef t = CTLineCreateTruncatedLine(ln.line, maxW, kCTLineTruncationEnd, dots)) {
                    CFRelease(ln.line);
                    ln = lineOf(t);
                }
                CFRelease(dots);
                CFRelease(e);
            }
            L->lines.push_back(ln);
        }
        CFRelease(a);
    }
    const float lh = L->ascent + L->descent + L->leading;
    metrics = {};
    metrics.layoutWidth = maxW;
    metrics.layoutHeight = maxH;
    metrics.lineCount = (UINT32)L->lines.size();
    for (auto& ln : L->lines) {
        metrics.width = std::max(metrics.width, ln.width);
        metrics.widthIncludingTrailingWhitespace = std::max(metrics.widthIncludingTrailingWhitespace, ln.widthWithSpace);
    }
    metrics.height = lh * (float)L->lines.size();
    // (where the text sits in its box, as DirectWrite says it: the paragraph's alignment its top, the text's its left)
    if (maxH > 0 && maxH < 1e5f) metrics.top = paragraph == DWRITE_PARAGRAPH_ALIGNMENT_CENTER ? (maxH - metrics.height) / 2 : paragraph == DWRITE_PARAGRAPH_ALIGNMENT_FAR ? maxH - metrics.height : 0;
    if (maxW > 0 && maxW < 1e5f) metrics.left = alignment == DWRITE_TEXT_ALIGNMENT_CENTER ? (maxW - metrics.width) / 2 : alignment == DWRITE_TEXT_ALIGNMENT_TRAILING ? maxW - metrics.width : 0;
}
HRESULT IDWriteTextLayout::GetMetrics(DWRITE_TEXT_METRICS* m)
{
    layout();
    *m = metrics;
    return S_OK;
}
HRESULT IDWriteTextLayout::GetLineMetrics(DWRITE_LINE_METRICS* m, UINT32 max, UINT32* count)
{
    layout();
    auto* L = (Lines*)lines;
    if (!L) {
        if (count) *count = 0;
        return S_OK;
    }
    const float lh = L->ascent + L->descent + L->leading;
    if (count) *count = (UINT32)L->lines.size();
    for (UINT32 i = 0; i < max && i < L->lines.size(); ++i) {
        const CFRange r = CTLineGetStringRange(L->lines[i].line);
        m[i] = {};
        m[i].length = (UINT32)r.length;
        m[i].height = lh;
        m[i].baseline = L->leading / 2 + L->ascent;   // (as drawLines places it)
    }
    return max < L->lines.size() ? E_NOT_SUFFICIENT_BUFFER : S_OK;
}
HRESULT IDWriteTextLayout::GetOverhangMetrics(DWRITE_OVERHANG_METRICS* m)
{
    layout();
    *m = {};
    auto* L = (Lines*)lines;
    if (!L || L->lines.empty()) return S_OK;
    // the ink (the glyphs' outlines) past the layout box, each side: as far as it reaches beyond, negative within
    const float lh = L->ascent + L->descent + L->leading, total = lh * (float)L->lines.size();
    float y = paragraph == DWRITE_PARAGRAPH_ALIGNMENT_CENTER ? (maxH - total) / 2 : paragraph == DWRITE_PARAGRAPH_ALIGNMENT_FAR ? maxH - total : 0;
    float l = 1e30f, t = 1e30f, r = -1e30f, b = -1e30f;
    for (auto& ln : L->lines) {
        const float x = alignment == DWRITE_TEXT_ALIGNMENT_CENTER ? (maxW - ln.width) / 2 : alignment == DWRITE_TEXT_ALIGNMENT_TRAILING ? maxW - ln.width : 0;
        const CGRect ink = CTLineGetBoundsWithOptions(ln.line, kCTLineBoundsUseGlyphPathBounds);
        const float base = y + L->leading / 2 + L->ascent;
        if (!CGRectIsEmpty(ink)) {
            l = std::min(l, x + (float)ink.origin.x);
            r = std::max(r, x + (float)CGRectGetMaxX(ink));
            t = std::min(t, base - (float)CGRectGetMaxY(ink));
            b = std::max(b, base - (float)ink.origin.y);
        }
        y += lh;
    }
    if (l > r) return S_OK;   // (no ink: blanks)
    m->left = -l;
    m->right = r - maxW;
    m->top = -t;
    m->bottom = b - maxH;
    return S_OK;
}
HRESULT IDWriteTextLayout::GetClusterMetrics(DWRITE_CLUSTER_METRICS*, UINT32, UINT32* count)
{
    if (count) *count = 0;
    return E_NOTIMPL;   // (Canvas::caretStops falls back to the glyphs' advances)
}
HRESULT IDWriteTextLayout::SetMaxWidth(float w)
{
    if (w == maxW) return S_OK;
    maxW = w;
    delete (Lines*)lines;
    lines = nullptr;
    laidOut = false;   // (laid out again at the new width, when next asked)
    return S_OK;
}
HRESULT IDWriteFactory::GetSystemFontCollection(IDWriteFontCollection** out, WINBOOL)
{
    static IDWriteFontCollection* sys = [] {
        auto* c = new IDWriteFontCollection;
        c->system = true;
        return c;
    }();
    sys->AddRef();
    *out = sys;
    return S_OK;
}
HRESULT IDWriteFactory::CreateFontFileReference(const wchar_t* path, const void*, IDWriteFontFile** out)
{
    std::FILE* f = std::fopen(utf8(path).c_str(), "rb");
    if (!f) return E_FAIL;
    auto* file = new IDWriteFontFile;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    file->bytes.resize(n > 0 ? (size_t)n : 0);
    const size_t got = n > 0 ? std::fread(file->bytes.data(), 1, (size_t)n, f) : 0;
    std::fclose(f);
    if (got != file->bytes.size()) {
        file->Release();
        return E_FAIL;
    }
    *out = file;
    return S_OK;
}

// ---- DXGI / D3D ----------------------------------------------------------------------------------------------------
HRESULT D3D11CreateDevice(void*, D3D_DRIVER_TYPE, void*, UINT, const void*, UINT, UINT, ID3D11Device** out, void*, void*)
{
    *out = new ID3D11Device;
    return S_OK;
}
HRESULT ID3D11Device::GetAdapter(IDXGIAdapter** out)
{
    *out = new IDXGIAdapter;
    return S_OK;
}
HRESULT IDXGIAdapter::GetParent(IDXGIFactory2** out)
{
    *out = new IDXGIFactory2;
    return S_OK;
}
static ComPtr<ID2D1Bitmap1> pixelsOf(UINT w, UINT h, D2D1_ALPHA_MODE a)
{
    ComPtr<ID2D1Bitmap1> b;
    b.Attach(new ID2D1Bitmap1);
    b->w = w;
    b->h = h;
    b->alpha = a;
    b->px.assign((size_t)w * h, 0);
    return b;
}
HRESULT IDXGIFactory2::CreateSwapChainForHwnd(IUnknown*, HWND w, const DXGI_SWAP_CHAIN_DESC1* desc, const void*, void*, IDXGISwapChain1** out)
{
    if (!w) return E_INVALIDARG;
    auto* s = new IDXGISwapChain1;
    s->window = w;
    s->buffer.Attach(new IDXGISurface);
    s->buffer->pixels = pixelsOf(std::max(1u, desc->Width), std::max(1u, desc->Height), D2D1_ALPHA_MODE_IGNORE);
    s->gpu = gpu::create(w->metalLayer(), s->buffer->pixels->w, s->buffer->pixels->h);   // (the window's frames on the graphics card, when it has a Metal layer)
    s->buffer->pixels->gpu = s->gpu;
    if (std::getenv("OOIDGET_UI_GPU_LOG")) std::fprintf(stderr, "ooidget-ui: swap chain %ux%u on the %s\n", s->buffer->pixels->w, s->buffer->pixels->h, s->gpu ? "GPU" : "CPU");
    *out = s;
    return S_OK;
}
IDXGISwapChain1::~IDXGISwapChain1()
{
    if (buffer && buffer->pixels) buffer->pixels->gpu = nullptr;
    gpu::destroy((gpu::Target*)gpu);
}
HRESULT IDXGISwapChain1::GetBuffer(UINT, IDXGISurface** out)
{
    *out = buffer.Get();
    buffer->AddRef();
    return S_OK;
}
HRESULT IDXGISwapChain1::ResizeBuffers(UINT, UINT w, UINT h, DXGI_FORMAT, UINT)
{
    if (!w || !h) return E_INVALIDARG;
    buffer.Attach(new IDXGISurface);
    buffer->pixels = pixelsOf(w, h, D2D1_ALPHA_MODE_IGNORE);
    if (gpu) {
        gpu::resize((gpu::Target*)gpu, w, h);
        buffer->pixels->gpu = gpu;
    }
    return S_OK;
}
HRESULT IDXGISwapChain1::Present(UINT, UINT)
{
    if (!window || !buffer || !buffer->pixels) return E_FAIL;
    if (gpu) {
        if (window->shown()) gpu::present((gpu::Target*)gpu);
        return S_OK;
    }
    auto& b = *buffer->pixels.Get();
    window->present(b.px.data(), b.w, b.h, (size_t)b.w * 4);
    return S_OK;
}

// ---- WIC -----------------------------------------------------------------------------------------------------------
IWICBitmapSource::~IWICBitmapSource()
{
    if (image) CGImageRelease((CGImageRef)image);
}
HRESULT IWICBitmapSource::GetSize(UINT* ow, UINT* oh) const
{
    *ow = w;
    *oh = h;
    return S_OK;
}
IWICBitmapDecoder::~IWICBitmapDecoder()
{
    if (source) CFRelease((CFTypeRef)source);
}
HRESULT IWICImagingFactory::CreateStream(IWICStream** out)
{
    *out = new IWICStream;
    return S_OK;
}
HRESULT IWICImagingFactory::CreateDecoderFromStream(IWICStream* s, const void*, WICDecodeOptions, IWICBitmapDecoder** out)
{
    CFDataRef data = CFDataCreate(nullptr, s->bytes.data(), (CFIndex)s->bytes.size());
    CGImageSourceRef src = CGImageSourceCreateWithData(data, nullptr);
    CFRelease(data);
    if (!src || CGImageSourceGetCount(src) < 1) {
        if (src) CFRelease(src);
        return E_FAIL;
    }
    auto* d = new IWICBitmapDecoder;
    d->source = (void*)src;
    *out = d;
    return S_OK;
}
HRESULT IWICBitmapDecoder::GetFrame(UINT i, IWICBitmapFrameDecode** out)
{
    CGImageRef img = CGImageSourceCreateImageAtIndex((CGImageSourceRef)source, i, nullptr);
    if (!img) return E_FAIL;
    auto* f = new IWICBitmapFrameDecode;
    f->image = (void*)img;
    f->w = (UINT)CGImageGetWidth(img);
    f->h = (UINT)CGImageGetHeight(img);
    *out = f;
    return S_OK;
}
HRESULT IWICImagingFactory::CreateFormatConverter(IWICFormatConverter** out)
{
    *out = new IWICFormatConverter;
    return S_OK;
}
HRESULT IWICImagingFactory::CreateBitmapScaler(IWICBitmapScaler** out)
{
    *out = new IWICBitmapScaler;
    return S_OK;
}
HRESULT IWICBitmapScaler::Initialize(IWICBitmapSource* from, UINT nw, UINT nh, WICBitmapInterpolationMode)
{
    if (!from || !from->image || !nw || !nh) return E_FAIL;
    image = (void*)CGImageRetain((CGImageRef)from->image);
    w = nw;
    h = nh;
    return S_OK;
}

// ---- the factory and device ----------------------------------------------------------------------------------------
HRESULT D2D1CreateFactory(D2D1_FACTORY_TYPE, ID2D1Factory1** out)
{
    *out = new ID2D1Factory1;
    return S_OK;
}
HRESULT ID2D1Factory1::CreatePathGeometry(ID2D1PathGeometry** out)
{
    *out = new ID2D1PathGeometry;
    return S_OK;
}
HRESULT ID2D1Factory1::CreateEllipseGeometry(const D2D1_ELLIPSE& e, ID2D1EllipseGeometry** out)
{
    auto* g = new ID2D1EllipseGeometry;
    g->fill = D2D1_FILL_MODE_WINDING;
    auto* p = CGPathCreateMutable();
    CGPathAddEllipseInRect(p, nullptr, CGRectMake(e.point.x - e.radiusX, e.point.y - e.radiusY, 2 * e.radiusX, 2 * e.radiusY));
    g->path = p;
    g->filledPath = CGPathCreateMutableCopy(p);
    *out = g;
    return S_OK;
}
static CGPathRef roundedPath(const D2D1_ROUNDED_RECT& r)
{
    const CGRect b = rect(r.rect);
    if (b.size.width <= 0 || b.size.height <= 0) return CGPathCreateWithRect(CGRectStandardize(b), nullptr);
    const CGFloat rx = std::clamp((CGFloat)r.radiusX, (CGFloat)0, b.size.width / 2), ry = std::clamp((CGFloat)r.radiusY, (CGFloat)0, b.size.height / 2);
    if (rx <= 0 || ry <= 0) return CGPathCreateWithRect(b, nullptr);
    return CGPathCreateWithRoundedRect(b, rx, ry, nullptr);
}
HRESULT ID2D1Factory1::CreateRoundedRectangleGeometry(const D2D1_ROUNDED_RECT& r, ID2D1RoundedRectangleGeometry** out)
{
    auto* g = new ID2D1RoundedRectangleGeometry;
    g->shape = r;
    g->fill = D2D1_FILL_MODE_WINDING;
    g->path = const_cast<CGPath*>(roundedPath(r));
    g->filledPath = (void*)CGPathCreateMutableCopy((CGPathRef)g->path);
    *out = g;
    return S_OK;
}
HRESULT ID2D1Factory1::CreateStrokeStyle(const D2D1_STROKE_STYLE_PROPERTIES& p, const float* dashes, UINT32 n, ID2D1StrokeStyle** out)
{
    auto* s = new ID2D1StrokeStyle;
    s->props = p;
    if (dashes && n) s->dashes.assign(dashes, dashes + n);
    *out = s;
    return S_OK;
}
HRESULT ID2D1Factory1::CreateDevice(ID3D11Device*, ID2D1Device** out)
{
    *out = new ID2D1Device;
    return S_OK;
}
HRESULT ID2D1Device::CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS, ID2D1DeviceContext** out)
{
    *out = new ID2D1DeviceContext;
    (*out)->device = this;
    return S_OK;
}

// ---- the drawing context -------------------------------------------------------------------------------------------
ID2D1DeviceContext::ID2D1DeviceContext() : impl(new Context) {}
ID2D1DeviceContext::~ID2D1DeviceContext()
{
    for (auto& s : impl->surfaces) {
        settle(s);
        release(s.clips);
        release(s.under);
    }
    delete impl;
}
void ID2D1DeviceContext::SetTarget(ID2D1Image* t)
{
    for (auto& s : impl->surfaces) {
        settle(s);
        release(s.clips);
        release(s.under);
    }
    impl->surfaces.clear();
    impl->pushes.clear();
    target = t;
    if (auto* b = dynamic_cast<ID2D1Bitmap1*>(t)) {
        Surface s;
        s.bmp = b;
        impl->surfaces.push_back(std::move(s));
    }
}
void ID2D1DeviceContext::GetTarget(ID2D1Image** t) const
{
    *t = target.Get();
    if (*t) (*t)->AddRef();
}
void ID2D1DeviceContext::BeginDraw()
{
    if (auto* b = dynamic_cast<ID2D1Bitmap1*>(target.Get())) {
        SetTarget(b);
        if (b->gpu) gpu::beginFrame((gpu::Target*)b->gpu);
    }
}
HRESULT ID2D1DeviceContext::EndDraw(void*, void*)
{
    while (!impl->pushes.empty()) {
        if (impl->pushes.back().kind == Push::Layer) PopLayer();
        else PopAxisAlignedClip();
    }
    for (auto& s : impl->surfaces) settle(s);
    if (auto* b = dynamic_cast<ID2D1Bitmap1*>(target.Get()); b && b->gpu) {
        gpu::endFrame((gpu::Target*)b->gpu);
        if (++gPatchFrame % 60 == 0)
            for (auto it = gPatches.begin(); it != gPatches.end();) it = gPatchFrame - it->second.used > 120 ? gPatches.erase(it) : std::next(it);   // (unused for 2 s: gone)
    }
    return target ? S_OK : E_FAIL;
}

HRESULT ID2D1DeviceContext::CreateBitmap(D2D1_SIZE_U size, const void* data, UINT32 pitch, const D2D1_BITMAP_PROPERTIES1& props, ID2D1Bitmap1** out)
{
    if (!size.width || !size.height) return E_INVALIDARG;
    auto b = pixelsOf(size.width, size.height, props.pixelFormat.alphaMode == D2D1_ALPHA_MODE_UNKNOWN ? D2D1_ALPHA_MODE_PREMULTIPLIED : props.pixelFormat.alphaMode);
    b->dpiX = props.dpiX > 0 ? props.dpiX : 96;
    b->dpiY = props.dpiY > 0 ? props.dpiY : 96;
    b->options = props.bitmapOptions;
    if (data)
        for (UINT32 y = 0; y < size.height; ++y) std::memcpy(&b->px[(size_t)y * size.width], (const BYTE*)data + (size_t)y * pitch, (size_t)size.width * 4);
    // A target (a canvas's sprite) for a device whose window draws on the graphics card: drawn there too (its own texture)
    if ((props.bitmapOptions & D2D1_BITMAP_OPTIONS_TARGET) && !data && device && device->gpu && gpu::alive((gpu::Target*)device->gpu))
        b->gpu = gpu::createSub((gpu::Target*)device->gpu, size.width, size.height);
    *out = b.Detach();
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateBitmapFromDxgiSurface(IDXGISurface* s, const D2D1_BITMAP_PROPERTIES1* props, ID2D1Bitmap1** out)
{
    if (!s || !s->pixels) return E_INVALIDARG;
    if (props) {
        s->pixels->dpiX = props->dpiX;
        s->pixels->dpiY = props->dpiY;
        s->pixels->options = props->bitmapOptions;
    }
    if (s->pixels->gpu && device) device->gpu = s->pixels->gpu;   // (the window this device draws: its contexts' bitmap targets drawn there too)
    *out = s->pixels.Get();
    (*out)->AddRef();
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateBitmapFromWicBitmap(IWICBitmapSource* s, const D2D1_BITMAP_PROPERTIES1*, ID2D1Bitmap1** out)
{
    if (!s || !s->image || !s->w || !s->h) return E_FAIL;
    auto b = pixelsOf(s->w, s->h, D2D1_ALPHA_MODE_PREMULTIPLIED);
    CGContextRef c = CGBitmapContextCreate(b->px.data(), b->w, b->h, 8, (size_t)b->w * 4, srgb(), kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    if (!c) return E_FAIL;
    CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
    CGContextDrawImage(c, CGRectMake(0, 0, b->w, b->h), (CGImageRef)s->image);   // (the bitmap's rows top first, as the image's)
    CGContextRelease(c);
    *out = b.Detach();
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateSolidColorBrush(const D2D1_COLOR_F& c, ID2D1SolidColorBrush** out)
{
    auto* b = new ID2D1SolidColorBrush;
    b->colour = c;
    *out = b;
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateGradientStopCollection(const D2D1_GRADIENT_STOP* stops, UINT32 n, ID2D1GradientStopCollection** out)
{
    if (!n) return E_INVALIDARG;
    auto* s = new ID2D1GradientStopCollection;
    s->stops.assign(stops, stops + n);
    std::stable_sort(s->stops.begin(), s->stops.end(), [](auto& a, auto& b) { return a.position < b.position; });
    *out = s;
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateLinearGradientBrush(const D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES& p, ID2D1GradientStopCollection* stops, ID2D1LinearGradientBrush** out)
{
    auto* b = new ID2D1LinearGradientBrush;
    b->from = p.startPoint;
    b->to = p.endPoint;
    b->stops = stops;
    *out = b;
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateRadialGradientBrush(const D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES& p, ID2D1GradientStopCollection* stops, ID2D1RadialGradientBrush** out)
{
    auto* b = new ID2D1RadialGradientBrush;
    b->props = p;
    b->stops = stops;
    *out = b;
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateBitmapBrush(ID2D1Bitmap1* bmp, const D2D1_BITMAP_BRUSH_PROPERTIES1& p, const D2D1_BRUSH_PROPERTIES& bp, ID2D1BitmapBrush1** out)
{
    if (!bmp) return E_INVALIDARG;
    auto* b = new ID2D1BitmapBrush1;
    b->bitmap = bmp;
    b->props = p;
    b->opacity = bp.opacity;
    b->transform = bp.transform;
    *out = b;
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateCommandList(ID2D1CommandList** out)
{
    *out = new ID2D1CommandList;
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateEffect(D2D1_EFFECT_ID id, ID2D1Effect** out)
{
    auto* e = new ID2D1Effect;
    e->kind = id;
    *out = e;
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateSvgDocument(IStream* s, D2D1_SIZE_F viewport, ID2D1SvgDocument** out)
{
    if (!s) return E_INVALIDARG;
    auto* d = new ID2D1SvgDocument;
    d->text.assign(s->bytes.begin(), s->bytes.end());
    d->viewport = viewport;
    if (!parsedOf(*d)) {
        d->Release();
        return E_FAIL;
    }
    *out = d;
    return S_OK;
}
HRESULT ID2D1DeviceContext::CreateSpriteBatch(ID2D1SpriteBatch** out)
{
    *out = new ID2D1SpriteBatch;
    return S_OK;
}

// drawing ------------------------------------------------------------------------------------------------------------
// the simple shapes straight to the graphics card (no CGPath made, none walked): solid strokes without dashes
static bool gpuShape(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, const gpu::Shape& sh, const Paint& p, bool fill, float width = 0, ID2D1StrokeStyle* style = nullptr)
{
    gpu::Target* g = gpuOf(dc);
    if (!g) return false;
    if (fill) {
        gpu::fill(g, sh, brushOf(p), gpuXf(dc, world), dc.aa != D2D1_ANTIALIAS_MODE_ALIASED, blendOf(dc));
        return true;
    }
    CGLineCap cap = kCGLineCapButt;
    CGLineJoin join = kCGLineJoinMiter;
    float miter = 10;
    if (style) {
        if (style->props.dashStyle != D2D1_DASH_STYLE_SOLID) return false;
        cap = style->props.startCap == D2D1_CAP_STYLE_ROUND ? kCGLineCapRound : style->props.startCap == D2D1_CAP_STYLE_SQUARE ? kCGLineCapSquare : kCGLineCapButt;
        join = style->props.lineJoin == D2D1_LINE_JOIN_ROUND ? kCGLineJoinRound : style->props.lineJoin == D2D1_LINE_JOIN_BEVEL ? kCGLineJoinBevel : kCGLineJoinMiter;
        miter = style->props.miterLimit;
    }
    gpu::stroke(g, sh, width, cap, join, miter, brushOf(p), gpuXf(dc, world), dc.aa != D2D1_ANTIALIAS_MODE_ALIASED, blendOf(dc));
    return true;
}
static gpu::Shape shapeOf(const D2D1_RECT_F& r)
{
    const CGRect b = CGRectStandardize(rect(r));
    return { gpu::Shape::Rect, (float)b.origin.x, (float)b.origin.y, (float)b.size.width, (float)b.size.height };
}
static bool shapeOf(const D2D1_ROUNDED_RECT& r, gpu::Shape& out)   // (corners circles only: NanoVG's rounded rectangle)
{
    const CGRect b = CGRectStandardize(rect(r.rect));
    const float rx = std::clamp(r.radiusX, 0.f, (float)b.size.width / 2), ry = std::clamp(r.radiusY, 0.f, (float)b.size.height / 2);
    if (std::fabs(rx - ry) > 1e-4f) return false;
    out = { rx > 0 ? gpu::Shape::RoundedRect : gpu::Shape::Rect, (float)b.origin.x, (float)b.origin.y, (float)b.size.width, (float)b.size.height, rx };
    return true;
}
static gpu::Shape shapeOf(const D2D1_ELLIPSE& e) { return { gpu::Shape::Ellipse, e.point.x - e.radiusX, e.point.y - e.radiusY, 2 * e.radiusX, 2 * e.radiusY }; }
static CGPathRef rectPath(const D2D1_RECT_F& r) { return CGPathCreateWithRect(CGRectStandardize(rect(r)), nullptr); }
void ID2D1DeviceContext::Clear(const D2D1_COLOR_F& col)
{
    submit(*this, [col](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world) {
        if (gpu::Target* g = gpuOf(dc)) {
            gpu::clear(g, col);
            return;
        }
        Drawing d(dc, world, false);
        if (!d) return;   // (all of the surface, within the clips; no transform)
        CGContextSetBlendMode(d.c, kCGBlendModeCopy);
        CGContextSetRGBFillColor(d.c, col.r, col.g, col.b, col.a);
        CGContextFillRect(d.c, CGRectMake(0, 0, d.s->bmp->w, d.s->bmp->h));
    });
}
void ID2D1DeviceContext::FillRectangle(const D2D1_RECT_F& r, ID2D1Brush* b)
{
    submit(*this, [r, p = paintOf(b)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        if (gpuShape(dc, w, shapeOf(r), p, true)) return;
        CGPathRef path = rectPath(r);
        fillPath(dc, w, path, false, p);
        CGPathRelease(path);
    });
}
void ID2D1DeviceContext::DrawRectangle(const D2D1_RECT_F& r, ID2D1Brush* b, float width, ID2D1StrokeStyle* s)
{
    submit(*this, [r, p = paintOf(b), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        if (gpuShape(dc, w, shapeOf(r), p, false, width, st.Get())) return;
        CGPathRef path = rectPath(r);
        strokePath(dc, w, path, width, st.Get(), p);
        CGPathRelease(path);
    });
}
void ID2D1DeviceContext::FillRoundedRectangle(const D2D1_ROUNDED_RECT& r, ID2D1Brush* b)
{
    submit(*this, [r, p = paintOf(b)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        gpu::Shape sh;
        if (shapeOf(r, sh) && gpuShape(dc, w, sh, p, true)) return;
        CGPathRef path = roundedPath(r);
        fillPath(dc, w, path, false, p);
        CGPathRelease(path);
    });
}
void ID2D1DeviceContext::DrawRoundedRectangle(const D2D1_ROUNDED_RECT& r, ID2D1Brush* b, float width, ID2D1StrokeStyle* s)
{
    submit(*this, [r, p = paintOf(b), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        gpu::Shape sh;
        if (shapeOf(r, sh) && gpuShape(dc, w, sh, p, false, width, st.Get())) return;
        CGPathRef path = roundedPath(r);
        strokePath(dc, w, path, width, st.Get(), p);
        CGPathRelease(path);
    });
}
static CGPathRef ellipsePath(const D2D1_ELLIPSE& e) { return CGPathCreateWithEllipseInRect(CGRectMake(e.point.x - e.radiusX, e.point.y - e.radiusY, 2 * e.radiusX, 2 * e.radiusY), nullptr); }
void ID2D1DeviceContext::FillEllipse(const D2D1_ELLIPSE& e, ID2D1Brush* b)
{
    submit(*this, [e, p = paintOf(b)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        if (gpuShape(dc, w, shapeOf(e), p, true)) return;
        CGPathRef path = ellipsePath(e);
        fillPath(dc, w, path, false, p);
        CGPathRelease(path);
    });
}
void ID2D1DeviceContext::DrawEllipse(const D2D1_ELLIPSE& e, ID2D1Brush* b, float width, ID2D1StrokeStyle* s)
{
    submit(*this, [e, p = paintOf(b), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        if (gpuShape(dc, w, shapeOf(e), p, false, width, st.Get())) return;
        CGPathRef path = ellipsePath(e);
        strokePath(dc, w, path, width, st.Get(), p);
        CGPathRelease(path);
    });
}
void ID2D1DeviceContext::DrawLine(D2D1_POINT_2F a, D2D1_POINT_2F b, ID2D1Brush* br, float width, ID2D1StrokeStyle* s)
{
    submit(*this, [a, b, p = paintOf(br), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        if (gpuShape(dc, w, { gpu::Shape::Line, a.x, a.y, b.x, b.y }, p, false, width, st.Get())) return;
        CGMutablePathRef path = CGPathCreateMutable();
        CGPathMoveToPoint(path, nullptr, a.x, a.y);
        CGPathAddLineToPoint(path, nullptr, b.x, b.y);
        strokePath(dc, w, path, width, st.Get(), p);
        CGPathRelease(path);
    });
}
void ID2D1DeviceContext::FillGeometry(ID2D1Geometry* g, ID2D1Brush* b, ID2D1Brush*)
{
    if (!g || !g->filledPath) return;
    submit(*this, [geo = ComPtr<ID2D1Geometry>(g), p = paintOf(b)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        fillPath(dc, w, (CGPathRef)geo->filledPath, geo->fill == D2D1_FILL_MODE_ALTERNATE, p);
    });
}
void ID2D1DeviceContext::DrawGeometry(ID2D1Geometry* g, ID2D1Brush* b, float width, ID2D1StrokeStyle* s)
{
    if (!g || !g->path) return;
    submit(*this, [geo = ComPtr<ID2D1Geometry>(g), p = paintOf(b), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        strokePath(dc, w, (CGPathRef)geo->path, width, st.Get(), p);
    });
}
void ID2D1DeviceContext::DrawBitmap(ID2D1Bitmap1* b, const D2D1_RECT_F* dest, float opacity, D2D1_INTERPOLATION_MODE m, const D2D1_RECT_F* src, const D2D1_MATRIX_3X2_F* perspective)
{
    if (!b) return;
    DrawBitmap(b, dest ? *dest : D2D1::RectF(0, 0, b->w * 96 / b->dpiX, b->h * 96 / b->dpiY), opacity, m, src, perspective);
}
void ID2D1DeviceContext::DrawBitmap(ID2D1Bitmap1* b, const D2D1_RECT_F& dest, float opacity, D2D1_INTERPOLATION_MODE m, const D2D1_RECT_F* src, const D2D1_MATRIX_3X2_F*)
{
    if (!b || !b->w || !b->h) return;
    const bool hasSrc = src != nullptr;
    const D2D1_RECT_F s = hasSrc ? *src : D2D1_RECT_F{};
    submit(*this, [bmp = ComPtr<ID2D1Bitmap1>(b), dest, opacity, m, hasSrc, s](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        if (gpu::Target* g = gpuOf(dc)) {
            const float kx = bmp->dpiX / 96, ky = bmp->dpiY / 96;
            const CGRect src = CGRectMake(s.left * kx, s.top * ky, (s.right - s.left) * kx, (s.bottom - s.top) * ky);
            gpu::image(g, bmp.Get(), CGRectStandardize(rect(dest)), hasSrc ? &src : nullptr, opacity, m == D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, gpuXf(dc, w), blendOf(dc));
            return;
        }
        Drawing d(dc, w);
        if (!d) return;
        CGImageRef img = (CGImageRef)bmp->cgImage();
        if (!img) return;
        CGImageRef part = nullptr;
        if (hasSrc) {   // (the source rect in the bitmap's DIPs: to its pixels)
            const float kx = bmp->dpiX / 96, ky = bmp->dpiY / 96;
            const CGRect pr = CGRectIntegral(CGRectMake(s.left * kx, s.top * ky, (s.right - s.left) * kx, (s.bottom - s.top) * ky));
            part = CGImageCreateWithImageInRect(img, pr);
            if (!part) return;
        }
        CGContextSetAlpha(d.c, std::clamp(opacity, 0.f, 1.f));
        CGContextSetInterpolationQuality(d.c, quality(m));
        drawImageAt(d.c, part ? part : img, CGRectStandardize(rect(dest)));
        if (part) CGImageRelease(part);
    });
}
// the blur and shadow effects: a Gaussian of their sigma (three box passes), in the input's pixels; transparent beyond it
static ComPtr<ID2D1Bitmap1> rendered(ID2D1Effect* e)
{
    auto* in = dynamic_cast<ID2D1Bitmap1*>(e->input.Get());
    if (!in || !in->w || !in->h) return nullptr;
    auto out = pixelsOf(in->w, in->h, D2D1_ALPHA_MODE_PREMULTIPLIED);
    out->dpiX = in->dpiX;
    out->dpiY = in->dpiY;
    std::vector<uint32_t> src = in->px;
    if (e->kind == CLSID_D2D1Shadow) {   // the shape's alpha, in the shadow's colour
        const float cr = e->colour.x, cg = e->colour.y, cb = e->colour.z, ca = e->colour.w;
        for (auto& p : src) {
            const float a = (p >> 24) / 255.f * ca;
            p = ((uint32_t)std::lround(a * 255) << 24) | ((uint32_t)std::lround(a * cr * 255) << 16) | ((uint32_t)std::lround(a * cg * 255) << 8) | (uint32_t)std::lround(a * cb * 255);
        }
    }
    const float sigma = e->sigma * in->dpiX / 96;   // (DIPs to its pixels)
    if (sigma <= .05f) {
        out->px = std::move(src);
        return out;
    }
    // the three box widths whose passes make this Gaussian (W. Jarosz / I. Kutskir)
    const float ideal = std::sqrt(12 * sigma * sigma / 3 + 1);
    int wl = (int)std::floor(ideal);
    if (wl % 2 == 0) --wl;
    const int wu = wl + 2;
    const float mIdeal = (12 * sigma * sigma - 3 * wl * wl - 12 * wl - 9) / (-4.f * wl - 4);
    const int mm = (int)std::lround(mIdeal);
    vImage_Buffer a{ src.data(), in->h, in->w, (size_t)in->w * 4 }, b{ out->px.data(), in->h, in->w, (size_t)in->w * 4 };
    const Pixel_8888 none = { 0, 0, 0, 0 };
    for (int i = 0; i < 3; ++i) {
        const uint32_t k = (uint32_t)std::max(1, i < mm ? wl : wu) | 1u;
        vImageBoxConvolve_ARGB8888(&a, &b, nullptr, 0, 0, k, k, none, kvImageBackgroundColorFill);
        std::swap(a, b);
    }
    if (a.data != out->px.data()) std::memcpy(out->px.data(), a.data, out->px.size() * 4);
    return out;
}
static void replay(ID2D1DeviceContext& dc, ID2D1CommandList* list, const D2D1_MATRIX_3X2_F& world)
{
    const auto aa = dc.aa;
    const auto blend = dc.blend;
    for (auto& op : list->ops) {
        dc.aa = op->aa;
        dc.blend = op->blend;
        op->run(dc, D2D1::operator*(op->transform, world));
    }
    dc.aa = aa;
    dc.blend = blend;
}
void ID2D1DeviceContext::DrawImage(ID2D1Image* i)
{
    if (auto* b = dynamic_cast<ID2D1Bitmap1*>(i)) {
        DrawBitmap(b, nullptr);
        return;
    }
    if (auto* e = dynamic_cast<ID2D1Effect*>(i)) {
        if (auto out = rendered(e)) DrawBitmap(out.Get(), nullptr, 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        return;
    }
    if (auto* l = dynamic_cast<ID2D1CommandList*>(i)) submit(*this, [list = ComPtr<ID2D1CommandList>(l)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) { replay(dc, list.Get(), w); });
}
static void drawLines(CGContextRef c, D2D1_POINT_2F at, IDWriteTextLayout* lay, Lines* L, const Paint& p, D2D1_DRAW_TEXT_OPTIONS o)
{
    CGContextSetShouldAntialias(c, true);   // (text has its own antialiasing: never the shapes' aliased mode)
    CGContextSetAllowsFontSmoothing(c, true);
    CGContextSetShouldSmoothFonts(c, true);
    CGContextSetShouldSubpixelPositionFonts(c, true);
    CGContextSetShouldSubpixelQuantizeFonts(c, false);
    if (o & D2D1_DRAW_TEXT_OPTIONS_CLIP) CGContextClipToRect(c, CGRectMake(at.x, at.y, lay->maxW, lay->maxH));
    const D2D1_COLOR_F col = p.kind == Paint::Solid ? p.colour : p.stops && !p.stops->stops.empty() ? p.stops->stops.front().color : D2D1_COLOR_F{ 0, 0, 0, 1 };
    CGContextSetRGBFillColor(c, col.r, col.g, col.b, col.a * std::clamp(p.opacity, 0.f, 1.f));
    CGContextSetTextMatrix(c, CGAffineTransformMakeScale(1, -1));
    const float lh = L->ascent + L->descent + L->leading, total = lh * (float)L->lines.size();
    float y = at.y + (lay->paragraph == DWRITE_PARAGRAPH_ALIGNMENT_CENTER ? (lay->maxH - total) / 2 : lay->paragraph == DWRITE_PARAGRAPH_ALIGNMENT_FAR ? lay->maxH - total : 0);
    for (auto& ln : L->lines) {
        const float x = at.x + (lay->alignment == DWRITE_TEXT_ALIGNMENT_CENTER ? (lay->maxW - ln.width) / 2 : lay->alignment == DWRITE_TEXT_ALIGNMENT_TRAILING ? lay->maxW - ln.width : 0);
        CGPoint base = CGContextConvertPointToDeviceSpace(
            c, CGPointMake(x, y + L->leading / 2 + L->ascent));   // (the baseline on a whole device pixel, as Chrome sets a line's: its glyphs placed in x to a fraction, in y not)
        base.y = std::round(base.y);
        base = CGContextConvertPointToUserSpace(c, base);
        CGContextSetTextPosition(c, x, base.y);
        CTLineDraw(ln.line, c);
        y += lh;
    }
}
void ID2D1DeviceContext::DrawTextLayout(D2D1_POINT_2F at, IDWriteTextLayout* l, ID2D1Brush* b, D2D1_DRAW_TEXT_OPTIONS o)
{
    if (!l) return;
    submit(*this, [at, lay = ComPtr<IDWriteTextLayout>(l), p = paintOf(b), o](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        lay->layout();
        auto* L = (Lines*)lay->lines;
        if (!L || L->lines.empty()) return;
        if (gpuOf(dc)) {   // (text: CoreText's, into a patch)
            const float wide = lay->maxW > 0 && lay->maxW < 1e5f ? lay->maxW : lay->metrics.widthIncludingTrailingWhitespace + 4,
                        high = lay->maxH > 0 && lay->maxH < 1e5f ? lay->maxH : lay->metrics.height + 4;
            const D2D1_COLOR_F col = p.colour;
            uint64_t extra = 0;
            std::memcpy(&extra, &col, 8);
            extra ^= ((uint64_t)std::lround(p.opacity * 255) << 48) ^ ((uint64_t)o << 60);
            extra ^= (uint64_t)std::lround(col.b * 1023) * 0x9E3779B97F4A7C15ull ^ (uint64_t)std::lround(col.a * 1023) * 0xC2B2AE3D27D4EB4Full;
            // (relative to the layout's own origin: the same layout at another place is the same patch)
            const D2D1_MATRIX_3X2_F at0 = D2D1::Matrix3x2F::Translation(at.x, at.y) * w;
            cpuPatch(dc, at0, CGRectMake(-2, -2, wide + 4, high + 4), [&](CGContextRef c) { drawLines(c, { 0, 0 }, lay.Get(), L, p, o); }, lay.Get(), extra);
            return;
        }
        Drawing d(dc, w);
        if (!d) return;
        drawLines(d.c, at, lay.Get(), L, p, o);
    });
}
bool ID2D1DeviceContext::KeepsTextPictures() { return !dynamic_cast<ID2D1CommandList*>(target.Get()) && gpuOf(*this) != nullptr; }
// DrawTextLayouts' stages. A layout's lines once laid out: none when it has none
static Lines* linesOf(IDWriteTextLayout* lay)
{
    if (!lay) return nullptr;
    lay->layout();
    auto* L = (Lines*)lay->lines;
    return L && !L->lines.empty() ? L : nullptr;
}
// where a group's layouts reach - each its maxW and maxH, else its text's own, with 2 DIPs round it: DrawTextLayout's
// patch's -; CGRectNull: none has lines
static CGRect groupBounds(const std::vector<ID2D1DeviceContext::TextItem>& items)
{
    CGRect out = CGRectNull;
    for (const auto& t : items) {
        if (!linesOf(t.layout)) continue;
        const IDWriteTextLayout& lay = *t.layout;
        const float wide = lay.maxW > 0 && lay.maxW < 1e5f ? lay.maxW : lay.metrics.widthIncludingTrailingWhitespace + 4, high = lay.maxH > 0 && lay.maxH < 1e5f ? lay.maxH : lay.metrics.height + 4;
        out = CGRectUnion(out, CGRectMake(t.at.x - 2, t.at.y - 2, wide + 4, high + 4));
    }
    return out;
}
void ID2D1DeviceContext::DrawTextLayouts(const TextItem* items, UINT32 count, uint64_t version)
{
    if (!items || !count) return;
    std::vector<ComPtr<IDWriteTextLayout>> held;   // (each layout kept until the group is drawn)
    for (UINT32 i = 0; i < count; ++i) held.emplace_back(items[i].layout);
    submit(*this, [items = std::vector<TextItem>(items, items + count), held = std::move(held), version](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        // (from the first's whole-DIP corner, as the version names them: the same group moved there is the same patch)
        const D2D1_POINT_2F o{ std::floor(items.front().at.x), std::floor(items.front().at.y) };
        std::vector<TextItem> here = items;
        for (TextItem& t : here) t.at = { t.at.x - o.x, t.at.y - o.y };
        const D2D1_MATRIX_3X2_F at0 = D2D1::Matrix3x2F::Translation(o.x, o.y) * w;
        const CGRect bounds = groupBounds(here);
        if (CGRectIsNull(bounds)) return;
        const auto drawAll = [&](CGContextRef c) {   // (each as drawLines draws it, unclipped: a paragraph's glyphs, each its own box)
            Paint p;
            p.kind = Paint::Solid;
            for (const TextItem& t : here)
                if (Lines* L = linesOf(t.layout)) {
                    p.colour = t.colour;
                    drawLines(c, t.at, t.layout, L, p, D2D1_DRAW_TEXT_OPTIONS_NONE);
                }
        };
        if (gpuOf(dc)) return cpuPatch(dc, at0, bounds, drawAll, &kTextGroups, version);   // (one patch, kept by version)
        Drawing d(dc, at0);
        if (d) drawAll(d.c);
    });
}
void ID2D1DeviceContext::DrawSvgDocument(ID2D1SvgDocument* doc)
{
    if (!doc) return;
    submit(*this, [svg = parsedOf(*doc), viewport = doc->viewport](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        if (!svg) return;
        if (gpuOf(dc)) {
            if (svg->onCard < 0) svg->onCard = svgOnCard(*svg) ? 1 : 0;
            static const bool cpu = std::getenv("OOIDGET_UI_SVG_CPU") != nullptr;   // (OOIDGET_UI_SVG_CPU=1: pictures made on the CPU - to compare)
            if (svg->onCard && !cpu) {
                drawSvgOnCard(dc, w, *svg, viewport);
                return;
            }
            cpuPatch(dc, w, CGRectMake(0, 0, viewport.width, viewport.height), [&](CGContextRef c) { drawSvg(c, *svg, viewport); }, svg.get(), 0);
            return;
        }
        Drawing d(dc, w);
        if (!d) return;
        drawSvg(d.c, *svg, viewport);
    });
}
void ID2D1DeviceContext::DrawSpriteBatch(ID2D1SpriteBatch* batch, ID2D1Bitmap1* bmp, D2D1_BITMAP_INTERPOLATION_MODE m, D2D1_SPRITE_OPTIONS)
{
    if (!batch || !bmp) return;
    submit(*this, [sprites = batch->sprites, b = ComPtr<ID2D1Bitmap1>(bmp), m](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        if (gpu::Target* g = gpuOf(dc)) {   // each sprite: its part of the bitmap, under its own transform (then the world's), tinted
            const CGAffineTransform dev = deviceOf(dc, w, ctx(dc).surfaces.front());
            std::vector<gpu::Sprite> all;
            all.reserve(sprites.size());   // (one draw: thousands of grains are one call, as Direct2D's batch)
            for (auto& sp : sprites) {
                if (sp.colour.a <= 0) continue;
                const CGRect src = sp.hasSrc ? CGRectMake(sp.src.left, sp.src.top, sp.src.right - sp.src.left, sp.src.bottom - sp.src.top) : CGRectMake(0, 0, b->w, b->h);
                all.push_back({ CGRectStandardize(rect(sp.dest)), src, sp.colour, xfOf(CGAffineTransformConcat(cg(sp.transform), dev)) });
            }
            gpu::sprites(g, b.Get(), all, m == D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, blendOf(dc));
            return;
        }
        // On the CPU: as Direct2D draws a batch - aliased, a pixel the sprite's when its centre is inside its rectangle (under
        // its transform and the world's), the bitmap sampled there (nearest, or bilinear), tinted, over (or added to) what is
        // below. (CoreGraphics' images soften their edges whatever its antialiasing: the dissolve's grains a pixel wider.)
        auto& x = ctx(dc);
        if (!x.surfaces.empty() && x.surfaces.back().bmp && !b->px.empty()) {
            Surface& surf = x.surfaces.back();
            ID2D1Bitmap1* to = surf.bmp.Get();
            settle(surf);   // (CoreGraphics' state put back: its drawing so far is in the pixels)
            const CGAffineTransform dev = deviceOf(dc, w, surf);
            CGRect clip = CGRectMake(0, 0, to->w, to->h);
            bool shaped = false;
            for (auto& k : surf.clips) {
                const CGRect r = CGPathGetPathBoundingBox(k.path);
                clip = CGRectIntersection(clip, r);
                if (!CGPathIsRect(k.path, nullptr)) shaped = true;
            }
            if (CGRectIsNull(clip)) return;
            const bool add = dc.blend == D2D1_PRIMITIVE_BLEND_ADD, nearest = m == D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
            const int bw = (int)b->w, bh = (int)b->h;
            const uint32_t* tex = b->px.data();
            auto texel = [&](int tx, int ty, float o[4]) {
                tx = std::clamp(tx, 0, bw - 1);
                ty = std::clamp(ty, 0, bh - 1);
                const uint32_t c = tex[(size_t)ty * bw + tx];
                o[0] = (float)((c >> 16) & 255);
                o[1] = (float)((c >> 8) & 255);
                o[2] = (float)(c & 255);
                o[3] = (float)(c >> 24);
            };
            for (auto& sp : sprites) {
                if (sp.colour.a <= 0) continue;
                const CGRect r = CGRectStandardize(rect(sp.dest));
                if (r.size.width <= 0 || r.size.height <= 0) continue;
                const CGRect src = sp.hasSrc ? CGRectMake(sp.src.left, sp.src.top, sp.src.right - sp.src.left, sp.src.bottom - sp.src.top) : CGRectMake(0, 0, bw, bh);
                const CGAffineTransform t = CGAffineTransformConcat(cg(sp.transform), dev), inv = CGAffineTransformInvert(t);
                const CGRect box = CGRectIntersection(CGRectApplyAffineTransform(r, t), clip);
                if (CGRectIsNull(box)) continue;
                const float tr = sp.colour.r * sp.colour.a, tg = sp.colour.g * sp.colour.a, tb = sp.colour.b * sp.colour.a, ta = sp.colour.a;
                const int x0 = (int)std::ceil(box.origin.x - .5), x1 = (int)std::ceil(CGRectGetMaxX(box) - .5), y0 = (int)std::ceil(box.origin.y - .5), y1 = (int)std::ceil(CGRectGetMaxY(box) - .5);
                for (int py = y0; py < y1; ++py)
                    for (int px = x0; px < x1; ++px) {
                        const CGPoint c = CGPointMake(px + .5, py + .5);
                        if (shaped) {
                            bool in = true;
                            for (auto& k : surf.clips)
                                if (!CGPathContainsPoint(k.path, nullptr, c, k.eo)) {
                                    in = false;
                                    break;
                                }
                            if (!in) continue;
                        }
                        const CGPoint q = CGPointApplyAffineTransform(c, inv);   // (in the sprite's rectangle: its centre inside, or not)
                        if (q.x < r.origin.x || q.y < r.origin.y || q.x >= CGRectGetMaxX(r) || q.y >= CGRectGetMaxY(r)) continue;
                        const double u = src.origin.x + (q.x - r.origin.x) / r.size.width * src.size.width, v = src.origin.y + (q.y - r.origin.y) / r.size.height * src.size.height;
                        float o[4];
                        if (nearest) texel((int)std::floor(u), (int)std::floor(v), o);
                        else {   // (bilinear between texel centres, held inside the sprite's own part of the bitmap)
                            const double uu = std::clamp(u - .5, src.origin.x, CGRectGetMaxX(src) - 1), vv = std::clamp(v - .5, src.origin.y, CGRectGetMaxY(src) - 1);
                            const int ix = (int)std::floor(uu), iy = (int)std::floor(vv);
                            const float fx = (float)(uu - ix), fy = (float)(vv - iy);
                            float a[4], b2[4], c2[4], d2[4];
                            texel(ix, iy, a);
                            texel(std::min(ix + 1, (int)CGRectGetMaxX(src) - 1), iy, b2);
                            texel(ix, std::min(iy + 1, (int)CGRectGetMaxY(src) - 1), c2);
                            texel(std::min(ix + 1, (int)CGRectGetMaxX(src) - 1), std::min(iy + 1, (int)CGRectGetMaxY(src) - 1), d2);
                            for (int k = 0; k < 4; ++k) o[k] = (a[k] * (1 - fx) + b2[k] * fx) * (1 - fy) + (c2[k] * (1 - fx) + d2[k] * fx) * fy;
                        }
                        const float sr = o[0] * tr, sg = o[1] * tg, sb = o[2] * tb, sa = o[3] * ta;   // (premultiplied, tinted)
                        uint32_t& dst = to->px[(size_t)py * to->w + px];
                        const float dr = (float)((dst >> 16) & 255), dg = (float)((dst >> 8) & 255), db = (float)(dst & 255), da = (float)(dst >> 24);
                        const float keep = add ? 1.f : 1.f - sa / 255.f;
                        auto q8 = [](float v) { return (uint32_t)std::lround(std::clamp(v, 0.f, 255.f)); };
                        dst = (q8(sa + da * keep) << 24) | (q8(sr + dr * keep) << 16) | (q8(sg + dg * keep) << 8) | q8(sb + db * keep);
                    }
            }
            to->touched();
            return;
        }
        Drawing d(dc, w);
        if (!d) return;
        CGImageRef img = (CGImageRef)b->cgImage();
        if (!img) return;
        CGContextSetInterpolationQuality(d.c, m == D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR ? kCGInterpolationNone : kCGInterpolationLow);
        CGContextSetShouldAntialias(d.c, false);   // (Direct2D's sprite batches are aliased - a pixel whole or not at all, by its centre: the grains' edges as on Windows)
        for (auto& s : sprites) {
            if (s.colour.a <= 0) continue;
            CGImageRef part = s.hasSrc ? CGImageCreateWithImageInRect(img, CGRectMake(s.src.left, s.src.top, s.src.right - s.src.left, s.src.bottom - s.src.top)) : CGImageRetain(img);
            if (!part) continue;
            CGContextSaveGState(d.c);
            CGContextConcatCTM(d.c, cg(s.transform));   // (the sprite's own, before the world's)
            const CGRect r = CGRectStandardize(rect(s.dest));
            if (s.colour.r >= .999f && s.colour.g >= .999f && s.colour.b >= .999f) {
                CGContextSetAlpha(d.c, s.colour.a);
                drawImageAt(d.c, part, r);
            } else {   // tinted: the image's alpha, in the colour (the glow's white dot)
                CGContextTranslateCTM(d.c, r.origin.x, r.origin.y + r.size.height);
                CGContextScaleCTM(d.c, 1, -1);
                CGContextClipToMask(d.c, CGRectMake(0, 0, r.size.width, r.size.height), part);
                CGContextSetRGBFillColor(d.c, s.colour.r, s.colour.g, s.colour.b, s.colour.a);
                CGContextFillRect(d.c, CGRectMake(0, 0, r.size.width, r.size.height));
            }
            CGContextRestoreGState(d.c);
            CGImageRelease(part);
        }
    });
}

// clips and layers -----------------------------------------------------------------------------------------------------
static CGPathRef devicePath(CGPathRef p, CGAffineTransform t) { return CGPathCreateCopyByTransformingPath(p, &t); }
static CGRect clipBounds(const Surface& s)
{
    CGRect r = CGRectMake(0, 0, s.bmp ? s.bmp->w : 0, s.bmp ? s.bmp->h : 0);
    for (auto& c : s.clips) r = CGRectIntersection(r, CGPathGetPathBoundingBox(c.path));
    return r;
}
void ID2D1DeviceContext::PushAxisAlignedClip(const D2D1_RECT_F& r, D2D1_ANTIALIAS_MODE m)
{
    submit(*this, [r, m](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        auto& x = ctx(dc);
        if (x.surfaces.empty()) return;
        auto& s = x.surfaces.back();
        CGRect d = CGRectApplyAffineTransform(CGRectStandardize(rect(r)), deviceOf(dc, w, s));   // (turned: its bounding box, as Direct2D's)
        if (m == D2D1_ANTIALIAS_MODE_ALIASED) {
            const CGFloat x0 = std::round(d.origin.x), y0 = std::round(d.origin.y), x1 = std::round(CGRectGetMaxX(d)), y1 = std::round(CGRectGetMaxY(d));
            d = CGRectMake(x0, y0, std::max<CGFloat>(0, x1 - x0), std::max<CGFloat>(0, y1 - y0));
        }
        if (gpu::Target* g = gpuOf(dc)) {
            gpu::pushClip(g, d);
            x.pushes.push_back({ Push::AxisClip, 1 });
            return;
        }
        s.clips.push_back({ CGPathCreateWithRect(d, nullptr), false });
        ++s.clipsVersion;
        x.pushes.push_back({ Push::AxisClip, 1 });
    });
}
void ID2D1DeviceContext::PopAxisAlignedClip()
{
    submit(*this, [](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F&) {
        auto& x = ctx(dc);
        if (x.pushes.empty() || x.surfaces.empty()) return;
        auto p = x.pushes.back();
        x.pushes.pop_back();
        if (gpu::Target* g = gpuOf(dc)) {
            if (p.kind == Push::Layer) gpu::popLayer(g);
            else
                for (int i = 0; i < std::max(1, p.count); ++i) gpu::popClip(g);
            return;
        }
        auto& s = x.surfaces.back();
        for (int i = 0; i < p.count && !s.clips.empty(); ++i) {
            CGPathRelease(s.clips.back().path);
            s.clips.pop_back();
        }
        ++s.clipsVersion;
    });
}
void ID2D1DeviceContext::PushLayer(const D2D1_LAYER_PARAMETERS1& lp, void*)
{
    submit(*this, [mask = ComPtr<ID2D1Geometry>(lp.geometricMask), maskTransform = lp.maskTransform, bounds = lp.contentBounds, opacity = lp.opacity,
                   brush = lp.opacityBrush ? std::make_shared<Paint>(paintOf(lp.opacityBrush)) : nullptr](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        auto& x = ctx(dc);
        if (x.surfaces.empty()) return;
        auto& s = x.surfaces.back();
        const CGAffineTransform dev = deviceOf(dc, w, s);
        if (gpu::Target* g = gpuOf(dc)) {
            // on the graphics card: bounds alone (or a mask that is a rectangle) at full opacity - a clip; else a layer of its
            // own, composited through the mask (an opacity brush not taken: its opacity alone)
            CGPathRef m = mask && mask->filledPath ? devicePath((CGPathRef)mask->filledPath, CGAffineTransformConcat(cg(maskTransform), dev)) : nullptr;
            CGRect b = infinite(bounds) ? CGRectNull : CGRectApplyAffineTransform(CGRectStandardize(rect(bounds)), dev);
            CGRect asRect;
            if (m && CGPathIsRect(m, &asRect)) {
                b = CGRectIsNull(b) ? asRect : CGRectIntersection(b, asRect);
                CGPathRelease(m);
                m = nullptr;
            }
            // a rounded rectangle, upright and its corners circles, at full opacity: a clip too (the scissor's rounded one)
            auto* rr = dynamic_cast<ID2D1RoundedRectangleGeometry*>(mask.Get());
            const CGAffineTransform mt = CGAffineTransformConcat(cg(maskTransform), dev);
            if (m && rr && opacity >= .999f && !brush && mt.b == 0 && mt.c == 0 && std::fabs(std::fabs(mt.a) - std::fabs(mt.d)) < 1e-4f && std::fabs(rr->shape.radiusX - rr->shape.radiusY) < 1e-4f &&
                !gpu::roundClipped(g)) {
                const CGRect r = CGRectApplyAffineTransform(CGRectStandardize(rect(rr->shape.rect)), mt);
                gpu::pushClip(g, CGRectIsNull(b) ? CGRectMake(-1e6, -1e6, 2e6, 2e6) : b);
                gpu::pushClip(g, r, rr->shape.radiusX * (float)std::fabs(mt.a));
                x.pushes.push_back({ Push::AxisClip, 2 });
                CGPathRelease(m);
                return;
            }
            if (!m && opacity >= .999f) {
                gpu::pushClip(g, CGRectIsNull(b) ? CGRectMake(-1e6, -1e6, 2e6, 2e6) : b);
                x.pushes.push_back({ Push::AxisClip, 1 });
            } else {
                gpu::pushLayer(g, m, b, opacity * (brush ? brush->opacity : 1));
                x.pushes.push_back({ Push::Layer, 0 });
            }
            if (m) CGPathRelease(m);
            return;
        }
        std::vector<Clip> clips;   // (in this surface's pixels)
        if (mask && mask->filledPath) clips.push_back({ devicePath((CGPathRef)mask->filledPath, CGAffineTransformConcat(cg(maskTransform), dev)), mask->fill == D2D1_FILL_MODE_ALTERNATE });
        if (!infinite(bounds)) {
            CGPathRef b = rectPath(bounds);
            clips.push_back({ devicePath(b, dev), false });
            CGPathRelease(b);
        }
        if (opacity >= .999f && !brush) {   // only a clip: no bitmap of its own
            for (auto& c : clips) s.clips.push_back(c);
            ++s.clipsVersion;
            x.pushes.push_back({ Push::ClipLayer, (int)clips.size() });
            return;
        }
        // a bitmap of its own, as big as it can show
        CGRect area = clipBounds(s);
        for (auto& c : clips) area = CGRectIntersection(area, CGPathGetPathBoundingBox(c.path));
        area = CGRectIsNull(area) ? CGRectZero : CGRectIntegral(area);
        Surface layer;
        layer.opacity = std::clamp(opacity, 0.f, 1.f);
        layer.under = std::move(clips);
        const UINT lw = (UINT)std::max<CGFloat>(0, area.size.width), lh = (UINT)std::max<CGFloat>(0, area.size.height);
        layer.ox = s.ox + (int)area.origin.x;
        layer.oy = s.oy + (int)area.origin.y;
        if (lw && lh) layer.bmp = pixelsOf(lw, lh, D2D1_ALPHA_MODE_PREMULTIPLIED);
        if (brush && lw && lh) {   // the opacity brush's alpha over it, as the world is now (its own transform within)
            auto m = pixelsOf(lw, lh, D2D1_ALPHA_MODE_PREMULTIPLIED);
            CGContextRef c = contextOf(m.Get());
            CGContextSaveGState(c);
            CGContextConcatCTM(c,
                               CGAffineTransformConcat(CGAffineTransformConcat(cg(w), CGAffineTransformMakeScale(dc.dpiX / 96, dc.dpiY / 96)), CGAffineTransformMakeTranslation(-layer.ox, -layer.oy)));
            const CGRect all = CGContextGetClipBoundingBox(c);
            if (brush->kind == Paint::Solid) {
                CGContextSetRGBFillColor(c, 0, 0, 0, brush->colour.a * brush->opacity);
                CGContextFillRect(c, all);
            } else {
                CGContextClipToRect(c, all);
                fillClipWith(c, *brush);
            }
            CGContextRestoreGState(c);
            layer.mask.resize((size_t)lw * lh);
            for (size_t i = 0; i < layer.mask.size(); ++i) layer.mask[i] = (uint8_t)(m->px[i] >> 24);
            layer.mx = (int)area.origin.x;
            layer.my = (int)area.origin.y;
        }
        x.surfaces.push_back(std::move(layer));
        x.pushes.push_back({ Push::Layer, 0 });
    });
}
void ID2D1DeviceContext::PopLayer()
{
    submit(*this, [](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F&) {
        auto& x = ctx(dc);
        if (x.pushes.empty() || x.surfaces.empty()) return;
        auto p = x.pushes.back();
        x.pushes.pop_back();
        if (gpu::Target* g = gpuOf(dc)) {
            if (p.kind == Push::Layer) gpu::popLayer(g);
            else
                for (int i = 0; i < std::max(1, p.count); ++i) gpu::popClip(g);
            return;
        }
        if (p.kind != Push::Layer) {   // a clip-only layer (or an axis clip popped as one)
            auto& s = x.surfaces.back();
            for (int i = 0; i < p.count && !s.clips.empty(); ++i) {
                CGPathRelease(s.clips.back().path);
                s.clips.pop_back();
            }
            ++s.clipsVersion;
            return;
        }
        if (x.surfaces.size() < 2) return;
        Surface layer = std::move(x.surfaces.back());
        x.surfaces.pop_back();
        Surface& below = x.surfaces.back();
        settle(layer);
        settle(below);
        if (layer.bmp && below.bmp)
            if (CGContextRef c = contextOf(below.bmp.Get())) {
                CGContextSaveGState(c);
                for (auto& k : below.clips) {
                    CGContextAddPath(c, k.path);
                    if (k.eo) CGContextEOClip(c);
                    else CGContextClip(c);
                }
                for (auto& k : layer.under) {
                    CGContextAddPath(c, k.path);
                    if (k.eo) CGContextEOClip(c);
                    else CGContextClip(c);
                }
                const CGRect at = CGRectMake(layer.ox - below.ox, layer.oy - below.oy, layer.bmp->w, layer.bmp->h);
                CGContextTranslateCTM(c, at.origin.x, at.origin.y + at.size.height);
                CGContextScaleCTM(c, 1, -1);
                CGImageRef maskImage = nullptr;
                if (!layer.mask.empty()) {
                    CFDataRef data = CFDataCreate(nullptr, layer.mask.data(), (CFIndex)layer.mask.size());
                    CGDataProviderRef prov = CGDataProviderCreateWithCFData(data);
                    maskImage = CGImageCreate(layer.bmp->w, layer.bmp->h, 8, 8, layer.bmp->w, gray(), kCGImageAlphaNone, prov, nullptr, false, kCGRenderingIntentDefault);
                    CGDataProviderRelease(prov);
                    CFRelease(data);
                    if (maskImage) CGContextClipToMask(c, CGRectMake(0, 0, at.size.width, at.size.height), maskImage);
                }
                CGContextSetAlpha(c, layer.opacity);
                if (CGImageRef img = (CGImageRef)layer.bmp->cgImage()) CGContextDrawImage(c, CGRectMake(0, 0, at.size.width, at.size.height), img);
                if (maskImage) CGImageRelease(maskImage);
                CGContextRestoreGState(c);
                below.bmp->touched();
            }
        release(layer.clips);
        release(layer.under);
    });
}

// ---- WIC: pixels out, PNG files in and out (UI tests' snapshots) ---------------------------------------------------
HRESULT IWICBitmapSource::CopyPixels(const WICRect* r, UINT stride, UINT size, BYTE* out)
{
    if (!image || !out) return E_INVALIDARG;
    const WICRect all{ 0, 0, (INT)w, (INT)h };
    const WICRect& q = r ? *r : all;
    if ((size_t)stride * (size_t)q.Height > size) return E_INVALIDARG;
    // the image drawn at the size it gives (a scaler's), premultiplied BGRA; then straight when asked (32bppBGRA)
    std::vector<uint32_t> px((size_t)w * h, 0);
    CGContextRef c = CGBitmapContextCreate(px.data(), w, h, 8, (size_t)w * 4, d2dshim::srgb(), kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    if (!c) return E_FAIL;
    CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
    CGContextDrawImage(c, CGRectMake(0, 0, w, h), (CGImageRef)image);
    CGContextRelease(c);
    for (INT y = 0; y < q.Height; ++y)
        for (INT x = 0; x < q.Width; ++x) {
            uint32_t p = px[(size_t)(q.Y + y) * w + (size_t)(q.X + x)];
            if (straight) {
                const uint32_t a = p >> 24;
                if (a && a < 255) {
                    auto un = [&](int s) { return std::min(255u, (((p >> s) & 255) * 255 + a / 2) / a) << s; };
                    p = (a << 24) | un(16) | un(8) | un(0);
                }
            }
            std::memcpy(out + (size_t)y * stride + (size_t)x * 4, &p, 4);
        }
    return S_OK;
}
HRESULT IWICFormatConverter::Initialize(IWICBitmapSource* from, WICPixelFormat f, WICBitmapDitherType, void*, double, WICBitmapPaletteType)
{
    if (!from || !from->image) return E_FAIL;
    image = (void*)CGImageRetain((CGImageRef)from->image);
    w = from->w;
    h = from->h;
    straight = f == GUID_WICPixelFormat32bppBGRA;
    return S_OK;
}
HRESULT IWICStream::InitializeFromFilename(const wchar_t* path, DWORD access)
{
    if (!path) return E_INVALIDARG;
    file = path;
    if (!(access & GENERIC_WRITE)) {
        FILE* f = _wfopen(path, L"rb");
        if (!f) return E_FAIL;
        bytes.clear();
        char b[65536];
        for (size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0;) bytes.insert(bytes.end(), b, b + n);
        std::fclose(f);
    }
    return S_OK;
}
HRESULT IWICImagingFactory::CreateDecoderFromFilename(const wchar_t* path, const void*, DWORD access, WICDecodeOptions o, IWICBitmapDecoder** out)
{
    ComPtr<IWICStream> s;
    s.Attach(new IWICStream);
    if (FAILED(s->InitializeFromFilename(path, access & ~GENERIC_WRITE))) return E_FAIL;
    return CreateDecoderFromStream(s.Get(), nullptr, o, out);
}
HRESULT IWICBitmapFrameEncode::WritePixels(UINT lines, UINT stride, UINT size, BYTE* data)
{
    if (!w || !h || !data || lines > h || (size_t)stride * lines > size) return E_INVALIDARG;
    px.resize((size_t)w * h);
    for (UINT y = 0; y < lines; ++y) std::memcpy(&px[(size_t)y * w], data + (size_t)y * stride, (size_t)w * 4);
    return S_OK;
}
HRESULT IWICBitmapEncoder::Commit()
{
    if (!stream || !frame || frame->px.empty() || stream->file.empty()) return E_FAIL;
    const auto& f = *frame.Get();
    const CGBitmapInfo info = (f.format == GUID_WICPixelFormat32bppBGRA ? kCGImageAlphaFirst : kCGImageAlphaPremultipliedFirst) | kCGBitmapByteOrder32Little;
    CFDataRef data = CFDataCreate(nullptr, (const UInt8*)f.px.data(), (CFIndex)f.px.size() * 4);
    CGDataProviderRef prov = CGDataProviderCreateWithCFData(data);
    CGImageRef img = CGImageCreate(f.w, f.h, 8, 32, (size_t)f.w * 4, d2dshim::srgb(), info, prov, nullptr, false, kCGRenderingIntentDefault);
    CFStringRef path = d2dshim::cfString(stream->file);
    CFURLRef url = CFURLCreateWithFileSystemPath(nullptr, path, kCFURLPOSIXPathStyle, false);
    CGImageDestinationRef dst = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, nullptr);
    bool ok = false;
    if (dst && img) {
        CGImageDestinationAddImage(dst, img, nullptr);
        ok = CGImageDestinationFinalize(dst);
    }
    if (dst) CFRelease(dst);
    CFRelease(url);
    CFRelease(path);
    if (img) CGImageRelease(img);
    CGDataProviderRelease(prov);
    CFRelease(data);
    return ok ? S_OK : E_FAIL;
}
