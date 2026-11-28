#pragma once
// The runtime of compiled painters (tools/paintc.mjs: a painter's JS -> C++): JS's values and operators, as the
// interpreter has them, so a compiled painter draws exactly what its source does - and g's calls straight on the Canvas,
// nothing recorded, nothing parsed. Header only: the generated code includes it, and links ooidget-ui.
#include "Canvas.h"
#include "PaintTarget.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace ooidget_ui::paintrt {
using json = nlohmann::json;

// a JS value: undefined, null, a boolean, a number, a string, an array (its own), or a value of the host's JSON (the
// state, the layer, the box - read in place)
struct V {
    enum T : uint8_t { U, Z, B, N, S, A, J } t = U;
    double n = 0;
    std::shared_ptr<const std::string> s;
    std::shared_ptr<std::vector<V>> a;
    const json* j = nullptr;
    V() = default;
    V(double v) : t(N), n(v) {}
    V(int v) : t(N), n(v) {}
    V(bool v) : t(B), n(v ? 1 : 0) {}
    V(const char* v) : t(S), s(std::make_shared<const std::string>(v)) {}
    V(std::string v) : t(S), s(std::make_shared<const std::string>(std::move(v))) {}
    static V null()
    {
        V v;
        v.t = Z;
        return v;
    }
    static V arr(std::vector<V> xs = {})
    {
        V v;
        v.t = A;
        v.a = std::make_shared<std::vector<V>>(std::move(xs));
        return v;
    }
    static V of(const json& x)
    {   // (a host value: scalars copied, objects and arrays read in place)
        if (x.is_number()) return V(x.get<double>());
        if (x.is_boolean()) return V(x.get<bool>());
        if (x.is_string()) return V(x.get<std::string>());
        if (x.is_null()) return null();
        V v;
        v.t = J;
        v.j = &x;
        return v;
    }
};

inline const V& undef()
{
    static const V u;
    return u;
}

