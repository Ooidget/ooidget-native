#include "SvgWrite.h"
#include "BlackMultiply.h"
#include "OoidgetHost.h"
#if OOIDGET_UI_GL
#include "Corners.h"
#endif
#include "Clipboard.h"
#include "Outline.h"
#include "RenderValues.h"
#include "SvgTexts.h"
#include "SlotPlaceholder.h"
#include "Dither.h"
#include "Snap.h"
#include "FieldShader.h"   // (procedural fields: core's own; on the GPU where a program registered one - the baker's Vulkan)
#include <atomic>
#include <chrono>
#include <list>
#include "WidgetScript.h"
#include "Paint.h"
#include "PaintSkia.h"
#include "Profiler.h"
#include "SvgSkia.h"
#include "Backdrop.h"
#include "LayerFilter.h"
#include "GradientRepeat.h"
#include "Trace.h"
#include "CorePhaseTrace.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include <numbers>

namespace ooidget_ui {
using json = nlohmann::json;
using ooidget::hashMix;
using ooidget::hashText;
using ooidget::hashFloat;
using ooidget::kHashSeed;
using ooidget::svgEffectTurned;
using ooidget::svgNum;
using ooidget::svgShapeEffects;
using ooidget::svgShapeGroup;
using namespace ooidget::render;

namespace {
#ifdef _WIN32
extern "C" __declspec(dllimport) unsigned int __stdcall GetCaretBlinkTime(void);
#endif
// whether bytes begin as a document does: with a tag, after a byte order mark and blanks - a raster picture does not,
// though its metadata may name <svg
bool startsWithTag(std::string_view s)
{
    const size_t first = s.find_first_not_of(" \t\r\n", s.starts_with("\xEF\xBB\xBF") ? 3 : 0);
    return first != std::string_view::npos && s[first] == '<';
}
// an image asset that is an SVG document, read once: its view (the viewBox, else width and height) - drawn stretched into
// the box as the page's <image preserveAspectRatio="none"> draws it - and its text, taken out to be drawn as text
// (Direct2D's SVG draws none); null: not an SVG
struct SvgAsset {
    std::wstring key;
    float x = 0, y = 0, w = 100, h = 100;
    std::vector<ooidget::SvgOp::Text> texts;
};
const SvgAsset* svgAsset(const std::string& name, const std::vector<unsigned char>& bytes)
{
    const std::string_view s(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (!startsWithTag(s)) return nullptr;
    const size_t at = s.substr(0, 4096).find("<svg");
    if (at == std::string_view::npos) return nullptr;
    const size_t hash = std::hash<std::string_view>{}(s);
    thread_local std::unordered_map<size_t, SvgAsset> read;   // (by content: an asset changed on disk is read again)
    if (const auto it = read.find(hash); it != read.end()) return &it->second;
    const size_t end = s.find('>', at);
    if (end == std::string_view::npos) return nullptr;
    const std::string head(s.substr(at, end - at));
    const auto attr = [&](const char* k) { return svgAttr(head, k); };
    SvgAsset a;
    a.key = L"asset|" + wide(name) + L"|" + std::to_wstring(hash);
    float vw = 0, vh = 0;
    if (const std::string vb = attr("viewBox"); !vb.empty()) {
        std::string t = vb;
        for (char& ch : t)
            if (ch == ',') ch = ' ';
        std::sscanf(t.c_str(), "%f %f %f %f", &a.x, &a.y, &vw, &vh);
    }
    if (vw <= 0 || vh <= 0) {
        a.x = a.y = 0;
        vw = std::strtof(attr("width").c_str(), nullptr);
        vh = std::strtof(attr("height").c_str(), nullptr);
    }
    if (vw > 0 && vh > 0) {
        a.w = vw;
        a.h = vh;
    }   // (none said: 100 - the browser's own guess differs, a document ought to say)
    std::string doc(s);
    doc.replace(at, end - at + (s[end - 1] == '/' ? 0 : 1), "<g>");   // (its root a plain group: its text in the view's own units)
    a.texts = takeTexts(doc);
    if (read.size() > 64) read.clear();
    return &read.emplace(hash, std::move(a)).first->second;
}
// a given fragment's document with its texts taken out, as the core gives a computed one's: the SVG renderer draws none
struct TextlessSvg {
    std::string doc;
    std::vector<ooidget::SvgOp::Text> texts;
};
const TextlessSvg& textsTaken(const std::string& doc)
{
    thread_local std::unordered_map<size_t, TextlessSvg> read;   // (by content)
    const size_t hash = std::hash<std::string>{}(doc);
    if (const auto it = read.find(hash); it != read.end()) return it->second;
    TextlessSvg taken{ ooidget::render::expandUses(doc), {} };   // (a text reached through a <use> too, as a computed one's)
    taken.texts = takeTexts(taken.doc);
    if (read.size() > 64) read.clear();
    return read.emplace(hash, std::move(taken)).first->second;
}
// the caret's blink, on and off (ms): the one set, else the system's - as its text boxes blink (0: it does not blink)
unsigned blinkMs(unsigned set)
{
    if (set) return set;
#ifdef _WIN32
    const unsigned b = GetCaretBlinkTime();
    return b == 0xFFFFFFFFu ? 0 : b;
#else
    return 530;
#endif
}
// a document's ids renamed in the order they are defined - "_i0", "_i1"..., each reference with them: the same picture
// the same text whatever names it made (a script numbering its ids afresh each call, unique on a page), kept as one
std::vector<std::string> definedIds(const std::string& doc)   // (in the order they are defined)
{
    std::vector<std::string> ids;
    for (size_t a = doc.find(" id=\""); a != std::string::npos; a = doc.find(" id=\"", a + 5)) {
        const size_t e = doc.find('"', a + 5);
        if (e == std::string::npos) break;
        ids.push_back(doc.substr(a + 5, e - a - 5));
    }
    return ids;
}
bool idNameEnd(char ch) { return ch == '"' || ch == ')' || ch == '\'' || ch == ' '; }
// (at i, an id's definition or a reference to one: where its name starts, and the markup before it - npos: neither)
std::pair<size_t, size_t> idNameAt(const std::string& doc, size_t i)
{
    if (doc.compare(i, 5, " id=\"") == 0) return { i + 5, 5 };
    if (doc[i] == '#') return { i + 1, 1 };
    return { std::string::npos, 0 };
}
std::string canonicalIds(const std::string& doc)
{
    const std::vector<std::string> ids = definedIds(doc);
    if (ids.empty()) return doc;
    std::unordered_map<std::string, std::string> to;
    for (size_t i = 0; i < ids.size(); ++i) to.emplace(ids[i], "_i" + std::to_string(i));
    std::string out;
    out.reserve(doc.size());
    for (size_t i = 0; i < doc.size();) {
        if (const auto [a, skip] = idNameAt(doc, i); a != std::string::npos) {
            size_t e = a;
            while (e < doc.size() && !idNameEnd(doc[e])) ++e;
            if (const auto it = to.find(doc.substr(a, e - a)); it != to.end() && e < doc.size()) {
                out.append(doc, i, skip);
                out += it->second;
                i = e;
                continue;
            }
        }
        out += doc[i++];
    }
    return out;
}
// an SVG layer drawn: by Skia's SVG module when built with it - masks, patterns, images as the browser draws them -
// rasterised at the device pixels it covers; else by the Canvas's own SVG
bool svgLayer(Canvas& c, Rect r, const std::wstring& key, const std::string& doc, float vw, float vh, float alpha)
{
    Rect dev;
    if (svgSkiaAvailable() && c.deviceRect(r, dev) && dev.w > 0 && dev.h > 0 && dev.w < 8192 && dev.h < 8192) {
        // (on whole device pixels, its box's fraction of a pixel kept - drawn where the browser draws it, not resampled)
        // (a box on whole pixels but for float's error - a snapped layer's - kept on them: never a pixel more, nor a fraction off)
        constexpr float e = 1e-3f;
        const int x0 = (int)std::floor(dev.x + e), y0 = (int)std::floor(dev.y + e), W = (int)std::ceil(dev.x + dev.w - e) - x0, H = (int)std::ceil(dev.y + dev.h - e) - y0;
        struct Kept {
            int x = 0, y = 0, w = 0, h = 0;
            float a = -1;
            std::vector<uint32_t> px;
        };
        // (by layer document, size and fraction of a pixel - not its place: moved whole pixels - a window resized, a
        // stage panned - it is the same picture, shown where it is now; drawn again only when it changed)
        // (the least recently drawn dropped first past a budget - every shape is one: an interface's hundreds stay kept)
        static std::unordered_map<std::wstring, Kept> kept;
        static std::list<std::wstring> order;
        static std::unordered_map<std::wstring, std::list<std::wstring>::iterator> where;
        static size_t bytes = 0;
        constexpr size_t budget = 96ull << 20;
        wchar_t at[96];
        std::swprintf(at, 96, L"|%dx%d|%.4f,%.4f|%.3f", W, H, dev.x - x0, dev.y - y0, alpha);
        const std::string same = canonicalIds(doc);   // (its ids as defined in order: a picture named afresh is the one kept)
        const std::wstring k = L"sk" + std::to_wstring(hashText(same)) + at;
        auto it = kept.find(k);
        if (it != kept.end()) order.splice(order.begin(), order, where[k]);
        else {
            while (bytes > budget && !order.empty()) {
                const std::wstring old = order.back();
                order.pop_back();
                where.erase(old);
                if (auto o = kept.find(old); o != kept.end()) {
                    bytes -= o->second.px.size() * 4;
                    kept.erase(o);
                }
            }
            Kept p;
            p.x = x0;
            p.y = y0;
            p.w = W;
            p.h = H;
            p.px.assign((size_t)W * H, 0);
            if (!svgSkia(same, vw, vh, dev.x - x0, dev.y - y0, p.px.data(), W, H, dev.w / vw)) return c.svg(r, key, doc, vw, vh, 0, alpha);
            if (alpha < 1)
                for (auto& v : p.px) {   // (faded as a whole: premultiplied, every channel)
                    uint32_t o = 0;
                    for (int sh = 0; sh < 32; sh += 8) o |= (uint32_t)std::lround(((v >> sh) & 255) * std::max(0.f, alpha)) << sh;
                    v = o;
                }
            bytes += p.px.size() * 4;
            order.push_front(k);
            where[k] = order.begin();
            it = kept.emplace(k, std::move(p)).first;
        }
        c.devicePixels(x0, y0, it->second.w, it->second.h, k, it->second.px.data());
        return true;
    }
    return c.svg(r, key, doc, vw, vh, 0, alpha);
}

double since(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }
std::vector<Canvas::Stop> stopsOf(const json& stops)
{
    std::vector<Canvas::Stop> out;
    for (const auto& s : stops)
        if (s.is_array() && s.size() >= 2) {
            const auto [rgb, alpha] = colourAndAlphaOf(s[1], 0);
            out.push_back({ s[0].get<float>(), rgb, (s.size() > 2 ? s[2].get<float>() : 1.f) * alpha });
        }
    if (out.empty()) out.push_back({ 0, 0, 1 });
    return out;
}
// a gradient's stops, its layer's opacity applied
std::vector<Canvas::Stop> fadedStops(const json& gradient, float alpha)
{
    auto st = stopsOf(gradient.value("stops", json::array()));
    for (auto& t : st) t.alpha *= alpha;
    return st;
}
// a linear gradient's axis across a box (x0, y0, x1, y1): through its centre at the CSS angle (180: top to bottom), as long
// as the box is deep that way
std::array<float, 4> linearAxis(const json& gradient, Rect box)
{
    const float an = gradient.value("angle", 180.f) * std::numbers::pi_v<float> / 180, dx = std::sin(an), dy = -std::cos(an);
    const float len = std::abs(box.w * dx) + std::abs(box.h * dy), cx = box.x + box.w / 2, cy = box.y + box.h / 2;
    return { cx - dx * len / 2, cy - dy * len / 2, cx + dx * len / 2, cy + dy * len / 2 };
}
// a radial gradient's ellipse (cx, cy, rx, ry): its centre and radii fractions of the box, a centred ellipse filling it unset
std::array<float, 4> radialEllipse(const json& gradient, Rect box)
{ return { box.x + gradient.value("cx", .5f) * box.w, box.y + gradient.value("cy", .5f) * box.h, gradient.value("rx", .5f) * box.w, gradient.value("ry", .5f) * box.h }; }
}

namespace {
// (letter-spacing after each character, the last too, as a browser adds it; a surrogate pair one character)
float spacingGaps(const std::wstring& s)
{
    size_t k = 0;
    for (const wchar_t ch : s)
        if ((ch & 0xfc00) != 0xdc00) ++k;
    return (float)k;
}
// SVG text: a line's spans one after the other, its baseline at y, the whole line anchored start / middle / end at x;
// its coordinates from (x0, y0), zx and zy each axis's zoom (a picture stretched into its box: its sizes the height's)
struct SvgTextPen {
    Canvas& c;
    float x0, y0, zx, zy;
    void face(const SvgText& t) const
    {
        if (!t.family.empty()) c.face(wide(t.family));
        c.weight(t.weight);
        c.fontAxes(t.axes);
    }
    // (the line's spans [i, end) laid side by side: their width, the gaps between them in it)
    float lineWidth(const std::vector<SvgText>& texts, size_t i, size_t end) const
    {
        float width = 0;
        for (size_t k = i; k < end; ++k) {
            const auto& t = texts[k];
            face(t);
            const std::wstring str = wide(t.content);
            width += (k > i ? t.x * zx : 0) + c.textWidth(str, t.size * zy, t.weight >= 600) + t.spacing * zx * spacingGaps(str);
        }
        return width;
    }
    // One span drawn from x, its baseline at y (the picture's units): how far it advances
    float span(const SvgText& t, float x, float y) const
    {
        const float size = t.size * zy, gap = t.spacing * zx;
        const bool bold = t.weight >= 600;
        const std::wstring str = wide(t.content);
        const auto lm = c.lineMetrics(size, bold);
        // (the line's top on a device pixel: its baseline where a browser puts it - at y, or for "central" the line's
        // middle at y: its ascent and descent split about it)
        const float base = t.baseline == "text-before-edge" ? 0.f : t.baseline == "central" ? lm.baseline - lm.central : lm.baseline;
        const float top = std::round((y0 + y * zy - base) * c.pixelScale()) / c.pixelScale();
        c.textAlpha = t.alpha;   // (fill-opacity, or #rrggbbaa: in its colour, as the browser fills it)
        const float tw = c.textWidth(str, size, bold);
        if (gap == 0) c.text({ x, top, tw + 2, lm.height }, str, size, t.fill, bold, false);
        else
            for (size_t a = 0, at = 0; a < str.size(); ++at) {   // (each character where the text before it ends - kerned - plus the gaps so far)
                size_t b = a + 1;
                while (b < str.size() && (str[b] & 0xfc00) == 0xdc00) ++b;
                const std::wstring one = str.substr(a, b - a);
                c.text({ x + c.textWidth(str.substr(0, a), size, bold) + gap * at, top, c.textWidth(one, size, bold) + 2, lm.height }, one, size, t.fill, bold, false);
                a = b;
            }
        c.textAlpha = 1;
        return tw + gap * spacingGaps(str);
    }
    // The line of spans [i, end), anchored; the face reset after it
    void line(const std::vector<SvgText>& texts, size_t i, size_t end) const
    {
        const float width = lineWidth(texts, i, end);
        const std::string& anchor = texts[i].anchor;
        float x = x0 + texts[i].x * zx - (anchor == "middle" ? width / 2 : anchor == "end" ? width : 0), y = texts[i].y;
        for (size_t k = i; k < end; ++k) {
            const auto& t = texts[k];
            face(t);
            if (k > i) {
                x += t.x * zx;
                y += t.y;
            }
            x += span(t, x, y);
        }
        c.face({});
        c.weight(0);
        c.fontAxes({});
    }
};
void drawSvgTexts(Canvas& c, float x0, float y0, float zx, float zy, float opacity, const std::vector<SvgText>& texts)
{
    if (opacity < 1) {   // (faded with the drawing it is part of)
        auto faded = texts;
        for (auto& t : faded) t.alpha *= opacity;
        return drawSvgTexts(c, x0, y0, zx, zy, 1, faded);
    }
    const SvgTextPen pen{ c, x0, y0, zx, zy };
    for (size_t i = 0; i < texts.size();) {
        size_t end = i + 1;
        while (end < texts.size() && texts[end].joined) ++end;
        pen.line(texts, i, end);
        i = end;
    }
}
}

// a shape layer: its outline (the primitive, its edge formula applied), then its effects in order
void OoidgetHost::drawShapeLayer(Canvas& c, const json& layer, Rect box, float zoom, const std::string& key)
{
    ooidget::DrawOps ops;
    evalShape({}, key, zoom, 0, layer, box, json::object(), {}, {}, ops);
    for (const auto& op : ops) paintShape(c, key, std::get<ooidget::ShapeOp>(op.as));
}

namespace {
// what is lit on a turned layer, drawn on the screen: the turn taken off while it lives - its light stays on the screen,
// as the page's does - and points turned by hand about the box's centre; the turn put back after. Not turned: as it is
struct Turned {
    Canvas& c;
    float t, cx, cy;
    Turned(Canvas& cv, float turn, Rect b) : c(cv), t(turn), cx(b.x + b.w / 2), cy(b.y + b.h / 2)
    {
        if (t != 0) c.popTransform();
    }
    ~Turned()
    {
        if (t != 0) c.pushRotation(t, cx, cy);
    }
    Turned(const Turned&) = delete;
    Turned& operator=(const Turned&) = delete;
    Pts screen(const Pts& p) const
    {
        if (t == 0) return p;
        const float q = t * std::numbers::pi_v<float> / 180, cq = std::cos(q), sq = std::sin(q);
        Pts s = p;
        for (size_t i = 0; i + 1 < s.size(); i += 2) {
            const float x = p[i] - cx, y = p[i + 1] - cy;
            s[i] = cx + cq * x - sq * y;
            s[i + 1] = cy + sq * x + cq * y;
        }
        return s;
    }
};

// how far a layer's effects reach past its outline, on the screen: shadows' blur, spread and offset; strokes outside it
float effectsReach(const std::vector<json>& es, float z)
{
    float reach = 2;
    for (const auto& e : es) {
        const std::string ty = e.value("type", std::string());
        const float sg = e.value("blur", 0.f) * z / 2, sp = std::abs(e.value("spread", 0.f)) * z, off = std::abs(e.value("x", 0.f) * z) + std::abs(e.value("y", 0.f) * z);
        if (ty == "dropShadow" || ty == "outerGlow") reach = std::max(reach, 3 * sg + sp + off + 2);
        if (ty == "stroke") reach = std::max(reach, (e.value("width", 1.f) + std::max(0.f, -e.value("inset", 0.f))) * z + 2);
        if (ty == "blur" && e.value("edge", std::string()) != "clamp") reach += 3 * std::max(0.f, e.value("radius", 0.f)) * z / 2;   // (a loose blur spreads what came before it further)
    }
    return reach;
}

// a frame turned by turn degrees about (cx, cy): the bounds of its corners turned
Rect turnedBounds(Rect fr, float turn, float cx, float cy)
{
    if (turn == 0) return fr;
    const float q = turn * std::numbers::pi_v<float> / 180, cq = std::cos(q), sq = std::sin(q);
    Pts corners;
    for (const float px : { fr.x, fr.x + fr.w })
        for (const float py : { fr.y, fr.y + fr.h }) {
            const float dx = px - cx, dy = py - cy;
            corners.push_back(cx + cq * dx - sq * dy);
            corners.push_back(cy + sq * dx + cq * dy);
        }
    return boundsOf(corners);
}

// a procedural field's painter: made off the UI thread - on the GPU where one is registered - its points the pixels'
// centres in the component's units (bw x bh), premultiplied BGRA as the canvas takes it
std::function<void(uint32_t*, int, int)> fieldPainter(const json& fd, double bw, double bh)
{
    return [fd, bw, bh](uint32_t* px, int W, int H) {
        std::vector<float> rgba;
        std::string how, err;
        if (!ooidget::fields::render(fd, W, H, .5 * bw / W, .5 * bh / H, bw / W, 0, true, rgba, how, err)) return;
        auto enc = [](float v) {
            v = std::clamp(v, 0.f, 1.f);
            return v <= .0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - .055f;
        };
        for (size_t k = 0; k < (size_t)W * H; ++k) {
            const float al = std::clamp(rgba[k * 4 + 3], 0.f, 1.f);
            auto ch = [&](int q) { return (uint32_t)std::lround(enc(rgba[k * 4 + q]) * al * 255); };
            px[k] = (uint32_t)std::lround(al * 255) << 24 | ch(0) << 16 | ch(1) << 8 | ch(2);
        }
    };
}

std::wstring fieldKey(const json& fd, const std::wstring& slot) { return L"field|" + std::to_wstring(hashJson(fd)) + L"|" + slot; }
}

// a shape op as paintShape paints it: its outline (on the screen), box, zoom, opacity and turn, and the canvas it goes on
struct OoidgetHost::ShapePaint {
    Canvas& c;
    const OoidgetHost& host;
    const std::string& path;
    const ooidget::ShapeOp& shape;
    const Pts& P;
    const Rect box;
    const float z, alpha, turn;
    ShapePaint(Canvas& canvas, const OoidgetHost& h, const std::string& p, const ooidget::ShapeOp& s)
        : c(canvas), host(h), path(p), shape(s), P(s.outline), box(s.box), z(s.zoom), alpha(s.opacity), turn(s.turn)
    {}

