// d2dshim.h drawn by Cairo (shapes, gradients, images, clips, layers), FreeType, HarfBuzz and fontconfig (text: its
// faces, shaping and the system's families), stb_image (decoding), libpng (PNG files) and nanosvg (SVG documents). Linux.
//
// Every surface is a premultiplied BGRA bitmap (a Cairo ARGB32 image surface over its pixels, top-left origin, as the
// canvas's). A draw call is run with the context's state at the time (its transform, antialiasing, blend) - or, while a
// command list is the target, kept with that state and run again by DrawImage, under the transform there.
// Clips and geometry-mask layers clip (Cairo's clips are antialiased); a layer with opacity, or an opacity brush, draws
// into a bitmap of its own (sized to what it can cover) composited onto the one below as it is popped.
// A window's frames on the graphics card when it has one (d2dshim_gl.h: NanoVG on OpenGL ES 3, as d2dshim_cg.cpp sends
// its frames to Metal): each call on such a frame goes there, what the card lacks drawn here into a patch first; every
// other bitmap stays Cairo's. Else (OOIDGET_UI_GPU=0, no EGL) the frames are drawn here and present()ed.
// Text is laid out as d2dshim_cg.cpp lays it out with CoreText: a paragraph's lines broken after spaces (else between
// clusters), shaped by HarfBuzz in the face - or, for a character it has not, the face fontconfig falls back to; an emoji
// in the system's colour emoji face (fontconfig's "emoji": Noto Color Emoji - its CBDT or COLR glyphs drawn in their own
// colours by Cairo), a joined sequence shaped whole in it. The core's text comes in UTF-16 (a surrogate pair one code
// point), a window's typed text whole.
#include "Trace.h"
#include "win32/d2dshim.h"
#include "d2dshim_gl.h"
#include <bit>
#include "d2dshim_emoji.h"
#include <cairo.h>
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_TRUETYPE_TABLES_H
#include <fontconfig/fontconfig.h>
#include <hb.h>
#include <png.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <cwctype>
#include <map>
#include <cstring>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <regex>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <sys/stat.h>
// nanosvg, vendored: its functions hidden - a shared libooidget-ui exports none of them (an app may have its own).
// Include its dependencies first so only NanoSVG's declarations are hidden.
#include "RenderValues.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#pragma GCC visibility push(hidden)
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#include "SvgUses.h"
#pragma GCC visibility pop
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "nanovg/stb_image.h"

using Microsoft::WRL::ComPtr;
static_assert(sizeof(wchar_t) == 4, "the text is UTF-32 (HarfBuzz's buffers take it as it is)");
// (an app's frame log, as macOS's shim keeps it: the last frame's end and present on the graphics card, ms - set by
// d2dshim_gl.cpp - and the text / SVG patches drawn anew this frame)
double d2dshim_presentMs = 0, d2dshim_endMs = 0;
int d2dshim_patchMisses = 0;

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

