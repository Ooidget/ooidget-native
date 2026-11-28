// The spike's native half: each case's recorded calls (record.mjs) replayed on Skia's CPU raster, its pixels written
// (out/<id>.rgba: RGBA, unpremultiplied as read) for web.html to compare with CanvasKit's - the same Skia, the same
// mapping of each call (web.html's replay is this, line for line).   native <calls.json> <out dir>
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSurface.h"
#include "include/effects/SkGradient.h"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using json = nlohmann::json;

static SkColor colourOf(const json& v, float alpha = 1)
{
    uint32_t rgb = 0;
    if (v.is_number()) rgb = (uint32_t)v.get<double>() & 0xffffff;
    else if (v.is_string()) {
        std::string h = v.get<std::string>();
        if (!h.empty() && h[0] == '#') h.erase(0, 1);
        if (h.size() == 3) h = { h[0], h[0], h[1], h[1], h[2], h[2] };
        if (h.size() == 6) rgb = (uint32_t)std::strtoul(h.c_str(), nullptr, 16);
    }
    const int a = (int)std::lround(std::clamp(alpha, 0.f, 1.f) * 255);
    return SkColorSetARGB((U8CPU)a, rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
}
static float f(const json& a, size_t i, float d = 0) { return i < a.size() && a[i].is_number() ? a[i].get<float>() : d; }
static SkRect rectOf(const json& a, size_t i)
{
    const json& r = a[i];
    return SkRect::MakeXYWH(r[0].get<float>(), r[1].get<float>(), r[2].get<float>(), r[3].get<float>());
}
static SkPath pathOf(const json& pts, bool close)
{
    SkPathBuilder b;
    for (size_t k = 0; k + 1 < pts.size(); k += 2) {
        const SkPoint p{ pts[k].get<float>(), pts[k + 1].get<float>() };
        if (k == 0) b.moveTo(p);
        else b.lineTo(p);
    }
    if (close) b.close();
    return b.detach();
}
static void stopsOf(const json& st, std::vector<SkColor4f>& cs, std::vector<float>& ps)   // (as CanvasKit's: each colour as floats, its 8-bit values / 255)
{
    for (const auto& s : st) {
        ps.push_back(s[0].get<float>());
        cs.push_back(SkColor4f::FromColor(colourOf(s[1], s.size() > 2 ? s[2].get<float>() : 1.f)));
    }
}
static SkGradient gradientOf(const std::vector<SkColor4f>& cs, const std::vector<float>& ps) { return SkGradient(SkGradient::Colors(SkSpan(cs), SkSpan(ps), SkTileMode::kClamp), {}); }
static SkPaint fillPaint(SkColor c)
{
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(c);
    return p;
}
static SkPaint strokePaint(SkColor c, float w)
{
    SkPaint p = fillPaint(c);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(w);
    return p;
}

static void replay(SkCanvas* c, const json& calls)
{
    for (const auto& a : calls) {
        const std::string n = a[0].get<std::string>();
        if (n == "fill") {
            const SkPaint p = fillPaint(colourOf(a[2], f(a, 3, 1)));
            const float r = f(a, 4);
            if (r > 0) c->drawRRect(SkRRect::MakeRectXY(rectOf(a, 1), r, r), p);
            else c->drawRect(rectOf(a, 1), p);
        } else if (n == "outline") {   // (snapped as ooidget-ui's: a whole number of pixels wide, an odd width on pixel centres)
            const float px = std::max(1.f, std::round(f(a, 3, 1))), half = (int)px % 2 ? .5f : 0.f;
            auto sn = [&](float v) { return std::round(v) + half; };
            const SkRect r0 = rectOf(a, 1);
            const SkRect r = SkRect::MakeLTRB(sn(r0.fLeft), sn(r0.fTop), sn(r0.fRight), sn(r0.fBottom));
            const SkPaint p = strokePaint(colourOf(a[2], f(a, 5, 1)), px);
            const float rad = f(a, 4);
            if (rad > 0) c->drawRRect(SkRRect::MakeRectXY(r, rad, rad), p);
            else c->drawRect(r, p);
        } else if (n == "line") c->drawLine(f(a, 1), f(a, 2), f(a, 3), f(a, 4), strokePaint(colourOf(a[5], f(a, 7, 1)), f(a, 6, 1)));
        else if (n == "polyline") {
            SkPaint p = strokePaint(colourOf(a[2], f(a, 4, 1)), f(a, 3, 1));
            if (a.size() > 5 && a[5].is_boolean() && a[5].get<bool>()) {
                p.setStrokeCap(SkPaint::kRound_Cap);
                p.setStrokeJoin(SkPaint::kRound_Join);
            }
            c->drawPath(pathOf(a[1], false), p);
        } else if (n == "polygon") c->drawPath(pathOf(a[1], true), fillPaint(colourOf(a[2], f(a, 3, 1))));
        else if (n == "circle") c->drawCircle(f(a, 1), f(a, 2), f(a, 3), fillPaint(colourOf(a[4], f(a, 5, 1))));
        else if (n == "ellipse") c->drawOval(SkRect::MakeLTRB(f(a, 1) - f(a, 3), f(a, 2) - f(a, 4), f(a, 1) + f(a, 3), f(a, 2) + f(a, 4)), fillPaint(colourOf(a[5], f(a, 6, 1))));
        else if (n == "ellipseOutline") c->drawOval(SkRect::MakeLTRB(f(a, 1) - f(a, 3), f(a, 2) - f(a, 4), f(a, 1) + f(a, 3), f(a, 2) + f(a, 4)), strokePaint(colourOf(a[5], f(a, 7, 1)), f(a, 6, 1)));
        else if (n == "arc") {   // (ooidget-ui's degrees: 0 up, clockwise - Skia's 0 is to the right)
            float from = f(a, 4), to = f(a, 5);
            if (to < from) std::swap(from, to);
            const float x = f(a, 1), y = f(a, 2), r = f(a, 3);
            SkPaint p = strokePaint(colourOf(a[6], f(a, 8, 1)), f(a, 7, 1));
            if (a.size() > 9 && a[9].is_boolean() && a[9].get<bool>()) p.setStrokeCap(SkPaint::kRound_Cap);
            c->drawArc(SkRect::MakeLTRB(x - r, y - r, x + r, y + r), from - 90, to - from, false, p);
        } else if (n == "linearFill") {
            std::vector<SkColor4f> cs;
            std::vector<float> ps;
            stopsOf(a[6], cs, ps);
            const SkPoint pts[2] = { { f(a, 2), f(a, 3) }, { f(a, 4), f(a, 5) } };
            SkPaint p;
            p.setAntiAlias(true);
            p.setShader(SkShaders::LinearGradient(pts, gradientOf(cs, ps)));
            const float r = f(a, 7);
            if (r > 0) c->drawRRect(SkRRect::MakeRectXY(rectOf(a, 1), r, r), p);
            else c->drawRect(rectOf(a, 1), p);
        } else if (n == "radial") {   // (an ellipse rx x ry about its centre, its focus fx, fy: a circle's gradient scaled in y)
            std::vector<SkColor4f> cs;
            std::vector<float> ps;
            stopsOf(a[7], cs, ps);
            const float cx = f(a, 1), cy = f(a, 2), rx = f(a, 3), ry = f(a, 4), fx = f(a, 5, cx), fy = f(a, 6, cy);
            SkMatrix lm;
            lm.setScale(1, ry / rx, cx, cy);
            SkPaint p;
            p.setAntiAlias(true);
            p.setShader(SkShaders::TwoPointConicalGradient({ fx, cy + (fy - cy) * rx / ry }, 0, { cx, cy }, rx, gradientOf(cs, ps), &lm));
            c->drawOval(SkRect::MakeLTRB(cx - rx, cy - ry, cx + rx, cy + ry), p);
        } else if (n == "pushView") {
            c->save();
            if (a.size() > 4) {
                c->translate(f(a, 3), f(a, 4));
                c->scale(f(a, 1, 1), f(a, 2, 1));
            } else {
                c->translate(f(a, 2), f(a, 3));
                c->scale(f(a, 1, 1), f(a, 1, 1));
            }
        } else if (n == "pushAffine") {
            c->save();
            c->concat(SkMatrix::MakeAll(f(a, 1, 1), f(a, 3), f(a, 5), f(a, 2), f(a, 4, 1), f(a, 6), 0, 0, 1));
        } else if (n == "pushOpacity") c->saveLayerAlphaf(nullptr, f(a, 1, 1));
        else if (n == "clip") {
            c->save();
            c->clipRect(rectOf(a, 1), true);
        } else if (n == "clipRounded") {
            c->save();
            c->clipRRect(SkRRect::MakeRectXY(rectOf(a, 1), f(a, 2), f(a, 2)), true);
        } else if (n == "popTransform" || n == "popOpacity" || n == "unclip") c->restore();
    }
}

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "native <calls.json> <out dir>\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    const json cases = json::parse(in);
    for (const auto& k : cases) {
        const int W = k["size"][0].get<int>(), H = k["size"][1].get<int>();
        sk_sp<SkSurface> s = SkSurfaces::Raster(SkImageInfo::Make(W, H, kRGBA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
        SkCanvas* c = s->getCanvas();
        c->clear(SkColorSetRGB(0x20, 0x22, 0x26));
        const auto t0 = std::chrono::steady_clock::now();
        c->save();
        c->translate(k["at"][0].get<float>(), k["at"][1].get<float>());
        replay(c, k["calls"]);
        c->restoreToCount(1);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::vector<uint8_t> px((size_t)W * H * 4);
        s->readPixels(SkImageInfo::Make(W, H, kRGBA_8888_SkColorType, kUnpremul_SkAlphaType, SkColorSpace::MakeSRGB()), px.data(), (size_t)W * 4, 0, 0);
        std::ofstream(std::string(argv[2]) + "/" + k["id"].get<std::string>() + ".rgba", std::ios::binary).write((const char*)px.data(), (std::streamsize)px.size());
        std::printf("%s %.3f ms\n", k["id"].get<std::string>().c_str(), ms);
    }
    return 0;
}