    // an effect as it is drawn: what each effect paints with - its colour and opacity, its offset, spread and blur on the
    // screen - and its picture's slot, this effect's of this layer
    struct Look {
        uint32_t col;
        float a, ox, oy, spread, sigma;
        std::wstring slot;
        uint64_t outline;   // (the outline's identity: with the effect, its blur's version)
        // (a blur's cache: one picture for this effect of this layer, under its place, painted again when its shape or the
        // effect changes - a moving arc's glow costs no new bitmaps a frame)
        std::wstring blurKey(const json& e, uint64_t& version) const
        {
            version = hashMix(outline, hashJson(e));
            return L"shape|" + slot;
        }
    };

    std::wstring slotOf(int k) const { return host.pictureKey_ + std::wstring(path.begin(), path.end()) + L"|" + std::to_wstring(shape.index) + L"|" + std::to_wstring(k); }

    // an effect as it is drawn: turned with the layer; natively its sampled gradient's period tiled, as SVG its spreadMethod repeats it
    json prepare(const json& e0, bool svgForm = false) const
    {
        json e = e0;
        if (turn != 0) {   // (a turned layer: its shape turns, its light stays - its gradients turned back, its shadows thrown as unturned, as the web does)
            const float q = turn * std::numbers::pi_v<float> / 180, cq = std::cos(q), sq = std::sin(q);
            // (or left as written, turned back by the SVG's gradientTransform - as the web writes them)
            if (!svgForm && e.contains("linear")) e["linear"]["angle"] = e["linear"].value("angle", 180.f) - turn;
            if (!svgForm && e.contains("radial")) {
                auto& g = e["radial"];
                const float x = (g.value("cx", .5f) - .5f) * box.w, y = (g.value("cy", .5f) - .5f) * box.h;
                g["cx"] = .5f + (cq * x + sq * y) / std::max(1e-6f, box.w);
                g["cy"] = .5f + (-sq * x + cq * y) / std::max(1e-6f, box.h);
            }
            e = svgEffectTurned(std::move(e), turn);
        }
        // (repeated: its stops - written, or a colour function's one period - laid as plain stops over all it covers, as the
        // page's are: GradientRepeat.h; a conic's pixels computed, repeat and all)
        if (!svgForm)
            for (const char* g : { "radial", "linear" })
                if (e.contains(g) && e[g].is_object()) e[g] = ooidget_ui::gradient::expanded(e[g], g[0] == 'r');
        return e;
    }

    // a backdrop first, under the rest: what is painted under it, filtered, inside its outline as the screen has it, tinted -
    // the page's redrawn scene; the layer's own other effects drawn over it as ever
    void drawBackdrop() const
    {
        const auto e = std::find_if(shape.effects.begin(), shape.effects.end(), [](const json& x) { return ooidget_ui::backdrop::is(x); });
        if (e == shape.effects.end()) return;
        const auto sp = ooidget_ui::backdrop::of(*e);
        const Turned t(c, turn, box);
        const Pts screen = t.screen(P);
        if (alpha < 1) c.pushOpacity(alpha);   // (faded with its layer, as the page's group is)
        c.backdrop(screen, sp.blur * z / 2, ooidget_ui::backdrop::matrix(sp), sp.refract * z, sp.refractWidth * z);
        if (alpha < 1) c.popOpacity();
        if (!sp.tint.empty() && sp.tintOpacity > 0) {
            const auto [rgb, tintAlpha] = colourAndAlphaOf(json(sp.tint), 0);
            c.polygon(screen, rgb, sp.tintOpacity * tintAlpha * alpha);
        }
    }

