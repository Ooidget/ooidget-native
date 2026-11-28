#include "Fields.h"
#include "FieldCode.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace ooidget::fields {

// (Perlin's permutation, as published with "Improving Noise" (2002) and its reference implementation)
static constexpr int kP[256] = { 151, 160, 137, 91,  90,  15,  131, 13,  201, 95,  96,  53,  194, 233, 7,   225, 140, 36,  103, 30,  69,  142, 8,   99,  37,  240, 21,  10,  23,  190, 6,   148,
                                 247, 120, 234, 75,  0,   26,  197, 62,  94,  252, 219, 203, 117, 35,  11,  32,  57,  177, 33,  88,  237, 149, 56,  87,  174, 20,  125, 136, 171, 168, 68,  175,
                                 74,  165, 71,  134, 139, 48,  27,  166, 77,  146, 158, 231, 83,  111, 229, 122, 60,  211, 133, 230, 220, 105, 92,  41,  55,  46,  245, 40,  244, 102, 143, 54,
                                 65,  25,  63,  161, 1,   216, 80,  73,  209, 76,  132, 187, 208, 89,  18,  169, 200, 196, 135, 130, 116, 188, 159, 86,  164, 100, 109, 198, 173, 186, 3,   64,
                                 52,  217, 226, 250, 124, 123, 5,   202, 38,  147, 118, 126, 255, 82,  85,  212, 207, 206, 59,  227, 47,  16,  58,  17,  182, 189, 28,  42,  223, 183, 170, 213,
                                 119, 248, 152, 2,   44,  154, 163, 70,  221, 153, 101, 155, 167, 43,  172, 9,   129, 22,  39,  253, 19,  98,  108, 110, 79,  113, 224, 232, 178, 185, 112, 104,
                                 218, 246, 97,  228, 251, 34,  242, 193, 238, 210, 144, 12,  191, 179, 162, 241, 81,  51,  145, 235, 249, 14,  239, 107, 49,  192, 214, 31,  181, 199, 106, 157,
                                 184, 84,  204, 176, 115, 121, 50,  45,  127, 4,   150, 254, 138, 236, 205, 93,  222, 114, 67,  29,  24,  72,  243, 141, 128, 195, 78,  66,  215, 61,  156, 180 };
const std::array<int, 512> kPermutation = [] {
    std::array<int, 512> p{};
    for (int i = 0; i < 512; ++i) p[i] = kP[i & 255];
    return p;
}();

namespace {
const auto& P = kPermutation;
double fade(double t) { return t * t * t * (t * (t * 6 - 15) + 10); }
double lerp(double t, double a, double b) { return a + t * (b - a); }
double grad(int hash, double x, double y, double z)   // (the paper's: the low four bits of the hash, one of 12 directions)
{
    const int h = hash & 15;
    const double u = h < 8 ? x : y, v = h < 4 ? y : h == 12 || h == 14 ? x : z;
    return ((h & 1) == 0 ? u : -u) + ((h & 2) == 0 ? v : -v);
}
}

double noise(double x, double y, double z)
{
    const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    const int X = (int)fx & 255, Y = (int)fy & 255, Z = (int)fz & 255;
    x -= fx;
    y -= fy;
    z -= fz;
    const double u = fade(x), v = fade(y), w = fade(z);
    const int A = P[X] + Y, AA = P[A] + Z, AB = P[A + 1] + Z, B = P[X + 1] + Y, BA = P[B] + Z, BB = P[B + 1] + Z;
    return lerp(w, lerp(v, lerp(u, grad(P[AA], x, y, z), grad(P[BA], x - 1, y, z)), lerp(u, grad(P[AB], x, y - 1, z), grad(P[BB], x - 1, y - 1, z))),
                lerp(v, lerp(u, grad(P[AA + 1], x, y, z - 1), grad(P[BA + 1], x - 1, y, z - 1)), lerp(u, grad(P[AB + 1], x, y - 1, z - 1), grad(P[BB + 1], x - 1, y - 1, z - 1))));
}

