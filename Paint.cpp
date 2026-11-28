#include "Paint.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace ooidget_ui {
using json = nlohmann::json;

namespace {
std::unordered_map<std::string, NativePainter>& registry()
{
    static std::unordered_map<std::string, NativePainter> r;
    return r;
}
}
void registerPainter(const std::string& source, NativePainter fn) { registry()[source] = fn; }
NativePainter nativePainter(const std::string& source)
{
    const auto it = registry().find(source);
    return it == registry().end() ? nullptr : it->second;
}

namespace {
uint32_t colourOf(const json& v)
{
    if (v.is_number()) return v.get<uint32_t>() & 0xffffff;
    if (!v.is_string()) return 0;
    std::string h = v.get<std::string>();
    if (!h.empty() && h[0] == '#') h.erase(0, 1);
    if (h.size() == 3) h = { h[0], h[0], h[1], h[1], h[2], h[2] };
    return h.size() == 6 ? (uint32_t)std::strtoul(h.c_str(), nullptr, 16) : 0;
}
float f(const json& a, size_t i, float d = 0) { return i < a.size() && a[i].is_number() ? a[i].get<float>() : d; }
Rect rectOf(const json& a, size_t i)
{
    const json r = i < a.size() ? a[i] : json();
    return r.is_array() && r.size() >= 4 ? Rect{ r[0].get<float>(), r[1].get<float>(), r[2].get<float>(), r[3].get<float>() } : Rect{};
}
std::vector<float> pointsOf(const json& a, size_t i)
{
    std::vector<float> p;
    if (i < a.size() && a[i].is_array())
        for (const auto& v : a[i])
            if (v.is_number()) p.push_back(v.get<float>());
    return p;
}
std::vector<Canvas::Stop> stopsOf(const json& a, size_t i)
{
    std::vector<Canvas::Stop> s;
    if (i < a.size() && a[i].is_array())
        for (const auto& st : a[i])
            if (st.is_array() && st.size() >= 2) s.push_back({ st[0].get<float>(), colourOf(st[1]), st.size() > 2 ? st[2].get<float>() : 1.f });
    return s;
}
std::wstring wide(const std::string& s)
{
    std::wstring w;
    for (size_t i = 0; i < s.size();) {   // (UTF-8 -> UTF-16)
        unsigned c = (unsigned char)s[i];
        int n = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        c &= n ? 0x3f >> n : 0x7f;
        for (int k = 1; k <= n && i + k < s.size(); ++k) c = c << 6 | ((unsigned char)s[i + k] & 0x3f);
        i += n + 1;
        if (c >= 0x10000) {
            c -= 0x10000;
            w += (wchar_t)(0xd800 + (c >> 10));
            w += (wchar_t)(0xdc00 + (c & 0x3ff));
        } else w += (wchar_t)c;
    }
    return w;
}
}