namespace d2dshim {
static std::wstring wide(std::string_view s)   // (UTF-8: a font's names, fontconfig's)
{
    std::wstring w;
    for (size_t i = 0; i < s.size();) {
        const auto b = (unsigned char)s[i];
        const int n = b < 0x80 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
        uint32_t c = n == 1 ? b : b & (0x7f >> n);
        for (int k = 1; k < n && i + k < s.size(); ++k) c = (c << 6) | ((unsigned char)s[i + k] & 63);
        w += (wchar_t)c;
        i += (size_t)n;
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

// A shared object behind one of the header's void*s (a font, decoded pixels): counted by hand, as CoreFoundation's are
struct Counted {
    std::atomic<int> refs{ 1 };
    virtual ~Counted() = default;
};
template <class T> static T* retain(T* o)
{
    if (o) ++o->refs;
    return o;
}
static void release(Counted* o)
{
    if (o && --o->refs == 0) delete o;
}

// ---- geometry ------------------------------------------------------------------------------------------------------
static cairo_matrix_t cm(const D2D1_MATRIX_3X2_F& m) { return { m._11, m._12, m._21, m._22, m._31, m._32 }; }
static cairo_matrix_t then(const cairo_matrix_t& a, const cairo_matrix_t& b)   // (a, then b)
{
    cairo_matrix_t r;
    cairo_matrix_multiply(&r, &a, &b);
    return r;
}
static cairo_matrix_t scaling(double x, double y)
{
    cairo_matrix_t m;
    cairo_matrix_init_scale(&m, x, y);
    return m;
}
static cairo_matrix_t translation(double x, double y)
{
    cairo_matrix_t m;
    cairo_matrix_init_translate(&m, x, y);
    return m;
}
static bool invertible(cairo_matrix_t m) { return cairo_matrix_invert(&m) == CAIRO_STATUS_SUCCESS; }
static bool infinite(const D2D1_RECT_F& r) { return r.left <= -FLT_MAX / 2 || r.right >= FLT_MAX / 2; }

// a rectangle, its edges in order (empty: no area - CoreGraphics' null rectangle as well)
struct Box {
    double l = 0, t = 0, r = 0, b = 0;
    double width() const { return r - l; }
    double height() const { return b - t; }
    bool empty() const { return !(r > l && b > t); }
};
static Box box(const D2D1_RECT_F& r) { return { std::min(r.left, r.right), std::min(r.top, r.bottom), std::max(r.left, r.right), std::max(r.top, r.bottom) }; }
static Box intersection(const Box& a, const Box& b) { return { std::max(a.l, b.l), std::max(a.t, b.t), std::min(a.r, b.r), std::min(a.b, b.b) }; }
static Box integral(const Box& a) { return { std::floor(a.l), std::floor(a.t), std::ceil(a.r), std::ceil(a.b) }; }
static Box applied(const Box& a, const cairo_matrix_t& m)   // (its corners through m: their bounds)
{
    Box out{ DBL_MAX, DBL_MAX, -DBL_MAX, -DBL_MAX };
    const std::pair<double, double> corners[] = { { a.l, a.t }, { a.r, a.t }, { a.r, a.b }, { a.l, a.b } };
    for (auto [x, y] : corners) {
        cairo_matrix_transform_point(&m, &x, &y);
        out = { std::min(out.l, x), std::min(out.t, y), std::max(out.r, x), std::max(out.b, y) };
    }
    return out;
}

// A path (a CGPath's place): figures of lines and cubic curves
struct Path {
    using Op = gpu::Op;   // (the graphics card's: a path given to it as it is - d2dshim_gl.h)
    static constexpr Op Move = Op::Move, Line = Op::Line, Curve = Op::Curve, Close = Op::Close;
    std::vector<Op> ops;
    std::vector<double> pts;   // (x, y: one point a Move or a Line, three a Curve)
    double x = 0, y = 0, x0 = 0, y0 = 0;   // (the current point, and its figure's start)
    bool empty() const { return ops.empty(); }
    void moveTo(double px, double py)
    {
        ops.push_back(Move);
        pts.insert(pts.end(), { px, py });
        x = x0 = px;
        y = y0 = py;
    }
    void lineTo(double px, double py)
    {
        ops.push_back(Line);
        pts.insert(pts.end(), { px, py });
        x = px;
        y = py;
    }
    void curveTo(double ax, double ay, double bx, double by, double px, double py)
    {
        ops.push_back(Curve);
        pts.insert(pts.end(), { ax, ay, bx, by, px, py });
        x = px;
        y = py;
    }
    void quadTo(double ax, double ay, double px, double py) { curveTo(x + (ax - x) * 2 / 3, y + (ay - y) * 2 / 3, px + (ax - px) * 2 / 3, py + (ay - py) * 2 / 3, px, py); }
    void close()
    {
        ops.push_back(Close);
        x = x0;
        y = y0;
    }
    // an arc of the unit circle from angle a, turning da (radians; positive is clockwise, y down), through m: a figure
    // of its own (begin), else joined to the current point by a line (as CGPathAddRelativeArc)
    void arc(const cairo_matrix_t& m, double a, double da, bool begin)
    {
        auto at = [&m](double ux, double uy) {
            cairo_matrix_transform_point(&m, &ux, &uy);
            return std::pair{ ux, uy };
        };
        const auto [sx, sy] = at(std::cos(a), std::sin(a));
        if (begin || ops.empty()) moveTo(sx, sy);
        else if (std::abs(sx - x) > 1e-9 || std::abs(sy - y) > 1e-9) lineTo(sx, sy);
        const int n = std::max(1, (int)std::ceil(std::abs(da) / (std::numbers::pi / 2) - 1e-9));   // (quarter turns at most: a cubic each)
        const double step = da / n, h = 4.0 / 3 * std::tan(step / 4);
        for (int i = 0; i < n; ++i) {
            const double a1 = a + step * i, a2 = a1 + step, c1 = std::cos(a1), s1 = std::sin(a1), c2 = std::cos(a2), s2 = std::sin(a2);
            const auto [p1x, p1y] = at(c1 - h * s1, s1 + h * c1);
            const auto [p2x, p2y] = at(c2 + h * s2, s2 - h * c2);
            const auto [p3x, p3y] = at(c2, s2);
            curveTo(p1x, p1y, p2x, p2y, p3x, p3y);
        }
    }
};
static void addPath(cairo_t* c, const Path& p, const cairo_matrix_t* t = nullptr)   // (as the context's path, through t)
{
    cairo_new_path(c);
    const double* q = p.pts.data();
    double pt[6];
    auto take = [&](int n) {
        for (int i = 0; i < n; ++i) {
            pt[2 * i] = *q++;
            pt[2 * i + 1] = *q++;
            if (t) cairo_matrix_transform_point(t, &pt[2 * i], &pt[2 * i + 1]);
        }
    };
    for (auto op : p.ops) {
        switch (op) {
        case Path::Move: take(1), cairo_move_to(c, pt[0], pt[1]); break;
        case Path::Line: take(1), cairo_line_to(c, pt[0], pt[1]); break;
        case Path::Curve: take(3), cairo_curve_to(c, pt[0], pt[1], pt[2], pt[3], pt[4], pt[5]); break;
        case Path::Close: cairo_close_path(c); break;
        }
    }
}
static Path transformed(const Path& p, const cairo_matrix_t& m)
{
    Path out = p;
    for (size_t i = 0; i + 1 < out.pts.size(); i += 2) cairo_matrix_transform_point(&m, &out.pts[i], &out.pts[i + 1]);
    return out;
}
// a context drawing nowhere: questions about paths (their bounds, the points they hold)
static cairo_t* scratch()
{
    struct Scratch {
        cairo_t* c;
        Scratch()
        {
            cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
            c = cairo_create(s);
            cairo_surface_destroy(s);
        }
        ~Scratch() { cairo_destroy(c); }
    };
    thread_local Scratch s;
    return s.c;
}
static Box bounds(const Path& p)   // (its own: no control points)
{
    if (p.empty()) return {};
    cairo_t* c = scratch();
    addPath(c, p);
    Box b;
    cairo_path_extents(c, &b.l, &b.t, &b.r, &b.b);
    cairo_new_path(c);
    return b;
}
static bool contains(const Path& p, double x, double y, bool eo)
{
    cairo_t* c = scratch();
    addPath(c, p);
    cairo_set_fill_rule(c, eo ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING);
    const bool in = cairo_in_fill(c, x, y);
    cairo_new_path(c);
    return in;
}
static bool isRect(const Path& p)   // (one figure of four lines, each along an axis)
{
    const size_t n = p.ops.size();
    if (n < 5 || n > 6 || p.ops.front() != Path::Move || p.ops.back() != Path::Close) return false;
    for (size_t i = 1; i + 1 < n; ++i)
        if (p.ops[i] != Path::Line) return false;
    const size_t k = n - 1;
    for (size_t i = 0; i < k; ++i) {
        const double *a = &p.pts[2 * i], *b = &p.pts[2 * ((i + 1) % k)];
        if (a[0] != b[0] && a[1] != b[1]) return false;
    }
    return true;
}
static Path rectPath(const Box& b)
{
    Path p;
    p.moveTo(b.l, b.t);
    p.lineTo(b.r, b.t);
    p.lineTo(b.r, b.b);
    p.lineTo(b.l, b.b);
    p.close();
    return p;
}
static Path ellipsePath(const D2D1_ELLIPSE& e)
{
    Path p;
    p.arc(then(scaling(e.radiusX, e.radiusY), translation(e.point.x, e.point.y)), 0, 2 * std::numbers::pi, true);
    p.close();
    return p;
}
static Path roundedPath(const D2D1_ROUNDED_RECT& r)
{
    const Box b = box(r.rect);
    if (r.rect.right <= r.rect.left || r.rect.bottom <= r.rect.top) return rectPath(b);
    const double rx = std::clamp((double)r.radiusX, 0.0, b.width() / 2), ry = std::clamp((double)r.radiusY, 0.0, b.height() / 2);
    if (rx <= 0 || ry <= 0) return rectPath(b);
    Path p;   // (clockwise from the top edge, a quarter ellipse each corner)
    auto corner = [&](double cx, double cy, double from) { p.arc(then(scaling(rx, ry), translation(cx, cy)), from, std::numbers::pi / 2, false); };
    p.moveTo(b.l + rx, b.t);
    corner(b.r - rx, b.t + ry, -std::numbers::pi / 2);
    corner(b.r - rx, b.b - ry, 0);
    corner(b.l + rx, b.b - ry, std::numbers::pi / 2);
    corner(b.l + rx, b.t + ry, std::numbers::pi);
    p.close();
    return p;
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
    Path path;
    bool eo = false;
};
struct Surface {
    ComPtr<ID2D1Bitmap1> bmp;
    int ox = 0, oy = 0;   // its pixels, and where they are in the target's
    std::vector<Clip> clips;   // (in its own pixels)
    // The clips as last set on its context: applied once in a saved state of their own, the drawing calls' states nested
    // in it - set again for each call, a path clip (a glass, a rounded card) was rasterised hundreds of times a frame.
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

static cairo_t* contextOf(ID2D1Bitmap1* b)
{
    if (!b->cg && b->w && b->h) {
        cairo_surface_t* s = cairo_image_surface_create_for_data((unsigned char*)b->px.data(), CAIRO_FORMAT_ARGB32, (int)b->w, (int)b->h, (int)b->w * 4);
        b->cg = cairo_create(s);
        cairo_surface_destroy(s);   // (the context holds it)
    }
    return (cairo_t*)b->cg;
}
// its pixels as drawn, to read or write directly (Cairo's drawing on it finished - or, drawn on the graphics card, its
// pixels back from there; touched() tells it of a change)
static void finished(ID2D1Bitmap1* b)
{
    if (auto* g = (gpu::Target*)b->gpu; g && g->live()) g->read(b->px.data());
    if (b->cg) cairo_surface_flush(cairo_get_target((cairo_t*)b->cg));
}
// its context's state back to before its clips (before anything else draws on it, or it goes)
static void settle(Surface& s)
{
    if (s.clipsSet) {
        if (s.bmp && s.bmp->cg) cairo_restore((cairo_t*)s.bmp->cg);
        s.clipsSet = false;
    }
}
static void clipTo(cairo_t* c, const std::vector<Clip>& clips)
{
    for (auto& k : clips) {
        addPath(c, k.path);
        cairo_set_fill_rule(c, k.eo ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING);
        cairo_clip(c);
    }
    cairo_set_fill_rule(c, CAIRO_FILL_RULE_WINDING);
}

// ---- paints as Cairo's patterns ------------------------------------------------------------------------------------
// Colours and opacities on the 8-bit grid, premultiplied as the pixels keep them: pixman takes Cairo's 16-bit values to
// 8 bits by truncating, so a colour given as it is lands a level low where Direct2D and CoreGraphics round (a blend mode
// doubles that); one given as round(c a 255) / round(a 255) lands exactly
static double level(double v) { return std::round(std::clamp(v, 0.0, 1.0) * 255) / 255; }
static void setColour(cairo_t* c, double r, double g, double b, double a)
{
    const double A = level(a);
    if (A <= 0) return cairo_set_source_rgba(c, 0, 0, 0, 0);
    auto un = [A, a](double v) { return std::min(1.0, level(v * std::clamp(a, 0.0, 1.0)) / A); };
    cairo_set_source_rgba(c, un(r), un(g), un(b), A);
}
static void addStops(cairo_pattern_t* pat, const ID2D1GradientStopCollection& s, float opacity)
{
    for (auto& st : s.stops) cairo_pattern_add_color_stop_rgba(pat, std::clamp(st.position, 0.f, 1.f), st.color.r, st.color.g, st.color.b, st.color.a * opacity);
}
static cairo_filter_t filterOf(D2D1_INTERPOLATION_MODE m)
{
    return m == D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR                                         ? CAIRO_FILTER_NEAREST :
           m == D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC || m == D2D1_INTERPOLATION_MODE_CUBIC ? CAIRO_FILTER_GOOD :
                                                                                                   CAIRO_FILTER_BILINEAR;
}
static float opacityOf(const Paint& p) { return std::clamp(p.opacity, 0.f, 1.f); }
// a pattern placed by place (its own space to the user's; null, and the pattern gone, if place has no inverse)
static cairo_pattern_t* placed(cairo_pattern_t* pat, cairo_matrix_t place)
{
    if (cairo_matrix_invert(&place) != CAIRO_STATUS_SUCCESS) {
        cairo_pattern_destroy(pat);
        return nullptr;
    }
    cairo_pattern_set_matrix(pat, &place);
    return pat;
}
// a bitmap paint's pattern, placed (null: no image)
static cairo_pattern_t* bitmapPattern(const Paint& p, cairo_matrix_t place)
{
    auto* img = (cairo_surface_t*)p.bitmap->cgImage();
    if (!img) return nullptr;
    cairo_pattern_t* pat = cairo_pattern_create_for_surface(img);   // (in DIPs: its pixels at its DPI)
    place = then(scaling(96 / p.bitmap->dpiX, 96 / p.bitmap->dpiY), place);
    const bool wrap = p.bitmapProps.extendModeX == D2D1_EXTEND_MODE_WRAP || p.bitmapProps.extendModeY == D2D1_EXTEND_MODE_WRAP;
    cairo_pattern_set_extend(pat, wrap ? CAIRO_EXTEND_REPEAT : CAIRO_EXTEND_NONE);
    cairo_pattern_set_filter(pat, filterOf(p.bitmapProps.interpolationMode));
    return placed(pat, place);
}
// a gradient paint's pattern with its stops, not yet placed - a radial one's unit circle to its centre and radii in place
// (null: no gradient, or one without stops or radii)
static cairo_pattern_t* gradientPattern(const Paint& p, cairo_matrix_t& place)
{
    cairo_pattern_t* pat = nullptr;
    if (p.kind == Paint::Linear && p.stops && !p.stops->stops.empty()) {
        pat = cairo_pattern_create_linear(p.from.x, p.from.y, p.to.x, p.to.y);
        addStops(pat, *p.stops.Get(), opacityOf(p));
    } else if (p.kind == Paint::Radial && p.stops && !p.stops->stops.empty() && p.radial.radiusX > 0 && p.radial.radiusY > 0) {
        const auto& r = p.radial;   // (a unit circle, its focus offset within it, to the centre and radii)
        pat = cairo_pattern_create_radial(r.gradientOriginOffset.x / r.radiusX, r.gradientOriginOffset.y / r.radiusY, 0, 0, 0, 1);
        addStops(pat, *p.stops.Get(), opacityOf(p));
        place = then(then(scaling(r.radiusX, r.radiusY), translation(r.center.x, r.center.y)), place);
    }
    return pat;
}
// A non-solid paint as a pattern in the user space as it is now (its brush's transform within); null: nothing to draw.
// A gradient's opacity is in its stops; a bitmap's is left to the caller (opacityLeft).
static cairo_pattern_t* patternOf(const Paint& p)
{
    cairo_matrix_t place = cm(p.transform);   // (the pattern's own space to the user's)
    if (p.kind == Paint::Bitmap && p.bitmap) return bitmapPattern(p, place);
    cairo_pattern_t* pat = gradientPattern(p, place);
    if (!pat) return nullptr;
    cairo_pattern_set_extend(pat, CAIRO_EXTEND_PAD);   // (beyond its ends: its end colours)
    return placed(pat, place);
}
static float opacityLeft(const Paint& p) { return p.kind == Paint::Bitmap ? opacityOf(p) : 1; }
// fills what is clipped now with a non-solid paint (the path already set as the clip)
static void fillClipWith(cairo_t* c, const Paint& p)
{
    cairo_pattern_t* pat = patternOf(p);
    if (!pat) return;
    cairo_set_source(c, pat);
    cairo_paint_with_alpha(c, level(opacityLeft(p)));
    cairo_pattern_destroy(pat);
}

// ---- drawing on the current surface --------------------------------------------------------------------------------
static Context& ctx(ID2D1DeviceContext& dc) { return *dc.impl; }
// the target's pixels to the current surface's, and DIPs (as the world transform leaves them) to the target's pixels
static cairo_matrix_t deviceOf(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, const Surface& s)
{ return then(then(cm(world), scaling(dc.dpiX / 96, dc.dpiY / 96)), translation(-s.ox, -s.oy)); }
struct Drawing {
    cairo_t* c = nullptr;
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
        const cairo_matrix_t device = deviceOf(dc, world, *s);
        if (transformed && !invertible(device)) return;   // (all of it flattened: nothing to see - and Cairo's context kept out of its error state)
        c = contextOf(s->bmp.Get());
        if (!s->clipsSet || s->clipsSetFor != s->clipsVersion) {   // (the clips changed since: set again, once)
            settle(*s);
            cairo_save(c);
            clipTo(c, s->clips);
            s->clipsSet = true;
            s->clipsSetFor = s->clipsVersion;
        }
        cairo_save(c);
        if (transformed) cairo_transform(c, &device);
        cairo_set_antialias(c, dc.aa == D2D1_ANTIALIAS_MODE_ALIASED ? CAIRO_ANTIALIAS_NONE : CAIRO_ANTIALIAS_DEFAULT);
        cairo_set_operator(c, dc.blend == D2D1_PRIMITIVE_BLEND_ADD ? CAIRO_OPERATOR_ADD : dc.blend == D2D1_PRIMITIVE_BLEND_COPY ? CAIRO_OPERATOR_SOURCE : CAIRO_OPERATOR_OVER);
    }
    ~Drawing()
    {
        if (!c) return;
        cairo_restore(c);
        if (const cairo_status_t e = cairo_status(c); e != CAIRO_STATUS_SUCCESS) {   // (a call Cairo refused: its context made again, the clips with it)
            std::fprintf(stderr, "d2dshim: Cairo: %s\n", cairo_status_to_string(e));
            cairo_destroy(c);
            s->bmp->cg = nullptr;
            s->clipsSet = false;
        }
        s->bmp->touched();
    }
    explicit operator bool() const { return c != nullptr; }
};
static void drawImageAt(cairo_t* c, cairo_surface_t* img, const Box& r, double alpha, cairo_filter_t filter)   // (its pixels to r, their edges held)
{
    const int iw = cairo_image_surface_get_width(img), ih = cairo_image_surface_get_height(img);
    if (r.width() <= 0 || r.height() <= 0 || iw <= 0 || ih <= 0) return;
    cairo_save(c);
    cairo_translate(c, r.l, r.t);
    cairo_scale(c, r.width() / iw, r.height() / ih);
    cairo_set_source_surface(c, img, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(c), filter);
    cairo_pattern_set_extend(cairo_get_source(c), CAIRO_EXTEND_PAD);
    cairo_rectangle(c, 0, 0, iw, ih);
    cairo_clip(c);
    cairo_paint_with_alpha(c, level(alpha));
    cairo_restore(c);
}
static cairo_surface_t* partOf(cairo_surface_t* img, const Box& want)   // (its pixels in want, a copy; null when none)
{
    const Box r = intersection(want, { 0, 0, (double)cairo_image_surface_get_width(img), (double)cairo_image_surface_get_height(img) });
    if (r.empty()) return nullptr;
    cairo_surface_t* part = cairo_image_surface_create(cairo_image_surface_get_format(img), (int)r.width(), (int)r.height());
    cairo_t* c = cairo_create(part);
    cairo_set_operator(c, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(c, img, -r.l, -r.t);
    cairo_paint(c);
    cairo_destroy(c);
    return part;
}
// ---- a window's frame on the graphics card (d2dshim_gl.h) --------------------------------------------------------------
static gpu::Target* gpuOf(ID2D1DeviceContext& dc)   // (the call's target there: none, a CPU bitmap's - drawn here)
{
    auto& x = ctx(dc);
    auto* g = x.surfaces.empty() || !x.surfaces.front().bmp ? nullptr : (gpu::Target*)x.surfaces.front().bmp->gpu;
    return g && g->live() ? g : nullptr;
}
static gpu::Xf xfOf(const cairo_matrix_t& m) { return { (float)m.xx, (float)m.yx, (float)m.xy, (float)m.yy, (float)m.x0, (float)m.y0 }; }
static gpu::Xf gpuXf(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world) { return xfOf(deviceOf(dc, world, ctx(dc).surfaces.front())); }
static int blendOf(ID2D1DeviceContext& dc) { return dc.blend == D2D1_PRIMITIVE_BLEND_ADD ? 1 : dc.blend == D2D1_PRIMITIVE_BLEND_COPY ? 2 : 0; }
static bool aaOf(ID2D1DeviceContext& dc) { return dc.aa != D2D1_ANTIALIAS_MODE_ALIASED; }
static gpu::Path viewOf(const Path& p) { return { p.ops.data(), p.ops.size(), p.pts.data() }; }
static gpu::Rect rectOf(const Box& b) { return { (float)b.l, (float)b.t, (float)b.width(), (float)b.height() }; }
static gpu::Brush brushOf(const Paint& p)
{
    gpu::Brush b;
    b.colour = p.colour;
    b.opacity = p.opacity;
    b.transform = xfOf(cm(p.transform));
    b.kind = p.kind == Paint::Linear ? gpu::Brush::Linear : p.kind == Paint::Radial ? gpu::Brush::Radial : p.kind == Paint::Bitmap ? gpu::Brush::Bitmap : gpu::Brush::Solid;
    b.from = p.from;
    b.to = p.to;
    b.centre = p.radial.center;
    b.rx = p.radial.radiusX;
    b.ry = p.radial.radiusY;
    b.stops = p.stops.Get();
    b.bitmap = p.bitmap.Get();
    b.wrap = p.bitmapProps.extendModeX == D2D1_EXTEND_MODE_WRAP || p.bitmapProps.extendModeY == D2D1_EXTEND_MODE_WRAP;
    b.nearest = p.bitmapProps.interpolationMode == D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
    return b;
}
#if OOIDGET_UI_GL
bool gpu::drawScene(ID2D1DeviceContext& dc, std::span<const ooidget_ui::prim::Primitive> primitives)
{
    if (!sceneSelected() || dynamic_cast<ID2D1CommandList*>(dc.target.Get()) || blendOf(dc) || !aaOf(dc)) return false;
    auto* g = gpuOf(dc);
    return g && g->primitives(primitives, gpuXf(dc, dc.transform));
}
#endif

// What the graphics card doesn't draw (text, SVG, an even-odd fill, dashes): drawn by Cairo into a patch of the frame's
// pixels - bounds (DIPs, the call's) as they land, within the clips - and that patch drawn as an image. Patches kept from
// frame to frame, by what they show (a text layout, an SVG document) and how (its colour; the transform's scale and turn,
// and where within a pixel it lands): the same text drawn again is the same texture, moved.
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
    uint64_t used = 0;
};
static auto& gPatches = *new std::unordered_map<PatchKey, KeptPatch, PatchHash>;   // (never destroyed: as svgCache)
static uint64_t gPatchFrame = 0;
// A picture too big to keep whole, as last drawn: what was seen of it - within the clip -, in tiles the card takes, for the
// transform and the clip it was drawn with. One a layout or document and colour: a still frame draws it again from these;
// a scrolled or clipped one draws them anew.
struct SeenTile {
    Box at;   // (the frame's pixels)
    ComPtr<ID2D1Bitmap1> bmp;
};
struct KeptBand {
    cairo_matrix_t dev{};
    Box seen;
    double side = 0;
    std::vector<SeenTile> tiles;
    uint64_t used = 0;
    bool shows(const cairo_matrix_t& m, const Box& s, double sd) const
    {
        const bool sameSeen = seen.l == s.l && seen.t == s.t && seen.r == s.r && seen.b == s.b;
        return std::memcmp(&dev, &m, sizeof m) == 0 && sameSeen && side == sd;
    }
};
struct BandKey {
    const void* what;
    uint64_t extra;
    bool operator==(const BandKey&) const = default;
};
struct BandHash {
    size_t operator()(const BandKey& k) const { return std::hash<const void*>{}(k.what) ^ (size_t)(k.extra * 0x9E3779B97F4A7C15ull); }
};
static auto& gBands = *new std::unordered_map<BandKey, KeptBand, BandHash>;   // (never destroyed: as gPatches)
static const int kTextGroups = 0;   // (DrawTextLayouts' patches: their key's what, their version its extra)
// (a text group's patches together, at most: a paragraph rewrapped by each size of a drag leaves one a size, and a window
//  gone still prunes none. Over it the least lately used go, never one of the frame being drawn)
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
    std::ranges::sort(old, {}, &std::pair<uint64_t, PatchKey>::first);
    for (const auto& [used, key] : old) {
        const auto it = gPatches.find(key);
        bytes -= it->second.bmp->px.size() * sizeof(uint32_t);
        gPatches.erase(it);
        if (bytes <= kMostGroupBytes) return;
    }
}
static void forgetPatches(const void* what)   // (what they showed is gone, or changed: its address may come again)
{
    for (auto it = gPatches.begin(); it != gPatches.end();) it = it->first.what == what ? gPatches.erase(it) : std::next(it);
    for (auto it = gBands.begin(); it != gBands.end();) it = it->first.what == what ? gBands.erase(it) : std::next(it);
}
static void prunePatches()   // (patches and bands unused for 2 s: gone)
{
    const auto stale = [](uint64_t used) { return gPatchFrame - used > 120; };
    for (auto it = gPatches.begin(); it != gPatches.end();) it = stale(it->second.used) ? gPatches.erase(it) : std::next(it);
    for (auto it = gBands.begin(); it != gBands.end();) it = stale(it->second.used) ? gBands.erase(it) : std::next(it);
}
static ComPtr<ID2D1Bitmap1> pixelsOf(UINT w, UINT h, D2D1_ALPHA_MODE a)   // (a bitmap of its own pixels, transparent)
{
    ComPtr<ID2D1Bitmap1> b;
    b.Attach(new ID2D1Bitmap1);
    b->w = w;
    b->h = h;
    b->alpha = a;
    b->px.assign((size_t)w * h, 0);
    return b;
}
// a patch of r (the frame's pixels) drawn by Cairo: the call's device transform, moved to the patch's origin
static ComPtr<ID2D1Bitmap1> patchOf(ID2D1DeviceContext& dc, const cairo_matrix_t& dev, const Box& r, const std::function<void(cairo_t*)>& draw)
{
    auto patch = pixelsOf((UINT)r.width(), (UINT)r.height(), D2D1_ALPHA_MODE_PREMULTIPLIED);
    cairo_t* c = contextOf(patch.Get());
    cairo_save(c);
    const cairo_matrix_t at = then(dev, translation(-r.l, -r.t));
    cairo_transform(c, &at);
    cairo_set_antialias(c, aaOf(dc) ? CAIRO_ANTIALIAS_DEFAULT : CAIRO_ANTIALIAS_NONE);
    draw(c);
    cairo_restore(c);
    patch->touched();
    return patch;
}
// (a kept picture's largest side: 4096 px, 64 MB of pixels - the cache's own bound on one picture, not a limit of Cairo's
//  or of today's cards, and never more than the card takes, its GL_MAX_TEXTURE_SIZE: GLES 3.0 promises only 2048)
constexpr double kMostKeptSide = 4096;

// what is seen of a picture too big to keep whole - within the clip -, drawn by Cairo in tiles the card takes
static std::vector<SeenTile> tilesOf(ID2D1DeviceContext& dc, const cairo_matrix_t& dev, const Box& seen, double side, const std::function<void(cairo_t*)>& draw)
{
    std::vector<SeenTile> tiles;
    for (double t = seen.t; t < seen.b; t += side)
        for (double l = seen.l; l < seen.r; l += side) {
            const Box tile{ l, t, std::min(l + side, seen.r), std::min(t + side, seen.b) };
            tiles.push_back({ tile, patchOf(dc, dev, tile, draw) });
        }
    return tiles;
}
static void drawTiles(ID2D1DeviceContext& dc, gpu::Target& g, const std::vector<SeenTile>& tiles)
{
    for (const SeenTile& t : tiles) g.image(t.bmp.Get(), rectOf(t.at), nullptr, 1, true, {}, blendOf(dc));
}
static void cpuPatch(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, const Box& bounds, const std::function<void(cairo_t*)>& draw, const void* what = nullptr, uint64_t extra = 0)
{
    gpu::Target* g = gpuOf(dc);
    const cairo_matrix_t dev = deviceOf(dc, world, ctx(dc).surfaces.front());
    if (!g || !invertible(dev)) return;
    Box whole = integral(applied(bounds, dev));
    whole = { whole.l - 2, whole.t - 2, whole.r + 2, whole.b + 2 };
    const double card = g->maxImageSide(), kept = std::min(kMostKeptSide, card);   // (card > 0: a target exists only once its card was asked)
    if (what && !whole.empty() && whole.width() <= kept && whole.height() <= kept) {   // a kept one: drawn whole (the clips cut it on the card), from its pixel's place
        PatchKey k;
        std::memset(&k, 0, sizeof k);
        k.what = what;
        k.extra = extra;
        k.a = (float)dev.xx;
        k.b = (float)dev.yx;
        k.c = (float)dev.xy;
        k.d = (float)dev.yy;
        k.fx = std::round((float)(dev.x0 - std::floor(dev.x0)) * 16) / 16;
        k.fy = std::round((float)(dev.y0 - std::floor(dev.y0)) * 16) / 16;
        auto& kp = gPatches[k];
        const bool made = !kp.bmp;
        if (made) {
            ++::d2dshim_patchMisses;
            kp.bmp = patchOf(dc, dev, whole, draw);
        }
        kp.used = gPatchFrame;
        if (made && what == &kTextGroups) trimTextGroups();   // (erasing others leaves kp where it is)
        // (where it lands now: its key fixes the transform but for whole pixels - moved by those)
        g->image(kp.bmp.Get(), rectOf(whole), nullptr, 1, true, {}, blendOf(dc));
        return;
    }
    // (not kept, or too big to keep whole - a long chapter's wrapped text: only what is seen, drawn in tiles; a big one's
    //  kept while the frames are still)
    const gpu::Rect clip = g->clipBounds();
    const Box seen = intersection(whole, { clip.x, clip.y, (double)clip.x + clip.w, (double)clip.y + clip.h });
    if (seen.width() < 1 || seen.height() < 1) return;
    if (!what) return drawTiles(dc, *g, tilesOf(dc, dev, seen, card, draw));
    KeptBand& band = gBands[{ what, extra }];
    if (!band.shows(dev, seen, card)) {
        ++::d2dshim_patchMisses;
        band = { dev, seen, card, tilesOf(dc, dev, seen, card, draw), 0 };
    }
    band.used = gPatchFrame;
    drawTiles(dc, *g, band.tiles);
}

// a path filled on c (its transform the call's), its paint's way
static void fillOn(cairo_t* c, const Path& path, bool eo, const Paint& p)
{
    addPath(c, path);
    cairo_set_fill_rule(c, eo ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING);
    if (p.kind == Paint::Solid) {
        setColour(c, p.colour.r, p.colour.g, p.colour.b, p.colour.a * opacityOf(p));
        cairo_fill(c);
    } else {
        cairo_clip(c);
        fillClipWith(c, p);
    }
}
static void fillPath(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, const Path& path, bool eo, const Paint& p)
{
    if (gpu::Target* g = gpuOf(dc)) {   // (one figure: even-odd and non-zero fill the same; several, even-odd: Cairo's, in a patch)
        if (!eo || std::count(path.ops.begin(), path.ops.end(), Path::Move) <= 1) g->fill(viewOf(path), brushOf(p), gpuXf(dc, world), aaOf(dc), blendOf(dc));
        else cpuPatch(dc, world, bounds(path), [&](cairo_t* c) { fillOn(c, path, eo, p); });
        return;
    }
    Drawing d(dc, world);
    if (d) fillOn(d.c, path, eo, p);
}
// (dashes as Cairo takes them, in stroke widths as Direct2D's: none negative, not all nothing)
static bool dashed(const ID2D1StrokeStyle* s, float width)
{
    return s && s->props.dashStyle == D2D1_DASH_STYLE_CUSTOM && !s->dashes.empty() && std::ranges::all_of(s->dashes, [](float v) { return v >= 0; }) &&
           std::ranges::any_of(s->dashes, [](float v) { return v > 0; }) && width > 0;
}
static void strokeSetup(cairo_t* c, float width, ID2D1StrokeStyle* s)
{
    cairo_set_line_width(c, std::max(0.f, width));
    cairo_line_cap_t cap = CAIRO_LINE_CAP_BUTT;
    cairo_line_join_t join = CAIRO_LINE_JOIN_MITER;
    float miter = 10;
    if (s) {
        cap = s->props.startCap == D2D1_CAP_STYLE_ROUND ? CAIRO_LINE_CAP_ROUND : s->props.startCap == D2D1_CAP_STYLE_SQUARE ? CAIRO_LINE_CAP_SQUARE : CAIRO_LINE_CAP_BUTT;
        join = s->props.lineJoin == D2D1_LINE_JOIN_ROUND ? CAIRO_LINE_JOIN_ROUND : s->props.lineJoin == D2D1_LINE_JOIN_BEVEL ? CAIRO_LINE_JOIN_BEVEL : CAIRO_LINE_JOIN_MITER;
        miter = s->props.miterLimit;
        if (dashed(s, width)) {
            std::vector<double> d;
            for (float v : s->dashes) d.push_back(v * width);
            cairo_set_dash(c, d.data(), (int)d.size(), s->props.dashOffset * width);
        }
    }
    cairo_set_line_cap(c, cap);
    cairo_set_line_join(c, join);
    cairo_set_miter_limit(c, std::max(1.f, miter));
}
// a stroke style as the graphics card's (false: dashed - the card has none; Cairo draws it, into a patch)
static bool strokeOf(const ID2D1StrokeStyle* s, float width, gpu::Stroke& out)
{
    using S = gpu::Stroke;
    out.width = width;
    if (!s) return true;
    out.cap = s->props.startCap == D2D1_CAP_STYLE_ROUND ? S::Cap::Round : s->props.startCap == D2D1_CAP_STYLE_SQUARE ? S::Cap::Square : S::Cap::Butt;
    out.join = s->props.lineJoin == D2D1_LINE_JOIN_ROUND ? S::Join::Round : s->props.lineJoin == D2D1_LINE_JOIN_BEVEL ? S::Join::Bevel : S::Join::Miter;
    out.miter = s->props.miterLimit;
    return !dashed(s, width);
}
static Box strokeBounds(const Path& p, float width, ID2D1StrokeStyle* s)   // (what its stroke covers, its own units)
{
    cairo_t* c = scratch();
    cairo_save(c);
    strokeSetup(c, width, s);
    addPath(c, p);
    Box b;
    cairo_stroke_extents(c, &b.l, &b.t, &b.r, &b.b);
    cairo_new_path(c);
    cairo_restore(c);
    return b;
}
static void strokeOn(cairo_t* c, const Path& path, float width, ID2D1StrokeStyle* style, const Paint& p)
{
    strokeSetup(c, width, style);
    addPath(c, path);
    if (p.kind == Paint::Solid) {
        setColour(c, p.colour.r, p.colour.g, p.colour.b, p.colour.a * opacityOf(p));
        cairo_stroke(c);
        return;
    }
    cairo_pattern_t* pat = patternOf(p);
    if (!pat) return;
    if (opacityLeft(p) >= 1) {
        cairo_set_source(c, pat);
        cairo_stroke(c);
    } else {   // (a bitmap's opacity: the stroke in a group, painted at it)
        cairo_push_group(c);
        cairo_set_source(c, pat);
        cairo_stroke(c);
        cairo_pop_group_to_source(c);
        cairo_paint_with_alpha(c, level(opacityLeft(p)));
    }
    cairo_pattern_destroy(pat);
}
static void strokePath(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world, const Path& path, float width, ID2D1StrokeStyle* style, const Paint& p)
{
    if (gpu::Target* g = gpuOf(dc)) {
        gpu::Stroke st;
        if (strokeOf(style, width, st)) g->stroke(viewOf(path), st, brushOf(p), gpuXf(dc, world), aaOf(dc), blendOf(dc));
        else cpuPatch(dc, world, strokeBounds(path, width, style), [&](cairo_t* c) { strokeOn(c, path, width, style, p); });
        return;
    }
    Drawing d(dc, world);
    if (d) strokeOn(d.c, path, width, style, p);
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
struct Svg {
    NSVGimage* image = nullptr;
    // its <image>s' pictures, by their shapes, decoded as it is parsed (null: one that can't be: nothing drawn)
    std::unordered_map<const NSVGshape*, cairo_surface_t*> pictures;
    ~Svg()
    {
        forgetPatches(this);
        for (const auto& [shape, pic] : pictures)
            if (pic) cairo_surface_destroy(pic);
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
// an <image>'s picture: a base64 data: URL's bytes ("data:image/png;base64,iVBOR...") decoded as stb_image reads them
// (PNG, JPEG...), premultiplied for cairo, at most kMaxPicture a side; null for any other href (a file's, the
// network's: never read) or a picture it can't read
static std::vector<unsigned char> dataUrlBytes(std::string_view href)
{
    const size_t comma = href.find(',');
    if (href.rfind("data:", 0) != 0 || comma == std::string_view::npos || comma < 7 || href.substr(comma - 7, 7) != ";base64") return {};
    std::vector<unsigned char> out;
    out.reserve((href.size() - comma) * 3 / 4);
    uint32_t acc = 0;
    int bits = 0;
    for (const char ch : href.substr(comma + 1)) {
        const char* const kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        const char* at = ch ? std::strchr(kDigits, ch) : nullptr;
        if (!at) continue;   // (padding, spaces, line breaks)
        acc = (acc << 6) | (uint32_t)(at - kDigits);
        if ((bits += 6) >= 8) out.push_back((unsigned char)(acc >> (bits -= 8)));
    }
    return out;
}
static cairo_surface_t* decodedPicture(const char* href)
{
    constexpr int kMaxPicture = 4096;
    const std::vector<unsigned char> bytes = dataUrlBytes(href);
    int w = 0, h = 0, comps = 0;
    stbi_uc* rgba = bytes.empty() ? nullptr : stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &comps, 4);
    if (!rgba) return nullptr;
    cairo_surface_t* pic = w <= kMaxPicture && h <= kMaxPicture ? cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h) : nullptr;
    auto* px = pic && cairo_surface_status(pic) == CAIRO_STATUS_SUCCESS ? (uint32_t*)cairo_image_surface_get_data(pic) : nullptr;
    if (px) {
        const int stride = cairo_image_surface_get_stride(pic) / 4;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const stbi_uc* q = &rgba[((size_t)y * w + x) * 4];
                const auto pre = [a = q[3]](stbi_uc v) { return (uint32_t)((v * a + 127) / 255); };
                px[(size_t)y * stride + x] = ((uint32_t)q[3] << 24) | (pre(q[0]) << 16) | (pre(q[1]) << 8) | pre(q[2]);
            }
        cairo_surface_mark_dirty(pic);
    } else if (pic) {
        cairo_surface_destroy(std::exchange(pic, nullptr));   // (cairo couldn't make it: nothing drawn)
    }
    stbi_image_free(rgba);
    return pic;
}
static std::shared_ptr<Svg> parse(const ID2D1SvgDocument& d)
{
    std::string text = ooidget::render::expandUses(withRootAttribute(withRootAttribute(d.text, "stroke", d.stroke), "fill", d.fill));   // (nanosvg draws no <use>)
    auto s = std::make_shared<Svg>();
    std::vector<char> buf(text.begin(), text.end());
    buf.push_back(0);
    s->image = nsvgParse(buf.data(), "px", 96);
    if (!s->image) return nullptr;
    for (const NSVGshape* sh = s->image->shapes; sh; sh = sh->next)
        if (sh->image) s->pictures[sh] = decodedPicture(sh->image);   // (its <image>s' pictures: decoded now, read while drawn)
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
static void svgFigure(Path& to, const NSVGpath* p, bool reversed)   // (one of nanosvg's paths, closed; turned round when reversed)
{
    const int n = (p->npts - 1) / 3;
    const float* q = p->pts;
    if (!reversed) {
        to.moveTo(q[0], q[1]);
        for (int i = 0; i < n; ++i) {
            const float* c = &q[(1 + 3 * i) * 2];
            to.curveTo(c[0], c[1], c[2], c[3], c[4], c[5]);
        }
    } else {
        to.moveTo(q[6 * n], q[6 * n + 1]);
        for (int i = n - 1; i >= 0; --i) {
            const float* c = &q[(1 + 3 * i) * 2];
            to.curveTo(c[2], c[3], c[0], c[1], c[-2], c[-1]);
        }
    }
    to.close();
}
static bool svgPositive(const NSVGpath* p)   // (its points' signed area not negative: which way round it goes)
{
    double sum = 0;
    for (int m = 0; m + 1 < p->npts; ++m) sum += (double)p->pts[m * 2] * p->pts[m * 2 + 3] - (double)p->pts[m * 2 + 2] * p->pts[m * 2 + 1];
    return sum >= 0;
}
// one clip shape's figures added to area (an even-odd one's within an odd number of its others turned round)
static void addSvgClipShape(Path& area, const NSVGshape* k)
{
    std::vector<NSVGpath*> figs;
    for (NSVGpath* p = k->paths; p; p = p->next)
        if (p->npts >= 4) figs.push_back(p);
    std::vector<Path> alone;
    if (k->fillRule == NSVG_FILLRULE_EVENODD && figs.size() > 1)
        for (NSVGpath* p : figs) svgFigure(alone.emplace_back(), p, false);
    for (size_t i = 0; i < figs.size(); ++i) {
        int depth = 0;
        if (!alone.empty())
            for (size_t j = 0; j < figs.size(); ++j)
                if (j != i && contains(alone[j], figs[i]->pts[0], figs[i]->pts[1], false)) ++depth;
        // (even-odd: the outer ones one way, those within the other; non-zero as they were drawn)
        svgFigure(area, figs[i], !alone.empty() && svgPositive(figs[i]) != (depth % 2 == 0));
    }
}
// A clip's area as one path to fill non-zero (the shapes of the clipPath it refers to, nanosvg's clips, placed as it
// says): an even-odd shape's figures within an odd number of its others turned round - holes (a ring: two circles) - as
// non-zero takes them. Empty for no such clip.
static Path svgClipArea(NSVGimage* im, const char* number, size_t len)
{
    Path area;
    const NSVGclipRef* ref = nsvgClipRef(im, number, len);
    if (!ref) return area;
    for (NSVGshape* k = im->clips; k; k = k->next)
        if (std::strcmp(k->clipOwner, ref->id) == 0) addSvgClipShape(area, k);
    const float* t = ref->xform;
    for (size_t i = 0; i + 1 < area.pts.size(); i += 2) {
        const double x = area.pts[i], y = area.pts[i + 1];
        area.pts[i] = t[0] * x + t[2] * y + t[4];
        area.pts[i + 1] = t[1] * x + t[3] * y + t[5];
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
static void svgColour(cairo_t* c, unsigned v, float opacity) { setColour(c, (v & 255) / 255.0, ((v >> 8) & 255) / 255.0, ((v >> 16) & 255) / 255.0, ((v >> 24) & 255) / 255.0 * opacity); }
static cairo_pattern_t* svgGradient(const NSVGpaint& paint, float opacity)   // (null: none to draw)
{
    const NSVGgradient* g = paint.gradient;
    if (!g || g->nstops <= 0) return nullptr;
    cairo_pattern_t* pat = paint.type == NSVG_PAINT_LINEAR_GRADIENT ? cairo_pattern_create_linear(0, 0, 0, 1) : cairo_pattern_create_radial(g->fx, g->fy, 0, 0, 0, 1);
    for (int i = 0; i < g->nstops; ++i) {
        const unsigned v = g->stops[i].color;
        cairo_pattern_add_color_stop_rgba(pat, g->stops[i].offset, (v & 255) / 255.0, ((v >> 8) & 255) / 255.0, ((v >> 16) & 255) / 255.0, ((v >> 24) & 255) / 255.0 * opacity);
    }
    cairo_pattern_set_extend(pat, CAIRO_EXTEND_PAD);
    // (nanosvg's xform takes a point to the gradient's own space: a pattern's matrix as it is)
    const cairo_matrix_t m = { g->xform[0], g->xform[1], g->xform[2], g->xform[3], g->xform[4], g->xform[5] };
    if (!invertible(m)) {
        cairo_pattern_destroy(pat);
        return nullptr;
    }
    cairo_pattern_set_matrix(pat, &m);
    return pat;
}
// a shape's paint (its fill or stroke) as the source: false when there is none to draw
static bool svgSource(cairo_t* c, const NSVGpaint& paint, float opacity)
{
    if (paint.type == NSVG_PAINT_COLOR) {
        svgColour(c, paint.color, opacity);
        return true;
    }
    cairo_pattern_t* pat = svgGradient(paint, opacity);
    if (!pat) return false;
    cairo_set_source(c, pat);
    cairo_pattern_destroy(pat);
    return true;
}
static Path svgShapePath(const NSVGshape* sh)   // (its paths' cubic curves, those closed closed)
{
    Path path;
    for (NSVGpath* p = sh->paths; p; p = p->next) {
        if (p->npts < 1) continue;
        path.moveTo(p->pts[0], p->pts[1]);
        for (int i = 1; i + 2 < p->npts; i += 3) {
            const float* q = &p->pts[i * 2];
            path.curveTo(q[0], q[1], q[2], q[3], q[4], q[5]);
        }
        if (p->closed) path.close();
    }
    return path;
}
static void strokeSvgShape(cairo_t* c, const NSVGshape* sh, const Path& path)   // (its source set: its line's width, caps, joins, dashes)
{
    cairo_save(c);
    cairo_set_line_width(c, sh->strokeWidth);
    cairo_set_line_cap(c, sh->strokeLineCap == NSVG_CAP_ROUND ? CAIRO_LINE_CAP_ROUND : sh->strokeLineCap == NSVG_CAP_SQUARE ? CAIRO_LINE_CAP_SQUARE : CAIRO_LINE_CAP_BUTT);
    cairo_set_line_join(c, sh->strokeLineJoin == NSVG_JOIN_ROUND ? CAIRO_LINE_JOIN_ROUND : sh->strokeLineJoin == NSVG_JOIN_BEVEL ? CAIRO_LINE_JOIN_BEVEL : CAIRO_LINE_JOIN_MITER);
    cairo_set_miter_limit(c, std::max(1.f, sh->miterLimit));
    const std::vector<double> dash(sh->strokeDashArray, sh->strokeDashArray + sh->strokeDashCount);
    if (std::ranges::any_of(dash, [](double v) { return v > 0; }) && std::ranges::all_of(dash, [](double v) { return v >= 0; })) cairo_set_dash(c, dash.data(), (int)dash.size(), sh->strokeDashOffset);
    addPath(c, path);
    cairo_stroke(c);
    cairo_restore(c);
}
static void drawSvgShape(cairo_t* c, const NSVGshape* sh)
{
    const Path path = svgShapePath(sh);
    if (sh->fill.type != NSVG_PAINT_NONE && svgSource(c, sh->fill, sh->opacity)) {
        addPath(c, path);
        cairo_set_fill_rule(c, sh->fillRule == NSVG_FILLRULE_EVENODD ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING);
        cairo_fill(c);
    }
    if (sh->stroke.type != NSVG_PAINT_NONE && sh->strokeWidth > 0 && svgSource(c, sh->stroke, sh->opacity)) strokeSvgShape(c, sh, path);
}
// an <image> shape: its picture (decoded once, as its document was parsed - an app's icon drawn every frame) stretched to
// its box (preserveAspectRatio aside: our icons' boxes are their pictures'), under the transform it was in, at its opacity
static void drawSvgImage(cairo_t* c, const Svg& svg, const NSVGshape* sh)
{
    const auto it = svg.pictures.find(sh);
    cairo_surface_t* pic = it != svg.pictures.end() ? it->second : nullptr;
    if (!pic) return;
    const float* t = sh->xform;
    cairo_matrix_t m;
    cairo_matrix_init(&m, t[0], t[1], t[2], t[3], t[4], t[5]);
    cairo_save(c);
    cairo_transform(c, &m);
    drawImageAt(c, pic, { sh->imageBox[0], sh->imageBox[1], sh->imageBox[0] + sh->imageBox[2], sh->imageBox[1] + sh->imageBox[3] }, sh->opacity, CAIRO_FILTER_GOOD);
    cairo_restore(c);
}
static void drawSvg(cairo_t* c, const Svg& svg, D2D1_SIZE_F viewport)
{
    NSVGimage* im = svg.image;
    if (!im || im->width <= 0 || im->height <= 0) return;
    const float k = std::min(viewport.width / im->width, viewport.height / im->height);   // (xMidYMid meet)
    if (!(k > 0)) return;
    cairo_translate(c, (viewport.width - im->width * k) / 2, (viewport.height - im->height * k) / 2);
    cairo_scale(c, k, k);
    for (NSVGshape* sh = im->shapes; sh; sh = sh->next) {
        if (!(sh->flags & NSVG_FLAGS_VISIBLE)) continue;
        cairo_save(c);
        // its clip paths (clip-path="url(#id)", its groups' too): each cuts it (an empty or unknown one: nothing shows)
        for (auto [id, n] : svgClipIds(sh->clipPath)) {
            const Path clip = svgClipArea(im, id, n);
            if (!clip.empty()) addPath(c, clip);
            else cairo_rectangle(c, 0, 0, 0, 0);
            cairo_clip(c);
        }
        if (sh->image) drawSvgImage(c, svg, sh);
        else drawSvgShape(c, sh);
        cairo_restore(c);
    }
}

// ---- fonts ---------------------------------------------------------------------------------------------------------
// FreeType's library and fontconfig's configuration: one caller at a time (faces made and dropped, families matched)
static std::mutex& fontLock()
{
    static auto& m = *new std::mutex;
    return m;
}
static FT_Library library()   // (under fontLock)
{
    static FT_Library lib = [] {
        FT_Library l = nullptr;
        FT_Init_FreeType(&l);
        return l;
    }();
    return lib;
}
typedef std::shared_ptr<const std::vector<BYTE>> Bytes;
// a face in a font file: the file's bytes (held while a font of it is), its index there, its family, weight and whether it
// is italic
struct Face {
    Bytes bytes;
    int index = 0;
    std::wstring family;
    int weight = 400;
    bool italic = false;
};
static std::optional<std::pair<FT_Var_Axis, FT_UInt>> weightAxis(FT_Face ft)   // (a variable face's: the axis and its index; under fontLock)
{
    FT_MM_Var* mm = nullptr;
    if (!FT_HAS_MULTIPLE_MASTERS(ft) || FT_Get_MM_Var(ft, &mm)) return {};
    std::optional<std::pair<FT_Var_Axis, FT_UInt>> out;
    for (FT_UInt i = 0; i < mm->num_axis; ++i)
        if (mm->axis[i].tag == FT_MAKE_TAG('w', 'g', 'h', 't')) out = { mm->axis[i], i };
    FT_Done_MM_Var(library(), mm);
    return out;
}
// the faces in a font file: each one's family (FreeType's - the typographic one, as CoreText names it) and its weight (a
// variable face's: its weight axis' default)
static std::vector<Face> facesIn(const Bytes& bytes)
{
    std::vector<Face> out;
    std::lock_guard lock(fontLock());
    for (FT_Long i = 0, n = 1; i < n; ++i) {
        FT_Face ft = nullptr;
        if (FT_New_Memory_Face(library(), bytes->data(), (FT_Long)bytes->size(), i, &ft)) break;
        n = ft->num_faces;
        Face f{ bytes, (int)i, wide(ft->family_name ? ft->family_name : "") };
        if (auto* os2 = (TT_OS2*)FT_Get_Sfnt_Table(ft, FT_SFNT_OS2)) f.weight = os2->usWeightClass;
        if (auto axis = weightAxis(ft)) f.weight = (int)std::lround(axis->first.def / 65536.0);
        f.italic = (ft->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
        FT_Done_Face(ft);
        out.push_back(std::move(f));
    }
    return out;
}

// ---- the installed fonts: fontconfig's, followed while the app runs ------------------------------------------------
// a font file read (by path): its bytes, and its date and size when read - one unchanged is kept from one configuration
// to the next, the same bytes: the fonts already made of it (a font's fallbacks) are found again, not made anew
struct FontFile {
    Bytes bytes;
    int64_t mtime = 0;
    int64_t size = -1;
    bool current = true;   // (asked for in this configuration: a file carried over is checked first)
};
// fontconfig's configuration, and what was worked out from it: the font files read, coveringFace's sorted lists
// (FcFontSort's, by family and weight) and its answers (by family, weight and character). Made again when the installed
// fonts change (refreshFonts); the fonts made from it keep their files' bytes (under fontLock)
struct FontSetup {
    FcConfig* config = nullptr;
    std::unordered_map<std::string, FontFile> files;
    std::map<std::pair<std::wstring, int>, FcFontSet*> sorted;
    std::map<std::tuple<std::wstring, int, uint32_t>, std::optional<Face>> found;
    uint64_t fingerprint = 0;   // (what it was made from, as it was: fontsLook's; 0 - changed while it loaded: made again)
    FontSetup();
    ~FontSetup()
    {
        for (auto& [key, set] : sorted)
            if (set) FcFontSetDestroy(set);
        if (config) FcConfigDestroy(config);
    }
};
constexpr int64_t kFontsCheckNs = 1'000'000'000;   // (the installed fonts checked for a change at most once a second)
// (a change dated this little before a configuration began loading counts as made while it loaded - a file system's
// coarse clock may date it a little early: the configuration is made again at the next check, once)
constexpr int64_t kLoadMarginNs = 50'000'000;
static std::atomic<int64_t> fontsChecked{ 0 };   // (when they were last: the steady clock's ns)
static std::atomic<unsigned> fontsGeneration{ 0 };   // (moved by each new configuration swapped in)
static std::atomic<size_t> fontsAlive{ 0 };   // (Fonts made and not yet released: d2dshimFontCounts')
static int64_t nsOf(const timespec& t) { return (int64_t)t.tv_sec * 1'000'000'000 + t.tv_nsec; }
static int64_t steadyNs() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static int64_t realNs()   // (the clock the file system dates changes by)
{
    timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    return nsOf(now);
}
// What a configuration was made from, as it is now: the modification times (ns) of its files (conf.d's folders among
// them - a font turned off is a file written there) and of its fonts' folders (one not there yet - ~/Library/Fonts
// before the first font installed - counts as such), folded into one fingerprint (FNV-1a). Any change to one, forward
// or back, changes it; a date in the future - a clock set back, an archive's dates - is only a date: while it stays,
// nothing is made again (fontconfig's FcConfigUptoDate guards the same case: OLPC #6046). FcConfigUptoDate itself
// isn't used: it compares whole seconds, and misses for good a font installed in the second it last checked.
// recent: one dated between since and until (the load's window)
struct FontsLook {
    uint64_t fingerprint = 14695981039346656037ull;
    bool recent = false;
};
static void lookAt(FontsLook& look, FcStrList* list, int64_t since, int64_t until)
{
    struct stat st;
    for (FcChar8* path; list && (path = FcStrListNext(list));) {
        const int64_t t = stat((const char*)path, &st) == 0 ? nsOf(st.st_mtim) : -1;
        look.recent = look.recent || (t >= since && t <= until);
        look.fingerprint = (look.fingerprint ^ (uint64_t)t) * 1099511628211ull;
    }
    if (list) FcStrListDone(list);
}
static FontsLook fontsLook(FcConfig* config, int64_t since = 1, int64_t until = 0)
{
    FontsLook look;
    lookAt(look, FcConfigGetConfigFiles(config), since, until);
    lookAt(look, FcConfigGetConfigDirs(config), since, until);
    lookAt(look, FcConfigGetFontDirs(config), since, until);
    return look;
}
FontSetup::FontSetup()
{
    const int64_t began = realNs() - kLoadMarginNs;
    config = FcInitLoadConfigAndFonts();
    const FontsLook look = fontsLook(config, began, realNs());
    fingerprint = look.recent ? 0 : look.fingerprint;
    fontsChecked = steadyNs();
}
static std::unique_ptr<FontSetup>& fontSetup()   // (under fontLock)
{
    static auto& setup = *new std::unique_ptr<FontSetup>(new FontSetup);
    return setup;
}
static FcConfig* fontConfig() { return fontSetup()->config; }   // (under fontLock)
static bool fontsCheckDue() { return steadyNs() - fontsChecked.load(std::memory_order_relaxed) >= kFontsCheckNs; }
// The installed fonts checked for a change, at most once a second, as a lookup comes: a font installed, removed or
// turned off while the app runs. Changed, a configuration loaded anew is swapped in, the old one and what was worked
// out from it dropped with it (FcFontSort's lists, the answers), and the generation moves - each Font finds its
// fallbacks again, a Canvas makes its text formats again. The files read in it are carried over, each checked when
// next asked (fileBytes); one not asked for in it goes (under fontLock)
static void refreshFonts()
{
    if (!fontsCheckDue()) return;
    std::unique_ptr<FontSetup>& setup = fontSetup();
    fontsChecked = steadyNs();
    if (fontsLook(setup->config).fingerprint == setup->fingerprint) return;
    auto next = std::make_unique<FontSetup>();   // (the new one loaded before the old one goes)
    for (auto& [path, file] : setup->files)
        if (file.current) next->files.emplace(path, FontFile{ file.bytes, file.mtime, file.size, false });
    setup = std::move(next);
    ++fontsGeneration;
}
// the installed fonts' generation, checked first when a check is due (the lock only then: asked for each format, each
// fallback, it stays cheap)
static unsigned fontsGenerationNow()
{
    if (fontsCheckDue()) {
        std::lock_guard lock(fontLock());
        refreshFonts();
    }
    return fontsGeneration.load();
}
// A system font file's bytes: read once, and kept while it is unchanged - across configurations too (under fontLock)
static Bytes fileBytes(const char* path)
{
    auto& files = fontSetup()->files;
    auto it = files.find(path);
    if (it != files.end() && it->second.current) return it->second.bytes;
    struct stat st;
    const bool there = stat(path, &st) == 0;
    if (it != files.end() && there && it->second.mtime == nsOf(st.st_mtim) && it->second.size == (int64_t)st.st_size) {
        it->second.current = true;   // (carried over from the configuration before, unchanged)
        return it->second.bytes;
    }
    std::vector<BYTE> b;
    if (FILE* f = std::fopen(path, "rb")) {
        char buf[65536];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) b.insert(b.end(), buf, buf + n);
        std::fclose(f);
    }
    Bytes bytes = b.empty() ? nullptr : std::make_shared<const std::vector<BYTE>>(std::move(b));
    files[path] = FontFile{ bytes, there ? nsOf(st.st_mtim) : 0, there ? (int64_t)st.st_size : -1 };
    return bytes;
}
// a font fontconfig gave as a face: its file's bytes, its index, family and weight (under fontLock)
static std::optional<Face> faceOf(FcPattern* font, int weight)
{
    FcChar8 *file = nullptr, *s = nullptr;
    int index = 0, fcWeight = 0;
    if (FcPatternGetString(font, FC_FILE, 0, &file) != FcResultMatch) return {};
    Bytes b = fileBytes((const char*)file);
    if (!b) return {};
    FcPatternGetInteger(font, FC_INDEX, 0, &index);
    Face out{ b, index & 0xffff, {}, weight };   // (a named instance's number above: the weight axis set instead, as asked)
    if (FcPatternGetString(font, FC_FAMILY, 0, &s) == FcResultMatch) out.family = wide((const char*)s);
    if (FcPatternGetInteger(font, FC_WEIGHT, 0, &fcWeight) == FcResultMatch) out.weight = FcWeightToOpenType(fcWeight);
    return out;
}
static bool hasChar(FcPattern* font, uint32_t ch)
{
    FcCharSet* has = nullptr;
    return FcPatternGetCharSet(font, FC_CHARSET, 0, &has) == FcResultMatch && FcCharSetHasChar(has, ch);
}
// a family at a weight, upright or italic, as fontconfig is asked for it (under fontLock)
static FcPattern* wanted(FcConfig* config, const std::wstring& family, int weight, bool italic = false)
{
    FcPattern* want = FcPatternCreate();
    FcPatternAddString(want, FC_FAMILY, (const FcChar8*)utf8(family).c_str());
    FcPatternAddInteger(want, FC_WEIGHT, FcWeightFromOpenType(weight));
    FcPatternAddInteger(want, FC_SLANT, italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
    FcPatternAddBool(want, FC_SCALABLE, FcTrue);
    FcConfigSubstitute(config, want, FcMatchPattern);
    FcDefaultSubstitute(want);
    return want;
}
// The face a character falls back to for a family at a weight: the first in fontconfig's order of preference for the
// family that has it (FcFontSort's, as Pango finds one: a match alone would be the family's own face, which may not
// have it - an emoji asked of the sans serif). The sorted list is made once per family and weight and kept; each
// character's answer is kept too, whatever the size asked - a picker's hundreds of emoji, at a grid's size and a
// detail's, sort the faces once (both until the installed fonts change: FontSetup's; under fontLock)
static std::optional<Face> coveringFace(const std::wstring& family, int weight, uint32_t ch)
{
    auto& found = fontSetup()->found;
    if (auto it = found.find({ family, weight, ch }); it != found.end()) return it->second;
    FcFontSet*& set = fontSetup()->sorted[{ family, weight }];
    if (!set) {
        FcPattern* want = wanted(fontConfig(), family, weight);
        FcResult result;
        set = FcFontSort(fontConfig(), want, FcTrue, nullptr, &result);
        FcPatternDestroy(want);
    }
    std::optional<Face> out;
    for (int i = 0; set && i < set->nfont && !out; ++i)
        if (hasChar(set->fonts[i], ch)) out = faceOf(set->fonts[i], weight);
    return found[{ family, weight, ch }] = out;
}
// An installed face, as fontconfig matches it: the family's nearest this weight and slant (exact: that family's alone, else what
// it falls back to), or - for a character, `ch` - the face it falls back to for it (coveringFace); none when none has it.
// The installed fonts as they are now: checked for a change first (refreshFonts)
static std::optional<Face> systemFace(const std::wstring& family, int weight, bool exact, uint32_t ch = 0, bool italic = false)
{
    std::lock_guard lock(fontLock());
    refreshFonts();
    if (ch) return coveringFace(family, weight, ch);
    FcPattern* want = wanted(fontConfig(), family, weight, italic);
    FcResult result;
    std::optional<Face> out;
    if (FcPattern* got = FcFontMatch(fontConfig(), want, &result)) {
        bool named = !exact;
        FcChar8* s = nullptr;
        for (int i = 0; !named && FcPatternGetString(got, FC_FAMILY, i, &s) == FcResultMatch; ++i) named = sameName(wide((const char*)s), family);
        if (named) out = faceOf(got, weight);
        FcPatternDestroy(got);
    }
    FcPatternDestroy(want);
    return out;
}

// A face at a size (and a variable one's at a weight), as a CTFont: Cairo's face to draw it, HarfBuzz's to shape it, its
// line metrics; and the faces it falls back to for characters it has not, found as they are asked for
#if OOIDGET_UI_GL
static std::atomic<uint64_t> sceneFontId{ 0 };
#endif
struct Font : Counted {
#if OOIDGET_UI_GL
    const uint64_t sceneId = ++sceneFontId;
    bool color = false;
#endif
    const void* file = nullptr;   // (which face it is: its file's bytes, its index)
    int index = 0;
    cairo_font_face_t* face = nullptr;
    cairo_font_options_t* options = nullptr;
    cairo_scaled_font_t* scaled = nullptr;   // (at its size, untransformed: its glyphs' ink; null at no size)
    hb_font_t* hb = nullptr;
    float size = 12, scale = 1;   // (scale: the face's units, HarfBuzz's, to pixels)
    float ascent = 0, descent = 0, leading = 0;
    int weight = 400;
    std::mutex fallbackLock;
    std::unordered_map<uint32_t, Font*> fallbacks;   // (by character: null, no face has it)
    unsigned fallbacksGeneration = 0;   // (the installed fonts' generation the fallbacks were found in)
    std::vector<Font*> fallbackFonts;   // (every one found, kept while this font is: laid out lines' glyphs point at them)
    Font() { ++fontsAlive; }
    ~Font() override
    {
        --fontsAlive;
        for (Font* f : fallbackFonts) release(f);
        if (scaled) cairo_scaled_font_destroy(scaled);
        cairo_font_options_destroy(options);
        hb_font_destroy(hb);
        cairo_font_face_destroy(face);
    }
};
static cairo_user_data_key_t ftFaceKey;
struct FtFace {   // (Cairo's face's FreeType face, and the bytes it reads: freed with it)
    FT_Face ft;
    Bytes bytes;
};
static Font* fontOf(const Face& from, float size, int weight)
{
    FT_Face ft = nullptr;
    std::string variations;
    {
        std::lock_guard lock(fontLock());
        if (FT_New_Memory_Face(library(), from.bytes->data(), (FT_Long)from.bytes->size(), from.index, &ft)) return nullptr;
        if (auto axis = weightAxis(ft)) {   // a variable face: its weight axis set, the others (its optical size) their defaults
            FT_MM_Var* mm = nullptr;
            FT_Get_MM_Var(ft, &mm);
            std::vector<FT_Fixed> coords(mm->num_axis);
            for (FT_UInt i = 0; i < mm->num_axis; ++i) coords[i] = mm->axis[i].def;
            coords[axis->second] = std::clamp((FT_Fixed)weight * 65536, axis->first.minimum, axis->first.maximum);
            FT_Set_Var_Design_Coordinates(ft, mm->num_axis, coords.data());
            variations = "wght=" + std::to_string(coords[axis->second] / 65536.0);
            FT_Done_MM_Var(library(), mm);
        }
    }
    auto* f = new Font;
#if OOIDGET_UI_GL
    f->color = FT_HAS_COLOR(ft);
#endif
    f->file = from.bytes.get();
    f->index = from.index;
    f->size = size;
    f->weight = weight;
    f->face = cairo_ft_font_face_create_for_ft_face(ft, 0);
    cairo_font_face_set_user_data(f->face, &ftFaceKey, new FtFace{ ft, from.bytes }, [](void* p) {
        auto* h = (FtFace*)p;
        {
            std::lock_guard lock(fontLock());
            FT_Done_Face(h->ft);
        }
        delete h;
    });
    const double k = size / ft->units_per_EM;   // (the face's horizontal header's, as CoreText's)
    f->ascent = (float)(ft->ascender * k);
    f->descent = (float)(-ft->descender * k);
    f->leading = (float)std::max(0.0, (ft->height - ft->ascender + ft->descender) * k);
    f->options = cairo_font_options_create();   // (outlines as they are, as CoreText's: no hinting, positions unrounded)
    cairo_font_options_set_hint_style(f->options, CAIRO_HINT_STYLE_NONE);
    cairo_font_options_set_hint_metrics(f->options, CAIRO_HINT_METRICS_OFF);
    cairo_font_options_set_antialias(f->options, CAIRO_ANTIALIAS_GRAY);
    if (!variations.empty()) cairo_font_options_set_variations(f->options, variations.c_str());
    if (size > 0) {
        cairo_matrix_t at, none;
        cairo_matrix_init_scale(&at, size, size);
        cairo_matrix_init_identity(&none);
        f->scaled = cairo_scaled_font_create(f->face, &at, &none, f->options);
    }
    hb_blob_t* blob = hb_blob_create((const char*)from.bytes->data(), (unsigned)from.bytes->size(), HB_MEMORY_MODE_READONLY, new Bytes(from.bytes), [](void* p) { delete (Bytes*)p; });
    hb_face_t* hf = hb_face_create(blob, (unsigned)from.index);
    const int upem = (int)hb_face_get_upem(hf);
    f->hb = hb_font_create(hf);
    hb_face_destroy(hf);
    hb_blob_destroy(blob);
    hb_font_set_scale(f->hb, upem, upem);
    f->scale = size / (float)upem;
    hb_variation_t v;
    if (!variations.empty() && hb_variation_from_string(variations.c_str(), -1, &v)) hb_font_set_variations(f->hb, &v, 1);
    return f;
}
static Font* fontFor(const std::wstring& family, IDWriteFontCollection* from, int weight, float size, bool italic)
{
    if (from && from->system) from = nullptr;   // (the system's: fontconfig's lookup below)
    if (from) {   // a built-in face: by its family and slant, the weight on its axis (a variable face) or the nearest of its faces
        const Face* best = nullptr;
        const auto apart = [&](const Face& f) { return std::pair(f.italic != italic, std::abs(f.weight - weight)); };
        for (size_t i = 0; i < from->faces.size(); ++i) {
            auto* face = (const Face*)from->faces[i];
            if (sameName(from->families[i], family) && (!best || apart(*face) < apart(*best))) best = face;
        }
        if (best) return fontOf(*best, size, weight);
    }
    if (!family.empty() && !sameName(family, L"Segoe UI"))   // a system face by name (a code font)
        if (auto face = systemFace(family, weight, true, 0, italic)) return fontOf(*face, size, weight);
    if (auto face = systemFace(L"sans-serif", weight, false, 0, italic)) return fontOf(*face, size, weight);   // the UI's own: the system's sans serif (Segoe UI's place)
    return nullptr;
}
// the font this one falls back to for a character it has not (the system's face for it, at its size and weight), or null
// - emoji: an emoji's (fontconfig's "emoji" family first: its colour face - Noto Color Emoji -, before a sans serif's
// black and white one). The installed fonts changed since they were found (d2dshimFontsGeneration), they are found again
static Font* fallbackFor(Font* f, uint32_t ch, bool emoji = false)
{
    std::lock_guard lock(f->fallbackLock);
    if (const unsigned now = fontsGenerationNow(); f->fallbacksGeneration != now) {   // (checked even when all is cached)
        f->fallbacks.clear();
        f->fallbacksGeneration = now;
    }
    const uint32_t key = ch | (emoji ? 0x80000000u : 0);   // (code points end at 0x10ffff: the top bit free)
    if (auto it = f->fallbacks.find(key); it != f->fallbacks.end()) return it->second;
    Font* found = nullptr;
    if (auto face = systemFace(emoji ? L"emoji" : L"sans-serif", f->weight, false, ch)) {
        for (Font* g : f->fallbackFonts)
            if (g->file == face->bytes.get() && g->index == face->index) found = g;
        if (!found && (found = fontOf(*face, f->size, f->weight))) f->fallbackFonts.push_back(found);
    }
    return f->fallbacks[key] = found;
}

// ---- text ----------------------------------------------------------------------------------------------------------
struct Glyph {
    Font* font;
    uint32_t index, cluster;   // (its glyph, and its cluster's first character in the paragraph)
    float advance, dx, dy;   // (pixels: the pen's move, its offset from the pen - dy up)
    float x = 0;   // (where the pen is, in its line)
};
// a paragraph shaped: its glyphs in order, each character's part of the advances, its clusters' starts
struct Para {
    std::wstring_view text;
    std::vector<uint32_t> codes;   // (its code points - a UTF-16 surrogate pair one, as the core gives text - for HarfBuzz)
    std::vector<size_t> at;   // (each code point's character in text: its first unit)
    std::vector<Glyph> glyphs;
    std::vector<float> advance;   // (by character: its cluster's advance on its first, nothing on the others)
    std::vector<bool> clusterStart;
};
struct Line {
    std::vector<Glyph> glyphs;
    size_t start = 0, length = 0;   // (its characters, the paragraph's)
    float width = 0, widthWithSpace = 0;
};
struct Lines {
    std::vector<Line> lines;
    float ascent = 0, descent = 0, leading = 0;
};
static bool isSpace(wchar_t c) { return c == ' ' || c == '\t' || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x205f || c == 0x3000; }
static bool joins(uint32_t c)   // (a mark, a joiner, a variation selector: in the font of what it follows)
{
    switch (hb_unicode_general_category(hb_unicode_funcs_get_default(), c)) {
    case HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK:
    case HB_UNICODE_GENERAL_CATEGORY_FORMAT: return true;
    default: return (c >= 0xfe00 && c <= 0xfe0f) || (c >= 0xe0100 && c <= 0xe01ef);
    }
}
// The font a character is drawn in: what joins the character before it (a mark, a joiner, a selector, a tag) in that
// one's - so an emoji's sequence (a family joined by zero-width joiners, a subdivision's flag and its tags) is shaped
// whole, in one face -; an emoji in the system's emoji face; else the base's when it has it, or the face it falls back to
static Font* fontForChar(Font* base, Font* previous, uint32_t c, uint32_t next)
{
    if (isSpace((wchar_t)c) || c < 0x20) return base;
    if (previous && joins(c)) return previous;
    if (d2dshim::emojiPresentation(c, next))
        if (Font* f = fallbackFor(base, c, true)) return f;
    hb_codepoint_t g = 0;
    if (hb_font_get_nominal_glyph(base->hb, c, &g)) return base;
    Font* f = fallbackFor(base, c);
    return f ? f : base;
}
// a paragraph's code points: the core gives its text in UTF-16 even where wchar_t is wider (CoreDetail's wide), so a
// surrogate pair is one - past the basic plane: most emoji -; a code point already whole is one too
static void decodeText(Para& P)
{
    const std::wstring_view t = P.text;
    for (size_t i = 0; i < t.size(); ++i) {
        uint32_t c = (uint32_t)t[i];
        P.at.push_back(i);
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < t.size() && ((uint32_t)t[i + 1] & 0xfc00) == 0xdc00) c = 0x10000 + ((c - 0xd800) << 10) + ((uint32_t)t[++i] - 0xdc00);
        P.codes.push_back(c);
    }
}
static void shapeRun(Para& P, Font* f, size_t start, size_t length)   // (code points start.. of P.codes; clusters made P.text's)
{
    hb_buffer_t* buf = hb_buffer_create();
    hb_buffer_add_utf32(buf, P.codes.data(), (int)P.codes.size(), (unsigned)start, (int)length);
    hb_buffer_guess_segment_properties(buf);
    hb_shape(f->hb, buf, nullptr, 0);
    unsigned n = 0;
    const hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buf, &n);
    const hb_glyph_position_t* pos = hb_buffer_get_glyph_positions(buf, nullptr);
    for (unsigned i = 0; i < n; ++i) P.glyphs.push_back({ f, info[i].codepoint, (uint32_t)P.at[info[i].cluster], pos[i].x_advance * f->scale, pos[i].x_offset * f->scale, pos[i].y_offset * f->scale });
    hb_buffer_destroy(buf);
}
static Para shape(Font* base, std::wstring_view text)   // (in runs of one font each: the base's, or a character's fallback)
{
    Para P;
    P.text = text;
    decodeText(P);
    Font* run = nullptr;
    size_t from = 0;
    const size_t n = P.codes.size();
    for (size_t i = 0; i < n; ++i) {
        Font* f = fontForChar(base, run, P.codes[i], i + 1 < n ? P.codes[i + 1] : 0);
        if (f != run && run) {
            shapeRun(P, run, from, i - from);
            from = i;
        }
        run = f;
    }
    if (run) shapeRun(P, run, from, n - from);
    P.advance.assign(text.size(), 0);
    P.clusterStart.assign(text.size(), false);
    for (auto& g : P.glyphs)
        if (g.cluster < text.size()) {
            P.advance[g.cluster] += g.advance;
            P.clusterStart[g.cluster] = true;
        }
    return P;
}
static Line lineOf(const Para& P, size_t a, size_t b)   // (characters a to b, as a line: its glyphs placed, its widths)
{
    Line ln;
    ln.start = a;
    ln.length = b - a;
    float x = 0;
    for (const auto& g : P.glyphs)
        if (g.cluster >= a && g.cluster < b) {
            ln.glyphs.push_back(g);
            ln.glyphs.back().x = x;
            x += g.advance;
        }
    size_t ink = b;
    while (ink > a && isSpace(P.text[ink - 1])) --ink;
    for (size_t i = a; i < b; ++i) {   // (summed as suggestBreak sums them: a line measured at its width fits it)
        ln.widthWithSpace += P.advance[i];
        if (i < ink) ln.width += P.advance[i];
    }
    return ln;
}
static bool ideographic(wchar_t c) { return (c >= 0x2e80 && c <= 0x9fff) || (c >= 0xac00 && c <= 0xd7af) || (c >= 0xf900 && c <= 0xfaff) || (c >= 0x20000 && c <= 0x3ffff); }
static bool canBreakAfter(std::wstring_view s, size_t i)   // (after spaces - the line's, past its end - a hyphen, an ideograph)
{
    const wchar_t c = s[i], next = i + 1 < s.size() ? s[i + 1] : 0;
    if (isSpace(c)) return !isSpace(next);
    if (!next || isSpace(next)) return false;
    return c == '-' || c == 0x2010 || c == 0x2013 || c == 0x2014 || c == 0x200b || ideographic(c) || ideographic(next);
}
// CTTypesetterSuggestLineBreak's: how many characters from `at` fit in `width` - to the last break that fits (the spaces
// after it hanging past), else to the last cluster that fits; a cluster at least
static size_t suggestBreak(const Para& P, size_t at, float width)
{
    const size_t n = P.text.size();
    float w = 0, ink = 0;
    size_t lastBreak = 0;
    for (size_t i = at; i < n; ++i) {
        w += P.advance[i];
        if (!isSpace(P.text[i])) ink = w;
        if (ink > width + 1e-3f && i > at) {   // (no further: back to a break, or to this character's cluster)
            if (lastBreak) return lastBreak;
            size_t k = i;
            while (k > at && !P.clusterStart[k]) --k;
            if (k == at)
                for (k = i; k < n && !P.clusterStart[k];) ++k;
            return k - at;
        }
        if (canBreakAfter(P.text, i)) lastBreak = i + 1 - at;
    }
    return n - at;
}
// CTLineCreateTruncatedLine's: the clusters from the start that fit in width with "…" after them (the line as it was
// when not even that fits)
static void truncateLine(Line& ln, const Para& P, Font* base, float width)
{
    static const std::wstring dots = L"\u2026";
    const Para D = shape(base, dots);
    const Line tail = lineOf(D, 0, dots.size());
    if (tail.widthWithSpace > width) return;
    size_t end = 0;
    float w = 0;
    for (size_t i = 0; i < P.text.size(); ++i) {
        if (P.clusterStart[i] && w + P.advance[i] > width - tail.widthWithSpace) break;
        w += P.advance[i];
        end = i + 1;
    }
    Line kept = lineOf(P, 0, end);
    for (auto g : tail.glyphs) {
        g.x += kept.widthWithSpace;
        kept.glyphs.push_back(g);
    }
    kept.width = kept.widthWithSpace = kept.widthWithSpace + tail.widthWithSpace;
    kept.start = ln.start;
    kept.length = ln.length;
    ln = std::move(kept);
}
// a line's ink (its glyphs' outlines' bounds) from its pen's start on the baseline, y down; false: none (blanks)
static bool inkOf(const Line& ln, Box& out)
{
    bool any = false;
    for (const auto& g : ln.glyphs) {
        if (!g.font->scaled) continue;
        const cairo_glyph_t cg{ g.index, g.x + g.dx, -g.dy };
        cairo_text_extents_t e;
        cairo_scaled_font_glyph_extents(g.font->scaled, &cg, 1, &e);
        if (e.width <= 0 && e.height <= 0) continue;
        const Box b{ e.x_bearing, e.y_bearing, e.x_bearing + e.width, e.y_bearing + e.height };
        out = any ? Box{ std::min(out.l, b.l), std::min(out.t, b.t), std::max(out.r, b.r), std::max(out.b, b.b) } : b;
        any = true;
    }
    return any;
}
}   // namespace d2dshim

using namespace d2dshim;

unsigned d2dshimFontsGeneration() { return fontsGenerationNow(); }
D2dshimFontCounts d2dshimFontCounts()
{
    std::lock_guard lock(fontLock());
    D2dshimFontCounts n;
    n.fonts = fontsAlive.load();
    for (const auto& [path, file] : fontSetup()->files)
        if (file.bytes) {
            ++n.files;
            n.fileBytes += file.bytes->size();
        }
    return n;
}

// ---- resources -----------------------------------------------------------------------------------------------------
ID2D1Geometry::~ID2D1Geometry()
{
    delete (Path*)path;
    delete (Path*)filledPath;
}
HRESULT ID2D1PathGeometry::Open(ID2D1GeometrySink** out)
{
    if (!path) {
        path = new Path;
        filledPath = new Path;
    }
    auto* s = new ID2D1GeometrySink;
    s->into = this;
    AddRef();
    *out = s;
    return S_OK;
}
// the geometry's paths a figure goes into: all of them, and the filled ones' (unless it is hollow)
static std::array<Path*, 2> figurePaths(ID2D1Geometry* g) { return { (Path*)g->path, (!g->hollow.empty() && !g->hollow.back()) ? (Path*)g->filledPath : nullptr }; }
void ID2D1GeometrySink::SetFillMode(D2D1_FILL_MODE m) { into->fill = m; }
void ID2D1GeometrySink::BeginFigure(D2D1_POINT_2F p, D2D1_FIGURE_BEGIN b)
{
    into->hollow.push_back(b != D2D1_FIGURE_BEGIN_FILLED);
    for (Path* q : figurePaths(into))
        if (q) q->moveTo(p.x, p.y);
    at = p;
}
void ID2D1GeometrySink::AddLine(D2D1_POINT_2F p)
{
    for (Path* q : figurePaths(into))
        if (q) q->lineTo(p.x, p.y);
    at = p;
}
void ID2D1GeometrySink::AddBezier(const D2D1_BEZIER_SEGMENT& s)
{
    for (Path* q : figurePaths(into))
        if (q) q->curveTo(s.point1.x, s.point1.y, s.point2.x, s.point2.y, s.point3.x, s.point3.y);
    at = s.point3;
}
void ID2D1GeometrySink::AddQuadraticBezier(const D2D1_QUADRATIC_BEZIER_SEGMENT& s)
{
    for (Path* q : figurePaths(into))
        if (q) q->quadTo(s.point1.x, s.point1.y, s.point2.x, s.point2.y);
    at = s.point2;
}
void ID2D1GeometrySink::AddArc(const D2D1_ARC_SEGMENT& s)
{
    // the endpoint arc (as SVG's) to its centre and angles (SVG 1.1 F.6.5); Direct2D's clockwise is SVG's sweep = 1
    const double x1 = at.x, y1 = at.y, x2 = s.point.x, y2 = s.point.y;
    double rx = std::abs(s.size.width), ry = std::abs(s.size.height);
    const double phi = s.rotationAngle * std::numbers::pi / 180, cp = std::cos(phi), sp = std::sin(phi);
    if (rx < 1e-9 || ry < 1e-9 || (std::abs(x1 - x2) < 1e-9 && std::abs(y1 - y2) < 1e-9)) {
        AddLine(s.point);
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
    if (!sweep && dt > 0) dt -= 2 * std::numbers::pi;
    else if (sweep && dt < 0) dt += 2 * std::numbers::pi;
    cairo_matrix_t m = translation(cx, cy);   // (the unit circle scaled, turned, then centred)
    cairo_matrix_rotate(&m, phi);
    cairo_matrix_scale(&m, rx, ry);
    for (Path* q : figurePaths(into))
        if (q) q->arc(m, t1, dt, false);
    at = s.point;
}
void ID2D1GeometrySink::EndFigure(D2D1_FIGURE_END e)
{
    if (e != D2D1_FIGURE_END_CLOSED) return;
    for (Path* q : figurePaths(into))
        if (q) q->close();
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
    if (image) cairo_surface_destroy((cairo_surface_t*)image);
    if (cg) cairo_destroy((cairo_t*)cg);
}
void ID2D1Bitmap1::touched()
{
    ++version;
    if (cg) cairo_surface_mark_dirty(cairo_get_target((cairo_t*)cg));   // (its pixels changed: drawn by Cairo, or written directly)
    if (image) {
        cairo_surface_destroy((cairo_surface_t*)image);
        image = nullptr;
    }
}
void* ID2D1Bitmap1::cgImage()   // (a Cairo image surface over its pixels)
{
    if (auto* g = (gpu::Target*)gpu; g && g->isSub() && g->live() && image) {   // (drawn on the card: its pixels back, each time - a CPU drawing of one is rare)
        cairo_surface_destroy((cairo_surface_t*)image);
        image = nullptr;
    }
    if (image || !w || !h) return image;
    finished(this);
    image = cairo_image_surface_create_for_data((unsigned char*)px.data(), alpha == D2D1_ALPHA_MODE_IGNORE ? CAIRO_FORMAT_RGB24 : CAIRO_FORMAT_ARGB32, (int)w, (int)h, (int)w * 4);
    return image;
}
HRESULT ID2D1Bitmap1::CopyFromMemory(const D2D1_RECT_U* to, const void* src, UINT32 pitch)
{
    if (!src) return E_INVALIDARG;
    const D2D1_RECT_U r = to ? *to : D2D1::RectU(0, 0, w, h);
    finished(this);
    for (UINT32 y = r.top; y < r.bottom && y < h; ++y) std::memcpy(&px[(size_t)y * w + r.left], (const BYTE*)src + (size_t)(y - r.top) * pitch, (size_t)(std::min(r.right, w) - r.left) * 4);
    touched();
    return S_OK;
}
HRESULT ID2D1Bitmap1::CopyFromBitmap(const D2D1_POINT_2U* to, ID2D1Bitmap1* from, const D2D1_RECT_U* src)
{
    if (!from) return E_INVALIDARG;
    finished(from);
    finished(this);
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
    finished(this);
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
    finished(in);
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

ID2D1GradientStopCollection::~ID2D1GradientStopCollection() { gpu::rampGone(this); }   // (no gradient object kept: Cairo's patterns are made per call, its stops in each; the card's ramps go)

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
    for (auto& f : set->files)
        for (Face& face : facesIn(std::make_shared<const std::vector<BYTE>>(f->bytes))) {
            c->families.push_back(face.family);
            c->faces.push_back(new Face(std::move(face)));
        }
    *out = c;
    return S_OK;
}
IDWriteFontCollection::~IDWriteFontCollection()
{
    for (void* f : faces) delete (Face*)f;
}
HRESULT IDWriteFontCollection::FindFamilyName(const wchar_t* name, UINT32* index, WINBOOL* exists)
{
    *exists = FALSE;
    if (system) {   // (installed: fontconfig finds the family by that name)
        *exists = name && systemFace(name, DWRITE_FONT_WEIGHT_NORMAL, true) ? TRUE : FALSE;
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
IDWriteTextFormat::~IDWriteTextFormat() { release((Font*)font); }
HRESULT IDWriteFactory::CreateTextFormat(const wchar_t* family, IDWriteFontCollection* from, DWRITE_FONT_WEIGHT w, DWRITE_FONT_STYLE style, DWRITE_FONT_STRETCH, float size, const wchar_t*,
                                         IDWriteTextFormat** out)
{
    auto* f = new IDWriteTextFormat;
    f->family = family ? family : L"";
    f->size = size;
    f->weight = w;
    f->font = fontFor(f->family, from, (int)w, size, style != DWRITE_FONT_STYLE_NORMAL);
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
    l->font = retain((Font*)f->font);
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
static std::vector<std::wstring_view> paragraphsOf(const std::wstring& text)   // (its lines between '\n's: one at least)
{
    std::vector<std::wstring_view> paras;
    size_t at = 0;
    for (;;) {
        const size_t nl = text.find(L'\n', at);
        paras.push_back(std::wstring_view(text).substr(at, nl == std::wstring::npos ? std::wstring::npos : nl - at));
        if (nl == std::wstring::npos) break;
        at = nl + 1;
    }
    return paras;
}
// a paragraph shaped and its lines added: broken to the layout's width when it wraps, else one (trimmed when it trims)
static void layParagraph(Lines& L, const IDWriteTextLayout& t, Font* font, std::wstring_view para)
{
    const Para P = shape(font, para);
    const size_t n = para.size();
    if (t.wrapping == DWRITE_WORD_WRAPPING_WRAP && t.maxW > 0) {
        if (!n) L.lines.push_back(lineOf(P, 0, 0));
        for (size_t at = 0; at < n;) {
            const size_t k = suggestBreak(P, at, t.maxW);
            L.lines.push_back(lineOf(P, at, at + k));
            at += k;
        }
    } else {
        Line ln = lineOf(P, 0, n);
        if (t.ellipsis && t.trimming.granularity != DWRITE_TRIMMING_GRANULARITY_NONE && ln.width > t.maxW + .01f) truncateLine(ln, P, font, t.maxW);   // trimmed to the box, with "…"
        L.lines.push_back(std::move(ln));
    }
}
// the layout's metrics from its lines
static void measure(IDWriteTextLayout& t, const Lines& L)
{
    const float lh = L.ascent + L.descent + L.leading;
    auto& metrics = t.metrics;
    const float maxW = t.maxW, maxH = t.maxH;
    metrics = {};
    metrics.layoutWidth = maxW;
    metrics.layoutHeight = maxH;
    metrics.lineCount = (UINT32)L.lines.size();
    for (auto& ln : L.lines) {
        metrics.width = std::max(metrics.width, ln.width);
        metrics.widthIncludingTrailingWhitespace = std::max(metrics.widthIncludingTrailingWhitespace, ln.widthWithSpace);
    }
    metrics.height = lh * (float)L.lines.size();
    // (where the text sits in its box, as DirectWrite says it: the paragraph's alignment its top, the text's its left)
    if (maxH > 0 && maxH < 1e5f)
        metrics.top = t.paragraph == DWRITE_PARAGRAPH_ALIGNMENT_CENTER ? (maxH - metrics.height) / 2 : t.paragraph == DWRITE_PARAGRAPH_ALIGNMENT_FAR ? maxH - metrics.height : 0;
    if (maxW > 0 && maxW < 1e5f) metrics.left = t.alignment == DWRITE_TEXT_ALIGNMENT_CENTER ? (maxW - metrics.width) / 2 : t.alignment == DWRITE_TEXT_ALIGNMENT_TRAILING ? maxW - metrics.width : 0;
}
void IDWriteTextLayout::layout()
{
    if (laidOut) return;
    laidOut = true;
    auto* L = new Lines;
    lines = L;
    auto* font = (Font*)this->font;
    if (!font) return;
    L->ascent = font->ascent;
    L->descent = font->descent;
    L->leading = font->leading;
    for (auto para : paragraphsOf(text)) layParagraph(*L, *this, font, para);
    measure(*this, *L);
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
        m[i] = {};
        m[i].length = (UINT32)L->lines[i].length;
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
    double l = 1e30, t = 1e30, r = -1e30, b = -1e30;
    for (auto& ln : L->lines) {
        const float x = alignment == DWRITE_TEXT_ALIGNMENT_CENTER ? (maxW - ln.width) / 2 : alignment == DWRITE_TEXT_ALIGNMENT_TRAILING ? maxW - ln.width : 0;
        const float base = y + L->leading / 2 + L->ascent;
        if (Box ink; inkOf(ln, ink)) {
            l = std::min(l, x + ink.l);
            r = std::max(r, x + ink.r);
            t = std::min(t, base + ink.t);
            b = std::max(b, base + ink.b);
        }
        y += lh;
    }
    if (l > r) return S_OK;   // (no ink: blanks)
    m->left = (float)-l;
    m->right = (float)(r - maxW);
    m->top = (float)-t;
    m->bottom = (float)(b - maxH);
    return S_OK;
}
// (each line's clusters in order: a cluster is the glyphs that start at one character - its advance theirs summed -, its
// length the characters to the next one's start or the line's end. Left to right: a right-to-left run's clusters are
// given in the text's order)
HRESULT IDWriteTextLayout::GetClusterMetrics(DWRITE_CLUSTER_METRICS* m, UINT32 max, UINT32* count)
{
    layout();
    auto* L = (Lines*)lines;
    std::vector<DWRITE_CLUSTER_METRICS> out;
    static const std::vector<Line> none;
    for (const Line& ln : L ? L->lines : none) {   // (a reference: the lines are not copied)
        std::vector<float> by(ln.length, 0.f);   // (each character's cluster's advance, on its first character)
        std::vector<bool> starts(ln.length, false);
        for (const Glyph& g : ln.glyphs)
            if (g.cluster >= ln.start && g.cluster < ln.start + ln.length) {
                by[g.cluster - ln.start] += g.advance;
                starts[g.cluster - ln.start] = true;
            }
        if (ln.length) starts[0] = true;   // (a line's first character starts a cluster, glyphs or none)
        for (size_t i = 0; i < ln.length;) {
            size_t j = i + 1;
            while (j < ln.length && !starts[j]) ++j;
            DWRITE_CLUSTER_METRICS c{};
            c.width = by[i];
            c.length = (uint16_t)std::min<size_t>(j - i, 0xffff);
            out.push_back(c);
            i = j;
        }
    }
    if (count) *count = (UINT32)out.size();
    if (!m || max < out.size()) return E_NOT_SUFFICIENT_BUFFER;
    std::copy(out.begin(), out.end(), m);
    return S_OK;
}
HRESULT IDWriteTextLayout::SetMaxWidth(float w)
{
    if (w == maxW) return S_OK;
    maxW = w;
    forgetPatches(this);   // (its patches on the graphics card: of its lines at the old width)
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
HRESULT IDXGIFactory2::CreateSwapChainForHwnd(IUnknown*, HWND w, const DXGI_SWAP_CHAIN_DESC1* desc, const void*, void*, IDXGISwapChain1** out)
{
    if (!w) return E_INVALIDARG;
    auto* s = new IDXGISwapChain1;
    s->window = w;
    s->buffer.Attach(new IDXGISurface);
    s->buffer->pixels = pixelsOf(std::max(1u, desc->Width), std::max(1u, desc->Height), D2D1_ALPHA_MODE_IGNORE);
    s->gpu = gpu::create(w, s->buffer->pixels->w, s->buffer->pixels->h);   // (the window's frames on the graphics card, when there is one)
    s->buffer->pixels->gpu = s->gpu;
    if (std::getenv("OOIDGET_UI_GPU_LOG")) std::fprintf(stderr, "ooidget-ui: swap chain %ux%u on the %s\n", s->buffer->pixels->w, s->buffer->pixels->h, s->gpu ? "GPU" : "CPU");
    *out = s;
    return S_OK;
}
IDXGISwapChain1::~IDXGISwapChain1()
{
    if (buffer && buffer->pixels) buffer->pixels->gpu = nullptr;
    delete (gpu::Target*)gpu;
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
    if (auto* g = (gpu::Target*)gpu) {
        g->resize(w, h);
        buffer->pixels->gpu = g;
    }
    return S_OK;
}
HRESULT IDXGISwapChain1::Present(UINT, UINT)
{
    if (!window || !buffer || !buffer->pixels) return E_FAIL;
    if (auto* g = (gpu::Target*)gpu) return g->present() ? S_OK : E_FAIL;   // (the card's frame to the window; failing, the canvas makes its swap chain again - on the CPU)
    auto& b = *buffer->pixels.Get();
    finished(&b);
    window->present(b.px.data(), b.w, b.h, (size_t)b.w * 4);
    return S_OK;
}

// ---- WIC -----------------------------------------------------------------------------------------------------------
namespace d2dshim {
// an image decoded: premultiplied BGRA (0xAARRGGBB), w x h
struct Pixels : Counted {
    UINT w = 0, h = 0;
    std::vector<uint32_t> px;
};
static Pixels* decoded(const std::vector<BYTE>& bytes)   // (any format stb_image reads: its first frame; null when it reads none)
{
    OOIDGET_UI_TRACE("image.decode");
    int w = 0, h = 0, comps = 0;
    stbi_uc* rgba = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &comps, 4);
    if (!rgba) return nullptr;
    auto* p = new Pixels;
    p->w = (UINT)w;
    p->h = (UINT)h;
    p->px.resize((size_t)w * h);
    for (size_t i = 0; i < p->px.size(); ++i) {
        const stbi_uc* q = &rgba[i * 4];
        auto pre = [a = q[3]](stbi_uc v) { return (uint32_t)((v * a + 127) / 255); };
        p->px[i] = ((uint32_t)q[3] << 24) | (pre(q[0]) << 16) | (pre(q[1]) << 8) | pre(q[2]);
    }
    stbi_image_free(rgba);
    return p;
}
static std::vector<uint32_t> drawnAt(Pixels& p, UINT w, UINT h)   // (its pixels at w x h: scaled smoothly when another size)
{
    if (p.w == w && p.h == h) return p.px;
    std::vector<uint32_t> out((size_t)w * h, 0);
    cairo_surface_t* from = cairo_image_surface_create_for_data((unsigned char*)p.px.data(), CAIRO_FORMAT_ARGB32, (int)p.w, (int)p.h, (int)p.w * 4);
    cairo_surface_t* to = cairo_image_surface_create_for_data((unsigned char*)out.data(), CAIRO_FORMAT_ARGB32, (int)w, (int)h, (int)w * 4);
    cairo_t* c = cairo_create(to);
    drawImageAt(c, from, { 0, 0, (double)w, (double)h }, 1, CAIRO_FILTER_GOOD);
    cairo_destroy(c);
    cairo_surface_finish(to);
    cairo_surface_destroy(to);
    cairo_surface_destroy(from);
    return out;
}
}   // namespace d2dshim
IWICBitmapSource::~IWICBitmapSource() { release((Pixels*)image); }
HRESULT IWICBitmapSource::GetSize(UINT* ow, UINT* oh) const
{
    *ow = w;
    *oh = h;
    return S_OK;
}
IWICBitmapDecoder::~IWICBitmapDecoder() { release((Pixels*)source); }
HRESULT IWICImagingFactory::CreateStream(IWICStream** out)
{
    *out = new IWICStream;
    return S_OK;
}
HRESULT IWICImagingFactory::CreateDecoderFromStream(IWICStream* s, const void*, WICDecodeOptions, IWICBitmapDecoder** out)
{
    Pixels* p = decoded(s->bytes);
    if (!p) return E_FAIL;
    auto* d = new IWICBitmapDecoder;
    d->source = p;
    *out = d;
    return S_OK;
}
HRESULT IWICBitmapDecoder::GetFrame(UINT i, IWICBitmapFrameDecode** out)
{
    if (i != 0 || !source) return E_FAIL;   // (an animation's first frame alone)
    auto* f = new IWICBitmapFrameDecode;
    f->image = retain((Pixels*)source);
    f->w = ((Pixels*)source)->w;
    f->h = ((Pixels*)source)->h;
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
    image = retain((Pixels*)from->image);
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
    g->path = new Path(ellipsePath(e));
    g->filledPath = new Path(*(Path*)g->path);
    *out = g;
    return S_OK;
}
HRESULT ID2D1Factory1::CreateRoundedRectangleGeometry(const D2D1_ROUNDED_RECT& r, ID2D1RoundedRectangleGeometry** out)
{
    auto* g = new ID2D1RoundedRectangleGeometry;
    g->shape = r;
    g->fill = D2D1_FILL_MODE_WINDING;
    g->path = new Path(roundedPath(r));
    g->filledPath = new Path(*(Path*)g->path);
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
    for (auto& s : impl->surfaces) settle(s);
    delete impl;
}
void ID2D1DeviceContext::SetTarget(ID2D1Image* t)
{
    for (auto& s : impl->surfaces) settle(s);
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
        if (auto* g = (gpu::Target*)b->gpu; g && g->live()) g->beginFrame();
    }
}
HRESULT ID2D1DeviceContext::EndDraw(void*, void*)
{
    while (!impl->pushes.empty()) {
        if (impl->pushes.back().kind == Push::Layer) PopLayer();
        else PopAxisAlignedClip();
    }
    for (auto& s : impl->surfaces) settle(s);
    if (auto* b = dynamic_cast<ID2D1Bitmap1*>(target.Get()); b && b->gpu && ((gpu::Target*)b->gpu)->live()) {
        ((gpu::Target*)b->gpu)->endFrame();
        if (++gPatchFrame % 60 == 0) prunePatches();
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
        b->gpu = ((gpu::Target*)device->gpu)->createSub(size.width, size.height);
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
    b->px = drawnAt(*(Pixels*)s->image, s->w, s->h);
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
// The simple shapes straight to the graphics card, as NanoVG's own (no path made, none walked); else - none there, a
// rounded rectangle's corners not circles, a dashed stroke - as their paths
static gpu::Shape shapeOf(const D2D1_RECT_F& r)
{
    const Box b = box(r);
    return { gpu::Shape::Rect, (float)b.l, (float)b.t, (float)b.width(), (float)b.height() };
}
static std::optional<gpu::Shape> shapeOf(const D2D1_ROUNDED_RECT& r)
{
    const Box b = box(r.rect);
    const float rx = std::clamp(r.radiusX, 0.f, (float)b.width() / 2), ry = std::clamp(r.radiusY, 0.f, (float)b.height() / 2);
    if (std::fabs(rx - ry) > 1e-4f) return std::nullopt;
    return gpu::Shape{ rx > 0 ? gpu::Shape::RoundedRect : gpu::Shape::Rect, (float)b.l, (float)b.t, (float)b.width(), (float)b.height(), rx };
}
static gpu::Shape shapeOf(const D2D1_ELLIPSE& e) { return { gpu::Shape::Ellipse, e.point.x - e.radiusX, e.point.y - e.radiusY, 2 * e.radiusX, 2 * e.radiusY }; }
template <class MakePath> static void fillShape(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w, const std::optional<gpu::Shape>& sh, MakePath path, const Paint& p)
{
    if (gpu::Target* g = gpuOf(dc); g && sh) g->fill(*sh, brushOf(p), gpuXf(dc, w), aaOf(dc), blendOf(dc));
    else fillPath(dc, w, path(), false, p);
}
template <class MakePath>
static void strokeShape(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w, const std::optional<gpu::Shape>& sh, MakePath path, float width, ID2D1StrokeStyle* style, const Paint& p)
{
    gpu::Stroke st;
    if (gpu::Target* g = gpuOf(dc); g && sh && strokeOf(style, width, st)) g->stroke(*sh, st, brushOf(p), gpuXf(dc, w), aaOf(dc), blendOf(dc));
    else strokePath(dc, w, path(), width, style, p);
}
void ID2D1DeviceContext::Clear(const D2D1_COLOR_F& col)
{
    submit(*this, [col](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& world) {
        if (gpu::Target* g = gpuOf(dc)) {
            g->clear(col);
            return;
        }
        Drawing d(dc, world, false);
        if (!d) return;   // (all of the surface, within the clips; no transform)
        cairo_set_operator(d.c, CAIRO_OPERATOR_SOURCE);
        setColour(d.c, col.r, col.g, col.b, col.a);
        cairo_paint(d.c);
    });
}
void ID2D1DeviceContext::FillRectangle(const D2D1_RECT_F& r, ID2D1Brush* b)
{
    submit(*this, [r, p = paintOf(b)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) { fillShape(dc, w, shapeOf(r), [&] { return rectPath(box(r)); }, p); });
}
void ID2D1DeviceContext::DrawRectangle(const D2D1_RECT_F& r, ID2D1Brush* b, float width, ID2D1StrokeStyle* s)
{
    submit(*this, [r, p = paintOf(b), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        strokeShape(dc, w, shapeOf(r), [&] { return rectPath(box(r)); }, width, st.Get(), p);
    });
}
void ID2D1DeviceContext::FillRoundedRectangle(const D2D1_ROUNDED_RECT& r, ID2D1Brush* b)
{
    submit(*this, [r, p = paintOf(b)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) { fillShape(dc, w, shapeOf(r), [&] { return roundedPath(r); }, p); });
}
void ID2D1DeviceContext::DrawRoundedRectangle(const D2D1_ROUNDED_RECT& r, ID2D1Brush* b, float width, ID2D1StrokeStyle* s)
{
    submit(*this, [r, p = paintOf(b), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        strokeShape(dc, w, shapeOf(r), [&] { return roundedPath(r); }, width, st.Get(), p);
    });
}
void ID2D1DeviceContext::FillEllipse(const D2D1_ELLIPSE& e, ID2D1Brush* b)
{
    submit(*this, [e, p = paintOf(b)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) { fillShape(dc, w, shapeOf(e), [&] { return ellipsePath(e); }, p); });
}
void ID2D1DeviceContext::DrawEllipse(const D2D1_ELLIPSE& e, ID2D1Brush* b, float width, ID2D1StrokeStyle* s)
{
    submit(*this, [e, p = paintOf(b), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        strokeShape(dc, w, shapeOf(e), [&] { return ellipsePath(e); }, width, st.Get(), p);
    });
}
static Path linePath(D2D1_POINT_2F a, D2D1_POINT_2F b)
{
    Path path;
    path.moveTo(a.x, a.y);
    path.lineTo(b.x, b.y);
    return path;
}
void ID2D1DeviceContext::DrawLine(D2D1_POINT_2F a, D2D1_POINT_2F b, ID2D1Brush* br, float width, ID2D1StrokeStyle* s)
{
    submit(*this, [a, b, p = paintOf(br), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        strokeShape(dc, w, gpu::Shape{ gpu::Shape::Line, a.x, a.y, b.x, b.y }, [&] { return linePath(a, b); }, width, st.Get(), p);
    });
}
void ID2D1DeviceContext::FillGeometry(ID2D1Geometry* g, ID2D1Brush* b, ID2D1Brush*)
{
    if (!g || !g->filledPath) return;
    submit(*this, [geo = ComPtr<ID2D1Geometry>(g), p = paintOf(b)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        fillPath(dc, w, *(const Path*)geo->filledPath, geo->fill == D2D1_FILL_MODE_ALTERNATE, p);
    });
}
void ID2D1DeviceContext::DrawGeometry(ID2D1Geometry* g, ID2D1Brush* b, float width, ID2D1StrokeStyle* s)
{
    if (!g || !g->path) return;
    submit(*this, [geo = ComPtr<ID2D1Geometry>(g), p = paintOf(b), width, st = ComPtr<ID2D1StrokeStyle>(s)](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        strokePath(dc, w, *(const Path*)geo->path, width, st.Get(), p);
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
        if (gpu::Target* g = gpuOf(dc)) {   // (the source rect in the bitmap's DIPs: to its pixels)
            const float kx = bmp->dpiX / 96, ky = bmp->dpiY / 96;
            const gpu::Rect src{ s.left * kx, s.top * ky, (s.right - s.left) * kx, (s.bottom - s.top) * ky };
            g->image(bmp.Get(), rectOf(box(dest)), hasSrc ? &src : nullptr, opacity, m == D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, gpuXf(dc, w), blendOf(dc));
            return;
        }
        Drawing d(dc, w);
        if (!d) return;
        auto* img = (cairo_surface_t*)bmp->cgImage();
        if (!img) return;
        cairo_surface_t* part = nullptr;
        if (hasSrc) {   // (the source rect in the bitmap's DIPs: to its pixels)
            const float kx = bmp->dpiX / 96, ky = bmp->dpiY / 96;
            part = partOf(img, integral({ s.left * kx, s.top * ky, s.right * kx, s.bottom * ky }));
            if (!part) return;
        }
        drawImageAt(d.c, part ? part : img, box(dest), std::clamp(opacity, 0.f, 1.f), filterOf(m));
        if (part) cairo_surface_destroy(part);
    });
}
// a k x k box's average, centred on each pixel, in place - transparent beyond the edges (vImage's background fill)
static void boxBlur(std::vector<uint32_t>& px, int w, int h, int k)
{
    const int r = k / 2;
    std::vector<uint32_t> rows(px.size() * 4);   // (each channel's sum along its row, over the box's width)
    for (int y = 0; y < h; ++y) {
        const uint32_t* in = &px[(size_t)y * w];
        uint32_t acc[4] = {};
        auto add = [&](int x, int sign) {
            if (x < 0 || x >= w) return;
            for (int c = 0; c < 4; ++c) acc[c] += (uint32_t)(sign * (int)((in[x] >> (24 - 8 * c)) & 255));
        };
        for (int x = 0; x <= r; ++x) add(x, 1);
        for (int x = 0; x < w; ++x) {
            std::copy(acc, acc + 4, &rows[((size_t)y * w + x) * 4]);
            add(x + r + 1, 1);
            add(x - r, -1);
        }
    }
    const uint32_t area = (uint32_t)k * (uint32_t)k;
    for (int x = 0; x < w; ++x) {
        uint32_t acc[4] = {};
        auto add = [&](int y, int sign) {
            if (y < 0 || y >= h) return;
            for (int c = 0; c < 4; ++c) acc[c] += (uint32_t)(sign * (int)rows[((size_t)y * w + x) * 4 + c]);
        };
        for (int y = 0; y <= r; ++y) add(y, 1);
        for (int y = 0; y < h; ++y) {
            uint32_t v = 0;
            for (int c = 0; c < 4; ++c) v |= std::min(255u, (acc[c] + area / 2) / area) << (24 - 8 * c);
            px[(size_t)y * w + x] = v;
            add(y + r + 1, 1);
            add(y - r, -1);
        }
    }
}
// the blur and shadow effects: a Gaussian of their sigma (three box passes), in the input's pixels; transparent beyond it
static ComPtr<ID2D1Bitmap1> rendered(ID2D1Effect* e)
{
    auto* in = dynamic_cast<ID2D1Bitmap1*>(e->input.Get());
    if (!in || !in->w || !in->h) return nullptr;
    auto out = pixelsOf(in->w, in->h, D2D1_ALPHA_MODE_PREMULTIPLIED);
    out->dpiX = in->dpiX;
    out->dpiY = in->dpiY;
    finished(in);
    out->px = in->px;
    if (e->kind == CLSID_D2D1Shadow) {   // the shape's alpha, in the shadow's colour
        const float cr = e->colour.x, cg = e->colour.y, cb = e->colour.z, ca = e->colour.w;
        for (auto& p : out->px) {
            const float a = (p >> 24) / 255.f * ca;
            p = ((uint32_t)std::lround(a * 255) << 24) | ((uint32_t)std::lround(a * cr * 255) << 16) | ((uint32_t)std::lround(a * cg * 255) << 8) | (uint32_t)std::lround(a * cb * 255);
        }
    }
    const float sigma = e->sigma * in->dpiX / 96;   // (DIPs to its pixels)
    if (sigma <= .05f) return out;
    // the three box widths whose passes make this Gaussian (W. Jarosz / I. Kutskir)
    const float ideal = std::sqrt(12 * sigma * sigma / 3 + 1);
    int wl = (int)std::floor(ideal);
    if (wl % 2 == 0) --wl;
    const int wu = wl + 2;
    const float mIdeal = (12 * sigma * sigma - 3 * wl * wl - 12 * wl - 9) / (-4.f * wl - 4);
    const int mm = (int)std::lround(mIdeal);
    for (int i = 0; i < 3; ++i) boxBlur(out->px, (int)in->w, (int)in->h, std::max(1, i < mm ? wl : wu) | 1);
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
static void drawLines(cairo_t* c, D2D1_POINT_2F at, IDWriteTextLayout* lay, Lines* L, const Paint& p, D2D1_DRAW_TEXT_OPTIONS o)
{
    if (o & D2D1_DRAW_TEXT_OPTIONS_CLIP) {
        cairo_rectangle(c, at.x, at.y, lay->maxW, lay->maxH);
        cairo_clip(c);
    }
    const D2D1_COLOR_F col = p.kind == Paint::Solid ? p.colour : p.stops && !p.stops->stops.empty() ? p.stops->stops.front().color : D2D1_COLOR_F{ 0, 0, 0, 1 };
    setColour(c, col.r, col.g, col.b, col.a * opacityOf(p));
    const float lh = L->ascent + L->descent + L->leading, total = lh * (float)L->lines.size();
    float y = at.y + (lay->paragraph == DWRITE_PARAGRAPH_ALIGNMENT_CENTER ? (lay->maxH - total) / 2 : lay->paragraph == DWRITE_PARAGRAPH_ALIGNMENT_FAR ? lay->maxH - total : 0);
    std::vector<cairo_glyph_t> run;
    for (auto& ln : L->lines) {
        const float x = at.x + (lay->alignment == DWRITE_TEXT_ALIGNMENT_CENTER ? (lay->maxW - ln.width) / 2 : lay->alignment == DWRITE_TEXT_ALIGNMENT_TRAILING ? lay->maxW - ln.width : 0);
        // (the baseline on a whole device pixel, as Chrome sets a line's: its glyphs placed in x to a fraction, in y not)
        double bx = x, base = y + L->leading / 2 + L->ascent;
        cairo_user_to_device(c, &bx, &base);
        base = std::round(base);
        cairo_device_to_user(c, &bx, &base);
        for (size_t i = 0; i < ln.glyphs.size();) {   // (a run of glyphs a font: one call)
            Font* f = ln.glyphs[i].font;
            run.clear();
            for (; i < ln.glyphs.size() && ln.glyphs[i].font == f; ++i) {
                const Glyph& g = ln.glyphs[i];
                run.push_back({ g.index, x + g.x + g.dx, base - g.dy });
            }
            if (!f->scaled) continue;
            cairo_set_font_face(c, f->face);
            cairo_set_font_size(c, f->size);
            cairo_set_font_options(c, f->options);
            cairo_show_glyphs(c, run.data(), (int)run.size());
        }
        y += lh;
    }
}
#if OOIDGET_UI_GL
static thread_local gpu::SceneTextCounts sceneText;
gpu::SceneTextCounts gpu::sceneTextCounts() { return sceneText; }

static const gpu::GlyphTile* rasterSceneGlyph(gpu::Target& gpu, const Glyph& glyph, const gpu::GlyphKey& key, float scale)
{
    const cairo_glyph_t origin{ glyph.index, 0, 0 };
    cairo_text_extents_t bounds;
    auto& f = *glyph.font;
    cairo_scaled_font_glyph_extents(f.scaled, &origin, 1, &bounds);
    if (!bounds.width || !bounds.height) return gpu.addGlyph(key, 0, 0, 0, 0, 0, nullptr);
    const int left = (int)std::floor(bounds.x_bearing * scale) - 2;
    const int top = (int)std::floor(bounds.y_bearing * scale) - 2;
    const int width = (int)std::ceil((bounds.x_bearing + bounds.width) * scale) - left + 2;
    const int height = (int)std::ceil((bounds.y_bearing + bounds.height) * scale) - top + 2;
    if (width <= 0 || height <= 0 || width > 256 || height > 256) return nullptr;
    auto* surface = cairo_image_surface_create(CAIRO_FORMAT_A8, width, height);
    auto* cr = cairo_create(surface);
    cairo_set_font_face(cr, f.face);
    cairo_set_font_size(cr, f.size);
    cairo_set_font_options(cr, f.options);
    cairo_scale(cr, scale, scale);
    cairo_set_source_rgba(cr, 1, 1, 1, 1);
    const cairo_glyph_t placed{ glyph.index, (key.xPhase * .25 - left) / scale, (key.yPhase * .25 - top) / scale };
    cairo_show_glyphs(cr, &placed, 1);
    const bool ok = cairo_status(cr) == CAIRO_STATUS_SUCCESS;
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    const auto* tile = ok ? gpu.addGlyph(key, left, top, width, height, cairo_image_surface_get_stride(surface), cairo_image_surface_get_data(surface)) : nullptr;
    cairo_surface_destroy(surface);
    return tile;
}

static bool appendSceneGlyph(gpu::Target& gpu, const Glyph& glyph, float x, double baseline, gpu::Xf xf, const std::array<float, 4>& ink, std::vector<ooidget_ui::prim::Primitive>& data)
{
    if (!glyph.font->scaled || glyph.font->color || glyph.font->size * xf.a > 192) return false;
    const double deviceX = std::round(((double)x + glyph.x + glyph.dx) * xf.a * 4 + xf.tx * 4) / 4;
    const double deviceY = baseline - std::round(glyph.dy * xf.a * 4) / 4;
    const float px = (float)std::floor(deviceX), py = (float)std::floor(deviceY);
    const gpu::GlyphKey key{ glyph.font->sceneId, glyph.index, std::bit_cast<uint32_t>(xf.a), (uint8_t)((deviceX - px) * 4), (uint8_t)((deviceY - py) * 4) };
    const auto* tile = gpu.glyph(key);
    if (!tile) tile = rasterSceneGlyph(gpu, glyph, key, xf.a);
    if (!tile) return false;
    if (tile->source.empty()) return true;
    auto& sprite = data.emplace_back();
    sprite.kind = ooidget_ui::prim::Kind::Glyph;
    sprite.color = ink;
    sprite.box = { px + tile->left, py + tile->top, tile->source.w, tile->source.h };
    sprite.source = { tile->source.x, tile->source.y, tile->source.w, tile->source.h };
    return true;
}

static bool drawSceneLines(ID2D1DeviceContext& dc, gpu::Target& gpu, const D2D1_MATRIX_3X2_F& world, D2D1_POINT_2F at, const IDWriteTextLayout& lay, const Lines& lines, const Paint& paint,
                           D2D1_DRAW_TEXT_OPTIONS options)
{
    if (!gpu.sceneReady() || paint.kind != Paint::Solid || blendOf(dc)) return false;
    const auto xf = gpuXf(dc, world);
    if (!xf.positiveUniformScale()) return false;
    const float alpha = paint.colour.a * opacityOf(paint);
    const std::array<float, 4> ink{ paint.colour.r * alpha, paint.colour.g * alpha, paint.colour.b * alpha, alpha };
    const float lh = lines.ascent + lines.descent + lines.leading, total = lh * (float)lines.lines.size();
    float y = at.y + (lay.paragraph == DWRITE_PARAGRAPH_ALIGNMENT_CENTER ? (lay.maxH - total) / 2 : lay.paragraph == DWRITE_PARAGRAPH_ALIGNMENT_FAR ? lay.maxH - total : 0);
    static thread_local std::vector<ooidget_ui::prim::Primitive> data;
    data.clear();
    for (const auto& line : lines.lines) {
        const float x = at.x + (lay.alignment == DWRITE_TEXT_ALIGNMENT_CENTER ? (lay.maxW - line.width) / 2 : lay.alignment == DWRITE_TEXT_ALIGNMENT_TRAILING ? lay.maxW - line.width : 0);
        const double baseline = std::round((y + lines.leading / 2 + lines.ascent) * xf.d + xf.ty);
        for (const auto& glyph : line.glyphs)
            if (!appendSceneGlyph(gpu, glyph, x, baseline, xf, ink, data)) return false;
        y += lh;
    }
    const bool clip = options & D2D1_DRAW_TEXT_OPTIONS_CLIP;
    if (clip) gpu.pushClip({ at.x * xf.a + xf.tx, at.y * xf.d + xf.ty, lay.maxW * xf.a, lay.maxH * xf.d });
    const bool drawn = gpu.primitives(data, {});
    if (clip) gpu.popClip();
    return drawn;
}
#endif

void ID2D1DeviceContext::DrawTextLayout(D2D1_POINT_2F at, IDWriteTextLayout* l, ID2D1Brush* b, D2D1_DRAW_TEXT_OPTIONS o)
{
    if (!l) return;
    submit(*this, [at, lay = ComPtr<IDWriteTextLayout>(l), p = paintOf(b), o](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        lay->layout();
        auto* L = (Lines*)lay->lines;
        if (!L || L->lines.empty()) return;
        if (auto* gpu = gpuOf(dc)) {   // (on the graphics card: Cairo's text in a patch, kept by the layout and its colour)
#if OOIDGET_UI_GL
            if (gpu::sceneSelected()) {
                if (drawSceneLines(dc, *gpu, w, at, *lay.Get(), *L, p, o)) {
                    ++sceneText.drawn;
                    return;
                }
                ++sceneText.fallback;
            }
#endif
            const float wide = lay->maxW > 0 && lay->maxW < 1e5f ? lay->maxW : lay->metrics.widthIncludingTrailingWhitespace + 4,
                        high = lay->maxH > 0 && lay->maxH < 1e5f ? lay->maxH : lay->metrics.height + 4;
            const D2D1_COLOR_F col = p.colour;
            uint64_t extra = 0;
            std::memcpy(&extra, &col, 8);
            extra ^= ((uint64_t)std::lround(p.opacity * 255) << 48) ^ ((uint64_t)o << 60);
            extra ^= (uint64_t)std::lround(col.b * 1023) * 0x9E3779B97F4A7C15ull ^ (uint64_t)std::lround(col.a * 1023) * 0xC2B2AE3D27D4EB4Full;
            // (relative to the layout's own origin: the same layout at another place is the same patch)
            const D2D1_MATRIX_3X2_F at0 = D2D1::Matrix3x2F::Translation(at.x, at.y) * w;
            cpuPatch(dc, at0, { -2, -2, wide + 2.0, high + 2.0 }, [&](cairo_t* c) { drawLines(c, { 0, 0 }, lay.Get(), L, p, o); }, lay.Get(), extra);
            return;
        }
        Drawing d(dc, w);
        if (!d) return;
        drawLines(d.c, at, lay.Get(), L, p, o);
    });
}
// (the scene renderer draws text as glyph sprites: no pictures to keep)
bool ID2D1DeviceContext::KeepsTextPictures()
{
#if OOIDGET_UI_GL
    if (gpu::sceneSelected()) return false;
#endif
    return !dynamic_cast<ID2D1CommandList*>(target.Get()) && gpuOf(*this) != nullptr;
}
// DrawTextLayouts' stages. A layout's lines once laid out: none when it has none
static Lines* linesOf(IDWriteTextLayout* lay)
{
    if (!lay) return nullptr;
    lay->layout();
    auto* L = (Lines*)lay->lines;
    return L && !L->lines.empty() ? L : nullptr;
}
// where a layout's lines start down, and a line across, as drawLines places them
static float linesTop(const IDWriteTextLayout& lay, float y, float total)
{
    if (lay.paragraph == DWRITE_PARAGRAPH_ALIGNMENT_CENTER) return y + (lay.maxH - total) / 2;
    return lay.paragraph == DWRITE_PARAGRAPH_ALIGNMENT_FAR ? y + lay.maxH - total : y;
}
static float lineLeft(const IDWriteTextLayout& lay, float x, float width)
{
    if (lay.alignment == DWRITE_TEXT_ALIGNMENT_CENTER) return x + (lay.maxW - width) / 2;
    return lay.alignment == DWRITE_TEXT_ALIGNMENT_TRAILING ? x + lay.maxW - width : x;
}
// a layout's box at `at`: its maxW and maxH, else its text's own - DrawTextLayout's patch's - with 2 DIPs round it
static Box layoutBox(const IDWriteTextLayout& lay, D2D1_POINT_2F at)
{
    const float wide = lay.maxW > 0 && lay.maxW < 1e5f ? lay.maxW : lay.metrics.widthIncludingTrailingWhitespace + 4, high = lay.maxH > 0 && lay.maxH < 1e5f ? lay.maxH : lay.metrics.height + 4;
    return { at.x - 2.0, at.y - 2.0, at.x + wide + 2.0, at.y + high + 2.0 };
}
// where a group's layouts reach; false: none has lines
static bool groupBounds(const std::vector<ID2D1DeviceContext::TextItem>& items, Box& out)
{
    bool any = false;
    for (const auto& t : items) {
        if (!linesOf(t.layout)) continue;
        const Box b = layoutBox(*t.layout, t.at);
        out = any ? Box{ std::min(out.l, b.l), std::min(out.t, b.t), std::max(out.r, b.r), std::max(out.b, b.b) } : b;
        any = true;
    }
    return any;
}
// glyphs shown a font and a colour at a time
struct GlyphBatch {
    cairo_t* c;
    std::vector<cairo_glyph_t> run;
    Font* font = nullptr;
    D2D1_COLOR_F ink{ 0, 0, 0, 0 };
    void use(Font* f, const D2D1_COLOR_F& colour)
    {
        if (f == font && std::memcmp(&ink, &colour, sizeof ink) == 0) return;
        flush();
        font = f;
        ink = colour;
    }
    void flush()
    {
        if (!run.empty() && font && font->scaled) {
            setColour(c, ink.r, ink.g, ink.b, ink.a);
            cairo_set_font_face(c, font->face);
            cairo_set_font_size(c, font->size);
            cairo_set_font_options(c, font->options);
            cairo_show_glyphs(c, run.data(), (int)run.size());
        }
        run.clear();
    }
};
// a group's layouts drawn as drawLines draws each (unclipped: a group's are a paragraph's glyphs, each its own box), their
// glyphs in as few calls as their fonts and colours allow - a paragraph's hundreds of one-glyph layouts, a few calls
static void drawGrouped(cairo_t* c, const std::vector<ID2D1DeviceContext::TextItem>& items)
{
    GlyphBatch batch{ c };
    for (const auto& t : items) {
        Lines* L = linesOf(t.layout);
        if (!L) continue;
        const float lh = L->ascent + L->descent + L->leading;
        float y = linesTop(*t.layout, t.at.y, lh * (float)L->lines.size());
        for (const auto& ln : L->lines) {
            const float x = lineLeft(*t.layout, t.at.x, ln.width);
            double bx = x, base = y + L->leading / 2 + L->ascent;   // (drawLines' baseline: on a whole device pixel)
            cairo_user_to_device(c, &bx, &base);
            base = std::round(base);
            cairo_device_to_user(c, &bx, &base);
            for (const Glyph& g : ln.glyphs) {
                batch.use(g.font, t.colour);
                batch.run.push_back({ g.index, x + g.x + g.dx, base - g.dy });
            }
            y += lh;
        }
    }
    batch.flush();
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
        Box bounds{ 0, 0, 0, 0 };
        if (!groupBounds(here, bounds)) return;
        const auto drawAll = [&](cairo_t* c) { drawGrouped(c, here); };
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
        if (gpuOf(dc)) {   // (on the graphics card: Cairo's picture in a patch, kept by the document)
            cpuPatch(dc, w, { 0, 0, viewport.width, viewport.height }, [&](cairo_t* c) { drawSvg(c, *svg, viewport); }, svg.get());
            return;
        }
        Drawing d(dc, w);
        if (!d) return;
        drawSvg(d.c, *svg, viewport);
    });
}
// A sprite batch being drawn on the CPU: the surface drawn on, the clip it is drawn within, the bitmap sampled
struct SpriteDraw {
    Surface& surf;
    ID2D1Bitmap1* to;   // (surf's bitmap)
    Box clip;   // (its clips' bounds, in its pixels)
    bool shaped;   // (a clip not a rectangle: each pixel tested against them all)
    bool add;   // (added to what is below, not drawn over it)
    bool nearest;   // (sampled nearest, not bilinear)
    const uint32_t* tex;
    int bw, bh;   // (the bitmap's pixels, its size)
};
static void spriteTexel(const SpriteDraw& d, int tx, int ty, float o[4])   // (held to the bitmap's edges)
{
    tx = std::clamp(tx, 0, d.bw - 1);
    ty = std::clamp(ty, 0, d.bh - 1);
    const uint32_t c = d.tex[(size_t)ty * d.bw + tx];
    o[0] = (float)((c >> 16) & 255);
    o[1] = (float)((c >> 8) & 255);
    o[2] = (float)(c & 255);
    o[3] = (float)(c >> 24);
}
// the bitmap at (u, v): nearest, or bilinear between texel centres, held inside the sprite's own part of it (src)
static void spriteSample(const SpriteDraw& d, const Box& src, double u, double v, float o[4])
{
    if (d.nearest) return spriteTexel(d, (int)std::floor(u), (int)std::floor(v), o);
    const double uu = std::clamp(u - .5, src.l, src.r - 1), vv = std::clamp(v - .5, src.t, src.b - 1);
    const int ix = (int)std::floor(uu), iy = (int)std::floor(vv), ix1 = std::min(ix + 1, (int)src.r - 1), iy1 = std::min(iy + 1, (int)src.b - 1);
    const float fx = (float)(uu - ix), fy = (float)(vv - iy);
    float a[4], b2[4], c2[4], d2[4];
    spriteTexel(d, ix, iy, a);
    spriteTexel(d, ix1, iy, b2);
    spriteTexel(d, ix, iy1, c2);
    spriteTexel(d, ix1, iy1, d2);
    for (int k = 0; k < 4; ++k) o[k] = (a[k] * (1 - fx) + b2[k] * fx) * (1 - fy) + (c2[k] * (1 - fx) + d2[k] * fx) * fy;
}
// a sample tinted (tint: premultiplied r, g, b, a) over, or added to, the pixel below
static void blendSpritePixel(uint32_t& dst, const float o[4], const float tint[4], bool add)
{
    const float sr = o[0] * tint[0], sg = o[1] * tint[1], sb = o[2] * tint[2], sa = o[3] * tint[3];   // (premultiplied, tinted)
    const float dr = (float)((dst >> 16) & 255), dg = (float)((dst >> 8) & 255), db = (float)(dst & 255), da = (float)(dst >> 24);
    const float keep = add ? 1.f : 1.f - sa / 255.f;
    auto q8 = [](float v) { return (uint32_t)(std::clamp(v, 0.f, 255.f) + .5f); };   // (v is never below 0 here: as lround, to a float's rounding)
    dst = (q8(sa + da * keep) << 24) | (q8(sr + dr * keep) << 16) | (q8(sg + dg * keep) << 8) | q8(sb + db * keep);
}
// A sample added to the pixel below in fixed point (additive and bilinear: a dissolve's glows, thousands of soft dots a
// frame, each a few hundred pixels - float arithmetic made them most of a frame's time). The four texels around (u, v)
// weighed in 1/256ths, the tint (premultiplied, 0..1) in 1/65536ths; nothing when all four are clear.
// (one axis of a bilinear sample: the texel before it, the one after, and how far between, in 1/256ths)
struct SpriteTap {
    int at, next;
    uint32_t frac;
};
static SpriteTap spriteTap(double t, double lo, double hi, int size)   // (lo..hi: the sprite's part of the bitmap)
{
    const double c = std::clamp(t - .5, lo, hi - 1);
    const int i = (int)c;
    return { std::clamp(i, 0, size - 1), std::clamp(std::min(i + 1, (int)hi - 1), 0, size - 1), (uint32_t)((c - i) * 256 + .5) };   // (0..256)
}
// The four texels around a sample weighed (in 1/256ths), tinted (in 1/65536ths) and added to dst - rounded once, at the
// end, as blendSpritePixel rounds; nothing when all four are clear
static void addSample(const SpriteDraw& d, const SpriteTap& x, const SpriteTap& y, const uint32_t tint[4], uint32_t& dst)
{
    const uint32_t* r0 = d.tex + (size_t)y.at * d.bw;
    const uint32_t* r1 = d.tex + (size_t)y.next * d.bw;
    const uint32_t a = r0[x.at], b = r0[x.next], c = r1[x.at], e = r1[x.next];
    if (!(a | b | c | e)) return;
    const uint32_t fx = x.frac, fy = y.frac;
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {   // (blue, green, red, alpha: tint[0..3] is r, g, b, a)
        auto ch = [shift](uint32_t p) { return (p >> shift) & 255u; };
        const uint64_t top = ch(a) * (256 - fx) + ch(b) * fx, bottom = ch(c) * (256 - fx) + ch(e) * fx;
        const uint64_t sample = top * (256 - fy) + bottom * fy;   // (0..255, in 1/65536ths)
        const uint64_t t = shift == 24 ? tint[3] : tint[2 - shift / 8];
        out |= (uint32_t)std::min<uint64_t>(255, ch(dst) + ((sample * t + (1ull << 31)) >> 32)) << shift;
    }
    dst = out;
}
static void addSpritePixel(const SpriteDraw& d, const Box& src, double u, double v, const uint32_t tint[4], uint32_t& dst)
{ addSample(d, spriteTap(u, src.l, src.r, d.bw), spriteTap(v, src.t, src.b, d.bh), tint, dst); }
// A sprite's place: its rectangle, its part of the bitmap, and the device's pixels to its rectangle's space
struct SpriteGeometry {
    Box r, src;
    cairo_matrix_t inv;
};
struct PixelSpan {   // (the device's pixels a sprite may cover: x0..x1, y0..y1, ends not included)
    int x0, x1, y0, y1;
};
// Its tint, and the ways the pixels may take a shortcut to the blend's result
struct SpriteTint {
    float f[4];   // (premultiplied r, g, b, a)
    uint32_t fixed[4];   // (the same in 1/65536ths: the additive path's)
    bool copies;   // (untinted, drawn over, sampled nearest - a dissolve's grains: an opaque texel is the pixel itself)
    bool adds;   // (additive and bilinear - its glows: in fixed point)
};
static SpriteTint spriteTint(const SpriteDraw& d, const float tint[4])
{
    SpriteTint t{};
    for (int k = 0; k < 4; ++k) {
        t.f[k] = tint[k];
        t.fixed[k] = (uint32_t)std::lround(std::clamp(tint[k], 0.f, 1.f) * 65536);
    }
    t.copies = d.nearest && !d.add && tint[0] == 1 && tint[1] == 1 && tint[2] == 1 && tint[3] == 1;
    t.adds = d.add && !d.nearest;
    return t;
}
// An additive sprite neither turned nor sheared (a glow): each column's and each row's sampling found once, not each
// pixel's - the same samples addSpritePixel takes there
static void addAlignedSprite(SpriteDraw& d, const SpriteGeometry& g, const PixelSpan& span, const uint32_t tint[4])
{
    static thread_local std::vector<std::pair<int, SpriteTap>> columns;   // (the pixel's column, its sampling)
    columns.clear();
    for (int px = span.x0; px < span.x1; ++px) {
        const double qx = g.inv.xx * (px + .5) + g.inv.x0;
        if (qx < g.r.l || qx >= g.r.r) continue;
        columns.push_back({ px, spriteTap(g.src.l + (qx - g.r.l) / g.r.width() * g.src.width(), g.src.l, g.src.r, d.bw) });
    }
    for (int py = span.y0; py < span.y1; ++py) {
        const double qy = g.inv.yy * (py + .5) + g.inv.y0;
        if (qy < g.r.t || qy >= g.r.b) continue;
        const SpriteTap row = spriteTap(g.src.t + (qy - g.r.t) / g.r.height() * g.src.height(), g.src.t, g.src.b, d.bh);
        uint32_t* line = d.to->px.data() + (size_t)py * d.to->w;
        for (auto& [px, column] : columns) addSample(d, column, row, tint, line[px]);
    }
}
// (an opaque texel at (u, v), nearest: copied, as the blend over would make it; false - not opaque - for the blend)
static bool copyOpaque(const SpriteDraw& d, double u, double v, uint32_t& dst)
{
    const uint32_t c = d.tex[(size_t)std::clamp((int)std::floor(v), 0, d.bh - 1) * d.bw + std::clamp((int)std::floor(u), 0, d.bw - 1)];
    if (c >> 24 != 255) return false;
    dst = c;
    return true;
}
// the device pixel (px, py) of a sprite: its if its centre is inside the clips and its rectangle
static void spritePixel(SpriteDraw& d, const SpriteGeometry& g, const SpriteTint& t, int px, int py, uint32_t& dst)
{
    const double cx = px + .5, cy = py + .5;
    if (d.shaped && !std::ranges::all_of(d.surf.clips, [&](const Clip& k) { return contains(k.path, cx, cy, k.eo); })) return;
    // (in the sprite's rectangle: its centre inside, or not - cairo_matrix_transform_point's own arithmetic, inline)
    const double qx = g.inv.xx * cx + g.inv.xy * cy + g.inv.x0, qy = g.inv.yx * cx + g.inv.yy * cy + g.inv.y0;
    if (qx < g.r.l || qy < g.r.t || qx >= g.r.r || qy >= g.r.b) return;
    const double u = g.src.l + (qx - g.r.l) / g.r.width() * g.src.width(), v = g.src.t + (qy - g.r.t) / g.r.height() * g.src.height();
    if (t.copies && copyOpaque(d, u, v, dst)) return;
    if (t.adds) return addSpritePixel(d, g.src, u, v, t.fixed, dst);
    float o[4];
    spriteSample(d, g.src, u, v, o);
    blendSpritePixel(dst, o, t.f, d.add);
}
// a sprite's pixels within area: those whose centre is inside its rectangle
static void fillSprite(SpriteDraw& d, const SpriteGeometry& g, const Box& area, const float tint[4])
{
    const PixelSpan span{ (int)std::ceil(area.l - .5), (int)std::ceil(area.r - .5), (int)std::ceil(area.t - .5), (int)std::ceil(area.b - .5) };
    const SpriteTint t = spriteTint(d, tint);
    if (t.adds && !d.shaped && g.inv.xy == 0 && g.inv.yx == 0) return addAlignedSprite(d, g, span, t.fixed);
    for (int py = span.y0; py < span.y1; ++py) {
        uint32_t* row = d.to->px.data() + (size_t)py * d.to->w;
        for (int px = span.x0; px < span.x1; ++px) spritePixel(d, g, t, px, py, row[px]);
    }
}
// one sprite of the batch (none drawn: clear, empty, its transform not invertible, or outside the clip)
static void drawSprite(SpriteDraw& d, const ID2D1SpriteBatch::Sprite& sp, const cairo_matrix_t& dev)
{
    if (sp.colour.a <= 0) return;
    const Box r = box(sp.dest);
    if (r.width() <= 0 || r.height() <= 0) return;
    const Box src = sp.hasSrc ? Box{ (double)sp.src.left, (double)sp.src.top, (double)sp.src.right, (double)sp.src.bottom } : Box{ 0, 0, (double)d.bw, (double)d.bh };
    const cairo_matrix_t t = then(cm(sp.transform), dev);
    cairo_matrix_t inv = t;
    if (cairo_matrix_invert(&inv) != CAIRO_STATUS_SUCCESS) return;
    const Box area = intersection(applied(r, t), d.clip);
    if (area.empty()) return;
    const float tint[4] = { sp.colour.r * sp.colour.a, sp.colour.g * sp.colour.a, sp.colour.b * sp.colour.a, sp.colour.a };
    fillSprite(d, { r, src, inv }, area, tint);
}
// A batch on the CPU, as Direct2D draws one - aliased, a pixel the sprite's when its centre is inside its rectangle (under
// its transform and the world's), the bitmap sampled there (nearest, or bilinear), tinted, over (or added to) what is
// below. (A surface's image drawing softens its edges whatever its antialiasing: the dissolve's grains a pixel wider.)
static void drawSprites(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w, const std::vector<ID2D1SpriteBatch::Sprite>& sprites, ID2D1Bitmap1* b, bool nearest)
{
    auto& x = ctx(dc);
    if (x.surfaces.empty() || !x.surfaces.back().bmp || b->px.empty()) return;
    Surface& surf = x.surfaces.back();
    ID2D1Bitmap1* to = surf.bmp.Get();
    finished(to);
    finished(b);
    const cairo_matrix_t dev = deviceOf(dc, w, surf);
    SpriteDraw d{ surf, to, { 0, 0, (double)to->w, (double)to->h }, false, dc.blend == D2D1_PRIMITIVE_BLEND_ADD, nearest, b->px.data(), (int)b->w, (int)b->h };
    for (auto& k : surf.clips) {
        d.clip = intersection(d.clip, bounds(k.path));
        if (!isRect(k.path)) d.shaped = true;
    }
    if (d.clip.empty()) return;
    for (auto& sp : sprites) drawSprite(d, sp, dev);
    to->touched();
}
void ID2D1DeviceContext::DrawSpriteBatch(ID2D1SpriteBatch* batch, ID2D1Bitmap1* bmp, D2D1_BITMAP_INTERPOLATION_MODE m, D2D1_SPRITE_OPTIONS)
{
    if (!batch || !bmp) return;
    submit(*this, [sprites = batch->sprites, b = ComPtr<ID2D1Bitmap1>(bmp), m](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        const bool nearest = m == D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
        if (gpu::Target* g = gpuOf(dc)) {   // each sprite: its part of the bitmap, under its own transform (then the world's), tinted - one draw
            const cairo_matrix_t dev = deviceOf(dc, w, ctx(dc).surfaces.front());
            std::vector<gpu::Sprite> all;
            all.reserve(sprites.size());
            for (auto& sp : sprites) {
                if (sp.colour.a <= 0) continue;
                const gpu::Rect src = sp.hasSrc ? gpu::Rect{ (float)sp.src.left, (float)sp.src.top, (float)(sp.src.right - sp.src.left), (float)(sp.src.bottom - sp.src.top) } :
                                                  gpu::Rect{ 0, 0, (float)b->w, (float)b->h };
                all.push_back({ rectOf(box(sp.dest)), src, sp.colour, xfOf(then(cm(sp.transform), dev)) });
            }
            g->sprites(b.Get(), all, nearest, blendOf(dc));
            return;
        }
        drawSprites(dc, w, sprites, b.Get(), nearest);
    });
}

// clips and layers -----------------------------------------------------------------------------------------------------
static Box clipBounds(const Surface& s)
{
    Box r{ 0, 0, s.bmp ? (double)s.bmp->w : 0, s.bmp ? (double)s.bmp->h : 0 };
    for (auto& c : s.clips) r = intersection(r, bounds(c.path));
    return r;
}
void ID2D1DeviceContext::PushAxisAlignedClip(const D2D1_RECT_F& r, D2D1_ANTIALIAS_MODE m)
{
    submit(*this, [r, m](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        auto& x = ctx(dc);
        if (x.surfaces.empty()) return;
        auto& s = x.surfaces.back();
        Box d = applied(box(r), deviceOf(dc, w, s));   // (turned: its bounding box, as Direct2D's)
        if (m == D2D1_ANTIALIAS_MODE_ALIASED) {
            d = { std::round(d.l), std::round(d.t), std::round(d.r), std::round(d.b) };
            d.r = std::max(d.l, d.r);
            d.b = std::max(d.t, d.b);
        }
        x.pushes.push_back({ Push::AxisClip, 1 });
        if (gpu::Target* g = gpuOf(dc)) g->pushClip(rectOf(d));
        else {
            s.clips.push_back({ rectPath(d), false });
            ++s.clipsVersion;
        }
    });
}
// a push popped on the graphics card: its layer, or its clips
static void popOnCard(gpu::Target* g, const Push& p)
{
    if (p.kind == Push::Layer) g->popLayer();
    else
        for (int i = 0; i < std::max(1, p.count); ++i) g->popClip();
}
void ID2D1DeviceContext::PopAxisAlignedClip()
{
    submit(*this, [](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F&) {
        auto& x = ctx(dc);
        if (x.pushes.empty() || x.surfaces.empty()) return;
        auto p = x.pushes.back();
        x.pushes.pop_back();
        if (gpu::Target* g = gpuOf(dc)) {
            popOnCard(g, p);
            return;
        }
        auto& s = x.surfaces.back();
        for (int i = 0; i < p.count && !s.clips.empty(); ++i) s.clips.pop_back();
        ++s.clipsVersion;
    });
}
// an opacity brush's alpha over a layer's pixels, as the world is now (its own transform within)
static std::vector<uint8_t> opacityMask(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w, const Paint& brush, const Surface& layer)
{
    auto m = pixelsOf(layer.bmp->w, layer.bmp->h, D2D1_ALPHA_MODE_PREMULTIPLIED);
    const cairo_matrix_t t = then(then(cm(w), scaling(dc.dpiX / 96, dc.dpiY / 96)), translation(-layer.ox, -layer.oy));
    if (invertible(t)) {
        cairo_t* c = contextOf(m.Get());
        cairo_save(c);
        cairo_transform(c, &t);
        Box all;
        cairo_clip_extents(c, &all.l, &all.t, &all.r, &all.b);
        cairo_rectangle(c, all.l, all.t, all.width(), all.height());
        if (brush.kind == Paint::Solid) {
            setColour(c, 0, 0, 0, brush.colour.a * brush.opacity);
            cairo_fill(c);
        } else {
            cairo_clip(c);
            fillClipWith(c, brush);
        }
        cairo_restore(c);
        finished(m.Get());
    }
    std::vector<uint8_t> mask(m->px.size());
    for (size_t i = 0; i < mask.size(); ++i) mask[i] = (uint8_t)(m->px[i] >> 24);
    return mask;
}
// A layer on the graphics card: bounds alone (or a mask that is a rectangle) at full opacity - a clip; a rounded rectangle,
// upright, its corners circles, at full opacity - the scissor's rounded clip; else a layer of its own, composited through
// its mask (non-zero) - an opacity brush not taken but for its opacity, as on macOS
static bool roundClipOnCard(gpu::Target* g, ID2D1Geometry* mask, const cairo_matrix_t& mt, const std::optional<Box>& b)
{
    auto* rr = dynamic_cast<ID2D1RoundedRectangleGeometry*>(mask);
    if (!rr || mt.yx != 0 || mt.xy != 0 || std::fabs(std::fabs(mt.xx) - std::fabs(mt.yy)) > 1e-4 || std::fabs(rr->shape.radiusX - rr->shape.radiusY) > 1e-4f || g->roundClipped()) return false;
    g->pushClip(b ? rectOf(*b) : gpu::Rect{ -1e6f, -1e6f, 2e6f, 2e6f });
    g->pushClip(rectOf(applied(box(rr->shape.rect), mt)), rr->shape.radiusX * (float)std::fabs(mt.xx));
    return true;
}
// a layer's mask (mt: to the device's pixels) and bounds there - a mask that is a rectangle taken into its bounds
struct CardLayer {
    std::optional<Path> m;
    std::optional<Box> b;
};
static CardLayer cardLayerOf(ID2D1Geometry* mask, const cairo_matrix_t& mt, const D2D1_RECT_F& content, const cairo_matrix_t& dev)
{
    CardLayer l;
    if (mask && mask->filledPath) l.m = transformed(*(const Path*)mask->filledPath, mt);
    if (!infinite(content)) l.b = applied(box(content), dev);
    if (l.m && isRect(*l.m)) {
        l.b = l.b ? intersection(*l.b, bounds(*l.m)) : bounds(*l.m);
        l.m.reset();
    }
    return l;
}
static void pushLayerOnCard(ID2D1DeviceContext& dc, gpu::Target* g, ID2D1Geometry* mask, const cairo_matrix_t& mt, const D2D1_RECT_F& content, const cairo_matrix_t& dev, float opacity, bool full)
{
    auto& x = ctx(dc);
    auto [m, b] = cardLayerOf(mask, mt, content, dev);
    if (m && full && roundClipOnCard(g, mask, mt, b)) x.pushes.push_back({ Push::AxisClip, 2 });
    else if (!m && full) {
        g->pushClip(b ? rectOf(*b) : gpu::Rect{ -1e6f, -1e6f, 2e6f, 2e6f });
        x.pushes.push_back({ Push::AxisClip, 1 });
    } else {
        const gpu::Path mv = m ? viewOf(*m) : gpu::Path{};
        const gpu::Rect br = b ? rectOf(*b) : gpu::Rect{};
        g->pushLayer(m ? &mv : nullptr, b ? &br : nullptr, opacity);
        x.pushes.push_back({ Push::Layer, 0 });
    }
}
// A layer's parameters as pushed (its opacity brush's paint taken then: none, no brush)
struct LayerPush {
    ComPtr<ID2D1Geometry> mask;
    D2D1_MATRIX_3X2_F maskTransform;
    D2D1_RECT_F content;
    float opacity;
    std::shared_ptr<Paint> brush;
};
// a layer on the CPU with a bitmap of its own, as big as it can show within its clips (in the surface's pixels)
static void pushLayerBitmap(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w, std::vector<Clip> clips, const LayerPush& p)
{
    auto& x = ctx(dc);
    auto& s = x.surfaces.back();
    Box area = clipBounds(s);
    for (auto& c : clips) area = intersection(area, bounds(c.path));
    area = area.empty() ? Box{} : integral(area);
    Surface layer;
    layer.opacity = std::clamp(p.opacity, 0.f, 1.f);
    layer.under = std::move(clips);
    const UINT lw = (UINT)std::max(0.0, area.width()), lh = (UINT)std::max(0.0, area.height());
    layer.ox = s.ox + (int)area.l;
    layer.oy = s.oy + (int)area.t;
    if (lw && lh) layer.bmp = pixelsOf(lw, lh, D2D1_ALPHA_MODE_PREMULTIPLIED);
    if (p.brush && lw && lh) {
        layer.mask = opacityMask(dc, w, *p.brush, layer);
        layer.mx = (int)area.l;
        layer.my = (int)area.t;
    }
    x.surfaces.push_back(std::move(layer));
    x.pushes.push_back({ Push::Layer, 0 });
}
// a layer on the CPU: its mask and bounds clips - only those at full opacity without a brush, else a bitmap of its own
static void pushLayerOnCpu(ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w, const cairo_matrix_t& dev, const LayerPush& p)
{
    auto& x = ctx(dc);
    auto& s = x.surfaces.back();
    std::vector<Clip> clips;   // (in this surface's pixels)
    if (p.mask && p.mask->filledPath) clips.push_back({ transformed(*(const Path*)p.mask->filledPath, then(cm(p.maskTransform), dev)), p.mask->fill == D2D1_FILL_MODE_ALTERNATE });
    if (!infinite(p.content)) clips.push_back({ transformed(rectPath(box(p.content)), dev), false });
    if (p.opacity >= .999f && !p.brush) {   // only a clip: no bitmap of its own
        for (auto& c : clips) s.clips.push_back(c);
        ++s.clipsVersion;
        x.pushes.push_back({ Push::ClipLayer, (int)clips.size() });
        return;
    }
    pushLayerBitmap(dc, w, std::move(clips), p);
}
void ID2D1DeviceContext::PushLayer(const D2D1_LAYER_PARAMETERS1& lp, void*)
{
    submit(*this, [p = LayerPush{ ComPtr<ID2D1Geometry>(lp.geometricMask), lp.maskTransform, lp.contentBounds, lp.opacity,
                                  lp.opacityBrush ? std::make_shared<Paint>(paintOf(lp.opacityBrush)) : nullptr }](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F& w) {
        auto& x = ctx(dc);
        if (x.surfaces.empty()) return;
        const cairo_matrix_t dev = deviceOf(dc, w, x.surfaces.back());
        if (gpu::Target* g = gpuOf(dc)) {
            pushLayerOnCard(dc, g, p.mask.Get(), then(cm(p.maskTransform), dev), p.content, dev, p.opacity * (p.brush ? p.brush->opacity : 1), p.opacity >= .999f && !p.brush);
            return;
        }
        pushLayerOnCpu(dc, w, dev, p);
    });
}
// a layer onto the one below: through the clips there and its own, its opacity brush's alpha and its opacity
static void composite(Surface& layer, Surface& below)
{
    cairo_t* c = contextOf(below.bmp.Get());
    auto* img = (cairo_surface_t*)layer.bmp->cgImage();
    if (!c || !img) return;
    cairo_save(c);
    clipTo(c, below.clips);
    clipTo(c, layer.under);
    const double ax = layer.ox - below.ox, ay = layer.oy - below.oy;
    cairo_set_source_surface(c, img, ax, ay);
    if (!layer.mask.empty()) {
        cairo_surface_t* m = cairo_image_surface_create(CAIRO_FORMAT_A8, (int)layer.bmp->w, (int)layer.bmp->h);
        const int stride = cairo_image_surface_get_stride(m);
        unsigned char* bits = cairo_image_surface_get_data(m);
        for (UINT y = 0; y < layer.bmp->h; ++y)
            for (UINT x = 0; x < layer.bmp->w; ++x) bits[(size_t)y * stride + x] = (unsigned char)std::lround(layer.mask[(size_t)y * layer.bmp->w + x] * layer.opacity);
        cairo_surface_mark_dirty(m);
        cairo_mask_surface(c, m, ax, ay);
        cairo_surface_destroy(m);
    } else cairo_paint_with_alpha(c, level(layer.opacity));
    cairo_restore(c);
    below.bmp->touched();
}
void ID2D1DeviceContext::PopLayer()
{
    submit(*this, [](ID2D1DeviceContext& dc, const D2D1_MATRIX_3X2_F&) {
        auto& x = ctx(dc);
        if (x.pushes.empty() || x.surfaces.empty()) return;
        auto p = x.pushes.back();
        x.pushes.pop_back();
        if (gpu::Target* g = gpuOf(dc)) {
            popOnCard(g, p);
            return;
        }
        if (p.kind != Push::Layer) {   // a clip-only layer (or an axis clip popped as one)
            auto& s = x.surfaces.back();
            for (int i = 0; i < p.count && !s.clips.empty(); ++i) s.clips.pop_back();
            ++s.clipsVersion;
            return;
        }
        if (x.surfaces.size() < 2) return;
        Surface layer = std::move(x.surfaces.back());
        x.surfaces.pop_back();
        Surface& below = x.surfaces.back();
        settle(layer);
        settle(below);
        if (layer.bmp && below.bmp) composite(layer, below);
    });
}

// ---- WIC: pixels out, PNG files in and out (UI tests' snapshots) ---------------------------------------------------
HRESULT IWICBitmapSource::CopyPixels(const WICRect* r, UINT stride, UINT size, BYTE* out)
{
    if (!image || !out) return E_INVALIDARG;
    const WICRect all{ 0, 0, (INT)w, (INT)h };
    const WICRect& q = r ? *r : all;
    if ((size_t)stride * (size_t)q.Height > size) return E_INVALIDARG;
    // the image at the size it gives (a scaler's), premultiplied BGRA; then straight when asked (32bppBGRA)
    const std::vector<uint32_t> px = drawnAt(*(Pixels*)image, w, h);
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
    image = retain((Pixels*)from->image);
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
    std::vector<uint32_t> px = f.px;   // (a PNG's alpha is straight: premultiplied pixels undone first)
    if (f.format != GUID_WICPixelFormat32bppBGRA)
        for (auto& p : px) {
            const uint32_t a = p >> 24;
            if (!a || a == 255) continue;
            auto un = [&](int s) { return std::min(255u, (((p >> s) & 255) * 255 + a / 2) / a) << s; };
            p = (a << 24) | un(16) | un(8) | un(0);
        }
    png_image img{};
    img.version = PNG_IMAGE_VERSION;
    img.width = f.w;
    img.height = f.h;
    img.format = PNG_FORMAT_BGRA;
    return png_image_write_to_file(&img, utf8(stream->file).c_str(), 0, px.data(), (png_int_32)(f.w * 4), nullptr) ? S_OK : E_FAIL;
}