double fbm(double x, double y, double z, int octaves, double lacunarity, double gain)
{
    double s = 0, a = 1, f = 1;
    for (int o = 0; o < std::clamp(octaves, 1, 16); ++o) {
        s += a * noise(x * f, y * f, z * f);
        a *= gain;
        f *= lacunarity;
    }
    return s;
}
double turbulence(double x, double y, double z, int octaves, double lacunarity, double gain)
{
    double s = 0, a = 1, f = 1;
    for (int o = 0; o < std::clamp(octaves, 1, 16); ++o) {
        s += a * std::abs(noise(x * f, y * f, z * f));
        a *= gain;
        f *= lacunarity;
    }
    return s;
}
double cellular(double x, double y, double z, Cell r)
{
    const double fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
    double d1 = 1e30, d2 = 1e30;
    for (int k = -1; k <= 1; ++k)
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
                const double cx = fx + i, cy = fy + j, cz = fz + k;
                const int X = (int)cx & 255, Y = (int)cy & 255, Z = (int)cz & 255, h = P[P[P[X] + Y] + Z];
                const double px = cx + P[h] / 256.0, py = cy + P[h + 1] / 256.0, pz = cz + P[h + 2] / 256.0;
                const double d = std::sqrt((px - x) * (px - x) + (py - y) * (py - y) + (pz - z) * (pz - z));
                if (d < d1) {
                    d2 = d1;
                    d1 = d;
                } else if (d < d2) d2 = d;
            }
    return r == Cell::F1 ? d1 : r == Cell::F2 ? d2 : d2 - d1;
}

// ---- colours
namespace {
// (a CSS colour's text: without its spaces, in lower case - a name as its hex)
std::string normalCss(const std::string& css0)
{
    std::string css;
    for (char ch : css0)
        if (!std::isspace((unsigned char)ch)) css += (char)std::tolower((unsigned char)ch);
    static const std::map<std::string, std::string> names = { { "black", "#000" },    { "white", "#fff" }, { "transparent", "#0000" }, { "red", "#f00" },
                                                              { "green", "#008000" }, { "blue", "#00f" },  { "gray", "#808080" },      { "grey", "#808080" } };
    if (auto n = names.find(css); n != names.end()) css = n->second;
    return css;
}
// (#rgb, #rgba, #rrggbb, #rrggbbaa: its channels into c, 0..1 - false when it is none of them)
bool hexColour(const std::string& css, std::array<double, 4>& c)
{
    std::string h = css.substr(1);
    if (h.size() == 3 || h.size() == 4) {
        std::string e;
        for (char ch : h) {
            e += ch;
            e += ch;
        }
        h = e;
    }
    if (h.size() != 6 && h.size() != 8) return false;
    for (char ch : h)
        if (!std::isxdigit((unsigned char)ch)) return false;
    auto byte = [&](int i) { return std::stoi(h.substr(i, 2), nullptr, 16) / 255.0; };
    c[0] = byte(0);
    c[1] = byte(2);
    c[2] = byte(4);
    if (h.size() == 8) c[3] = byte(6);
    return true;
}
// (rgb(...), rgba(...): its numbers or percentages into c, 0..1 - false when it has fewer than three)
bool rgbColour(const std::string& css, std::array<double, 4>& c)
{
    const size_t o = css.find('('), e = css.find(')');
    if (o == std::string::npos || e == std::string::npos) return false;
    std::vector<double> v;
    std::string cur, inner = css.substr(o + 1, e - o - 1);
    for (char ch : inner + ",") {
        if (ch == ',' || ch == '/') {
            if (!cur.empty()) v.push_back(cur.back() == '%' ? std::stod(cur) / 100 * 255 : std::stod(cur));
            cur.clear();
        } else cur += ch;
    }
    if (v.size() < 3) return false;
    c[0] = v[0] / 255;
    c[1] = v[1] / 255;
    c[2] = v[2] / 255;
    if (v.size() > 3) c[3] = v[3] > 1 ? v[3] / 255 : v[3];
    return true;
}
}

