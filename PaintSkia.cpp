#include "PaintSkia.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSurface.h"
#include "include/effects/SkGradient.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

namespace ooidget_ui {
namespace {

// (as CanvasKit's: an alpha in 8 bits; gradient colours as floats, 8-bit values / 255)
SkColor colourOf(uint32_t rgb, float alpha) { return SkColorSetARGB((U8CPU)std::lround(std::clamp(alpha, 0.f, 1.f) * 255), rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255); }
SkPaint fillPaint(SkColor c)
{
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(c);
    return p;
}
SkPaint strokePaint(SkColor c, float w)
{
    SkPaint p = fillPaint(c);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(w);
    return p;
}
SkRect sk(Rect r) { return SkRect::MakeXYWH(r.x, r.y, r.w, r.h); }
SkPath pathOf(const std::vector<float>& xy, bool close)
{
    SkPathBuilder b;
    for (size_t k = 0; k + 1 < xy.size(); k += 2) {
        const SkPoint p{ xy[k], xy[k + 1] };
        if (k == 0) b.moveTo(p);
        else b.lineTo(p);
    }
    if (close) b.close();
    return b.detach();
}
SkGradient gradientOf(const PaintTarget::Stops& st, std::vector<SkColor4f>& cs, std::vector<float>& ps)
{
    for (const auto& s : st) {
        ps.push_back(s.pos);
        cs.push_back(SkColor4f::FromColor(colourOf(s.rgb, s.alpha)));
    }
    return SkGradient(SkGradient::Colors(SkSpan(cs), SkSpan(ps), SkTileMode::kClamp), {});
}

struct SkiaTarget final : PaintTarget {
    SkCanvas* c;
    const std::function<const std::vector<unsigned char>*(const std::string&)>& asset;
    std::map<std::string, sk_sp<SkImage>>& images;
    SkiaTarget(SkCanvas* canvas, const std::function<const std::vector<unsigned char>*(const std::string&)>& a, std::map<std::string, sk_sp<SkImage>>& im) : c(canvas), asset(a), images(im) {}
    void fill(Rect r, uint32_t rgb, float a, float rad) override
    {
        const SkPaint p = fillPaint(colourOf(rgb, a));
        if (rad > 0) c->drawRRect(SkRRect::MakeRectXY(sk(r), rad, rad), p);
        else c->drawRect(sk(r), p);
    }
    void outline(Rect r0, uint32_t rgb, float w, float rad, float a) override
    {   // (snapped as ooidget-ui's Canvas: a whole number of pixels wide, an odd width on pixel centres)
        const float px = std::max(1.f, std::round(w)), half = (int)px % 2 ? .5f : 0.f;
        auto sn = [&](float v) { return std::round(v) + half; };
        const SkRect r = SkRect::MakeLTRB(sn(r0.x), sn(r0.y), sn(r0.x + r0.w), sn(r0.y + r0.h));
        const SkPaint p = strokePaint(colourOf(rgb, a), px);
        if (rad > 0) c->drawRRect(SkRRect::MakeRectXY(r, rad, rad), p);
        else c->drawRect(r, p);
    }
    void line(float x1, float y1, float x2, float y2, uint32_t rgb, float w, float a) override { c->drawLine(x1, y1, x2, y2, strokePaint(colourOf(rgb, a), w)); }
    void polyline(const std::vector<float>& xy, uint32_t rgb, float w, float a, bool round) override
    {
        SkPaint p = strokePaint(colourOf(rgb, a), w);
        if (round) {
            p.setStrokeCap(SkPaint::kRound_Cap);
            p.setStrokeJoin(SkPaint::kRound_Join);
        }
        c->drawPath(pathOf(xy, false), p);
    }
    void polygon(const std::vector<float>& xy, uint32_t rgb, float a) override { c->drawPath(pathOf(xy, true), fillPaint(colourOf(rgb, a))); }
    void circle(float x, float y, float r, uint32_t rgb, float a) override { c->drawCircle(x, y, r, fillPaint(colourOf(rgb, a))); }
    void ellipse(float x, float y, float rx, float ry, uint32_t rgb, float a) override { c->drawOval(SkRect::MakeLTRB(x - rx, y - ry, x + rx, y + ry), fillPaint(colourOf(rgb, a))); }
    void ellipseOutline(float x, float y, float rx, float ry, uint32_t rgb, float w, float a) override
    { c->drawOval(SkRect::MakeLTRB(x - rx, y - ry, x + rx, y + ry), strokePaint(colourOf(rgb, a), w)); }
    void arc(float x, float y, float r, float from, float to, uint32_t rgb, float w, float a, bool round) override
    {   // (0 up, clockwise - Skia's 0 is to the right)
        if (to < from) std::swap(from, to);
        SkPaint p = strokePaint(colourOf(rgb, a), w);
        if (round) p.setStrokeCap(SkPaint::kRound_Cap);
        c->drawArc(SkRect::MakeLTRB(x - r, y - r, x + r, y + r), from - 90, to - from, false, p);
    }
    void linearFill(Rect r, float x0, float y0, float x1, float y1, const Stops& st, float rad) override
    {
        std::vector<SkColor4f> cs;
        std::vector<float> ps;
        const SkGradient g = gradientOf(st, cs, ps);
        const SkPoint pts[2] = { { x0, y0 }, { x1, y1 } };
        SkPaint p;
        p.setAntiAlias(true);
        p.setShader(SkShaders::LinearGradient(pts, g));
        if (rad > 0) c->drawRRect(SkRRect::MakeRectXY(sk(r), rad, rad), p);
        else c->drawRect(sk(r), p);
    }
    void radial(float cx, float cy, float rx, float ry, float fx, float fy, const Stops& st) override
    {   // (an ellipse about its centre, its focus fx, fy: a circle's gradient scaled in y)
        if (!(rx > 0 && ry > 0)) return;
        std::vector<SkColor4f> cs;
        std::vector<float> ps;
        const SkGradient g = gradientOf(st, cs, ps);
        SkMatrix lm;
        lm.setScale(1, ry / rx, cx, cy);
        SkPaint p;
        p.setAntiAlias(true);
        p.setShader(SkShaders::TwoPointConicalGradient({ fx, cy + (fy - cy) * rx / ry }, 0, { cx, cy }, rx, g, &lm));
        c->drawOval(SkRect::MakeLTRB(cx - rx, cy - ry, cx + rx, cy + ry), p);
    }
    void text(Rect, const std::wstring&, float, uint32_t, bool, bool) override {}   // (not yet: fonts on both sides first - docs/features-paint.md)
    void image(Rect r, const std::string& name, int frame, int frames) override
    {
        auto it = images.find(name);
        if (it == images.end()) {
            const auto* b = asset ? asset(name) : nullptr;
            sk_sp<SkImage> im;
            if (b && !b->empty()) im = SkImages::DeferredFromEncodedData(SkData::MakeWithCopy(b->data(), b->size()));
            it = images.emplace(name, im ? im->makeRasterImage(nullptr) : nullptr).first;
        }
        if (!it->second) return;
        const float fh = (float)it->second->height() / std::max(1, frames);
        const float k = (float)std::clamp(frame, 0, std::max(1, frames) - 1);
        SkPaint p;
        p.setAntiAlias(true);
        c->drawImageRect(it->second, SkRect::MakeXYWH(0, k * fh, (float)it->second->width(), fh), sk(r), SkSamplingOptions(SkFilterMode::kLinear), &p, SkCanvas::kStrict_SrcRectConstraint);
    }
    void pushView(float zx, float zy, float ox, float oy) override
    {
        c->save();
        c->translate(ox, oy);
        c->scale(zx, zy);
    }
    void pushAffine(float m11, float m12, float m21, float m22, float dx, float dy) override
    {
        c->save();
        c->concat(SkMatrix::MakeAll(m11, m21, dx, m12, m22, dy, 0, 0, 1));
    }
    void popTransform() override { c->restore(); }
    void pushOpacity(float a) override { c->saveLayerAlphaf(nullptr, a); }
    void popOpacity() override { c->restore(); }
    void clip(Rect r) override
    {
        c->save();
        c->clipRect(sk(r), true);
    }
    void clipRounded(Rect r, float rad) override
    {
        c->save();
        c->clipRRect(SkRRect::MakeRectXY(sk(r), rad, rad), true);
    }
    void unclip() override { c->restore(); }
};

}

bool skiaAvailable() { return true; }

bool paintSkia(Rect box, float k, const std::function<void(PaintTarget&)>& draw, const std::function<const std::vector<unsigned char>*(const std::string&)>& asset, PaintedPixels& out)
{
    // (the whole pixels it covers - its fraction of a pixel kept as an offset: the web does the same sums)
    const int x0 = (int)std::floor(box.x), y0 = (int)std::floor(box.y);
    const int W = (int)std::ceil(box.x + box.w) - x0, H = (int)std::ceil(box.y + box.h) - y0;
    if (W <= 0 || H <= 0 || W > 8192 || H > 8192) return false;
    const SkImageInfo info = SkImageInfo::Make(W, H, kBGRA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    out.x = x0;
    out.y = y0;
    out.w = W;
    out.h = H;
    out.px.assign((size_t)W * H, 0);
    std::unique_ptr<SkCanvas> c = SkCanvas::MakeRasterDirect(info, out.px.data(), (size_t)W * 4);
    if (!c) return false;
    c->translate(box.x - x0, box.y - y0);
    c->scale(k, k);
    static thread_local std::map<std::string, sk_sp<SkImage>> images;   // (pictures decoded once)
    SkiaTarget t(c.get(), asset, images);
    draw(t);
    c->restoreToCount(1);
    return true;
}

std::vector<uint8_t> rgbaOf(const PaintedPixels& p)
{
    std::vector<uint8_t> rgba((size_t)p.w * p.h * 4);
    const SkImageInfo src = SkImageInfo::Make(p.w, p.h, kBGRA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    const SkImageInfo dst = SkImageInfo::Make(p.w, p.h, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB());
    SkPixmap(src, p.px.data(), (size_t)p.w * 4).readPixels(dst, rgba.data(), (size_t)p.w * 4, 0, 0);
    return rgba;
}

}