    // On Skia: the layer as the web runtime writes it - its outline a path, each effect the elements, gradients, blur
    // filters and clips the web gives it, in screen units over all it reaches - drawn by Skia's SVG module, as Chrome draws
    // that SVG with Skia: the same edges and blurs. False: not drawn so (off the device), the canvas's own to draw it.
    // (turned: its turn written into the document, rotate() about its box's centre as the web writes it - the canvas's
    // turn taken off while it is drawn, put back after)
    bool drawAsSvg() const
    {
        const float tcx = box.x + box.w / 2, tcy = box.y + box.h / 2;
        if (turn != 0) c.popTransform();
        struct Returned {
            Canvas& c;
            float t, x, y;
            ~Returned()
            {
                if (t != 0) c.pushRotation(t, x, y);
            }
        } returned{ c, turn, tcx, tcy };
        Rect probe;
        if (!c.deviceRect(shape.closed ? box : inflate(boundsOf(P), 1), probe)) return false;
        std::vector<json> es;
        es.reserve(shape.effects.size());
        for (const auto& e0 : shape.effects) es.push_back(prepare(e0, true));
        const Rect fr = turnedBounds(inflate(boundsOf(P), effectsReach(es, z)), turn, tcx, tcy);   // (the frame of all it reaches, turned)
        const float fx = std::floor(fr.x), fy = std::floor(fr.y), fw = std::ceil(fr.x + fr.w) - fx, fh = std::ceil(fr.y + fr.h) - fy;
        const auto f = [](float v) { return svgNum(v); };
        // (written from its frame's corner - moved whole pixels, it is the same document: its picture kept, shown where it is)
        // (and in its design units, the zoom one scale over it all - as the web writes it: strokes, joins and blurs made
        // at its own size, then scaled, as Chrome makes them)
        Pts Pl = moved(P, -fx, -fy);
        for (auto& v : Pl) v /= z;
        const Rect bl{ (box.x - fx) / z, (box.y - fy) / z, box.w / z, box.h / z };
        const float tx = (tcx - fx) / z, ty = (tcy - fy) / z;
        const std::string unturn = turn != 0 ? "rotate(" + f(-turn) + " " + f(tx) + " " + f(ty) + ")" : std::string();   // (its gradients turned back: its light stays)
        const auto fieldImage = [&](const json& e, int ei) -> std::string {   // (its pixels made off the UI thread)
            const std::wstring fk = fieldKey(e["field"], slotOf(ei));
            const auto px = c.rasterPixelsAsync(fk, box, fieldPainter(e["field"], box.w / z, box.h / z), L"field|" + slotOf(ei));
            if (!px) return {};
            const std::string name = "ooidget-field-" + std::to_string(hashText(std::wstring_view(fk))) + "-" + std::to_string((uintptr_t)px.get());
            if (!svgSkiaHasImage(name)) svgSkiaImage(name, px->px.data(), px->W, px->H);
            return name;
        };
        const std::string doc = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " + f(fw) + " " + f(fh) + "\">" +
                                svgShapeGroup(z, turn, tx, ty, alpha,
                                              svgShapeEffects(es, Pl, bl, z, "", unturn, fieldImage, {},
                                                              ooidget::SvgDevice{ c.pixelScale(), fx * c.pixelScale(), fy * c.pixelScale(), shape.hairline, turn, tx, ty }, shape.closed)) +
                                "</svg>";
        return svgLayer(c, { fx, fy, fw, fh }, L"shape|" + std::to_wstring(hashText(doc)), doc, fw, fh, 1);
    }

    // only flat colours filling it - most shapes: drawn as they are, nothing copied or resolved (false: not so, nothing drawn)
    bool drawFlat() const
    {
        if (!flatFills(shape.effects)) return false;
        for (const auto& e : shape.effects) {
            const auto [rgb, fillAlpha] = colourAndAlphaOf(e["color"], 0);
            c.polygon(P, rgb, e.value("opacity", 1.f) * fillAlpha * alpha);
        }
        return true;
    }

    // blur and adjust filter what the effects before them painted: a filtered group each, opened now - the last outermost -
    // closed at its effect; how many opened
    int openFilters() const
    {
        const float filterReach = 64 * z;
        int open = 0;
        for (size_t q = shape.effects.size(); q-- > 0;) {
            const json& f = shape.effects[q];
            const std::string ft = f.value("type", std::string());
            if (ft != "blur" && ft != "adjust") continue;
            const float fs = ft == "blur" ? std::max(0.f, f.value("radius", 0.f)) * z / 2 : 0.f;
            const auto fm = ft == "blur" ? ooidget_ui::layerfilter::identity() :
                                           ooidget_ui::layerfilter::adjust(f.value("brightness", 1.f), f.value("contrast", 1.f), f.value("saturate", 1.f), f.value("hueRotate", 0.f),
                                                                           f.value("invert", 0.f), f.value("grayscale", 0.f));
            const bool clamp = ft == "blur" && f.value("edge", std::string()) == "clamp";
            if (c.pushFilter(fs, fm, clamp ? P : Pts(), inflate(boundsOf(P), 3 * fs + filterReach))) ++open;
        }
        return open;
    }

    // (an effect's look: a glow thrown nowhere, the k-th effect's picture slot)
    Look lookOf(const json& e, const std::string& type, int k, uint64_t outline) const
    {
        const bool glow = type == "outerGlow" || type == "innerGlow";
        const auto [rgb, colourAlpha] = colourAndAlphaOf(e.value("color", json()), 0);   // (none: black)
        return { rgb,
                 e.value("opacity", 1.f) * colourAlpha * alpha,
                 glow ? 0.f : e.value("x", 0.f) * z,
                 glow ? 0.f : e.value("y", 0.f) * z,
                 e.value("spread", 0.f) * z,
                 e.value("blur", 0.f) * z / 2,
                 slotOf(k),
                 outline };
    }

    // the canvas's own drawing: each effect in order - its filters around what comes before them - over the layer's own
    // flat colour so far, which a dithered gradient goes over
    void drawEffects() const
    {
        uint64_t outline = kHashSeed;
        for (const float v : P) outline = hashMix(outline, (uint64_t)std::llround(v * 8));   // (its outline's identity: the blurs' cache keys)
        int k = 0;
        ooidget_ui::dither::Under under;
        const json* prev = nullptr;
        int filtersOpen = openFilters();
        for (const auto& e0 : shape.effects) {
            if (prev) under.after(*prev);
            prev = &e0;
            const json e = prepare(e0);
            ++k;
            const std::string type = e.value("type", std::string());
            if (type == "blur" || type == "adjust") {
                if (filtersOpen) {
                    c.popGroup();
                    --filtersOpen;
                }
                continue;
            }
            const Look look = lookOf(e, type, k, outline);
            if (type == "dropShadow" || type == "outerGlow") drawShadow(e, look);
            else if (type == "fill") drawFill(e0, e, look, under.get());
            else if (type == "innerShadow" || type == "innerGlow") drawInnerShadow(e, look);
            else if (type == "stroke") drawStroke(e, look);
        }
        while (filtersOpen-- > 0) c.popGroup();   // (a filter whose effect never came: closed all the same)
    }

    // a drop shadow or an outer glow: the outline grown by its spread, moved, blurred (turned: on the screen, as the page
    // blurs it); a knockout one painted only outside the shape - clipped to all it reaches but the outline
    void drawShadow(const json& e, const Look& look) const
    {
        const Pts q0 = moved(offset(P, look.spread), look.ox, look.oy);
        const Turned t(c, turn, box);
        const Pts q = t.screen(q0);
        const Rect r = boundsOf(q);
        const bool knockout = e.value("knockout", false);
        if (knockout) {
            const Pts shape = t.screen(P);
            Pts both = q;
            both.insert(both.end(), shape.begin(), shape.end());
            c.clipPath(outsideOf(shape, inflate(boundsOf(both), 3 * look.sigma + 2)));
        }
        if (look.sigma < .25f) c.polygon(q, look.col, look.a);
        else {
            uint64_t version = 0;
            const std::wstring key = look.blurKey(e, version);
            c.blurred(key, r, look.sigma, [&](Rect rr) { c.polygon(moved(q, rr.x - r.x, rr.y - r.y), look.col, 1); }, look.a, &version);
        }
        if (knockout) c.unclip();
    }

    // a fill: a field; a computed gradient (dithered, a conic: its pixels as the page's - none when it covers nothing); a
    // linear gradient - its CSS angle, 180 top to bottom - or a radial one across the box; a colour; and its grain over it
    void drawFill(const json& e0, const json& e, const Look& look, const float* under) const
    {
        if (e.contains("field")) drawField(e, look.a, look.slot);
        else if (computedFill(e0, e.value("opacity", 1.f) * alphaOf(e.value("color", json())), look.slot, under)) {
        }   // (its gradient as written: made on the screen's pixels, where a turned layer's light stays)
        else if (e.contains("linear")) {
            c.clipPath(P);
            linearIn(inflate(boundsOf(P), 1), e["linear"], look.a);
            c.unclip();
        } else if (e.contains("radial")) fillRadial(e["radial"], look.a);
        else if (e.contains("conic")) {
        } else if (e.contains("color") || !e.contains("grain")) c.polygon(P, look.col, look.a);   // (a fill of grain alone paints no colour)
        if (const auto g = e.find("grain"); g != e.end() && g->is_object()) drawGrain(*g, alpha, look.slot);
    }

    // a linear gradient's fill of frame, along its axis across the box
    void linearIn(Rect frame, const json& g, float a) const
    {
        const auto [x0, y0, x1, y1] = linearAxis(g, box);
        c.linearFill(frame, x0, y0, x1, y1, fadedStops(g, a), 0);
    }

    // a radial gradient's fill of frame: its last stop's colour under it, its ellipse (cx, cy, rx, ry) over it
    void radialIn(Rect frame, const std::vector<Canvas::Stop>& st, const std::array<float, 4>& ellipse) const
    {
        const auto [cx, cy, rx, ry] = ellipse;
        c.fill(frame, st.back().rgb, st.back().alpha);
        c.radial(cx, cy, rx, ry, cx, cy, st);
    }

    // a radial gradient filling the outline: of many stops - a repeated or sampled one - its picture cached by stops, centre, size
    void fillRadial(const json& g, float a) const
    {
        const auto st = fadedStops(g, a);
        const auto ellipse = radialEllipse(g, box);
        const auto [cx, cy, rx, ry] = ellipse;
        c.clipPath(P);
        const auto fill = [&]() { radialIn(inflate(boundsOf(P), 1), st, ellipse); };
        if (st.size() > 16) {
            const std::wstring key =
                L"radial|" + std::to_wstring(hashMix(hashJson(g), hashText("|" + std::to_string(a) + "|" + std::to_string(std::lround(cx * 4)) + "," + std::to_string(std::lround(cy * 4)) + "|" +
                                                                           std::to_string(std::lround(rx * 4)) + "," + std::to_string(std::lround(ry * 4)))));
            if (!c.cachedAt(key, inflate(boundsOf(P), 1), fill)) fill();
        } else fill();
        c.unclip();
    }

    // an inner shadow or glow: inside it, everything outside its hole - the outline shrunk by the spread, moved - blurred,
    // clipped to it (turned: blurred on the screen, as the page blurs it)
    void drawInnerShadow(const json& e, const Look& look) const
    {
        const Turned t(c, turn, box);
        const Pts hole = t.screen(moved(offset(P, -look.spread), look.ox, look.oy)), shape = t.screen(P);
        const Rect frame = inflate(boundsOf(shape), 3 * look.sigma + std::abs(look.ox) + std::abs(look.oy) + 2);
        const Pts out = outsideOf(hole, frame);
        c.clipPath(shape);
        if (look.sigma < .25f) c.polygon(out, look.col, look.a);
        else {
            uint64_t version = 0;
            const std::wstring key = look.blurKey(e, version);
            c.blurred(key, frame, look.sigma, [&](Rect rr) { c.polygon(moved(out, rr.x - frame.x, rr.y - frame.y), look.col, 1); }, look.a, &version);
        }
        c.unclip();
    }