bool parseColour(const std::string& css0, std::array<double, 4>& out)
{
    const std::string css = normalCss(css0);
    auto lin = [](double c) { return c <= .04045 ? c / 12.92 : std::pow((c + .055) / 1.055, 2.4); };   // (sRGB's transfer, undone)
    std::array<double, 4> c{ 0, 0, 0, 1 };   // (r, g, b, a: as written)
    if (css.size() > 1 && css[0] == '#') {
        if (!hexColour(css, c)) return false;
    } else if (css.rfind("rgb", 0) == 0) {
        if (!rgbColour(css, c)) return false;
    } else return false;
    out = { lin(c[0]), lin(c[1]), lin(c[2]), c[3] };
    return true;
}

// ---- the built-in types
namespace {
using J = nlohmann::json;
struct Fn : Field {   // (a field given as a function)
    std::function<Value(const Point&)> f;
    explicit Fn(std::function<Value(const Point&)> g) : f(std::move(g)) {}
    Value at(const Point& p) const override { return f(p); }
};
FieldPtr fn(std::function<Value(const Point&)> f) { return std::make_shared<Fn>(std::move(f)); }
FieldPtr operand(const J& d, const char* k, const Registry& r, double fallback = 0)
{
    if (!d.contains(k)) return fn([fallback](const Point&) { return Value::number(fallback); });
    return r.make(d[k]);
}
double num(const J& d, const char* k, double dflt) { return d.contains(k) && d[k].is_number() ? d[k].get<double>() : dflt; }
Value zip(const Value& a, const Value& b, double (*op)(double, double))
{
    Value v;
    v.colour = a.colour || b.colour;
    const auto x = a.colour ? a.c : a.rgba(), y = b.colour ? b.c : b.rgba();
    if (!v.colour) return Value::number(op(a.n(), b.n()));
    const auto xa = a.colour ? a.c : std::array<double, 4>{ a.n(), a.n(), a.n(), a.n() }, yb = b.colour ? b.c : std::array<double, 4>{ b.n(), b.n(), b.n(), b.n() };
    for (int q = 0; q < 4; ++q) v.c[q] = op(xa[q], yb[q]);
    (void)x;
    (void)y;
    return v;
}
Value each(const Value& a, double (*op)(double))
{
    Value v = a;
    for (double& c : v.c) c = op(c);
    if (a.colour) v.c[3] = a.c[3];
    return v;
}

// (noise, fbm, turbulence, cellular)
void addNoises(Registry& R)
{
    R.add("noise", [](const J&, const Registry&) { return fn([](const Point& p) { return Value::number(noise(p[0], p[1], p[2])); }); });
    for (const char* name : { "fbm", "turbulence" }) {
        const bool t = std::string(name) == "turbulence";
        R.add(name, [=](const J& d, const Registry&) {
            const int o = (int)num(d, "octaves", 5);
            const double l = num(d, "lacunarity", 2), g = num(d, "gain", .5);
            return fn([=](const Point& p) { return Value::number(t ? turbulence(p[0], p[1], p[2], o, l, g) : fbm(p[0], p[1], p[2], o, l, g)); });
        });
    }
    R.add("cellular", [](const J& d, const Registry&) {
        const std::string r = d.value("return", "f1");
        const Cell c = r == "f2" ? Cell::F2 : r == "f2-f1" ? Cell::F2MinusF1 : Cell::F1;
        if (r != "f1" && r != "f2" && r != "f2-f1") FIELDS_THROW(std::runtime_error("cellular: return is f1, f2 or f2-f1, not " + r));
        return fn([c](const Point& p) { return Value::number(cellular(p[0], p[1], p[2], c)); });
    });
}
// (the operations: of two values, a and b; of one, a)
void addOperations(Registry& R)
{
    static const std::map<std::string, double (*)(double, double)> binary = {
        { "add", [](double a, double b) { return a + b; } },         { "sub", [](double a, double b) { return a - b; } },          { "mul", [](double a, double b) { return a * b; } },
        { "div", [](double a, double b) { return a / b; } },         { "min", [](double a, double b) { return std::min(a, b); } }, { "max", [](double a, double b) { return std::max(a, b); } },
        { "pow", [](double a, double b) { return std::pow(a, b); } }
    };
    for (const auto& [name, op] : binary) {
        auto o = op;
        R.add(name, [o](const J& d, const Registry& r) {
            auto a = operand(d, "a", r), b = operand(d, "b", r);
            return fn([=](const Point& p) { return zip(a->at(p), b->at(p), o); });
        });
    }
    static const std::map<std::string, double (*)(double)> unary = { { "abs", [](double a) { return std::abs(a); } },     { "sin", [](double a) { return std::sin(a); } },
                                                                     { "cos", [](double a) { return std::cos(a); } },     { "sqrt", [](double a) { return std::sqrt(a); } },
                                                                     { "floor", [](double a) { return std::floor(a); } }, { "fract", [](double a) { return a - std::floor(a); } } };
    for (const auto& [name, op] : unary) {
        auto o = op;
        R.add(name, [o](const J& d, const Registry& r) {
            auto a = operand(d, "a", r);
            return fn([=](const Point& p) { return each(a->at(p), o); });
        });
    }
}
// (mix, clamp, smoothstep)
void addBlends(Registry& R)
{
    R.add("mix", [](const J& d, const Registry& r) {
        auto a = operand(d, "a", r), b = operand(d, "b", r), t = operand(d, "t", r);
        return fn([=](const Point& p) {
            const Value x = a->at(p), y = b->at(p);
            const double k = t->at(p).n();
            Value v;
            v.colour = x.colour || y.colour;
            const auto xa = v.colour ? x.rgba() : x.c, yb = v.colour ? y.rgba() : y.c;
            for (int q = 0; q < 4; ++q) v.c[q] = xa[q] + (yb[q] - xa[q]) * k;
            return v;
        });
    });
    R.add("clamp", [](const J& d, const Registry& r) {
        auto a = operand(d, "a", r), lo = operand(d, "lo", r, 0), hi = operand(d, "hi", r, 1);
        return fn([=](const Point& p) {
            Value v = a->at(p);
            const double l = lo->at(p).n(), h = hi->at(p).n();
            for (double& c : v.c) c = std::clamp(c, l, h);
            return v;
        });
    });
    R.add("smoothstep", [](const J& d, const Registry& r) {
        auto a = operand(d, "a", r), lo = operand(d, "lo", r, 0), hi = operand(d, "hi", r, 1);
        return fn([=](const Point& p) {
            const double l = lo->at(p).n(), h = hi->at(p).n();
            Value v = a->at(p);
            for (double& c : v.c) {
                const double t = std::clamp((c - l) / (h - l), 0.0, 1.0);
                c = t * t * (3 - 2 * t);
            }
            return v;
        });
    });
}
FieldPtr warp(const J& d, const Registry& r)
{
    auto of = operand(d, "of", r), by = operand(d, "by", r);
    const double amount = num(d, "amount", 1);
    return fn([=](const Point& p) {
        const double dx = by->at(p).n(), dy = by->at({ p[0] + 5.2, p[1] + 1.3, p[2] }).n(), dz = by->at({ p[0] + 1.7, p[1] + 9.2, p[2] }).n();
        return of->at({ p[0] + amount * dx, p[1] + amount * dy, p[2] + amount * dz });
    });
}
using Stops = std::vector<std::pair<double, std::array<double, 4>>>;   // (a ramp's: its positions, rising, and their colours)
// (a ramp's colour at t: its first's or its last's beyond them, between two stops their mix)
Value rampAt(const Stops& stops, double t)
{
    Value v;
    v.colour = true;
    if (t <= stops.front().first) {
        v.c = stops.front().second;
        return v;
    }
    if (t >= stops.back().first) {
        v.c = stops.back().second;
        return v;
    }
    for (size_t k = 1; k < stops.size(); ++k)
        if (t <= stops[k].first) {
            const double u = (t - stops[k - 1].first) / std::max(1e-12, stops[k].first - stops[k - 1].first);
            for (int q = 0; q < 4; ++q) v.c[q] = stops[k - 1].second[q] + (stops[k].second[q] - stops[k - 1].second[q]) * u;
            return v;
        }
    v.c = stops.back().second;
    return v;
}
FieldPtr ramp(const J& d, const Registry& r)
{
    auto of = operand(d, "of", r);
    Stops stops;
    for (const J& s : d.value("stops", J::array())) {
        if (!s.is_array() || s.size() != 2 || !s[0].is_number()) FIELDS_THROW(std::runtime_error("ramp: a stop is [position, colour]"));
        std::array<double, 4> c{};
        if (!(s[1].is_string() && parseColour(s[1].get<std::string>(), c))) FIELDS_THROW(std::runtime_error("ramp: not a colour: " + s[1].dump()));
        stops.push_back({ s[0].get<double>(), c });
    }
    if (stops.empty()) FIELDS_THROW(std::runtime_error("ramp: no stops"));
    return fn([=](const Point& p) { return rampAt(stops, of->at(p).n()); });
}
}

