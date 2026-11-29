// The Canvas's frame on Skia (CanvasSkia.h): a raster surface on the CPU, as Chrome draws with --disable-gpu - its pixels
// the frame read back, or uploaded to be shown.
#include <algorithm>
#include "CanvasSkia.h"
#include "BackdropFilter.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontArguments.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkImage.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSurface.h"
#include "include/core/SkSurfaceProps.h"
#include "include/core/SkTextBlob.h"
#include "include/core/SkTypeface.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"
#include "include/core/SkColorFilter.h"
#include "modules/skshaper/include/SkShaper.h"
#include "modules/skshaper/include/SkShaper_factory.h"
#ifdef _WIN32
#include "include/ports/SkTypeface_win.h"
#else
#include "include/ports/SkFontMgr_mac_ct.h"
#endif
#include <cmath>
#include <map>
#include <unordered_map>
#include <mutex>

namespace ooidget_ui::skf {

struct Frame {
    SkBitmap bitmap;
    std::unique_ptr<SkCanvas> canvas;
    bool alpha = false;
    std::vector<int> saves;   // (each push: the saves it made)
    SkCanvas* cur = nullptr;   // (what is drawn into: the frame, or a picture being recorded)
    // pictures kept: a part's drawing recorded once - its commands, not its pixels - and played back while it is the same;
    // its pixels those of drawing it, wherever it is now (m0: the transform it was recorded under)
    struct Kept {
        sk_sp<SkPicture> pic;
        uint64_t version = 0;
        SkMatrix m0;
        uint64_t used = 0;
    };
    std::unordered_map<std::wstring, Kept> kept;
    uint64_t frameNo = 0;
    struct Recording {
        std::unique_ptr<SkPictureRecorder> rec;
        SkCanvas* was = nullptr;
        std::vector<int> saves;
        SkMatrix m0;
    };
    std::vector<Recording> recording;
};

struct FileTypeface {
    sk_sp<SkTypeface> base;
    mutable std::map<std::string, sk_sp<SkTypeface>> variations;
};

bool available() { return true; }

namespace {
// (subpixel text as Chrome draws it on Windows: its stripes red, green, blue)
SkSurfaceProps propsOf()
{
    // (contrast 1, gamma 2.2: Chrome's text on Windows, against its screenshots - light on dark within a level or so; Skia's
    // own 0.2 and 1.4 drew it a little light. OOIDGET_SK_TEXT="contrast,gamma" to try others)
    float contrast = 1.f, gamma = 2.2f;
    if (const char* e = std::getenv("OOIDGET_SK_TEXT")) std::sscanf(e, "%f,%f", &contrast, &gamma);
    return SkSurfaceProps(0, kRGB_H_SkPixelGeometry, contrast, gamma);
}
const SkSurfaceProps kProps = propsOf();
void make(Frame* f, int w, int h)
{
    f->bitmap.allocPixels(SkImageInfo::Make(std::max(1, w), std::max(1, h), kBGRA_8888_SkColorType, f->alpha ? kPremul_SkAlphaType : kOpaque_SkAlphaType));
    f->canvas = std::make_unique<SkCanvas>(f->bitmap, kProps);
    f->cur = f->canvas.get();
    f->saves.clear();
}
SkColor4f colour(uint32_t rgb, float a) { return SkColor4f::FromColor(SkColorSetARGB((U8CPU)std::lround(std::clamp(a, 0.f, 1.f) * 255), (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255)); }
SkPaint paintOf(uint32_t rgb, float a)
{
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(SkColorSetARGB((U8CPU)std::lround(std::clamp(a, 0.f, 1.f) * 255), (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255));
    return p;
}
SkPath pathOf(const std::vector<float>& xy, bool close)
{
    SkPathBuilder b;
    if (xy.size() < 4) return b.detach();
    b.moveTo(xy[0], xy[1]);
    for (size_t i = 2; i + 1 < xy.size(); i += 2) b.lineTo(xy[i], xy[i + 1]);
    if (close) b.close();
    return b.detach();
}
SkGradient gradientOf(const std::vector<Stop>& st)
{
    std::vector<SkColor4f> cs;
    std::vector<float> ps;
    for (const auto& s : st) {
        cs.push_back(colour(s.rgb, s.alpha));
        ps.push_back(s.pos);
    }
    SkGradient::Interpolation premul;
    premul.fInPremul = SkGradient::Interpolation::InPremul::kYes;   // (as a browser mixes its gradients)
    return SkGradient(SkGradient::Colors({ cs.data(), cs.size() }, { ps.data(), ps.size() }, SkTileMode::kClamp), premul);
}

// fonts: the system's (DirectWrite's, as Chrome's), and the files added - the built-in Inter among them
std::mutex fontLock;
sk_sp<SkFontMgr> fontMgr()
{
#ifdef _WIN32
    static sk_sp<SkFontMgr> m = SkFontMgr_New_DirectWrite();
#else
    static sk_sp<SkFontMgr> m = SkFontMgr_New_CoreText(nullptr);
#endif
    return m;
}
std::map<std::wstring, sk_sp<SkTypeface>>& added()
{
    static std::map<std::wstring, sk_sp<SkTypeface>> a;
    return a;
}   // (by family)
std::wstring& fallbackFamily()
{
    static std::wstring f;
    return f;
}   // (defaultFamily's; under fontLock)
std::string utf8(std::wstring_view w)
{
    std::string o;
    for (size_t i = 0; i < w.size(); ++i) {
        uint32_t c = w[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < w.size()) {
            c = 0x10000 + ((c - 0xd800) << 10) + (w[i + 1] - 0xdc00);
            ++i;
        }
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) {
            o += (char)(0xc0 | (c >> 6));
            o += (char)(0x80 | (c & 63));
        } else if (c < 0x10000) {
            o += (char)(0xe0 | (c >> 12));
            o += (char)(0x80 | ((c >> 6) & 63));
            o += (char)(0x80 | (c & 63));
        } else {
            o += (char)(0xf0 | (c >> 18));
            o += (char)(0x80 | ((c >> 12) & 63));
            o += (char)(0x80 | ((c >> 6) & 63));
            o += (char)(0x80 | (c & 63));
        }
    }
    return o;
}
void remember(sk_sp<SkTypeface> tf, const std::vector<std::wstring>& aliases = {})
{
    if (!tf) return;
    {
        std::lock_guard<std::mutex> g(fontLock);
        for (const auto& a : aliases) added()[a] = tf;
    }
    SkString name;
    tf->getFamilyName(&name);
    std::wstring w;
    for (const char* p = name.c_str(); *p; ++p) w += (wchar_t)(unsigned char)*p;
    std::lock_guard<std::mutex> g(fontLock);
    added()[w] = std::move(tf);
}
// The system's fonts already select instances by style. Only the app's own faces are varied by the caller.
std::pair<sk_sp<SkTypeface>, bool> baseTypeface(const Font& f)
{
    if (f.fileTypeface) return { f.fileTypeface->base, true };
    sk_sp<SkTypeface> base;
    {
        std::lock_guard<std::mutex> g(fontLock);
        if (auto it = added().find(f.family); it != added().end()) return { it->second, true };
    }
    const SkFontStyle style(f.weight > 0 ? f.weight : 400, f.stretch > 0 ? f.stretch : 5, f.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant);
    if (auto match = fontMgr()->matchFamilyStyle(utf8(f.family).c_str(), style)) return { std::move(match), false };
    {
        std::lock_guard<std::mutex> g(fontLock);
        if (auto it = added().find(fallbackFamily()); it != added().end()) return { it->second, true };
    }
    base = fontMgr()->matchFamilyStyle("Segoe UI", style);
    if (!base) base = fontMgr()->legacyMakeTypeface(nullptr, style);
    return { std::move(base), false };
}
std::vector<SkFontArguments::VariationPosition::Coordinate> fontCoordinates(const Font& f)
{
    std::vector<SkFontArguments::VariationPosition::Coordinate> co;
    co.push_back({ SkSetFourByteTag('w', 'g', 'h', 't'), (float)(f.weight > 0 ? f.weight : 400) });
    static const float widths[] = { 100, 50, 62.5f, 75, 87.5f, 100, 112.5f, 125, 150, 200 };
    if (f.stretch > 0 && f.stretch <= 9 && f.stretch != 5) co.push_back({ SkSetFourByteTag('w', 'd', 't', 'h'), widths[f.stretch] });
    for (const auto& [t, v] : f.axes)
        if (t.size() == 4) {
            const SkFourByteTag tag = SkSetFourByteTag(t[0], t[1], t[2], t[3]);
            bool set = false;
            for (auto& c : co)
                if (c.axis == tag) {
                    c.value = v;
                    set = true;
                }
            if (!set) co.push_back({ tag, v });
        }
    return co;
}
sk_sp<SkTypeface> varyTypeface(const SkTypeface& base, const Font& f)
{
    auto co = fontCoordinates(f);
    // Keep the face's optical size unless explicitly set (CSS font-optical-sizing: none).
    const SkFourByteTag opsz = SkSetFourByteTag('o', 'p', 's', 'z');
    if (std::none_of(co.begin(), co.end(), [&](const auto& c) { return c.axis == opsz; })) {
        std::vector<SkFontParameters::Variation::Axis> axes(std::max(0, base.getVariationDesignParameters({})));
        base.getVariationDesignParameters(axes);
        for (const auto& a : axes)
            if (a.tag == opsz) co.push_back({ opsz, a.def });
    }
    SkFontArguments args;
    args.setVariationDesignPosition({ co.data(), (int)co.size() });
    return base.makeClone(args);
}
sk_sp<SkTypeface> typefaceOf(const Font& f)
{
    static std::map<std::string, sk_sp<SkTypeface>> made;
    static std::mutex lock;
    auto& cache = f.fileTypeface ? f.fileTypeface->variations : made;
    std::string key = utf8(f.family) + "|" + std::to_string(f.weight) + "|" + std::to_string(f.stretch) + (f.italic ? "|i" : "");
    for (const auto& [t, v] : f.axes) key += "|" + t + "=" + std::to_string(v);
    {
        std::lock_guard<std::mutex> g(lock);
        if (auto it = cache.find(key); it != cache.end()) return it->second;
    }
    auto [base, own] = baseTypeface(f);
    if (own && base && base->getVariationDesignPosition({}) > 0)
        if (auto varied = varyTypeface(*base, f)) base = std::move(varied);
    std::lock_guard<std::mutex> g(lock);
    return cache.emplace(std::move(key), std::move(base)).first->second;
}
SkFont fontOf(const Font& f, bool lcd)
{
    SkFont font(typefaceOf(f), f.size);
    font.setSubpixel(true);
    font.setHinting(SkFontHinting::kNone);   // (Chrome's, as the parity tests run it: --font-render-hinting=none)
    font.setEdging(lcd ? SkFont::Edging::kSubpixelAntiAlias : SkFont::Edging::kAntiAlias);
    font.setLinearMetrics(true);
#ifdef __APPLE__
    font.setHinting(SkFontHinting::kSlight);   // (Chrome's on macOS: Skia's CoreText glyphs smoothed - as CoreText draws them - only when hinted)
#endif
    return font;
}
sk_sp<SkTextBlob> shapedNow(const Font& f, std::wstring_view s, bool lcd, float* width)
{
    const std::string u = utf8(s);
    const SkFont font = fontOf(f, lcd);
    thread_local std::unique_ptr<SkShaper> sh = SkShaper::Make(fontMgr());   // (HarfBuzz's, as Chrome's: its kerning and ligatures - made once)
    // (its width: its runs' advances summed - the handler's end point is the next line's start, back at x 0)
    struct Measured final : SkShaper::RunHandler {
        SkTextBlobBuilderRunHandler inner;
        float width = 0;
        explicit Measured(const char* t) : inner(t, { 0, 0 }) {}
        void beginLine() override { inner.beginLine(); }
        void runInfo(const RunInfo& info) override
        {
            width += info.fAdvance.fX;
            inner.runInfo(info);
        }
        void commitRunInfo() override { inner.commitRunInfo(); }
        Buffer runBuffer(const RunInfo& info) override { return inner.runBuffer(info); }
        void commitRunBuffer(const RunInfo& info) override { inner.commitRunBuffer(info); }
        void commitLine() override { inner.commitLine(); }
    } handler(u.c_str());
    if (sh) sh->shape(u.c_str(), u.size(), font, true, 1e6f, &handler);
    if (width) *width = handler.width;
    return handler.inner.makeBlob();
}
// a line shaped once: its glyphs and width kept by font, size, edging and text - the same labels every frame shaped once,
// not each time they are drawn (and measured: a centred line asks its width first)
sk_sp<SkTextBlob> shaped(const Font& f, std::wstring_view s, bool lcd, float* width)
{
    struct Shaped {
        sk_sp<SkTextBlob> blob;
        float width = 0;
        uint64_t used = 0;
    };
    thread_local std::unordered_map<std::wstring, Shaped> cache;
    thread_local uint64_t tick = 0;
    std::wstring key;
    key.reserve(f.family.size() + s.size() + 56);
    wchar_t head[80];
    const unsigned faceId = f.fileTypeface ? f.fileTypeface->base->uniqueID() : 0;
    swprintf(head, 80, L"|%u|%d|%d|%.3f|%d|%d|", faceId, f.weight, f.stretch, f.size, lcd ? 1 : 0, f.italic ? 1 : 0);
    key += f.family;
    key += head;
    for (const auto& [t, v] : f.axes) {
        wchar_t a[32];
        swprintf(a, 32, L"%hs=%.2f,", t.c_str(), v);
        key += a;
    }
    key += L'\x1f';
    key += s;
    ++tick;
    if (auto it = cache.find(key); it != cache.end()) {
        it->second.used = tick;
        if (width) *width = it->second.width;
        return it->second.blob;
    }
    if (cache.size() > 8000)   // (lines not drawn for a while go)
        for (auto it = cache.begin(); it != cache.end();) it = tick - it->second.used > 4000 ? cache.erase(it) : std::next(it);
    Shaped& e = cache[key];
    e.blob = shapedNow(f, s, lcd, &e.width);
    e.used = tick;
    if (width) *width = e.width;
    return e.blob;
}
}

Frame* create(int w, int h, bool alpha)
{
    auto* f = new Frame;
    f->alpha = alpha;
    make(f, w, h);
    return f;
}
void destroy(Frame* f) { delete f; }
void resize(Frame* f, int w, int h)
{
    if (f->bitmap.width() != w || f->bitmap.height() != h) make(f, w, h);
}

void matrix(Frame* f, const float m[6], float scale)
{
    // (Direct2D's row vectors: x' = m11 x + m21 y + dx, y' = m12 x + m22 y + dy - then device pixels)
    f->cur->setMatrix(SkMatrix::MakeAll(m[0] * scale, m[2] * scale, m[4] * scale, m[1] * scale, m[3] * scale, m[5] * scale, 0, 0, 1));
}
void clear(Frame* f, uint32_t rgb, float a) { f->cur->clear(colour(rgb, f->alpha ? a : 1.f)); }

void rect(Frame* f, float x, float y, float w, float h, uint32_t rgb, float a, float radius)
{
    const SkPaint p = paintOf(rgb, a);
    const SkRect r = SkRect::MakeXYWH(x, y, w, h);
    if (radius > 0) f->cur->drawRRect(SkRRect::MakeRectXY(r, radius, radius), p);
    else f->cur->drawRect(r, p);
}
void strokeRect(Frame* f, float x, float y, float w, float h, uint32_t rgb, float a, float width, float radius)
{
    SkPaint p = paintOf(rgb, a);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(width);
    const SkRect r = SkRect::MakeXYWH(x, y, w, h);
    if (radius > 0) f->cur->drawRRect(SkRRect::MakeRectXY(r, radius, radius), p);
    else f->cur->drawRect(r, p);
}
void line(Frame* f, float x0, float y0, float x1, float y1, uint32_t rgb, float a, float width)
{
    SkPaint p = paintOf(rgb, a);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(width);
    f->cur->drawLine(x0, y0, x1, y1, p);
}
void polygon(Frame* f, const std::vector<float>& xy, uint32_t rgb, float a)
{
    if (xy.size() >= 6) f->cur->drawPath(pathOf(xy, true), paintOf(rgb, a));
}
void polyline(Frame* f, const std::vector<float>& xy, uint32_t rgb, float a, float width, bool roundCaps)
{
    if (xy.size() < 4) return;
    SkPaint p = paintOf(rgb, a);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(width);
    if (roundCaps) {
        p.setStrokeCap(SkPaint::kRound_Cap);
        p.setStrokeJoin(SkPaint::kRound_Join);
    }
    f->cur->drawPath(pathOf(xy, false), p);
}
void ellipse(Frame* f, float cx, float cy, float rx, float ry, uint32_t rgb, float a) { f->cur->drawOval(SkRect::MakeLTRB(cx - rx, cy - ry, cx + rx, cy + ry), paintOf(rgb, a)); }
void radial(Frame* f, float cx, float cy, float rx, float ry, float fx, float fy, const std::vector<Stop>& st)
{
    if (rx <= 0 || ry <= 0 || st.empty()) return;
    // (its own space: a circle of radius rx, scaled to ry down; the focus where it was asked for)
    const SkMatrix lm = SkMatrix::Translate(cx, cy) * SkMatrix::Scale(1, ry / rx) * SkMatrix::Translate(-cx, -cy);
    const float fyl = cy + (fy - cy) * rx / ry;
    SkPaint p;
    p.setAntiAlias(true);
    p.setShader(fx == cx && fyl == cy ? SkShaders::RadialGradient({ cx, cy }, rx, gradientOf(st), &lm) : SkShaders::TwoPointConicalGradient({ fx, fyl }, 0, { cx, cy }, rx, gradientOf(st), &lm));
    f->cur->drawOval(SkRect::MakeLTRB(cx - rx, cy - ry, cx + rx, cy + ry), p);
}
void linear(Frame* f, float x, float y, float w, float h, float x0, float y0, float x1, float y1, const std::vector<Stop>& st, float radius)
{
    if (w <= 0 || h <= 0 || st.empty()) return;
    const SkPoint pts[2] = { { x0, y0 }, { x1, y1 } };
    SkPaint p;
    p.setAntiAlias(true);
    p.setShader(SkShaders::LinearGradient(pts, gradientOf(st)));
    const SkRect r = SkRect::MakeXYWH(x, y, w, h);
    if (radius > 0) f->cur->drawRRect(SkRRect::MakeRectXY(r, radius, radius), p);
    else f->cur->drawRect(r, p);
}

void polygonLinear(Frame* f, const std::vector<float>& xy, float x0, float y0, float x1, float y1, const std::vector<Stop>& st)
{
    if (xy.size() < 6 || st.empty()) return;
    const SkPoint pts[2] = { { x0, y0 }, { x1, y1 } };
    SkPaint p;
    p.setAntiAlias(true);
    p.setShader(SkShaders::LinearGradient(pts, gradientOf(st)));
    f->cur->drawPath(pathOf(xy, true), p);
}
void strokePolygon(Frame* f, const std::vector<float>& xy, uint32_t rgb, float a, float width, bool roundJoins)
{
    if (xy.size() < 6) return;
    SkPaint p = paintOf(rgb, a);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(width);
    if (roundJoins) p.setStrokeJoin(SkPaint::kRound_Join);
    f->cur->drawPath(pathOf(xy, true), p);
}
void strokeEllipse(Frame* f, float cx, float cy, float rx, float ry, uint32_t rgb, float a, float width)
{
    SkPaint p = paintOf(rgb, a);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(width);
    f->cur->drawOval(SkRect::MakeLTRB(cx - rx, cy - ry, cx + rx, cy + ry), p);
}
void arc(Frame* f, float cx, float cy, float radius, float fromDeg, float toDeg, uint32_t rgb, float a, float width, bool roundCaps)
{
    if (radius <= 0 || toDeg == fromDeg) return;
    if (toDeg < fromDeg) std::swap(fromDeg, toDeg);
    SkPaint p = paintOf(rgb, a);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(width);
    if (roundCaps) p.setStrokeCap(SkPaint::kRound_Cap);
    // (0 degrees up, clockwise; Skia's 0 to the right)
    f->cur->drawArc(SkRect::MakeLTRB(cx - radius, cy - radius, cx + radius, cy + radius), fromDeg - 90, toDeg - fromDeg, false, p);
}
void dashedRect(Frame* f, float x, float y, float w, float h, uint32_t rgb, float a, float width, float radius, float dash, float gap, float offset)
{
    SkPaint p = paintOf(rgb, a);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(width);
    const float iv[2] = { dash, std::max(.01f, gap) };
    p.setPathEffect(SkDashPathEffect::Make({ iv, 2 }, offset));
    const SkRect r = SkRect::MakeXYWH(x, y, w, h);
    if (radius > 0) f->cur->drawRRect(SkRRect::MakeRectXY(r, radius, radius), p);
    else f->cur->drawRect(r, p);
}
void clipRect(Frame* f, float x, float y, float w, float h, bool aa)
{
    f->cur->save();
    f->saves.push_back(1);
    f->cur->clipRect(SkRect::MakeXYWH(x, y, w, h), aa);
}
void clipRounded(Frame* f, float x, float y, float w, float h, float radius)
{
    f->cur->save();
    f->saves.push_back(1);
    f->cur->clipRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(x, y, w, h), radius, radius), true);
}
void clipPath(Frame* f, const std::vector<float>& xy)
{
    f->cur->save();
    f->saves.push_back(1);
    if (xy.size() >= 6) f->cur->clipPath(pathOf(xy, true), true);
    else f->cur->clipRect(SkRect::MakeEmpty());
}
void layer(Frame* f, float alpha, const float* b)
{
    if (b) {   // (clipped to its bounds, then faded as a whole: one push, two saves)
        const SkRect r = SkRect::MakeXYWH(b[0], b[1], b[2], b[3]);
        f->cur->save();
        f->cur->clipRect(r, true);
        f->cur->saveLayerAlphaf(&r, std::clamp(alpha, 0.f, 1.f));
        f->saves.push_back(2);
    } else {
        f->cur->saveLayerAlphaf(nullptr, std::clamp(alpha, 0.f, 1.f));
        f->saves.push_back(1);
    }
}
void group(Frame* f, int mode, const float* b)
{
    // (Blend.h's Mode order: normal, the separable ones, the non-separable ones, plus-lighter)
    static constexpr SkBlendMode modes[] = { SkBlendMode::kSrcOver,    SkBlendMode::kMultiply,   SkBlendMode::kScreen,    SkBlendMode::kOverlay,    SkBlendMode::kDarken,     SkBlendMode::kLighten,
                                             SkBlendMode::kColorDodge, SkBlendMode::kColorBurn,  SkBlendMode::kHardLight, SkBlendMode::kSoftLight,  SkBlendMode::kDifference, SkBlendMode::kExclusion,
                                             SkBlendMode::kHue,        SkBlendMode::kSaturation, SkBlendMode::kColor,     SkBlendMode::kLuminosity, SkBlendMode::kPlus };
    SkPaint p;
    p.setBlendMode(mode >= 0 && mode < (int)std::size(modes) ? modes[mode] : SkBlendMode::kSrcOver);
    if (b) {   // (clipped to the device pixels it reaches, rounded out, as the Direct2D window blends them)
        const SkMatrix m = f->cur->getTotalMatrix();
        const SkRect dev = SkRect::Make(m.mapRect(SkRect::MakeXYWH(b[0], b[1], b[2], b[3])).roundOut());
        f->cur->save();
        f->cur->resetMatrix();
        f->cur->clipRect(dev, false);
        f->cur->setMatrix(m);
        f->cur->saveLayer(nullptr, &p);
        f->saves.push_back(2);
    } else {
        f->cur->saveLayer(nullptr, &p);
        f->saves.push_back(1);
    }
}
void backdrop(Frame* f, const std::vector<float>& xy, float sigma, const float m[20], float refract, float refractWidth)
{
    if (xy.size() < 6 || !f->recording.empty()) return;
    const SkPath path = pathOf(xy, true);
    const SkMatrix now = f->cur->getTotalMatrix();
    const float pad = 3 * sigma + 1;
    SkIRect dev = now.mapRect(path.getBounds()).makeOutset(pad, pad).roundOut();
    if (!dev.intersect(SkIRect::MakeWH(f->bitmap.width(), f->bitmap.height()))) return;
    // (the pixels under it, copied: filtered, then drawn back over themselves inside the outline)
    SkBitmap under;
    if (!under.tryAllocPixels(f->bitmap.info().makeWH(dev.width(), dev.height())) || !f->bitmap.readPixels(under.pixmap(), dev.x(), dev.y())) return;
    under.setImmutable();
    const sk_sp<SkImage> image = under.asImage();
    sk_sp<SkImageFilter> filter = SkImageFilters::ColorFilter(SkColorFilters::Matrix(m), sigma >= .25f ? SkImageFilters::Blur(sigma, sigma, SkTileMode::kDecal, nullptr) : nullptr);
    if (refract > 0 && refractWidth > 0) {   // (refraction: its map on these device pixels, Skia's feDisplacementMap - Chrome's)
        std::vector<float> dp(xy.size());
        for (size_t i = 0; i + 1 < xy.size(); i += 2) {
            const SkPoint q = now.mapPoint({ xy[i], xy[i + 1] });
            dp[i] = q.x();
            dp[i + 1] = q.y();
        }
        const auto map = ooidget_ui::backdrop::refractionMap(dp, dev.x(), dev.y(), 1, dev.width(), dev.height(), refract, refractWidth);
        const sk_sp<SkImage> mapImage =
            SkImages::RasterFromPixmapCopy(SkPixmap(SkImageInfo::Make(dev.width(), dev.height(), kRGBA_8888_SkColorType, kUnpremul_SkAlphaType), map.data(), (size_t)dev.width() * 4));
        const SkRect at = SkRect::Make(dev);
        filter = SkImageFilters::DisplacementMap(SkColorChannel::kR, SkColorChannel::kG, 2 * refract,
                                                 SkImageFilters::Image(mapImage, SkRect::MakeWH((float)dev.width(), (float)dev.height()), at, SkSamplingOptions()), std::move(filter));
    }
    SkPaint p;
    p.setImageFilter(std::move(filter));
    p.setBlendMode(SkBlendMode::kSrc);
    f->cur->save();
    f->cur->clipPath(path, true);
    f->cur->resetMatrix();
    f->cur->drawImage(image, (float)dev.x(), (float)dev.y(), SkSamplingOptions(), &p);
    f->cur->restore();
}
void filterGroup(Frame* f, float sigma, const float m[20], const std::vector<float>& clip)
{
    SkPaint p;
    p.setImageFilter(SkImageFilters::ColorFilter(SkColorFilters::Matrix(m), sigma >= .25f ? SkImageFilters::Blur(sigma, sigma, SkTileMode::kDecal, nullptr) : nullptr));
    if (clip.size() >= 6) {
        f->cur->save();
        f->cur->clipPath(pathOf(clip, true), true);
        f->cur->saveLayer(nullptr, &p);
        f->saves.push_back(2);
    }   // (clipped first: what it blurs too)
    else {
        f->cur->saveLayer(nullptr, &p);
        f->saves.push_back(1);
    }
}
void pop(Frame* f)
{
    if (f->saves.empty()) return;
    for (int k = f->saves.back(); k > 0; --k) f->cur->restore();
    f->saves.pop_back();
}
void reset(Frame* f)
{
    f->recording.clear();
    f->cur = f->canvas.get();
    f->cur->restoreToCount(1);
    f->saves.clear();
    f->cur->resetMatrix();
    if (++f->frameNo % 120 == 0)   // (pictures not drawn for a while go)
        for (auto it = f->kept.begin(); it != f->kept.end();) it = f->frameNo - it->second.used > 600 ? f->kept.erase(it) : std::next(it);
}
bool drawKept(Frame* f, const std::wstring& key, uint64_t version)
{
    const auto it = f->kept.find(key);
    if (it == f->kept.end() || it->second.version != version || !it->second.pic) return false;
    it->second.used = f->frameNo;
    SkMatrix inv;
    if (!it->second.m0.invert(&inv)) return false;
    // (recorded under m0, its own transforms absolute: played back under now * m0^-1 - moved, zoomed, as it is now)
    const SkMatrix now = f->cur->getTotalMatrix();
    f->cur->save();
    f->cur->setMatrix(now * inv);
    f->cur->drawPicture(it->second.pic);
    f->cur->restore();
    return true;
}
void beginKept(Frame* f)
{
    Frame::Recording r;
    r.rec = std::make_unique<SkPictureRecorder>();
    r.was = f->cur;
    r.saves = std::move(f->saves);
    r.m0 = f->cur->getTotalMatrix();
    const SkRect all = SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f);
    SkCanvas* c = r.rec->beginRecording(all);
    c->setMatrix(r.m0);
    f->saves.clear();
    f->cur = c;
    f->recording.push_back(std::move(r));
}
void endKept(Frame* f, const std::wstring& key, uint64_t version, bool keep)
{
    if (f->recording.empty()) return;
    Frame::Recording r = std::move(f->recording.back());
    f->recording.pop_back();
    while (!f->saves.empty()) pop(f);   // (a drawing left unbalanced: its own pushes closed)
    sk_sp<SkPicture> pic = r.rec->finishRecordingAsPicture();
    f->cur = r.was;
    f->saves = std::move(r.saves);
    Frame::Kept& k = f->kept[key];
    k.pic = pic;
    k.version = version;
    k.m0 = r.m0;
    k.used = f->frameNo;
    drawKept(f, key, version);   // (and shown: played back where it was recorded)
    if (!keep) f->kept.erase(key);   // (provisional: recorded again next frame)
}

