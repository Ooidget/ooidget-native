// SVG layers on Skia's SVG module (OOIDGET_UI_SKIA_SVG): the renderer the browser draws them with - masks, patterns,
// images, <use>, clips - on its CPU raster, the pixels then shown by the Canvas. Without it the Canvas's own SVG
// (Direct2D's, or the macOS shim's as Direct2D draws it), which has no masks, patterns or images.
#include "SvgSkia.h"
#include "Hash.h"
#include "include/codec/SkCodec.h"
#include "include/codec/SkPngDecoder.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/effects/SkGradient.h"
#include "include/encode/SkPngEncoder.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkStream.h"
#include "modules/skresources/include/SkResources.h"
#include "modules/svg/include/SkSVGDOM.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <string>

namespace ooidget_ui {

namespace {
float attr(const std::string& tag, const char* name, float d)
{
    const std::string k = std::string(" ") + name + "=\"";
    const size_t a = tag.find(k);
    if (a == std::string::npos) return d;
    return std::strtof(tag.c_str() + a + k.size(), nullptr);
}
bool hexColour(std::string_view s, SkColor4f& c)
{
    if (s.rfind("rgba(", 0) == 0) {   // (CSS rgba(r,g,b,a), as the web writes a conic's translucent stops)
        float v[4] = { 0, 0, 0, 1 };
        const std::string t(s.substr(5));
        const char* p = t.c_str();
        for (int i = 0; i < 4; ++i) {
            char* r = nullptr;
            v[i] = std::strtof(p, &r);
            if (r == p) return false;
            p = r;
            while (*p == ',' || *p == ' ') ++p;
        }
        c = { v[0] / 255, v[1] / 255, v[2] / 255, v[3] };
        return true;
    }
    if (s.empty() || s[0] != '#' || (s.size() != 7 && s.size() != 4)) return false;
    const unsigned long v = std::strtoul(std::string(s.substr(1)).c_str(), nullptr, 16);
    if (s.size() == 4) c = SkColor4f::FromColor(SkColorSetRGB((uint8_t)(((v >> 8) & 15) * 17), (uint8_t)(((v >> 4) & 15) * 17), (uint8_t)((v & 15) * 17)));
    else c = SkColor4f::FromColor(SkColorSetRGB((uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v));
    return true;
}
std::string trim(std::string s)
{
    while (!s.empty() && std::isspace((unsigned char)s.front())) s.erase(0, 1);
    while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
    return s;
}
std::string base64(const SkData& d)
{
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const auto* p = d.bytes();
    const size_t n = d.size();
    std::string o;
    o.reserve((n + 2) / 3 * 4);
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = (uint32_t)p[i] << 16 | (i + 1 < n ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        o += t[v >> 18 & 63];
        o += t[v >> 12 & 63];
        o += i + 1 < n ? t[v >> 6 & 63] : '=';
        o += i + 2 < n ? t[v & 63] : '=';
    }
    return o;
}
// a CSS background (a colour, or a conic-gradient: "from A at X% Y%, colour angle, ...") painted into w x h pixels
bool paintBackground(const std::string& css, SkCanvas& c, float w, float h)
{
    SkPaint paint;
    paint.setAntiAlias(true);
    SkColor4f solid;
    if (hexColour(trim(css), solid)) {
        paint.setColor4f(solid);
        c.drawRect(SkRect::MakeWH(w, h), paint);
        return true;
    }
    const size_t a = css.find("conic-gradient("), e = css.rfind(')');
    if (a == std::string::npos || e == std::string::npos || e < a) return false;
    std::vector<std::string> parts;
    {
        std::string cur;
        int depth = 0;
        for (char ch : css.substr(a + 15, e - a - 15)) {
            if (ch == '(') ++depth;
            if (ch == ')') --depth;
            if (ch == ',' && !depth) {
                parts.push_back(trim(cur));
                cur.clear();
            } else cur += ch;
        }
        parts.push_back(trim(cur));
    }
    float from = 0, cx = .5f, cy = .5f;
    size_t first = 0;
    if (!parts.empty() && (parts[0].rfind("from", 0) == 0 || parts[0].rfind("at", 0) == 0)) {
        const std::string& p = parts[0];
        first = 1;
        if (const size_t f = p.find("from"); f != std::string::npos) from = std::strtof(p.c_str() + f + 4, nullptr);
        if (const size_t t = p.find(" at "); t != std::string::npos || p.rfind("at ", 0) == 0) {
            const char* q = p.c_str() + (t != std::string::npos ? t + 4 : 3);
            char* r = nullptr;
            cx = std::strtof(q, &r) / 100;
            while (*r == '%' || *r == ' ') ++r;
            cy = std::strtof(r, nullptr) / 100;
        }
    }
    std::vector<SkColor4f> cols;
    std::vector<float> pos;
    for (size_t i = first; i < parts.size(); ++i) {
        const std::string& p = parts[i];
        const size_t sp = p.find(' ');
        SkColor4f col;
        if (!hexColour(p.substr(0, sp), col)) return false;
        float at = cols.empty() ? 0 : -1;
        if (sp != std::string::npos) {
            const std::string v = trim(p.substr(sp));
            at = std::strtof(v.c_str(), nullptr) / (v.find('%') != std::string::npos ? 100.f : 360.f);
        }
        cols.push_back(col);
        pos.push_back(at);
    }
    if (cols.size() < 2) return false;
    if (pos.back() < 0) pos.back() = 1;
    for (size_t i = 1; i + 1 < pos.size(); ++i)
        if (pos[i] < 0) pos[i] = pos[i - 1];   // (no position: where the one before is - enough for these)
    // (CSS: 0 up, clockwise, from "from"; Skia's sweep: 0 to the right, clockwise)
    SkGradient::Interpolation premul;
    premul.fInPremul = SkGradient::Interpolation::InPremul::kYes;   // (CSS images' gradients mix premultiplied)
    const SkMatrix lm = SkMatrix::RotateDeg(from - 90, { cx * w, cy * h });
    const SkGradient grad(SkGradient::Colors({ cols.data(), cols.size() }, { pos.data(), pos.size() }, SkTileMode::kClamp), premul);
    paint.setShader(SkShaders::SweepGradient({ cx * w, cy * h }, grad, &lm));
    c.drawRect(SkRect::MakeWH(w, h), paint);
    return true;
}
// images painted here (a foreignObject's background), by name: given to the renderer as they are, no codec
std::unordered_map<std::string, sk_sp<SkImage>> painted;
std::mutex paintedLock;
struct Painted final : skresources::ImageAsset {
    sk_sp<SkImage> im;
    explicit Painted(sk_sp<SkImage> i) : im(std::move(i)) {}
    bool isMultiFrame() override { return false; }
    FrameData getFrameData(float) override
    {
        FrameData d;
        d.image = im;
        return d;
    }
};
// (a document's own: held for its render - the shared cache may be cleared by another meanwhile)
using PaintedSet = std::unordered_map<std::string, sk_sp<SkImage>>;
struct PaintedProvider final : skresources::ResourceProvider {
    PaintedSet held;
    explicit PaintedProvider(PaintedSet h) : held(std::move(h)) {}
    sk_sp<skresources::ImageAsset> loadImageAsset(const char[], const char name[], const char[]) const override
    {
        if (const auto f = held.find(name); f != held.end()) return sk_make_sp<Painted>(f->second);
        std::lock_guard<std::mutex> g(namedLock);
        const auto f = named.find(name);
        return f == named.end() ? nullptr : sk_make_sp<Painted>(f->second.first);
    }
    // images the host named (a procedural field's pixels): by name, oldest dropped past 64
    static inline std::unordered_map<std::string, std::pair<sk_sp<SkImage>, uint64_t>> named;
    static inline std::mutex namedLock;
    static inline uint64_t namedSeq = 0;
};
// each <foreignObject> whose one element has a CSS background (as the web draws it: HTML in the SVG) as an <image> of
// that background, painted here - the SVG renderer draws no HTML
void foreignBackgrounds(std::string& svg, float k, PaintedSet& held)
{
    for (size_t a = svg.find("<foreignObject"); a != std::string::npos; a = svg.find("<foreignObject", a + 1)) {
        const size_t gt = svg.find('>', a), end = svg.find("</foreignObject>", a);
        if (gt == std::string::npos || end == std::string::npos) return;
        const std::string tag = svg.substr(a, gt - a), inner = svg.substr(gt + 1, end - gt - 1);
        const size_t bg = inner.find("background:");
        if (bg == std::string::npos) continue;
        const size_t q = inner.find('"', bg);
        const std::string css = inner.substr(bg + 11, (q == std::string::npos ? inner.size() : q) - bg - 11);
        const float x = attr(tag, "x", 0), y = attr(tag, "y", 0), w = attr(tag, "width", 0), h = attr(tag, "height", 0);
        if (w <= 0 || h <= 0) continue;
        const float kk = k * attr(tag, "data-scale", 1);   // (under a scale: painted at the pixels it covers, not its units)
        const int W = std::max(1, (int)std::ceil(w * kk)), H = std::max(1, (int)std::ceil(h * kk));
        // (painted once for its background and size, kept in memory and named to the renderer: a moving arc over a still
        // gradient neither painted nor encoded and decoded as a PNG each frame - most of such a layer's time)
        const std::string name = "ooidget-painted-" + std::to_string(ooidget::hashText(css + "|" + std::to_string(W) + "x" + std::to_string(H)));
        sk_sp<SkImage> im;
        {
            std::lock_guard<std::mutex> g(paintedLock);
            if (const auto f = painted.find(name); f != painted.end()) im = f->second;
        }
        if (!im) {
            SkBitmap bm;
            bm.allocN32Pixels(W, H);
            bm.eraseColor(SK_ColorTRANSPARENT);
            SkCanvas c(bm);
            c.scale(W / w, H / h);
            if (!paintBackground(css.back() == ';' ? css.substr(0, css.size() - 1) : css, c, w, h)) continue;
            bm.setImmutable();
            im = bm.asImage();
            std::lock_guard<std::mutex> g(paintedLock);
            if (painted.size() > 64) painted.clear();
            painted[name] = im;
        }
        held[name] = im;
        char img[240];
        std::snprintf(img, sizeof img, "<image x=\"%g\" y=\"%g\" width=\"%g\" height=\"%g\" preserveAspectRatio=\"none\" href=\"%s\"/>", x, y, w, h, name.c_str());
        svg.replace(a, end + 16 - a, img);
    }
}
// each <feDropShadow> as the primitives Filter Effects defines it by - the alpha blurred, offset, flooded with its colour,
// the graphic merged over it: Skia's SVG has no feDropShadow (an LCD's digits drew with no shadow)
void dropShadows(std::string& svg)
{
    for (size_t a = svg.find("<feDropShadow"); a != std::string::npos; a = svg.find("<feDropShadow", a + 1)) {
        size_t e = svg.find('>', a);
        if (e == std::string::npos) return;
        const std::string tag = svg.substr(a, e - a);
        size_t end = e + 1;
        if (svg[e - 1] != '/') {
            const size_t c = svg.find("</feDropShadow>", e);
            if (c != std::string::npos) end = c + 15;
        }
        const auto str = [&](const char* name, const char* d) {
            const std::string k = std::string(" ") + name + "=\"";
            const size_t p = tag.find(k);
            if (p == std::string::npos) return std::string(d);
            const size_t q = tag.find('"', p + k.size());
            return tag.substr(p + k.size(), q - p - k.size());
        };
        const std::string in = str("in", "SourceGraphic"), result = str("result", "");
        const std::string dsIn = in == "SourceGraphic" ? "SourceAlpha" : in;
        std::string r = "<feGaussianBlur in=\"" + dsIn + "\" stdDeviation=\"" + str("stdDeviation", "2") +
                        "\"/>"
                        "<feOffset dx=\"" +
                        str("dx", "2") + "\" dy=\"" + str("dy", "2") +
                        "\" result=\"__ds_o\"/>"
                        "<feFlood flood-color=\"" +
                        str("flood-color", "#000000") + "\" flood-opacity=\"" + str("flood-opacity", "1") +
                        "\"/>"
                        "<feComposite in2=\"__ds_o\" operator=\"in\"/>"
                        "<feMerge" +
                        (result.empty() ? std::string() : " result=\"" + result + "\"") + "><feMergeNode/><feMergeNode in=\"" + in + "\"/></feMerge>";
        svg.replace(a, end - a, r);
    }
}
}

bool svgSkiaAvailable() { return true; }

void svgSkiaImage(const std::string& name, const uint32_t* px, int W, int H)
{
    const SkImageInfo info = SkImageInfo::Make(W, H, kBGRA_8888_SkColorType, kPremul_SkAlphaType);
    sk_sp<SkImage> im = SkImages::RasterFromPixmapCopy(SkPixmap(info, px, (size_t)W * 4));
    if (!im) return;
    std::lock_guard<std::mutex> g(PaintedProvider::namedLock);
    auto& n = PaintedProvider::named;
    if (n.size() >= 64 && !n.count(name)) {
        auto o = n.begin();
        for (auto it = n.begin(); it != n.end(); ++it)
            if (it->second.second < o->second.second) o = it;
        n.erase(o);
    }
    n[name] = { std::move(im), ++PaintedProvider::namedSeq };
}
bool svgSkiaHasImage(const std::string& name)
{
    std::lock_guard<std::mutex> g(PaintedProvider::namedLock);
    return PaintedProvider::named.count(name) > 0;
}

bool svgSkia(std::string_view doc, float vw, float vh, float ox, float oy, uint32_t* px, int W, int H, float k)
{
    static std::once_flag codecs;
    std::call_once(codecs, [] { SkCodecs::Register(SkPngDecoder::Decoder()); });   // (an <image>'s data: URI)
    // (SVG 2's href - the browser's and the spec's - as SVG 1.1's xlink:href, the only one Skia reads)
    std::string text(doc);
    PaintedSet held;
    foreignBackgrounds(text, k, held);   // (HTML backgrounds in it: images first, before href is renamed)
    dropShadows(text);
    for (size_t a = text.find(" href="); a != std::string::npos; a = text.find(" href=", a + 12)) text.replace(a, 6, " xlink:href=");
    if (const size_t a = text.find("<svg"); a != std::string::npos && text.find("xmlns:xlink") == std::string::npos) text.insert(a + 4, " xmlns:xlink=\"http://www.w3.org/1999/xlink\"");
    SkMemoryStream stream(text.data(), text.size(), false);
    const sk_sp<SkSVGDOM> dom = SkSVGDOM::Builder()
                                    .setResourceProvider(skresources::DataURIResourceProviderProxy::Make(sk_make_sp<PaintedProvider>(std::move(held)), skresources::ImageDecodeStrategy::kPreDecode))
                                    .make(stream);
    if (!dom) return false;
    dom->setContainerSize(SkSize::Make(vw, vh));
    const SkImageInfo info = SkImageInfo::Make(W, H, kBGRA_8888_SkColorType, kPremul_SkAlphaType);   // (as Direct2D takes them)
    std::unique_ptr<SkCanvas> c = SkCanvas::MakeRasterDirect(info, px, (size_t)W * 4);
    if (!c) return false;
    c->clear(SK_ColorTRANSPARENT);
    c->translate(ox, oy);
    c->scale(k, k);   // (its units k device pixels each, its origin (ox, oy) into the pixels: a box's fraction of a pixel)
    dom->render(c.get());
    return true;
}

}