Registry Registry::standard()
{
    Registry R;
    addNoises(R);
    addOperations(R);
    addBlends(R);
    R.add("warp", warp);
    R.add("ramp", ramp);
    addCode(R);   // ("code": the author's own, compiled - FieldCode.h)
    return R;
}

FieldPtr Registry::make(const J& d) const
{
    if (d.is_number()) {
        const double v = d.get<double>();
        return fn([v](const Point&) { return Value::number(v); });
    }
    if (d.is_string()) {
        std::array<double, 4> c{};
        if (parseColour(d.get<std::string>(), c))
            return fn([c](const Point&) {
                Value v;
                v.c = c;
                v.colour = true;
                return v;
            });
    }
    if (!d.is_object() || !d.contains("field") || !d["field"].is_string()) FIELDS_THROW(std::runtime_error("not a field description: " + d.dump().substr(0, 80)));
    const std::string type = d["field"].get<std::string>();
    const auto t = types.find(type);
    if (t == types.end()) FIELDS_THROW(std::runtime_error("no field type " + type));
    FieldPtr f = t->second(d, *this);
    // (its scale and offset: the point divided, then moved, before it is evaluated)
    std::array<double, 3> s{ 1, 1, 1 }, o{ 0, 0, 0 };
    if (d.contains("scale")) {
        const J& v = d["scale"];
        if (v.is_number()) s = { v.get<double>(), v.get<double>(), v.get<double>() };
        else
            for (size_t k = 0; k < std::min<size_t>(3, v.size()); ++k) s[k] = v[k].get<double>();
    }
    if (d.contains("offset")) {
        const J& v = d["offset"];
        for (size_t k = 0; k < std::min<size_t>(3, v.size()); ++k) o[k] = v[k].get<double>();
    }
    if (s == std::array<double, 3>{ 1, 1, 1 } && o == std::array<double, 3>{ 0, 0, 0 }) return f;
    return fn([f, s, o](const Point& p) { return f->at({ p[0] / s[0] + o[0], p[1] / s[1] + o[1], p[2] / s[2] + o[2] }); });
}

std::vector<float> raster(const Field& f, int w, int h, double x0, double y0, double step, double z0)
{
    std::vector<float> out((size_t)w * h * 4);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            const auto c = f.at({ x0 + i * step, y0 + j * step, z0 }).rgba();
            for (int q = 0; q < 4; ++q) out[((size_t)j * w + i) * 4 + q] = (float)c[q];
        }
    return out;
}

}