    // points on the device's pixels, a stroke width wide on them - Snap.h, as the page's: true when it could map them, and
    // then width the snapped width in layout units
    bool snapToDevice(Pts& pts, bool closed, float& width) const
    {
        Rect dev;
        const Rect bounds = boundsOf(P);
        if (bounds.w <= 0 || !c.deviceRect(bounds, dev)) return false;
        const double scale = dev.w / bounds.w;
        const ooidget_ui::snap::Map map{ scale, dev.x - bounds.x * scale, dev.y - bounds.y * scale };
        const int pixels = ooidget_ui::snap::deviceWidth(width, map);
        std::vector<double> xy(pts.begin(), pts.end());
        ooidget_ui::snap::points(xy, closed, pixels, map);
        for (size_t i = 0; i < xy.size(); ++i) pts[i] = (float)xy[i];
        width = (float)(pixels / scale);
        return true;
    }

    // a stroke along the outline: inside it, centred on it, or outside it - an open one a line along it
    void drawStroke(const json& e, const Look& look) const
    {
        float sw = e.value("width", 1.f) * z;
        if (!shape.closed) {
            Pts line = P;
            if (shape.hairline) snapToDevice(line, false, sw);
            c.polyline(line, look.col, sw, look.a, false);
            return;
        }
        const std::string pos = e.value("position", std::string("inside"));
        const float inset = e.value("inset", 0.f) * z;
        Pts centre = offset(P, ooidget::svgStrokeMid(pos, sw) - inset);   // (where position puts it, moved in by its inset)
        const bool snapped = shape.hairline && snapToDevice(centre, true, sw);   // (on the device's pixels, whole ones wide)
        // (its ring: snapped, the centre line mitred out and in by half its width - filled, as the page fills it; else offset)
        const float mid = ooidget::svgStrokeMid(pos, sw) - inset;   // (unsnapped: the outline offset once by mid + d, as ever - not its centre line offset again)
        const auto ringOf = [&](float d) {
            if (!snapped) return offset(P, mid + d);
            const auto v = ooidget_ui::snap::mitred(std::vector<double>(centre.begin(), centre.end()), d);
            return Pts(v.begin(), v.end());
        };
        // (the ring between the centre line offset by +-w/2, clipped to, and filled across its frame)
        const auto inRing = [&](const auto& fill) {
            const Pts outer = ringOf(sw / 2), inner = ringOf(-sw / 2);
            const Rect frame = inflate(boundsOf(outer), 2);
            c.clipPath(outer);
            c.clipPath(outsideOf(inner, frame));
            fill(frame);
            c.unclip();
            c.unclip();
        };
        if (e.contains("linear")) inRing([&](Rect frame) { linearIn(frame, e["linear"], look.a); });   // (a gradient along it: across the box)
        else if (e.contains("radial")) inRing([&](Rect frame) { radialIn(frame, fadedStops(e["radial"], look.a), radialEllipse(e["radial"], box)); });
        else if (snapped) inRing([&](Rect frame) { c.fill(frame, look.col, look.a); });
        else c.strokeClosed(centre, look.col, sw, look.a);   // (closed, its corners round: as the page strokes it)
    }

    // a computed fill - a dithered gradient, a conic: its pixels as the page's (Dither.h - the same bytes, premultiplied as a
    // decoded image is), one bitmap exactly on the device's pixels, clipped to it; false when it is none
    bool computedFill(const json& e, float own, const std::wstring& slot, const float* under) const
    {
        ooidget_ui::dither::Spec sp;
        if (!ooidget_ui::dither::computed(e, sp)) return false;
        const Turned turned(c, turn, box);
        const Pts screen = turned.screen(P);   // (its gradient stays on the screen, as its light does)
        const Rect sb = boundsOf(screen);
        Rect db, dbox;
        if (sb.w <= 0 || sb.h <= 0 || !c.deviceRect(sb, db) || !c.deviceRect(box, dbox)) return false;
        const float s = db.w / sb.w;
        const int ix = (int)std::floor(db.x), iy = (int)std::floor(db.y), W = (int)std::ceil(db.x + db.w) - ix, H = (int)std::ceil(db.y + db.h) - iy;
        const Rect r{ sb.x + (ix - db.x) / s, sb.y + (iy - db.y) / s, (W - .001f) / s, (H - .001f) / s };   // (its bitmap W x H: ceil, never one more)
        const std::wstring key =
            L"dither|" + slot + L"|" +
            std::to_wstring(hashMix(hashJson(e), hashText(std::to_string(ix) + "," + std::to_string(iy) + "," + std::to_string(dbox.x) + "," + std::to_string(dbox.y) + "," + std::to_string(dbox.w) +
                                                          "," + std::to_string(dbox.h) + "|" + std::to_string(own) +
                                                          (under ? "|" + std::to_string(under[0]) + "," + std::to_string(under[1]) + "," + std::to_string(under[2]) : std::string()))));
        c.clipPath(screen);
        const bool drawn = c.rasterImage(
            key, r,
            [&](uint32_t* px, int w, int h) {
                const auto bgra = ooidget_ui::dither::premultipliedBgra(ooidget_ui::dither::pixels(e, dbox.x, dbox.y, dbox.w, dbox.h, ix, iy, w, h, own, sp, under));
                std::copy(bgra.begin(), bgra.end(), px);
            },
            alpha);
        c.unclip();
        return drawn;
    }

    // grain: Filter Effects 1's fractal noise in the layer's units, made on the device's pixels, clipped to the outline - as
    // the page's feTurbulence makes it; LayerFilter.h
    void drawGrain(const json& g, float a, const std::wstring& slot) const
    {
        Rect dev;
        const Rect bb = boundsOf(P);
        if (bb.w <= 0 || !c.deviceRect(bb, dev)) return;
        const float s = dev.w / bb.w;   // (device pixels a layout unit)
        const int ix = (int)std::floor(dev.x), iy = (int)std::floor(dev.y), W = (int)std::ceil(dev.x + dev.w) - ix, H = (int)std::ceil(dev.y + dev.h) - iy;
        const Rect r{ bb.x + (ix - dev.x) / s, bb.y + (iy - dev.y) / s, (W - .001f) / s, (H - .001f) / s };
        const double size = std::max(1e-3f, g.value("size", 1.f)), amount = std::clamp(g.value("amount", .05f), 0.f, 1.f);
        const long seed = g.value("seed", 0);
        const bool mono = g.value("mono", true);
        const std::wstring key =
            L"grain|" + slot + L"|" +
            std::to_wstring(hashMix(hashJson(g), hashText(std::to_string(ix) + "," + std::to_string(iy) + "," + std::to_string(W) + "," + std::to_string(H) + "," + std::to_string(s))));
        c.clipPath(P);
        c.rasterImage(
            key, r,
            [&](uint32_t* px, int w, int h) {
                const auto v = ooidget_ui::layerfilter::grain(r.x / z, r.y / z, s * z, w, h, size, seed, mono, amount);
                std::copy(v.begin(), v.end(), px);
            },
            a);
        c.unclip();
    }

    // a procedural field filling the outline: made off the UI thread, clipped to the shape
    void drawField(const json& e, float a, const std::wstring& slot) const
    {
        c.clipPath(P);
        c.rasterImageAsync(fieldKey(e["field"], slot), box, fieldPainter(e["field"], box.w / z, box.h / z), a, 0, L"field|" + slot);
        c.unclip();
    }
};

// a shape op: its backdrop, then its outline and effects - on Skia as the web's SVG of it, else flat colours as they are,
// else each effect in order by the canvas
void OoidgetHost::paintShape(Canvas& c, const std::string& path, const ooidget::ShapeOp& shape)
{
    OOIDGET_UI_TRACE("widget.shape");
    const ShapePaint s(c, *this, path, shape);
    s.drawBackdrop();
    if ((!shape.closed || (svgSkiaAvailable() && skiaShapes)) && s.drawAsSvg()) return;
    if (s.drawFlat()) return;
    s.drawEffects();
}

// a text's face set on the canvas (on) or put back (off): font or fontFile, weight, italic, stretch, variable axes
void OoidgetHost::textStyle(Canvas& c, const json& l, bool on)
{
    if (!on) {
        c.face({});
        c.weight(0);
        c.stretch(0);
        c.fontAxes({});
        c.italic(false);
        return;
    }
    if (l.contains("fontFile")) {
        const std::string f = l["fontFile"].get<std::string>();
        c.addFontFile(resolveFile ? resolveFile(f) : wide(f));
    }
    const std::string font = l.value("font", std::string());
    if (!font.empty()) c.face(wide(font));
    const json st = l.value("stretch", json());   // (CSS: font-weight 100..900, font-stretch a keyword or 1..9)
    static const std::map<std::string, int> stretches{ { "ultra-condensed", 1 }, { "extra-condensed", 2 }, { "condensed", 3 },      { "semi-condensed", 4 }, { "normal", 5 },
                                                       { "semi-expanded", 6 },   { "expanded", 7 },        { "extra-expanded", 8 }, { "ultra-expanded", 9 } };
    c.weight(l.value("weight", 0));
    c.italic(l.contains("italic") && l["italic"] == true);
    c.stretch(st.is_number() ? st.get<int>() : st.is_string() && stretches.count(st.get<std::string>()) ? stretches.at(st.get<std::string>()) : 0);
    std::vector<std::pair<std::string, float>> axes;   // (CSS font-variation-settings: {"wght": 200, "wdth": 40})
    const json axesJ = l.value("axes", json::object());
    for (const auto& [k, v] : axesJ.items())
        if (v.is_number()) axes.push_back({ k, v.get<float>() });
    // (its optical size the face's default unless its axes set one - the web runtime's font-optical-sizing: none)
    c.fontAxes(std::move(axes));
}

// the Canvas as the core's TextMeasure: its text as it will be drawn
// A script's measure, and the core's between frames (a context menu's labels, opened by a click): the canvas last drawn
// on, while it lives - kept weakly, so a canvas gone (a snapshot's, a test's) is never measured through; without one,
// the estimates below, as before any frame.
struct OoidgetHost::CanvasMeasure final : ooidget::TextMeasure {
    OoidgetHost& h;
    explicit CanvasMeasure(OoidgetHost& host) : h(host) {}
    void use(Canvas& canvas)
    {
        drawnOn = &canvas;
        alive = canvas.lifetime();
    }
    void style(const json* l) override
    {
        if (Canvas* c = canvas()) {
            if (l) h.textStyle(*c, *l, true);
            else h.textStyle(*c, json::object(), false);
        }
    }
    void family(const std::string& name) override
    {
        if (Canvas* c = canvas()) c->face(wide(name));
    }
    Line line(float size, bool bold) override
    {
        Canvas* c = canvas();
        if (!c) return { size * .8f, size * 1.2f, size * .7f, size * .3f };
        const auto m = c->lineMetrics(size, bold);
        return { m.baseline, m.height, m.cap, m.central };
    }
    Ink ink(std::wstring_view g, float size, bool bold) override
    {
        Canvas* c = canvas();
        if (!c) return { 0, size * .5f, size * .5f };
        const auto i = c->ink(g, size, bold);
        return { i.left, i.right, i.advance };
    }
    // (the line as paintTextOp lays it out, in one layout: its clusters, kerned and shaped - where an edited text layer's
    //  caret stands; without a canvas or clusters, the glyphs' advances)
    std::vector<float> stops(std::wstring_view s, float size, bool bold) override
    {
        Canvas* c = canvas();
        std::vector<float> at = c ? c->caretStops(s, size, bold) : std::vector<float>{};
        return at.empty() ? TextMeasure::stops(s, size, bold) : at;
    }

private:
    Canvas* drawnOn = nullptr;
    std::weak_ptr<const void> alive;
    Canvas* canvas() const { return alive.expired() ? nullptr : drawnOn; }
};

OoidgetHost::OoidgetHost() : canvasMeasure_(std::make_unique<CanvasMeasure>(*this))
{
    static std::atomic<uint64_t> next{ 0 };
    pictureKey_ = L"wnode|" + std::to_wstring(++next) + L"|";
    measure = canvasMeasure_.get();
    drawsMenus = true;   // (a native window has no menu of its own: a part's $menu is drawn by the core, as the text menu is)
    clock = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
#ifdef _WIN32
    // (Windows' clipboard for the active window; off Windows a host with a window sets its own: Clipboard.h's for it.
    //  This default discards setText's answer - the core's port returns nothing -, so a copy the clipboard refused goes
    //  unreported here: a host that must tell its user sets its own clipboardSet, as ooidget_app's windows do - their
    //  TextClipboard's set answers, and a refused copy reaches the app as "clipboardFailed".)
    clipboardGet = [] { return clipboard::text(GetActiveWindow()); };
    clipboardSet = [](const std::string& text) { (void)clipboard::setText(GetActiveWindow(), text); };
#endif
}
OoidgetHost::~OoidgetHost() = default;

// Automatic identities cover one complete public call only. Split layout/paint
// callers supply an explicit CoreCaptureScope to establish their own frame.
class NativeCoreFrameScope {
    std::optional<ooidget::diagnostics::CoreCaptureScope> identity_;
    std::optional<ooidget::diagnostics::CorePhaseScope> boundary_;

public:
    NativeCoreFrameScope(const std::wstring& host, const char* phase)
    {
        if (!trace::active()) return;
        using namespace ooidget::diagnostics;
        if (!currentCoreCaptureIdentity()) {
            static std::atomic<uint64_t> nextFrame{ 0 };
            identity_.emplace(CoreCaptureIdentity{ std::string(host.begin(), host.end()), std::to_string(coreTraceCaptureGeneration()), ++nextFrame });
        }
        boundary_.emplace(phase, "");
    }
};

void OoidgetHost::draw(Canvas& c, const json& widget, Rect area, const Resolve& resolve, float zoom)
{
    NativeCoreFrameScope coreCapture(pictureKey_, "host.coreFrame.draw");
    canvasMeasure_->use(c);   // (what a script's measure asks: this canvas's text)
    OOIDGET_UI_TRACE("widget.draw");
    blinkDefaultMs = blinkMs(0);
    redrawn.clear();
    layoutAt(widget, area, resolve, zoom, c.pixelScale(), clock());
    const auto t0 = std::chrono::steady_clock::now();
    const ooidget::Frame frame = evaluate();
    paintFrame(c, frame);
    lastDrawMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
    auto& P = Profiler::global();
    P.add("widget.hash", parts_.hash);
    P.add("widget.build", parts_.build);
    P.add("widget.view", parts_.view);
    P.add("widget.shape", parts_.shape);
    P.add("widget.text", parts_.text);
    P.add("widget.svg", parts_.svg);
    P.add("widget.use", parts_.use);
}

void OoidgetHost::layout(const json& widget, Rect area, const Resolve& resolve, float zoom)
{
    NativeCoreFrameScope coreCapture(pictureKey_, "host.coreFrame.layout");
    stepHeadless(widget, area, resolve, zoom, 1, clock());
}

namespace {
// (the box both reach)
Rect unionOf(Rect a, Rect b)
{
    const float x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
    const float x1 = std::max(a.x + a.w, b.x + b.w), y1 = std::max(a.y + a.h, b.y + b.h);
    return { x0, y0, x1 - x0, y1 - y0 };
}
// A node's own pictures' hashes mixed into sig; and why it is not all still pictures (null: it is)
const char* signPictures(const ooidget::DrawNode& n, uint64_t& sig)
{
    const char* why = !n.text.empty() ? "live text" : n.opacity < 1 ? "fading" : n.blend || n.isolated || n.kidsGroup ? "blending" : nullptr;
    if (n.keepable) {
        if (!n.keep && !why) why = "changed";
        sig = hashMix(sig, n.hash);
    } else if (n.body)
        for (const auto& s : *n.body) {
            if (!s.keep && !why) why = "a live layer (a slot, a blend)";
            sig = hashMix(hashMix(sig, s.hash), s.first);
        }
    return why;
}
}

// A subtree's signature - each node's pictures' hashes, its box, its kids' - and whether all of it is still pictures
const OoidgetHost::Tree& OoidgetHost::treeOf(const ooidget::DrawNode& n)
{
    Tree t;
    t.sig = hashMix(kHashSeed, hashText(n.path));
    const float mg = n.margin * n.zoom;
    t.bounds = { n.rect.x - mg, n.rect.y - mg, n.rect.w + 2 * mg, n.rect.h + 2 * mg };
    const char* why = signPictures(n, t.sig);
    t.still = !why;
    if (why) liveNodes.push_back({ n.path, why });
    for (const float v : { n.rect.x, n.rect.y, n.rect.w, n.rect.h, n.zoom }) t.sig = hashMix(t.sig, hashFloat(v));
    t.sig = hashMix(t.sig, n.clip);
    for (const auto& k : n.kids) {
        const Tree& kt = treeOf(k);
        t.still = t.still && kt.still;
        t.sig = hashMix(t.sig, kt.sig);
        if (!n.clip) t.bounds = unionOf(t.bounds, kt.bounds);   // (a clipping node's kids reach no further than it)
    }
    return trees_[&n] = t;
}

#if OOIDGET_UI_GL
namespace {
struct SceneCoverage;
thread_local SceneCoverage* activeCoverage = nullptr;

struct SceneCoverage {
    SceneCoverage* previous = activeCoverage;
    size_t total = 0, shapes = 0, texts = 0;
    bool enabled;