void devicePixels(Frame* f, int x, int y, int w, int h, const uint32_t* px)
{
    if (w <= 0 || h <= 0 || !px) return;
    const SkPixmap pm(SkImageInfo::Make(w, h, kBGRA_8888_SkColorType, kPremul_SkAlphaType), px, (size_t)w * 4);
    const sk_sp<SkImage> im = f->recording.empty() ? SkImages::RasterFromPixmap(pm, nullptr, nullptr) :
                                                     SkImages::RasterFromPixmapCopy(pm);   // (borrowed: drawn now - copied into a picture being recorded, which outlives them)
    if (!im) return;
    const SkMatrix was = f->cur->getTotalMatrix();
    f->cur->resetMatrix();
    f->cur->drawImage(im, (float)x, (float)y);
    f->cur->setMatrix(was);
}
void image(Frame* f, const uint32_t* px, int w, int h, float x, float y, float dw, float dh, float a, bool smooth)
{
    if (w <= 0 || h <= 0 || !px) return;
    const SkPixmap pm(SkImageInfo::Make(w, h, kBGRA_8888_SkColorType, kPremul_SkAlphaType), px, (size_t)w * 4);
    const sk_sp<SkImage> im = f->recording.empty() ? SkImages::RasterFromPixmap(pm, nullptr, nullptr) : SkImages::RasterFromPixmapCopy(pm);
    if (!im) return;
    SkPaint p;
    p.setAlphaf(std::clamp(a, 0.f, 1.f));
    f->cur->drawImageRect(im, SkRect::MakeXYWH(x, y, dw, dh), smooth ? SkSamplingOptions(SkFilterMode::kLinear) : SkSamplingOptions(), &p);
}