// a finite, non-zero number as its shortest round-trip digits: d = (neg ? -1 : 1) x 0.digits x 10^n
struct NumDigits {
    bool neg;
    std::string digits;
    int n;
};
inline NumDigits numDigits(double d)
{
    char b[64];
    auto r = std::to_chars(b, b + sizeof b, d, std::chars_format::scientific);
    std::string sci(b, r.ptr);
    const size_t e = sci.find('e');
    std::string mant = sci.substr(0, e);
    const int exp = std::stoi(sci.substr(e + 1));
    const bool neg = mant[0] == '-';
    if (neg) mant.erase(0, 1);
    std::string digits;
    for (char ch : mant)
        if (ch != '.') digits += ch;
    return { neg, std::move(digits), exp + 1 };
}
// (the digits laid out as JS does: plain from 1e-6 up to 1e21, an exponent past them)
inline std::string numLayout(const std::string& digits, int n)
{
    const int k = (int)digits.size();
    std::string o;
    if (k <= n && n <= 21) o = digits + std::string((size_t)(n - k), '0');
    else if (0 < n && n <= 21) o = digits.substr(0, (size_t)n) + "." + digits.substr((size_t)n);
    else if (-6 < n && n <= 0) o = "0." + std::string((size_t)-n, '0') + digits;
    else {
        o = digits.substr(0, 1);
        if (k > 1) o += "." + digits.substr(1);
        o += "e";
        o += (n - 1 >= 0 ? "+" : "-");
        o += std::to_string(std::abs(n - 1));
    }
    return o;
}
inline std::string numStr(double d)   // (Number's toString: JS's shortest, its exponent past 1e21 and under 1e-6)
{
    if (std::isnan(d)) return "NaN";
    if (std::isinf(d)) return d > 0 ? "Infinity" : "-Infinity";
    if (d == 0) return "0";
    const NumDigits p = numDigits(d);
    const std::string o = numLayout(p.digits, p.n);
    return p.neg ? "-" + o : o;
}
inline std::string str(const V& v);
inline double num(const V& v)
{
    switch (v.t) {
    case V::N:
    case V::B: return v.n;
    case V::Z: return 0;
    case V::S: {
        const std::string& x = *v.s;
        size_t a = x.find_first_not_of(" \t\n\r");
        if (a == std::string::npos) return 0;
        size_t b = x.find_last_not_of(" \t\n\r");
        const std::string t = x.substr(a, b - a + 1);
        double d = 0;
        auto r = std::from_chars(t.data(), t.data() + t.size(), d);
        return r.ec == std::errc() && r.ptr == t.data() + t.size() ? d : std::numeric_limits<double>::quiet_NaN();
    }
    case V::A: return v.a->empty() ? 0 : v.a->size() == 1 ? num((*v.a)[0]) : std::numeric_limits<double>::quiet_NaN();
    default: return std::numeric_limits<double>::quiet_NaN();
    }
}
// (an array's string: its items joined by commas, undefined and null as nothing)
inline std::string arrayStr(const std::vector<V>& xs)
{
    std::string o;
    for (size_t i = 0; i < xs.size(); ++i) {
        if (i) o += ",";
        const V& x = xs[i];
        if (x.t != V::U && x.t != V::Z) o += str(x);
    }
    return o;
}
// (a host value's: an array's items joined by commas, an object's "[object Object]")
inline std::string jsonStr(const json& j)
{
    if (!j.is_array()) return "[object Object]";
    std::string o;
    for (size_t i = 0; i < j.size(); ++i) {
        if (i) o += ",";
        o += str(V::of(j[i]));
    }
    return o;
}
inline std::string str(const V& v)
{
    switch (v.t) {
    case V::U: return "undefined";
    case V::Z: return "null";
    case V::B: return v.n ? "true" : "false";
    case V::N: return numStr(v.n);
    case V::S: return *v.s;
    case V::A: return arrayStr(*v.a);
    case V::J: return jsonStr(*v.j);
    }
    return "";
}
inline bool truthy(const V& v)
{
    switch (v.t) {
    case V::U:
    case V::Z: return false;
    case V::B: return v.n != 0;
    case V::N: return v.n != 0 && !std::isnan(v.n);
    case V::S: return !v.s->empty();
    default: return true;
    }
}
inline bool isStrLike(const V& v) { return v.t == V::S || v.t == V::A || v.t == V::J; }   // (+ concatenates: a string, or an object (its string))
inline V add(const V& a, const V& b)
{
    if (isStrLike(a) || isStrLike(b)) return V(str(a) + str(b));
    return V(num(a) + num(b));
}
inline double mod(double a, double b) { return std::fmod(a, b); }
inline bool strictEq(const V& a, const V& b)
{
    if (a.t != b.t) {
        if ((a.t == V::N || a.t == V::B) && false) return false;
        return false;
    }
    switch (a.t) {
    case V::U:
    case V::Z: return true;
    case V::B:
    case V::N: return a.n == b.n;
    case V::S: return *a.s == *b.s;
    case V::A: return a.a == b.a;
    case V::J: return a.j == b.j;
    }
    return false;
}
inline bool looseEq(const V& a, const V& b)
{
    if (a.t == b.t) return strictEq(a, b);
    const bool an = a.t == V::U || a.t == V::Z, bn = b.t == V::U || b.t == V::Z;
    if (an || bn) return an && bn;
    if (a.t == V::A || a.t == V::J || b.t == V::A || b.t == V::J) return str(a) == str(b);
    return num(a) == num(b);
}
inline bool less(const V& a, const V& b)
{
    if (a.t == V::S && b.t == V::S) return *a.s < *b.s;
    return num(a) < num(b);
}
inline bool lessEq(const V& a, const V& b)
{
    if (a.t == V::S && b.t == V::S) return *a.s <= *b.s;
    const double x = num(a), y = num(b);
    return x <= y;
}