    SceneCoverage() : enabled(Canvas::sceneSelected() && std::getenv("OOIDGET_UI_SCENE_LOG"))
    {
        if (enabled) activeCoverage = this;
    }
    ~SceneCoverage()
    {
        if (!enabled) return;
        activeCoverage = previous;
        if (total) std::fprintf(stderr, "ooidget-ui scene ops: %zu/%zu (%zu shapes, %zu texts)\n", shapes + texts, total, shapes, texts);
    }
};

struct SceneTextCoverage {
    SceneCoverage* coverage;
    Canvas::SceneTextCounts before;
    explicit SceneTextCoverage(bool track) : coverage(track ? activeCoverage : nullptr), before(coverage ? Canvas::sceneTextCounts() : Canvas::SceneTextCounts{}) {}
    ~SceneTextCoverage()
    {
        if (!coverage) return;
        const auto after = Canvas::sceneTextCounts();
        if (after.drawn > before.drawn && after.fallback == before.fallback) ++coverage->texts;
    }
};
}
#endif

void OoidgetHost::paintFrame(Canvas& c, const ooidget::Frame& frame)
{
#if OOIDGET_UI_GL
    const SceneCoverage coverage;
#endif
    occludedNodes = occlusionCandidates = 0;
    if (occlusion) {
        Rect unit;
        const bool mapped = c.deviceRect({ 0, 0, 1, 1 }, unit);
        const float scale = mapped ? std::min(std::abs(unit.w), std::abs(unit.h)) : 0;
        if (scale > 0 && std::isfinite(scale)) {
            occlusionPlan_.build(frame, 2 / scale);
            occlusionCandidates = occlusionPlan_.hidden.size();
        } else occlusionPlan_.hidden.clear();
    }
    trees_.clear();
    trees_.reserve(1024);
    liveNodes.clear();
    if (flatten)
        for (const auto& n : frame.roots) treeOf(n);
    OOIDGET_UI_TRACE("host.paintFrame");
    const bool wasGray = c.textGray(true);   // (grey text: the same whether a node is drawn live or from its picture)
    for (const auto& n : frame.roots) paintNode(c, n);
    c.textGray(wasGray);
}

namespace {
// paintOps' guards about an op, each undone as the op ends: its blend's group, its time while profiled, ClearType for its
// text, the share of the frame's time it adds to
// (a blended layer: drawn into a group of its own, then blended onto what is under it - over its box and all it can reach past it)
struct Grouped {
    Canvas& c;
    bool on;
    ~Grouped()
    {
        if (on) c.popGroup();
    }
};
// (a layer drawn at its opacity below 1: faded as a whole, as the page's group with its opacity is)
struct Faded {
    Canvas& c;
    bool on;
    Faded(Canvas& canvas, float opacity) : c(canvas), on(opacity < 1)
    {
        if (on) c.pushOpacity(std::max(0.f, opacity));
    }
    ~Faded()
    {
        if (on) c.popOpacity();
    }
    Faded(const Faded&) = delete;
    Faded& operator=(const Faded&) = delete;
};
// (its time, by layer - "path#index" - while profiled)
struct Timed {
    std::map<std::string, double>& layerMs;
    const ooidget::DrawNode& n;
    size_t i;
    bool enabled;
    std::chrono::steady_clock::time_point t;
    ~Timed()
    {
        if (enabled) layerMs[n.path + "#" + std::to_string(i)] += since(t);
    }
};
// (a text in ClearType, as Chrome draws it - the canvas keeps it grey where it is drawn over transparent)
struct ClearText {
    Canvas& c;
    bool on, was = false, live = false;
    ClearText(Canvas& canvas, bool clear) : c(canvas), on(clear)
    {
        if (!on) return;
        was = c.textGray(false);
        live = c.clearType;
        c.clearType = true;
    }
    ~ClearText()
    {
        if (on) {
            c.textGray(was);
            c.clearType = live;
        }
    }
    ClearText(const ClearText&) = delete;
    ClearText& operator=(const ClearText&) = delete;
};
struct Added {
    std::chrono::steady_clock::time_point t;
    double& to;
    ~Added() { to += since(t); }
};

// an SVG op's document with its strokes on the device's pixels (dev: its node's box there) - Snap.h, as the page's - and
// drawn on whole device pixels, its view box moved by the fraction it starts into one: its picture never resampled
void drawSnappedSvg(Canvas& c, Rect rect, Rect dev, const ooidget::SvgOp& v)
{
    const double s = dev.w / v.w, ax = std::floor(dev.x), ay = std::floor(dev.y), aw = std::ceil(dev.x + dev.w) - ax, ah = std::ceil(dev.y + dev.h) - ay;
    const double vbx = -(dev.x - ax) / s, vby = -(dev.y - ay) / s, vw = aw / s, vh = ah / s, lpd = rect.w / dev.w;
    std::string doc = ooidget_ui::snap::svg(v.doc, { s, dev.x, dev.y });
    const size_t head = doc.find('>');
    for (const auto& [attr, value] :
         { std::pair<const char*, std::string>{ " width=\"", svgNum(vw) }, { " height=\"", svgNum(vh) }, { " viewBox=\"", svgNum(vbx) + " " + svgNum(vby) + " " + svgNum(vw) + " " + svgNum(vh) } }) {
        const size_t a = doc.find(attr);
        if (a == std::string::npos || a > head) continue;
        const size_t b = a + std::strlen(attr), e = doc.find('"', b);
        if (e != std::string::npos) doc.replace(b, e - b, value);
    }
    const Rect at{ rect.x + (float)((ax - dev.x) * lpd), rect.y + (float)((ay - dev.y) * lpd), (float)(aw * lpd),
                   (float)(ah * lpd) };   // (its bitmap aw x ah, at the scale s exactly: its lines on whole pixels)
    svgLayer(c, at, (v.computed ? L"widgetx|" : L"widget|") + std::to_wstring(hashText(doc)), doc, (float)vw, (float)vh, v.opacity);
}

// a drawing's document, its texts apart, in `at`
void paintDrawing(Canvas& c, Rect at, float zoom, const ooidget::SvgOp& v)
{
    if (!v.doc.empty()) {
        Rect dev;
        const bool snapped = v.hairline && v.w > 0 && at.w > 0 && c.deviceRect(at, dev);   // (its strokes on the device's pixels - Snap.h, as the page's)
        if (!snapped) svgLayer(c, at, (v.computed ? L"widgetx|" : L"widget|") + std::to_wstring(hashText(v.doc)), v.doc, v.w, v.h, v.opacity);
        else drawSnappedSvg(c, at, dev, v);
    }
    drawSvgTexts(c, at.x, at.y, zoom, zoom, v.opacity, v.texts);
}

// a slot with no host to draw it: the placeholder naming it - SlotPlaceholder.h, the page's the same
void drawSlotPlaceholder(Canvas& c, const json& l, Rect at, const ooidget::HostOp& h)
{
    namespace sp = ooidget::slotPlaceholder;
    const float step = sp::pitch * h.zoom;
    c.clipPath(sp::outline(l, at, h.zoom));
    for (float d = sp::firstLine(at, step); d < at.w + at.h + step; d += step)   // (lines x + y = at.x + at.y + d)
        c.line(at.x + d - at.h, at.y + at.h, at.x + d, at.y, sp::hatch, h.zoom, sp::hatchOpacity);
    c.unclip();
    c.fontAxes({ { "opsz", sp::labelSize } });
    c.text(at, wide("slot: " + h.name), sp::labelSize * h.zoom, sp::label, false, true);
    c.fontAxes({});
}

// a painter's box, as the core placed it (at): its layer's box's size, else at's in the layer's units - and as the painter reads it
struct PainterBox {
    float w, h;
    json size;
};
PainterBox painterBox(const json& l, Rect at, float zoom)
{
    const json b = l.value("box", json());
    const float bw = b.is_array() ? b[2].get<float>() : at.w / zoom, bh = b.is_array() ? b[3].get<float>() : at.h / zoom;
    return { bw, bh, { { "w", b.is_array() ? b[2] : json(bw) }, { "h", b.is_array() ? b[3] : json(bh) } } };
}
}

void OoidgetHost::paintOps(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawOps& ops)
{
    using namespace ooidget;
    for (const DrawOp& op : ops) {
        OOIDGET_UI_TRACE("widget.layers");
        const Grouped grouped{ c, op.blend && !blackMultiplySourceOver(op) && c.pushGroup(op.blend, inflate(op.rect, std::max(2.f, n.margin * n.zoom))) };
        const Timed timed{ layerMs, n, op.layerIndex, profileLayers, profileLayers ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{} };
        const ClearText clear(c, op.clearText);
        const auto tl = std::chrono::steady_clock::now();
        double& part = std::holds_alternative<SvgOp>(op.as)                                            ? parts_.svg :
                       std::holds_alternative<GroupOp>(op.as) || std::holds_alternative<HostOp>(op.as) ? parts_.use :
                       std::holds_alternative<ShapeOp>(op.as)                                          ? parts_.shape :
                                                                                                         parts_.text;
        const Added addLayer{ tl, part };
        paintOp(c, n, op);
    }
}

#if OOIDGET_UI_GL
namespace {
bool roundOutlineMatches(const ooidget::ShapeOp& shape, const std::array<float, 4>& radii, float w, float h)
{
    const Rect b = shape.box;
    size_t offset = 0;
    bool verified = true;
    corners::forOutlinePoints(w, h, radii, corners::Kind::Round, 0, [&](float x, float y) {
        if (offset + 1 >= shape.outline.size() || std::abs(b.x + x * shape.zoom - shape.outline[offset]) >= .001f || std::abs(b.y + y * shape.zoom - shape.outline[offset + 1]) >= .001f)
            verified = false;
        offset += 2;
    });
    return verified && offset == shape.outline.size();
}

bool sceneOutline(const ooidget::ShapeOp& shape, const json& layer, prim::Primitive& quad)
{
    const Rect b = shape.box;
    if (!shape.closed || shape.turn != 0 || !shape.contours.empty() || !(b.w > 0 && b.h > 0 && shape.zoom > 0)) return false;
    if (layer.value("shape", std::string("rect")) != "rect" || layer.contains("ops") || layer.contains("edge")) return false;
    const auto radius = layer.find("radius");
    const auto radii = radius == layer.end() ? std::array<float, 4>{} : corners::radiiOf(*radius);
    quad.box = b;
    const float w = b.w / shape.zoom, h = b.h / shape.zoom;
    for (size_t i = 0; i < radii.size(); ++i) quad.radii[i] = std::clamp(radii[i], 0.f, std::min(w, h) / 2) * shape.zoom;
    if (std::ranges::any_of(quad.radii, [](float r) { return r > 0; })) {
        if (corners::kindOf(layer) != corners::Kind::Round) return false;
        return roundOutlineMatches(shape, radii, w, h);
    }
    const std::array<float, 8> rectangle{ b.x, b.y, b.x + b.w, b.y, b.x + b.w, b.y + b.h, b.x, b.y + b.h };
    return std::ranges::equal(shape.outline, rectangle, [](float a, float b) { return std::abs(a - b) < .001f; });
}

bool sceneBorder(prim::Primitive& p, const ooidget::ShapeOp& shape, const json& effect)
{
    const float width = effect.value("width", 1.f) * shape.zoom;
    const float inset = effect.value("inset", 0.f) * shape.zoom;
    if (!(width > 0) || shape.hairline) return false;
    p.outer = ooidget::svgStrokeMid(effect.value("position", std::string("inside")), width) - inset + width / 2;
    p.inner = p.outer - width;
    if (!(p.inner > -std::min(p.box.w, p.box.h) / 2)) return false;
    // An inset stroke of a square corner rounds around the inset polygon.
    // Its outer edge is not a concentric offset of the original square.
    if (p.outer < 0 && std::ranges::any_of(p.radii, [&](float r) { return r + p.inner <= 0; })) return false;
    p.border = true;
    return true;
}

bool sceneShadow(prim::Primitive& p, const ooidget::ShapeOp& shape, const json& effect, bool glow)
{
    if (effect.value("knockout", false) || effect.value("spread", 0.f) != 0) return false;
    p.box.x += (glow ? 0.f : effect.value("x", 0.f)) * shape.zoom;
    p.box.y += (glow ? 0.f : effect.value("y", 0.f)) * shape.zoom;
    p.sigma = effect.value("blur", 0.f) * shape.zoom / 2;
    if (p.sigma >= .25f) p.kind = prim::Kind::Shadow;
    return true;
}

bool sceneEffect(prim::Primitive& p, const ooidget::ShapeOp& shape, const json& effect)
{
    for (const char* key : { "field", "linear", "radial", "conic", "grain" })
        if (effect.contains(key)) return false;
    const auto found = effect.find("color");
    const json none;
    const auto& color = found == effect.end() ? none : *found;
    const auto [rgb, colourAlpha] = colourAndAlphaOf(color, 0);
    const float alpha = std::clamp(effect.value("opacity", 1.f) * colourAlpha * shape.opacity, 0.f, 1.f);
    p.color = prim::color(rgb, alpha);
    const auto type = effect.value("type", std::string());
    if (type == "fill") return true;
    if (type == "stroke") return sceneBorder(p, shape, effect);
    if (type == "dropShadow" || type == "outerGlow") return sceneShadow(p, shape, effect, type == "outerGlow");
    return false;
}

size_t classifyShape(const ooidget::DrawOp& op, const ooidget::ShapeOp& shape, std::span<prim::Primitive> data)
{
    if (op.blend) return 0;
    if (shape.effects.empty() || shape.effects.size() > data.size()) return 0;
    prim::Primitive quad;
    if (!sceneOutline(shape, op.layer, quad)) return 0;
    size_t count = 0;
    for (const auto& effect : shape.effects) {
        auto& primitive = data[count++];
        primitive = quad;
        if (!sceneEffect(primitive, shape, effect)) return 0;
    }
    return count;
}

bool paintSceneShape(Canvas& canvas, const ooidget::DrawOp& op, const ooidget::ShapeOp& shape)
{
    if (!Canvas::sceneSelected()) return false;
    std::array<prim::Primitive, 8> data;
    const size_t count = classifyShape(op, shape, data);
    if (!count) return false;
    if (shape.clipped) canvas.clip(shape.clip);
    const bool drawn = canvas.drawScene(std::span(data).first(count));
    if (shape.clipped) canvas.unclip();
    return drawn;
}
}
#endif

// one op, as its kind is painted
void OoidgetHost::paintOp(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawOp& op)
{
    using namespace ooidget;
#if OOIDGET_UI_GL
    if (activeCoverage && !std::holds_alternative<GroupOp>(op.as)) ++activeCoverage->total;
    const SceneTextCoverage textCoverage(std::holds_alternative<TextOp>(op.as) || std::holds_alternative<RunsOp>(op.as));
#endif
    if (const auto* v = std::get_if<SvgOp>(&op.as)) paintSvgOp(c, n, *v);
    else if (const auto* h = std::get_if<HostOp>(&op.as)) paintHostOp(c, n, op, *h);
    else if (const auto* i = std::get_if<ImageOp>(&op.as)) paintImageOp(c, *i, op.rect);
    else if (const auto* g = std::get_if<GroupOp>(&op.as)) paintNode(c, *g->node);
    else if (const auto* s = std::get_if<ShapeOp>(&op.as)) {
#if OOIDGET_UI_GL
        if (paintSceneShape(c, op, *s)) {
            if (activeCoverage) ++activeCoverage->shapes;
            return;
        }
#endif
        paintShapeOp(c, n.path, *s);
    } else if (const auto* r = std::get_if<RunsOp>(&op.as)) paintRunsOp(c, *r);
    else if (const auto* t = std::get_if<TextOp>(&op.as)) paintTextOp(c, op.layer, *t);
}

// a drawing: its document in its node's box - on the device's pixels when its strokes are hairlines - then its texts
void OoidgetHost::paintSvgOp(Canvas& c, const ooidget::DrawNode& n, const ooidget::SvgOp& v)
{
    if (v.computed || v.doc.find("<text") == std::string::npos) return paintDrawing(c, n.rect, n.zoom, v);
    const TextlessSvg& taken = textsTaken(v.doc);   // (a given fragment's text is in its document)
    ooidget::SvgOp drawn = v;
    drawn.doc = taken.doc;
    drawn.texts = taken.texts;
    paintDrawing(c, n.rect, n.zoom, drawn);
}

// the host's: a painter's layer, a primitive, a slot - its placeholder when no host draws it - or another component
void OoidgetHost::paintHostOp(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawOp& op, const ooidget::HostOp& h)
{
    const json& nv = h.state ? *h.state : state;
    const json& l = op.layer;
    const Rect& at = op.rect;
    if (h.kind == "paint") paintPainterOp(c, n, op, h, nv);
    else if (h.kind == "primitive") {
        if (drawPrimitive) drawPrimitive(c, l, at, nv);
    } else if (h.kind == "slot") {
        if (!drawSlot || !drawSlot(c, h.name, at)) drawSlotPlaceholder(c, l, at, h);
    } else if (drawUse) drawUse(c, h.name, at, l);
}

// a painter's layer: its compiled painter - the host's, when it has any say; else this program's - straight on the target,
// else its source run in QuickJS, its calls replayed. On Skia: the web's pixels, its bitmap shown on the device's own -
// drawn again only when what it reads, or where it lands, changed
void OoidgetHost::paintPainterOp(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawOp& op, const ooidget::HostOp& h, const json& nv)
{
    const json& l = op.layer;
    const Rect& at = op.rect;
    const PainterBox box = painterBox(l, at, h.zoom);
    const std::string& src = h.source;
    const std::string key = "paint|" + std::to_string(hashText(src));
    const NativePainter fn = compiledPainter ? compiledPainter(src) : nativePainter(src);
    auto paint = [&](PaintTarget& t) {
        if (fn) {
            fn(t, box.size, nv, l);
            return;
        }
        const std::string out = runPainterScript(key, paintScript(src), json::array({ box.size, nv, l }).dump(), n.path + "|" + std::to_string(op.layerIndex));
        paintCalls(t, json::parse(out.empty() ? "[]" : out, nullptr, false));
    };
    Rect dev;
    if (!(skiaPainters && skiaAvailable() && box.w > 0 && c.deviceRect(at, dev))) {
        CanvasTarget t(c, asset);
        c.pushView(h.zoom, at.x, at.y);
        paint(t);
        c.popTransform();
        return;
    }
    const std::string slot = n.path + "|" + std::to_string(op.layerIndex);
    uint64_t hash = hashMix(hashJson(l, hashJson(nv)), hashText(src));
    for (const float v : { dev.x, dev.y, dev.w, dev.h }) hash = hashMix(hash, hashFloat(v));
    auto& kept = painted_[slot];
    if (kept.hash != hash || kept.pixels.px.empty()) {
        PaintedPixels pp;
        if (paintSkia(dev, dev.w / box.w, paint, asset, pp)) {
            kept.pixels = std::move(pp);
            kept.hash = hash;
        }
    }
    if (!kept.pixels.px.empty()) c.devicePixels(kept.pixels.x, kept.pixels.y, kept.pixels.w, kept.pixels.h, pictureKey_ + std::wstring(slot.begin(), slot.end()), kept.pixels.px.data());
}

// an asset's picture: an SVG one drawn as a document, its texts by the canvas - faded with it; any other decoded, a
// filmstrip's frame of it
namespace {
// (where a picture of w x h lands in its box, as CSS object-fit places it, centred: stretched to it, inside it whole, or over
// all of it)
Rect fittedPicture(Rect box, float w, float h, const std::string& fit)
{
    if (fit == "fill" || w <= 0 || h <= 0) return box;
    const float k = fit == "cover" ? std::max(box.w / w, box.h / h) : std::min(box.w / w, box.h / h);
    return { box.x + (box.w - w * k) / 2, box.y + (box.h - h * k) / 2, w * k, h * k };
}
// (a picture clipped to its box rounded - rounded: that box's outline, empty when square -, or, covering its box, to the
// box: what is past it not drawn)
struct ClippedTo {
    Canvas& c;
    bool on;
    ClippedTo(Canvas& canvas, Rect box, const std::vector<float>& rounded, bool cover) : c(canvas), on(cover || !rounded.empty())
    {
        if (!rounded.empty()) c.clipPath(rounded);
        else if (cover) c.clip(box);
    }
    ~ClippedTo()
    {
        if (on) c.unclip();
    }
    ClippedTo(const ClippedTo&) = delete;
    ClippedTo& operator=(const ClippedTo&) = delete;
};
}

// an image in its box, fitted as its fit says: a picture (one frame of a filmstrip), or an SVG asset with its text
void OoidgetHost::paintImageOp(Canvas& c, const ooidget::ImageOp& i, Rect box)
{
    const std::vector<unsigned char>* bytes = asset && !i.name.empty() ? asset(i.name) : nullptr;
    if (!bytes || bytes->empty()) return;
    const SvgAsset* a = i.frames <= 1 ? svgAsset(i.name, *bytes) : nullptr;
    const ClippedTo clipped(c, box, i.outline, i.fit == "cover");
    if (!a) {
        const std::wstring key = L"asset|" + wide(i.name);
        float w = 0, h = 0;
        const bool sized = i.fit != "fill" && c.pictureSize(key, *bytes, w, h);
        c.picture(sized ? fittedPicture(box, w, h / std::max(1, i.frames), i.fit) : box, key, *bytes, i.opacity, i.frame, i.frames);
        return;
    }
    const Rect at = fittedPicture(box, a->w, a->h, i.fit);
    c.svg(at, a->key, { reinterpret_cast<const char*>(bytes->data()), bytes->size() }, a->w, a->h, 0, i.opacity);
    const float zx = at.w / a->w, zy = at.h / a->h;
    drawSvgTexts(c, at.x - a->x * zx, at.y - a->y * zy, zx, zy, i.opacity, a->texts);
}

// a shape: clipped to its clip, turned about its box's centre, painted
void OoidgetHost::paintShapeOp(Canvas& c, const std::string& path, const ooidget::ShapeOp& s)
{
    if (s.clipped) c.clip(s.clip);
    if (s.turn != 0) {
        const float turn = s.turnRadians;
        const float cs = std::cos(turn), sn = std::sin(turn), cx = s.box.x + s.box.w / 2, cy = s.box.y + s.box.h / 2;
        c.pushAffine(cs, sn, -sn, cs, cx - cs * cx + sn * cy, cy - sn * cx - cs * cy);
    }
    paintShape(c, path, s);
    if (s.turn != 0) c.popTransform();
    if (s.clipped) c.unclip();
}

// spans on a line: their fills, then each glyph in its run's face
namespace {
// (a runs op draws its glyphs as one picture when it is a paragraph, not a label: this many or more; and no wider or
//  taller than this many units - a reader's widest column at its largest type fits - so that the picture stays one the
//  card keeps whole, 4096 px, up to a scale of 2.5; past that it is drawn in tiles)
constexpr size_t kGroupedGlyphs = 32;
constexpr float kGroupedSide = 1600;

bool groupable(const ooidget::RunsOp& r)
{
    if (r.glyphs.size() < kGroupedGlyphs) return false;
    float left = r.glyphs.front().at.x, top = r.glyphs.front().at.y, right = left, bottom = top;
    for (const auto& g : r.glyphs) {
        left = std::min(left, g.at.x);
        top = std::min(top, g.at.y);
        right = std::max(right, g.at.x + g.at.w);
        bottom = std::max(bottom, g.at.y + g.at.h);
    }
    return right - left <= kGroupedSide && bottom - top <= kGroupedSide;
}

// (a text group begun is dropped if drawing its glyphs throws: later text would be collected, never drawn)
struct TextGroup {
    Canvas& c;
    ~TextGroup() { c.dropTextGroup(); }
};

// what a runs op's glyphs draw, from the first's whole-DIP corner: the same paragraph moved by whole DIPs - a column a
// resize moves - is the same picture, as is the same text elsewhere
uint64_t glyphsVersion(const ooidget::RunsOp& r, float opacity)
{
    const float x0 = std::floor(r.glyphs.front().at.x), y0 = std::floor(r.glyphs.front().at.y);
    // (of a style only its face, what textStyle reads: its box moves with the paragraph, its text and colour are the glyphs')
    uint64_t h = hashFloat(opacity);
    for (const json& style : r.styles)
        for (const char* member : { "font", "fontFile", "weight", "italic", "stretch", "axes" }) h = hashMix(h, style.contains(member) ? hashJson(style[member]) : 0);
    for (const auto& g : r.glyphs) {
        h = hashMix(hashMix(hashMix(h, (uint64_t)g.ch), g.ink), (uint64_t)g.bold << 32 | g.run);
        // (to a 64th of a unit: moved, the same places differ in a float's last bits)
        for (const float v : { g.at.x - x0, g.at.y - y0, g.at.w, g.at.h, g.size }) h = hashMix(h, (uint64_t)std::llround(v * 64));
    }
    return h;
}
}

void OoidgetHost::paintRunsOp(Canvas& c, const ooidget::RunsOp& r)
{
    const Faded faded(c, r.opacity);
    if (r.clip) c.clip(r.clipBox);
    for (const auto& f : r.fills) c.fill(f.r, f.rgb, f.alpha, f.radius);
    const bool grouped = groupable(r);
    const uint64_t version = grouped ? glyphsVersion(r, c.textAlpha) : 0;
    const D2D1_POINT_2F corner = grouped ? D2D1::Point2F(std::floor(r.glyphs.front().at.x), std::floor(r.glyphs.front().at.y)) : D2D1_POINT_2F{};
    if (grouped && c.drawTextGroup(version, corner)) {
        if (r.clip) c.unclip();
        return;
    }
    const TextGroup group{ c };
    if (grouped) c.beginTextGroup(version, corner);
    // (a run's face set once for its glyphs, which come together: set and reset for each glyph was much of a paragraph's)
    constexpr size_t kNone = SIZE_MAX;
    size_t styled = kNone;
    for (const auto& g : r.glyphs) {
        if (g.run != styled) {
            if (styled != kNone) textStyle(c, r.styles[styled], false);
            textStyle(c, r.styles[g.run], true);
            styled = g.run;
        }
        c.text(g.at, std::wstring(1, g.ch), g.size, g.ink, g.bold, false);
    }
    if (styled != kNone) textStyle(c, r.styles[styled], false);
    if (grouped) c.endTextGroup();
    if (r.clip) c.unclip();
}

namespace {
// (the part of a text's box its line - a wrapped text's lines - is laid out in, as its valign puts it: a single line's line
// box, centred in the box by the Canvas, at the top or the bottom of it; a wrapped text's lines, drawn from their top, in the
// middle or at the bottom. The whole box when they fill it)
Rect alignedTextBox(Canvas& c, const ooidget::TextOp& t)
{
    using VAlign = ooidget::TextOp::VAlign;
    if (t.wrap ? t.valign == VAlign::Top : t.valign == VAlign::Middle) return t.box;
    const float h = t.wrap ? c.paragraphHeight(t.text, t.box.w, t.size) : c.lineMetrics(t.size, t.bold).height;
    if (h <= 0 || h >= t.box.h) return t.box;
    const float y = t.valign == VAlign::Top ? t.box.y : t.valign == VAlign::Bottom ? t.box.y + t.box.h - h : t.box.y + (t.box.h - h) / 2;
    return { t.box.x, y, t.box.w, h };
}
}

// a text in its box, in its layer's face, at its opacity: wrapped, or on one line aligned - across, and down as its valign says
void OoidgetHost::paintTextOp(Canvas& c, const json& l, const ooidget::TextOp& t)
{
    using Align = ooidget::TextOp::Align;
    const Faded faded(c, t.opacity);
    textStyle(c, l, true);
    if (t.clip) c.clip(t.box);
    const Rect box = alignedTextBox(c, t);
    if (t.wrap) c.paragraph(box, t.text, t.size, t.ink, true);   // (wrapped in its box, from its lines' top)
    else if (t.align == Align::Center) c.text(box, t.text, t.size, t.ink, t.bold, true);
    else if (t.align == Align::Right) {
        const float tw = c.textWidth(t.text, t.size, t.bold);
        // Ordinary labels keep their beginning and ellipsis inside the box.
        // Explicit text clipping retains the full run, as an editable field needs.
        c.text(!t.clip && tw > box.w ? box : Rect{ box.x + box.w - tw, box.y, tw + 2, box.h }, t.text, t.size, t.ink, t.bold, false);
    } else c.text(t.clip ? Rect{ box.x, box.y, box.w + 400, box.h } : box, t.text, t.size, t.ink, t.bold, false);
    if (t.clip) c.unclip();
    textStyle(c, l, false);
}

#if OOIDGET_UI_GL
namespace {
bool samePlacement(Rect a, Rect b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }

void classifySceneSegment(const ooidget::DrawOps& ops, std::vector<prim::Primitive>& out)
{
    out.clear();
    std::array<prim::Primitive, 8> data;
    for (const auto& op : ops) {
        const auto* shape = std::get_if<ooidget::ShapeOp>(&op.as);
        const size_t count = shape && !shape->clipped && !op.clearText ? classifyShape(op, *shape, data) : 0;
        if (!count || out.size() + count > 64) {
            out.clear();
            return;
        }
        out.insert(out.end(), data.begin(), data.begin() + count);
    }
}

bool sceneFitsPicture(Canvas& canvas, const ooidget::DrawNode& node, std::span<const prim::Primitive> data)
{
    const float margin = node.margin * node.zoom;
    const Rect area = canvas.snapToPixels(node.rect.inset(-margin));
    // The old bitmap is cropped to its area. Keep that path when a primitive
    // reaches beyond it.
    for (const auto& primitive : data) {
        const float reach = 1 + std::max(primitive.outer, 3 * primitive.sigma);
        const Rect box = primitive.box.inset(-reach);
        if (box.x < area.x || box.y < area.y || box.x + box.w > area.x + area.w || box.y + box.h > area.y + area.h) return false;
    }
    return true;
}
}

const OoidgetHost::SceneSegment* OoidgetHost::sceneSegmentFor(const ooidget::DrawNode& node, const ooidget::DrawSegment& segment, bool& hit)
{
    if (sceneSegmentCount_ >= 256 && !sceneSegments_.contains(node.path)) {
        sceneSegments_.clear();
        sceneSegmentCount_ = 0;
    }
    auto& entries = sceneSegments_[node.path];
    auto it = std::ranges::find(entries, segment.first, &SceneSegment::first);
    hit = it != entries.end() && it->hash == segment.hash && samePlacement(it->rect, node.rect);
    if (hit) return &*it;
    if (it == entries.end()) {
        if (entries.size() >= 16 || sceneSegmentCount_ >= 256) return nullptr;
        it = entries.emplace(entries.end());
        ++sceneSegmentCount_;
    }
    it->first = segment.first;
    it->hash = segment.hash;
    it->rect = node.rect;
    classifySceneSegment(*segment.ops, it->data);
    return &*it;
}
#endif

bool OoidgetHost::paintSceneSegment(Canvas& canvas, const ooidget::DrawNode& node, const ooidget::DrawSegment& segment, bool& hit)
{
#if OOIDGET_UI_GL
    if (!Canvas::sceneSelected() || !segment.keep || !segment.ops || segment.ops->empty() || segment.ops->size() > 32 || node.opacity != 1 || node.blend || node.isolated) return false;
    const auto* cached = sceneSegmentFor(node, segment, hit);
    if (!cached || cached->data.empty() || !sceneFitsPicture(canvas, node, cached->data)) return false;
    if (!canvas.drawScene(cached->data)) return false;
    if (activeCoverage) {
        activeCoverage->total += segment.ops->size();
        activeCoverage->shapes += segment.ops->size();
    }
    return true;
#else
    (void)canvas;
    (void)node;
    (void)segment;
    (void)hit;
    return false;
#endif
}

namespace {
// (a segment of paragraphs alone, where each is kept as its own picture - a text group on the graphics card: a picture of
//  the segment too would only be made again each time the paragraph moved or its box changed - a resize, a page turned)
bool paragraphsAlone(const ooidget::DrawOps& ops)
{
    return !ops.empty() && std::all_of(ops.begin(), ops.end(), [](const ooidget::DrawOp& op) {
        const auto* r = std::get_if<ooidget::RunsOp>(&op.as);
        return r && !op.blend && groupable(*r);
    });
}

// (a segment of images alone: never kept - each its bitmap, drawn anew every frame -, so a picture of them would only be
//  made, and made again every frame, to be drawn once)
bool imagesAlone(const ooidget::DrawOps& ops)
{
    return !ops.empty() && std::all_of(ops.begin(), ops.end(), [](const ooidget::DrawOp& op) { return std::holds_alternative<ooidget::ImageOp>(op.as) && !op.blend; });
}
}

void OoidgetHost::paintSegments(Canvas& c, const ooidget::DrawNode& n, const ooidget::DrawSegments& segs)
{
    const float mg = n.margin * n.zoom;
    for (const auto& s : segs) {
        if (s.keep && s.ops->empty()) {   // (its layers all hidden: nothing to draw, or to keep a picture of)
            layersKept += s.count;
            continue;
        }
        if (!s.keep || imagesAlone(*s.ops) || (paragraphsAlone(*s.ops) && c.keepsTextPictures())) {
            paintOps(c, n, *s.ops);
            if (s.countLive) layersLive += s.count;
            continue;
        }
        bool sceneHit = false;
        if (paintSceneSegment(c, n, s, sceneHit)) {
            (sceneHit ? layersKept : layersLive) += s.count;
            continue;
        }
        const Rect area = c.snapToPixels({ n.rect.x - mg, n.rect.y - mg, n.rect.w + 2 * mg, n.rect.h + 2 * mg });
        bool painted = false;
        const bool drew = c.keptAt(pictureKey_ + std::wstring(n.path.begin(), n.path.end()) + L"|run" + std::to_wstring(s.first), s.hash, area, [&] {
            painted = true;
            paintOps(c, n, *s.ops);
        });
        if (!drew && !painted) {
            painted = true;
            paintOps(c, n, *s.ops);
        }
        if (painted) layersLive += s.count;
        else layersKept += s.count;
    }
}

// How long a subtree or a run of kids is the same before it is drawn as one picture: one that changes every few frames
// (a meter's neighbour, a step lit in turn) would be drawn into its picture again and again, dearer than drawn as it is
constexpr int kStillFrames = 12;

bool OoidgetHost::stillKid(const ooidget::DrawNode& n, size_t i) const
{
    if (!flatten || inTree_) return false;
    const auto it = trees_.find(&n.kids[i]);
    return it != trees_.end() && it->second.still;
}

uint64_t OoidgetHost::runSignature(const ooidget::DrawNode& n, size_t i, size_t j, Rect& bounds)
{
    uint64_t sig = hashMix(hashText(n.path), i);
    bounds = trees_[&n.kids[i]].bounds;
    for (size_t k = i; k < j; ++k) {
        const Tree& t = trees_[&n.kids[k]];
        sig = hashMix(sig, t.sig);
        bounds = unionOf(bounds, t.bounds);
    }
    return sig;
}

bool OoidgetHost::paintKeptRun(Canvas& c, const ooidget::DrawNode& n, size_t i, size_t j)
{
    Rect b;
    const uint64_t sig = runSignature(n, i, j, b);
    TreeSeen& seen = treesSeen_[n.path + "|kids" + std::to_string(i)];
    if (seen.sig == sig) ++seen.frames;
    else seen = { sig, 0 };
    if (seen.frames < kStillFrames) return false;
    // (still long enough: their picture)
    OOIDGET_UI_TRACE("host.run");
    bool painted = false;
    inTree_ = true;
    const bool drew = c.keptAt(pictureKey_ + L"kids|" + std::wstring(n.path.begin(), n.path.end()) + L"|" + std::to_wstring(i), sig, c.snapToPixels(b), [&] {
        painted = true;
        for (size_t k = i; k < j; ++k) paintNode(c, n.kids[k]);
    });
    inTree_ = false;
    if (drew) {
        if (painted) ++treesDrawn;
        else ++treesKept;
    }
    return drew;
}

// A node's kids in order: a run of still ones, side by side, one picture (a header's thirty labels and buttons around a
// live meter: one picture and the meter, not thirty); the others each as it is
void OoidgetHost::paintKids(Canvas& c, const ooidget::DrawNode& n)
{
    for (size_t i = 0; i < n.kids.size();) {
        size_t j = i;
        while (j < n.kids.size() && stillKid(n, j)) ++j;
        if (j - i < 2) {
            paintNode(c, n.kids[i]);
            ++i;
            continue;
        }
        if (!paintKeptRun(c, n, i, j))
            for (size_t k = i; k < j; ++k) paintNode(c, n.kids[k]);
        i = j;
    }
}

void OoidgetHost::paintNode(Canvas& c, const ooidget::DrawNode& n)
{
    std::string instanceContext;
    if (ooidget_ui::trace::active()) {
        const std::string host(pictureKey_.begin(), pictureKey_.end());
        instanceContext = "ooidget-instance:" + std::to_string(host.size()) + ":" + host + n.path;
    }
    ooidget_ui::trace::Scope instanceTrace("host.instance", &instanceContext);
    // Cached pictures always contain the complete subtree. Visibility is a submission decision.
    if (occlusion && !inTree_ && occlusionPlan_.hidden.count(&n)) {
        ++occludedNodes;
        return;
    }
    if (flatten && !inTree_ && !n.kids.empty())
        if (const auto it = trees_.find(&n); it != trees_.end() && it->second.still) {
            TreeSeen& seen = treesSeen_[n.path];
            if (seen.sig == it->second.sig) ++seen.frames;
            else seen = { it->second.sig, 0 };
            if (seen.frames >= kStillFrames) {   // (still long enough: its picture)
                OOIDGET_UI_TRACE("host.tree");
                bool painted = false;
                inTree_ = true;
                const bool drew = c.keptAt(pictureKey_ + L"tree|" + std::wstring(n.path.begin(), n.path.end()), seen.sig, c.snapToPixels(it->second.bounds), [&] {
                    painted = true;
                    paintNodeItself(c, n);
                });
                inTree_ = false;
                if (drew) {
                    if (painted) ++treesDrawn;
                    else ++treesKept;
                    return;
                }
            }
        }
    paintNodeItself(c, n);
}

void OoidgetHost::paintNodeItself(Canvas& c, const ooidget::DrawNode& n)
{
    OOIDGET_UI_TRACE("host.paintNode");
    // (an isolated instance with blending in it, or a blended one: a group of its own, laid or blended onto what is under it)
    const float reach = std::max(2.f, n.margin * n.zoom);
    const bool grouped = (n.blend || n.isolated) && c.pushGroup(n.blend, inflate(n.rect, reach));
    const bool faint = n.opacity < 1;
    if (faint) c.pushOpacity(n.opacity);
    // (the instance's layers as much as its children: a scrolled child's text past its box is not drawn)
    if (n.clip) c.clip(n.rect);
    if (!n.keepable) paintSegments(c, n, *n.body);
    else {
        bool painted = false;
        // (its area on whole device pixels: the picture laid down where it was drawn, not resampled half a pixel over)
        const float mg = n.margin * n.zoom;
        const Rect area = c.snapToPixels({ n.rect.x - mg, n.rect.y - mg, n.rect.w + 2 * mg, n.rect.h + 2 * mg });
        // (its picture, under its path: made again in place when it changed - not while it changes every frame, when its
        // layers are drawn by their runs instead)
        const bool drew = n.keep && c.keptAt(pictureKey_ + std::wstring(n.path.begin(), n.path.end()), n.hash, area, [&] {
            painted = true;
            paintSegments(c, n, *n.body);
        });
        if (!drew && !painted) {
            painted = true;
            paintSegments(c, n, *n.body);
        }
        if (painted) {
            ++retainedDrawn;
            redrawn.push_back(n.path);
        } else ++retainedHits;
        paintSegments(c, n, n.text);   // (its text over its picture, live)
    }
    const bool kidsGrouped = n.kidsGroup && c.pushGroup(0, n.rect);   // (clipped children blending: a group of their own, as the page's clipped group is)
    paintKids(c, n);
    if (kidsGrouped) c.popGroup();
    if (n.clip) c.unclip();
    if (faint) c.popOpacity();
    if (grouped) c.popGroup();
}

namespace {
// (a text's widest line, a line feed ending each)
float widestLine(Canvas& c, const std::wstring& w, float size)
{
    float widest = 0;
    for (size_t start = 0; start <= w.size();) {
        const size_t end = std::min(w.find(L'\n', start), w.size());
        widest = std::max(widest, c.textWidth(std::wstring_view(w).substr(start, end - start), size));
        start = end + 1;
    }
    return widest;
}
Rect inBounds(Rect bounds, float x, float y, float width, float height)
{ return { std::clamp(x, bounds.x + 6, bounds.x + bounds.w - width - 6), std::clamp(y, bounds.y + 6, bounds.y + bounds.h - height - 6), width, height }; }
// (right of the part, or - no room there - left of it)
Rect tooltipBeside(Rect bounds, Rect part, float gap, float width, float height)
{
    float x = part.x + part.w + gap + 6;
    if (x + width > bounds.x + bounds.w - 6) x = part.x - gap - width - 6;
    return inBounds(bounds, x, part.y + (part.h - height) / 2, width, height);
}
// (under the part and clear of the pointer's own picture; over both where there is no room under)
Rect tooltipUnder(Rect bounds, Rect part, float pointerY, float width, float height)
{
    constexpr float kCursorBelow = 22, kCursorAbove = 4;
    float y = std::max(part.y + part.h + 6, pointerY + kCursorBelow);
    if (y + height > bounds.y + bounds.h - 6) y = std::min(part.y, pointerY - kCursorAbove) - height - 6;
    return inBounds(bounds, part.x, y, width, height);
}
}

bool OoidgetHost::tooltipLayout(Canvas& c, Rect bounds, std::string& text, Rect& box)
{
    Rect under;
    float beside = -1;
    box = {};
    if (bounds.w <= 28 || bounds.h <= 20 || !tooltip(text, under, &beside)) return false;
    const std::wstring w = wide(text);
    const float width = std::min(bounds.w - 12, std::max(32.f, widestLine(c, w, 11) + 16)), height = std::min(bounds.h - 12, std::max(22.f, c.paragraphHeight(w, width - 16, 11) + 8));
    // (a part larger than a button - a page, a whole panel - is pointed at somewhere in it: the tooltip is by the pointer)
    constexpr float kLargePartW = 160, kLargePartH = 64;
    if (beside < 0 && under.w > kLargePartW * zoom() && under.h > kLargePartH * zoom()) under = { pointerX() - 8, pointerY() - 8, 16, 16 };
    box = beside >= 0 ? tooltipBeside(bounds, under, beside, width, height) : tooltipUnder(bounds, under, pointerY(), width, height);
    return true;
}
void OoidgetHost::drawTooltip(Canvas& c, Rect bounds, uint32_t fill, uint32_t ink)
{
    std::string text;
    Rect box;
    if (!tooltipLayout(c, bounds, text, box)) return;
    c.shadow(box, 4, 2, .3f);
    c.fill(box, fill, 1, 4);
    c.paragraph({ box.x + 8, box.y + 4, box.w - 16, box.h - 8 }, wide(text), 11, ink, true);
}
void OoidgetHost::drawThemedTooltip(Canvas& c, Rect bounds)
{
    std::string text;
    Rect box;
    if (!tooltipLayout(c, bounds, text, box)) return;
    const auto dark = hostEnv.find("dark");
    const ooidget::menu::Look look = ooidget::menu::lookOf(tokens, dark != hostEnv.end() && dark->is_boolean() && dark->get<bool>());
    const auto colour = [](const std::string& s) { return ooidget::render::colourAndAlphaOf(nlohmann::json(s), 0); };
    const auto back = colour(look.background), edge = colour(look.separator), ink = colour(look.text);
    c.shadow(box, 5, 3, .22f);
    c.fill(box, back.rgb, back.alpha, 5);
    c.outline(box, edge.rgb, 1, 5, edge.alpha);
    c.paragraph({ box.x + 8, box.y + 4, box.w - 16, box.h - 8 }, wide(text), 11, ink.rgb, true);
}

}