void imagePart(Frame* f, const uint32_t* px, int w, int h, float sx, float sy, float sw, float sh, float x, float y, float dw, float dh, float a, bool smooth)
{
    if (w <= 0 || h <= 0 || !px) return;
    const SkPixmap pm(SkImageInfo::Make(w, h, kBGRA_8888_SkColorType, kPremul_SkAlphaType), px, (size_t)w * 4);
    const sk_sp<SkImage> im = f->recording.empty() ? SkImages::RasterFromPixmap(pm, nullptr, nullptr) : SkImages::RasterFromPixmapCopy(pm);
    if (!im) return;
    SkPaint p;
    p.setAlphaf(std::clamp(a, 0.f, 1.f));
    f->cur->drawImageRect(im, SkRect::MakeXYWH(sx, sy, sw, sh), SkRect::MakeXYWH(x, y, dw, dh), smooth ? SkSamplingOptions(SkFilterMode::kLinear) : SkSamplingOptions(), &p,
                          SkCanvas::kFast_SrcRectConstraint);
}
void pattern(Frame* f, const uint32_t* px, int size, float x, float y, float w, float h, float ax, float ay, float scale, float a)
{
    if (size <= 0 || !px) return;
    const SkPixmap pm(SkImageInfo::Make(size, size, kBGRA_8888_SkColorType, kPremul_SkAlphaType), px, (size_t)size * 4);
    const sk_sp<SkImage> im = SkImages::RasterFromPixmapCopy(pm);
    if (!im) return;
    const SkMatrix lm = SkMatrix::Translate(ax, ay) * SkMatrix::Scale(scale, scale);
    SkPaint p;
    p.setAlphaf(std::clamp(a, 0.f, 1.f));
    p.setShader(im->makeShader(SkTileMode::kRepeat, SkTileMode::kRepeat, SkSamplingOptions(SkFilterMode::kLinear), &lm));
    f->cur->drawRect(SkRect::MakeXYWH(x, y, w, h), p);
}
std::shared_ptr<FileTypeface> loadFileTypeface(const void* bytes, size_t size)
{
    if (auto face = fontMgr()->makeFromData(SkData::MakeWithCopy(bytes, size), 0)) return std::make_shared<FileTypeface>(FileTypeface{ std::move(face), {} });
    return {};
}
void addFontFile(const std::wstring& path) { remember(fontMgr()->makeFromFile(utf8(path).c_str(), 0)); }
void defaultFamily(const std::wstring& family)
{
    std::lock_guard<std::mutex> g(fontLock);
    fallbackFamily() = family;
}
void addFontData(const void* bytes, size_t size, const std::vector<std::wstring>& aliases) { remember(fontMgr()->makeFromData(SkData::MakeWithCopy(bytes, size), 0), aliases); }