namespace {
// (the call's colour argument at i - or, when it has none, fallback's)
uint32_t colourAt(const json& a, size_t i, const json& fallback = json()) { return colourOf(a.size() > i ? a[i] : fallback); }
bool flagAt(const json& a, size_t i) { return a.size() > i && a[i].is_boolean() && a[i].get<bool>(); }

// A shape call, drawn. False when n is none
bool drawShape(PaintTarget& c, const std::string& n, const json& a)
{
    if (n == "fill") c.fill(rectOf(a, 1), colourAt(a, 2), f(a, 3, 1), f(a, 4));
    else if (n == "outline") c.outline(rectOf(a, 1), colourAt(a, 2), f(a, 3, 1), f(a, 4), f(a, 5, 1));
    else if (n == "line") c.line(f(a, 1), f(a, 2), f(a, 3), f(a, 4), colourAt(a, 5), f(a, 6, 1), f(a, 7, 1));
    else if (n == "polyline") c.polyline(pointsOf(a, 1), colourAt(a, 2), f(a, 3, 1), f(a, 4, 1), flagAt(a, 5));
    else if (n == "polygon") c.polygon(pointsOf(a, 1), colourAt(a, 2), f(a, 3, 1));
    else if (n == "circle") c.circle(f(a, 1), f(a, 2), f(a, 3), colourAt(a, 4), f(a, 5, 1));
    else if (n == "ellipse") c.ellipse(f(a, 1), f(a, 2), f(a, 3), f(a, 4), colourAt(a, 5), f(a, 6, 1));
    else if (n == "ellipseOutline") c.ellipseOutline(f(a, 1), f(a, 2), f(a, 3), f(a, 4), colourAt(a, 5), f(a, 6, 1), f(a, 7, 1));
    else if (n == "arc") c.arc(f(a, 1), f(a, 2), f(a, 3), f(a, 4), f(a, 5), colourAt(a, 6), f(a, 7, 1), f(a, 8, 1), flagAt(a, 9));
    else return false;
    return true;
}

// A gradient, text or image call, drawn. False when n is none (or a text or image without its string)
bool drawContent(PaintTarget& c, const std::string& n, const json& a)
{
    if (n == "linearFill") c.linearFill(rectOf(a, 1), f(a, 2), f(a, 3), f(a, 4), f(a, 5), stopsOf(a, 6), f(a, 7));
    else if (n == "radial") c.radial(f(a, 1), f(a, 2), f(a, 3), f(a, 4), f(a, 5, f(a, 1)), f(a, 6, f(a, 2)), stopsOf(a, 7));
    else if (n == "text" && a.size() > 2 && a[2].is_string()) c.text(rectOf(a, 1), wide(a[2].get<std::string>()), f(a, 3, 12), colourAt(a, 4, json("#ffffff")), flagAt(a, 5), flagAt(a, 6));
    else if (n == "image" && a.size() > 2 && a[2].is_string()) c.image(rectOf(a, 1), a[2].get<std::string>(), (int)f(a, 3), std::max(1, (int)f(a, 4, 1)));
    else return false;
    return true;
}

// what a painter's calls have pushed and not yet popped: a pop with nothing open is dropped, and what is left open
// at the end is closed
struct OpenStacks { int views = 0, opacities = 0, clips = 0; };

// A transform, opacity or clip push or pop (anything else: ignored)
void stackCall(PaintTarget& c, const std::string& n, const json& a, OpenStacks& open)
{
    if (n == "pushView") {
        if (a.size() > 4) c.pushView(f(a, 1, 1), f(a, 2, 1), f(a, 3), f(a, 4));
        else c.pushView(f(a, 1, 1), f(a, 1, 1), f(a, 2), f(a, 3));
        ++open.views;
    } else if (n == "pushAffine") {
        c.pushAffine(f(a, 1, 1), f(a, 2), f(a, 3), f(a, 4, 1), f(a, 5), f(a, 6));
        ++open.views;
    } else if (n == "popTransform") {
        if (open.views > 0) {
            c.popTransform();
            --open.views;
        }
    } else if (n == "pushOpacity") {
        c.pushOpacity(f(a, 1, 1));
        ++open.opacities;
    } else if (n == "popOpacity") {
        if (open.opacities > 0) {
            c.popOpacity();
            --open.opacities;
        }
    } else if (n == "clip") {
        c.clip(rectOf(a, 1));
        ++open.clips;
    } else if (n == "clipRounded") {
        c.clipRounded(rectOf(a, 1), f(a, 2));
        ++open.clips;
    } else if (n == "unclip") {
        if (open.clips > 0) {
            c.unclip();
            --open.clips;
        }
    }
}
}

void paintCalls(PaintTarget& c, const json& calls)
{
    if (!calls.is_array()) return;
    OpenStacks open;
    for (const auto& a : calls) {
        if (!a.is_array() || a.empty() || !a[0].is_string()) continue;
        const std::string& n = a[0].get_ref<const std::string&>();
        if (!drawShape(c, n, a) && !drawContent(c, n, a)) stackCall(c, n, a, open);
    }
    while (open.clips-- > 0) c.unclip();   // (whatever it left open, closed - in the order it opened them, the inner first)
    while (open.opacities-- > 0) c.popOpacity();
    while (open.views-- > 0) c.popTransform();
}
void paintCalls(Canvas& c, const json& calls, const std::function<const std::vector<unsigned char>*(const std::string&)>& asset)
{
    CanvasTarget t(c, asset);
    paintCalls(t, calls);
}
void CanvasTarget::image(Rect r, const std::string& name, int frame, int frames)
{
    if (const auto* b = asset ? asset(name) : nullptr; b && !b->empty()) c.picture(r, L"asset|" + wide(name), *b, 1.f, frame, frames);
}

}