// reading: a.b, a[i]
inline V get(const V& o, const std::string& k)
{
    if (o.t == V::J) {
        if (o.j->is_object()) {
            const auto it = o.j->find(k);
            return it == o.j->end() ? V() : V::of(*it);
        }
        if (o.j->is_array() && k == "length") return V((double)o.j->size());
        return V();
    }
    if (o.t == V::A && k == "length") return V((double)o.a->size());
    if (o.t == V::S && k == "length") return V((double)o.s->size());
    return V();
}
inline V at(const V& o, const V& i)
{
    if (i.t == V::S) return get(o, *i.s);
    const double d = num(i);
    if (!(d >= 0) || d != std::floor(d)) return V();
    const size_t k = (size_t)d;
    if (o.t == V::A) return k < o.a->size() ? (*o.a)[k] : V();
    if (o.t == V::J && o.j->is_array()) return k < o.j->size() ? V::of((*o.j)[k]) : V();
    if (o.t == V::S) return k < o.s->size() ? V(std::string(1, (*o.s)[k])) : V();
    return V();
}
inline void setAt(V& o, const V& i, const V& v)   // (an array's element set: only arrays the painter made)
{
    if (o.t != V::A) return;
    const double d = num(i);
    if (!(d >= 0) || d != std::floor(d)) return;
    const size_t k = (size_t)d;
    if (k >= o.a->size()) o.a->resize(k + 1);
    (*o.a)[k] = v;
}
inline size_t len(const V& o) { return o.t == V::A ? o.a->size() : o.t == V::S ? o.s->size() : o.t == V::J && o.j->is_array() ? o.j->size() : 0; }
inline V spread(const V& o)   // ([...x]: an array of its items - a string's characters)
{
    std::vector<V> xs;
    const size_t n = len(o);
    xs.reserve(n);
    for (size_t i = 0; i < n; ++i) xs.push_back(at(o, V((double)i)));
    return V::arr(std::move(xs));
}
// methods on strings and arrays the subset knows
inline const V& argAt(const std::vector<V>& a, size_t i) { return i < a.size() ? a[i] : undef(); }
// (a string's toUpperCase or toLowerCase: ASCII only)
inline V strCase(const std::string& x, bool upper)
{
    std::string r = x;
    for (auto& ch : r) ch = (char)(upper ? std::toupper((unsigned char)ch) : std::tolower((unsigned char)ch));
    return V(r);
}
// (a string's slice position: v, or d when undefined - NaN as 0, a negative one from the end, clamped to n)
inline double strPos(const V& v, double d, double n)
{
    if (v.t == V::U) return d;
    double p = num(v);
    if (std::isnan(p)) p = 0;
    p = std::trunc(p);
    return p < 0 ? std::max(0.0, n + p) : std::min(p, n);
}
inline V strSlice(const std::string& x, const std::vector<V>& a)
{
    const double n = (double)x.size();
    const double b = strPos(argAt(a, 0), 0, n), e = strPos(argAt(a, 1), n, n);
    return V(b < e ? x.substr((size_t)b, (size_t)(e - b)) : std::string());
}
inline V strCharAt(const std::string& x, const std::vector<V>& a)
{
    const double n = (double)x.size();
    const double i = num(argAt(a, 0));
    return V(i >= 0 && i < n ? std::string(1, x[(size_t)i]) : std::string());
}
inline V strCharCodeAt(const std::string& x, const std::vector<V>& a)
{
    const double n = (double)x.size();
    const double i = argAt(a, 0).t == V::U ? 0 : num(argAt(a, 0));
    return V(i >= 0 && i < n ? (double)(unsigned char)x[(size_t)i] : std::numeric_limits<double>::quiet_NaN());
}
// (padStart and padEnd: o, the string itself, when already as wide or with nothing to pad with)
inline V strPad(const V& o, const std::string& m, const std::vector<V>& a)
{
    const std::string& x = *o.s;
    const size_t w = (size_t)std::max(0.0, num(argAt(a, 0)));
    const std::string f = argAt(a, 1).t == V::U ? " " : str(argAt(a, 1));
    if (x.size() >= w || f.empty()) return o;
    std::string p;
    while (p.size() < w - x.size()) p += f;
    p.resize(w - x.size());
    return V(m == "padStart" ? p + x : x + p);
}
inline V strTrim(const std::string& x)
{
    const size_t b = x.find_first_not_of(" \t\n\r");
    if (b == std::string::npos) return V(std::string());
    return V(x.substr(b, x.find_last_not_of(" \t\n\r") - b + 1));
}
inline V strCall(const V& o, const std::string& m, const std::vector<V>& a)
{
    const std::string& x = *o.s;
    if (m == "toUpperCase") return strCase(x, true);
    if (m == "toLowerCase") return strCase(x, false);
    if (m == "slice") return strSlice(x, a);
    if (m == "charAt") return strCharAt(x, a);
    if (m == "charCodeAt") return strCharCodeAt(x, a);
    if (m == "padStart" || m == "padEnd") return strPad(o, m, a);
    if (m == "indexOf") {
        const auto k = x.find(str(argAt(a, 0)));
        return V(k == std::string::npos ? -1.0 : (double)k);
    }
    if (m == "includes") return V(x.find(str(argAt(a, 0))) != std::string::npos);
    if (m == "trim") return strTrim(x);
    if (m == "toString") return o;
    return V();
}
inline V numToFixed(double x, const std::vector<V>& a)
{
    const int d = (int)std::clamp(num(argAt(a, 0)), 0.0, 100.0);
    char b[400];
    std::snprintf(b, sizeof b, "%.*f", d, x);
    return V(std::string(b));
}
inline V arrJoin(const V& o, const std::vector<V>& a)
{
    const std::string sep = argAt(a, 0).t == V::U ? "," : str(argAt(a, 0));
    std::string r;
    const size_t n = len(o);
    for (size_t i = 0; i < n; ++i) {
        if (i) r += sep;
        const V x = at(o, V((double)i));
        if (x.t != V::U && x.t != V::Z) r += str(x);
    }
    return V(r);
}
// (the first index whose item is strictly x, or -1)
inline double arrIndexOf(const V& o, const V& x)
{
    const size_t n = len(o);
    for (size_t i = 0; i < n; ++i)
        if (strictEq(at(o, V((double)i)), x)) return (double)i;
    return -1.0;
}
inline V arrSlice(const V& o, const std::vector<V>& a)
{
    const double n = (double)len(o);
    auto pos = [&](const V& v, double d) {
        if (v.t == V::U) return d;
        double p = std::trunc(num(v));
        return p < 0 ? std::max(0.0, n + p) : std::min(p, n);
    };
    std::vector<V> r;
    for (double i = pos(argAt(a, 0), 0); i < pos(argAt(a, 1), n); ++i) r.push_back(at(o, V(i)));
    return V::arr(std::move(r));
}
// (on the painter's own arrays or a host's; push only on its own)
inline V arrCall(const V& o, const std::string& m, const std::vector<V>& a)
{
    if (m == "join") return arrJoin(o, a);
    if (m == "push" && o.t == V::A) {
        for (const auto& x : a) o.a->push_back(x);
        return V((double)o.a->size());
    }
    if (m == "includes") return V(arrIndexOf(o, argAt(a, 0)) >= 0);
    if (m == "indexOf") return V(arrIndexOf(o, argAt(a, 0)));
    if (m == "slice") return arrSlice(o, a);
    return V();
}
inline V call(const V& o, const std::string& m, const std::vector<V>& a)
{
    if (o.t == V::S) return strCall(o, m, a);
    if (o.t == V::N && m == "toFixed") return numToFixed(o.n, a);
    if (o.t == V::A || (o.t == V::J && o.j->is_array())) return arrCall(o, m, a);
    return V();
}
// Math, as JS rounds: half up
inline double jsRound(double x) { return std::floor(x + 0.5); }
inline double jsMin(std::initializer_list<double> xs)
{
    double r = std::numeric_limits<double>::infinity();
    for (double x : xs) {
        if (std::isnan(x)) return x;
        r = std::min(r, x);
    }
    return r;
}
inline double jsMax(std::initializer_list<double> xs)
{
    double r = -std::numeric_limits<double>::infinity();
    for (double x : xs) {
        if (std::isnan(x)) return x;
        r = std::max(r, x);
    }
    return r;
}
inline double sign(double x) { return std::isnan(x) ? x : x > 0 ? 1 : x < 0 ? -1 : x; }