void text(Frame* f, const Font& font, std::wstring_view s, float x, float baseline, uint32_t rgb, float a, bool lcd)
{
    if (s.empty()) return;
    const sk_sp<SkTextBlob> blob = shaped(font, s, lcd, nullptr);
    // (the shaper's blob begins at its line's top - its glyphs an ascent below it: drawn that far above the baseline)
    SkFontMetrics m{};
    fontOf(font, lcd).getMetrics(&m);
    if (blob) f->cur->drawTextBlob(blob, x, baseline + m.fAscent, paintOf(rgb, a));
}
float advance(const Font& font, std::wstring_view s)
{
    float w = 0;
    shaped(font, s, false, &w);
    return w;
}

const uint32_t* pixels(Frame* f, unsigned& w, unsigned& h)
{
    w = (unsigned)f->bitmap.width();
    h = (unsigned)f->bitmap.height();
    return f->bitmap.getAddr32(0, 0);
}
void read(Frame* f, std::vector<uint32_t>& out, unsigned& w, unsigned& h)
{
    w = (unsigned)f->bitmap.width();
    h = (unsigned)f->bitmap.height();
    out.resize((size_t)w * h);
    for (unsigned y = 0; y < h; ++y) std::memcpy(out.data() + (size_t)y * w, f->bitmap.getAddr32(0, (int)y), (size_t)w * 4);
}

}