// g: the target's calls (PaintTarget.h - the Canvas or Skia), from JS values
struct G {
    PaintTarget& t;
    int views = 0, opacities = 0, clips = 0;
    static uint32_t colour(const V& v)
    {
        if (v.t == V::N) return (uint32_t)(int64_t)v.n & 0xffffff;
        if (v.t != V::S) return 0;
        std::string h = *v.s;
        if (!h.empty() && h[0] == '#') h.erase(0, 1);
        if (h.size() == 3) h = { h[0], h[0], h[1], h[1], h[2], h[2] };
        return h.size() == 6 ? (uint32_t)std::strtoul(h.c_str(), nullptr, 16) : 0;
    }
    static float f(const V& v, float d = 0)
    {
        if (v.t == V::U) return d;
        const double x = num(v);
        return (float)x;
    }
    static Rect rect(const V& v) { return len(v) >= 4 ? Rect{ f(at(v, V(0))), f(at(v, V(1))), f(at(v, V(2))), f(at(v, V(3))) } : Rect{}; }
    static std::vector<float> points(const V& v)
    {
        std::vector<float> p;
        const size_t n = len(v);
        p.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            const V x = at(v, V((double)i));
            if (x.t == V::N) p.push_back((float)x.n);
        }
        return p;
    }
    static std::vector<Canvas::Stop> stops(const V& v)
    {
        std::vector<Canvas::Stop> s;
        const size_t n = len(v);
        for (size_t i = 0; i < n; ++i) {
            const V st = at(v, V((double)i));
            if (len(st) >= 2) s.push_back({ f(at(st, V(0))), colour(at(st, V(1))), len(st) > 2 ? f(at(st, V(2))) : 1.f });
        }
        return s;
    }
    static std::wstring wide(const std::string& s)
    {
        std::wstring w;
        for (size_t i = 0; i < s.size();) {
            unsigned ch = (unsigned char)s[i];
            int n = ch < 0x80 ? 0 : ch < 0xe0 ? 1 : ch < 0xf0 ? 2 : 3;
            ch &= n ? 0x3f >> n : 0x7f;
            for (int k = 1; k <= n && i + k < s.size(); ++k) ch = ch << 6 | ((unsigned char)s[i + k] & 0x3f);
            i += n + 1;
            if (ch >= 0x10000) {
                ch -= 0x10000;
                w += (wchar_t)(0xd800 + (ch >> 10));
                w += (wchar_t)(0xdc00 + (ch & 0x3ff));
            } else w += (wchar_t)ch;
        }
        return w;
    }
    // (each as Paint.cpp replays a recorded call - the same defaults)
    void fill(const V& r, const V& col, const V& a = V(), const V& rad = V()) { t.fill(rect(r), colour(col), f(a, 1), f(rad)); }
    void outline(const V& r, const V& col, const V& th = V(), const V& rad = V(), const V& a = V()) { t.outline(rect(r), colour(col), f(th, 1), f(rad), f(a, 1)); }
    void line(const V& x1, const V& y1, const V& x2, const V& y2, const V& col, const V& th = V(), const V& a = V()) { t.line(f(x1), f(y1), f(x2), f(y2), colour(col), f(th, 1), f(a, 1)); }
    void polyline(const V& p, const V& col, const V& th = V(), const V& a = V(), const V& round = V()) { t.polyline(points(p), colour(col), f(th, 1), f(a, 1), round.t == V::B && round.n); }
    void polygon(const V& p, const V& col, const V& a = V()) { t.polygon(points(p), colour(col), f(a, 1)); }
    void circle(const V& x, const V& y, const V& r, const V& col, const V& a = V()) { t.circle(f(x), f(y), f(r), colour(col), f(a, 1)); }
    void ellipse(const V& x, const V& y, const V& rx, const V& ry, const V& col, const V& a = V()) { t.ellipse(f(x), f(y), f(rx), f(ry), colour(col), f(a, 1)); }
    void ellipseOutline(const V& x, const V& y, const V& rx, const V& ry, const V& col, const V& th = V(), const V& a = V())
    { t.ellipseOutline(f(x), f(y), f(rx), f(ry), colour(col), f(th, 1), f(a, 1)); }
    void arc(const V& x, const V& y, const V& r, const V& from, const V& to, const V& col, const V& th = V(), const V& a = V(), const V& round = V())
    { t.arc(f(x), f(y), f(r), f(from), f(to), colour(col), f(th, 1), f(a, 1), round.t == V::B && round.n); }
    void linearFill(const V& r, const V& x0, const V& y0, const V& x1, const V& y1, const V& st, const V& rad = V()) { t.linearFill(rect(r), f(x0), f(y0), f(x1), f(y1), stops(st), f(rad)); }
    void radial(const V& cx, const V& cy, const V& rx, const V& ry, const V& fx, const V& fy, const V& st) { t.radial(f(cx), f(cy), f(rx), f(ry), f(fx, f(cx)), f(fy, f(cy)), stops(st)); }
    void text(const V& r, const V& s, const V& size = V(), const V& col = V(), const V& bold = V(), const V& centred = V())
    {
        if (s.t != V::S) return;
        t.text(rect(r), wide(*s.s), f(size, 12), col.t == V::U ? 0xffffff : colour(col), bold.t == V::B && bold.n, centred.t == V::B && centred.n);
    }
    void image(const V& r, const V& name, const V& frame = V(), const V& frames = V())
    {
        if (name.t == V::S) t.image(rect(r), *name.s, (int)f(frame), std::max(1, (int)f(frames, 1)));
    }
    void pushView(const V& z, const V& a, const V& b, const V& d = V())
    {
        if (d.t != V::U) t.pushView(f(z, 1), f(a, 1), f(b), f(d));
        else t.pushView(f(z, 1), f(z, 1), f(a), f(b));
        ++views;
    }
    void pushAffine(const V& m11, const V& m12, const V& m21, const V& m22, const V& dx, const V& dy)
    {
        t.pushAffine(f(m11, 1), f(m12), f(m21), f(m22, 1), f(dx), f(dy));
        ++views;
    }
    void popTransform()
    {
        if (views > 0) {
            t.popTransform();
            --views;
        }
    }
    void pushOpacity(const V& a)
    {
        t.pushOpacity(f(a, 1));
        ++opacities;
    }
    void popOpacity()
    {
        if (opacities > 0) {
            t.popOpacity();
            --opacities;
        }
    }
    void clip(const V& r)
    {
        t.clip(rect(r));
        ++clips;
    }
    void clipRounded(const V& r, const V& rad = V())
    {
        t.clipRounded(rect(r), f(rad));
        ++clips;
    }
    void unclip()
    {
        if (clips > 0) {
            t.unclip();
            --clips;
        }
    }
    void close()
    {
        while (clips-- > 0) t.unclip();
        while (opacities-- > 0) t.popOpacity();
        while (views-- > 0) t.popTransform();
        clips = opacities = views = 0;
    }
};

}
