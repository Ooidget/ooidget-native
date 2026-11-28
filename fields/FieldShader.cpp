#include "FieldShader.h"
#include "FieldCode.h"
#include <cstdio>
#include <map>
#include <regex>

#if __has_include("FieldsInc.h")
#include "FieldsInc.h"   // (generated: shaders/Fields.inc as kFieldsInc)
#define OOIDGET_FIELDS_INC 1
#endif

namespace ooidget::fields {
namespace {
using J = nlohmann::json;
std::string lit(double v)
{
    char b[48];
    std::snprintf(b, sizeof b, "%.9g", v);
    std::string s = b;
    if (s.find_first_of(".eEn") == std::string::npos) s += ".0";
    return s;
}

// Each node a function of its point, n<k>(p) -> vec4: a number in every channel, a colour as itself (as the reference's Value)
struct Gen {
    bool wgsl;
    std::string out;
    int next = 0;
    std::string err;   // (its first error: the rest stops)
    // (a node being written: its description and number, its body so far, what it returns, whether it is a colour)
    struct Node {
        const J& d;
        int k;
        bool& colour;
        std::string body, ret;
    };
    using Kind = bool (Gen::*)(Node&, const std::string&);   // (a field type's writer: false when it failed)
    bool failed(const std::string& w)
    {
        if (err.empty()) err = w;
        return false;
    }
    std::string v4() const { return wgsl ? "vec4f" : "vec4"; }
    std::string v3() const { return wgsl ? "vec3f" : "vec3"; }
    std::string head(int k) const { return wgsl ? "fn n" + std::to_string(k) + "(p0: vec3f) -> vec4f {\n" : "vec4 n" + std::to_string(k) + "(vec3 p0) {\n"; }
    std::string let(const std::string& name, const std::string& type, const std::string& e) const
    { return wgsl ? "    let " + name + " = " + e + ";\n" : "    " + type + " " + name + " = " + e + ";\n"; }
    std::string toInt(const std::string& e) const { return (wgsl ? "i32(" : "int(") + e + ")"; }
    std::string colourLit(const std::array<double, 4>& c) const { return v4() + "(" + lit(c[0]) + ", " + lit(c[1]) + ", " + lit(c[2]) + ", " + lit(c[3]) + ")"; }
    static double num(const J& d, const char* m, double dflt) { return d.contains(m) && d[m].is_number() ? d[m].get<double>() : dflt; }
    // (a number's or a colour's constant)
    std::string constant(const J& d, bool& colour)
    {
        if (d.is_number()) {
            colour = false;
            return v4() + "(" + lit(d.get<double>()) + ")";
        }
        std::array<double, 4> c{};
        if (!(d.is_string() && parseColour(d.get<std::string>(), c))) {
            failed("not a field description: " + d.dump().substr(0, 60));
            return v4() + "(0.0)";
        }
        colour = true;
        return colourLit(c);
    }
    // A description's function: its number; whether it is a colour
    int node(const J& d, bool& colour)
    {
        if (!err.empty()) return 0;
        const int k = next++;
        if (!d.is_object()) {
            std::string c = constant(d, colour);
            out += head(k) + "    return " + c + ";\n}\n";
            return k;
        }
        if (!d.contains("field") || !d["field"].is_string()) {
            failed("not a field description: " + d.dump().substr(0, 60));
            return 0;
        }
        const std::string t = d["field"].get<std::string>();
        Node n{ d, k, colour, point(d), {} };
        const auto kind = kinds().find(t);
        if (kind == kinds().end()) {
            failed("field type " + t + " has no GPU form (a program's own C++ type): evaluate it on the CPU");
            return 0;
        }
        if (!(this->*kind->second)(n, t)) return 0;
        out += head(k) + n.body + "    return " + n.ret + ";\n}\n";
        return k;
    }
    // (the field types with a GPU form: their writers, by name)
    static const std::map<std::string, Kind>& kinds()
    {
        static const std::map<std::string, Kind> k = { { "noise", &Gen::noises }, { "fbm", &Gen::noises },  { "turbulence", &Gen::noises }, { "cellular", &Gen::noises }, { "add", &Gen::binary },
                                                       { "sub", &Gen::binary },   { "mul", &Gen::binary },  { "div", &Gen::binary },        { "min", &Gen::binary },      { "max", &Gen::binary },
                                                       { "pow", &Gen::binary },   { "abs", &Gen::unary },   { "sin", &Gen::unary },         { "cos", &Gen::unary },       { "sqrt", &Gen::unary },
                                                       { "floor", &Gen::unary },  { "fract", &Gen::unary }, { "mix", &Gen::mix },           { "clamp", &Gen::range },     { "smoothstep", &Gen::range },
                                                       { "warp", &Gen::warp },    { "ramp", &Gen::ramp },   { "code", &Gen::code } };
        return k;
    }
    // (its point: scaled, then moved)
    std::string point(const J& d) const
    {
        std::array<double, 3> s{ 1, 1, 1 }, o{ 0, 0, 0 };
        if (d.contains("scale")) {
            const J& v = d["scale"];
            if (v.is_number()) s = { v.get<double>(), v.get<double>(), v.get<double>() };
            else
                for (size_t q = 0; q < std::min<size_t>(3, v.size()); ++q) s[q] = v[q].get<double>();
        }
        if (d.contains("offset")) {
            const J& v = d["offset"];
            for (size_t q = 0; q < std::min<size_t>(3, v.size()); ++q) o[q] = v[q].get<double>();
        }
        return let("p", v3(), "p0 / " + v3() + "(" + lit(s[0]) + ", " + lit(s[1]) + ", " + lit(s[2]) + ") + " + v3() + "(" + lit(o[0]) + ", " + lit(o[1]) + ", " + lit(o[2]) + ")");
    }
    // (the field d's member m - the number dflt when it has none: its function's name; c whether it is a colour)
    std::string child(const J& d, const char* m, double dflt, bool& c)
    {
        int ck;
        if (!d.contains(m)) {
            J x = dflt;
            ck = node(x, c);
        } else ck = node(d[m], c);
        return "n" + std::to_string(ck);
    }
    std::string grey(const std::string& e, bool c) const { return c ? e : v4() + "((" + e + ").x, (" + e + ").x, (" + e + ").x, 1.0)"; }

    // ---- the field types: each writes its node's body and result
    // (noise, fbm, turbulence, cellular: numbers)
    bool noises(Node& n, const std::string& t)
    {
        if (t == "noise") {
            n.colour = false;
            n.ret = v4() + "(noise(p.x, p.y, p.z))";
        } else if (t == "cellular") {
            const std::string r = n.d.value("return", "f1");
            n.colour = false;
            n.ret = v4() + "(cellular(p.x, p.y, p.z, " + (r == "f2" ? "1" : r == "f2-f1" ? "2" : "0") + "))";
        } else {
            n.colour = false;
            n.ret = v4() + "(" + t + "(p.x, p.y, p.z, " + toInt(lit(num(n.d, "octaves", 5))) + ", " + lit(num(n.d, "lacunarity", 2)) + ", " + lit(num(n.d, "gain", .5)) + "))";
        }
        return true;
    }
    // (add, sub, mul, div, min, max, pow: of a and b)
    bool binary(Node& n, const std::string& t)
    {
        bool ca, cb;
        const std::string a = child(n.d, "a", 0, ca), b = child(n.d, "b", 0, cb);
        n.colour = ca || cb;
        const std::string x = a + "(p)", y = b + "(p)";
        n.ret = t == "add" ? "(" + x + " + " + y + ")" :
                t == "sub" ? "(" + x + " - " + y + ")" :
                t == "mul" ? "(" + x + " * " + y + ")" :
                t == "div" ? "(" + x + " / " + y + ")" :
                             t + "(" + x + ", " + y + ")";
        return true;
    }
    // (abs, sin, cos, sqrt, floor, fract: of a - a colour's alpha kept)
    bool unary(Node& n, const std::string& t)
    {
        bool ca;
        const std::string a = child(n.d, "a", 0, ca);
        n.colour = ca;
        n.body += let("a", v4(), a + "(p)");
        n.ret = ca ? v4() + "(" + t + "(a.xyz), a.w)" : t + "(a)";
        return true;
    }
    bool mix(Node& n, const std::string&)
    {
        bool ca, cb, ct;
        const std::string a = child(n.d, "a", 0, ca), b = child(n.d, "b", 0, cb), tt = child(n.d, "t", 0, ct);
        n.colour = ca || cb;
        const std::string x = n.colour ? grey(a + "(p)", ca) : a + "(p)", y = n.colour ? grey(b + "(p)", cb) : b + "(p)";
        n.ret = "mix(" + x + ", " + y + ", " + tt + "(p).x)";
        return true;
    }
    // (clamp, smoothstep: of a, between lo and hi)
    bool range(Node& n, const std::string& t)
    {
        bool ca, cl, ch;
        const std::string a = child(n.d, "a", 0, ca), lo = child(n.d, "lo", 0, cl), hi = child(n.d, "hi", 1, ch);
        n.colour = ca;
        n.ret = t == "clamp" ? "clamp(" + a + "(p), " + v4() + "(" + lo + "(p).x), " + v4() + "(" + hi + "(p).x))" :
                               "smoothstep(" + v4() + "(" + lo + "(p).x), " + v4() + "(" + hi + "(p).x), " + a + "(p))";
        return true;
    }
    bool warp(Node& n, const std::string&)
    {
        bool co, cb;
        const std::string of = child(n.d, "of", 0, co), by = child(n.d, "by", 0, cb);
        n.colour = co;
        const std::string amt = lit(num(n.d, "amount", 1));
        n.body += let("w", v3(), v3() + "(" + by + "(p).x, " + by + "(p + " + v3() + "(5.2, 1.3, 0.0)).x, " + by + "(p + " + v3() + "(1.7, 9.2, 0.0)).x)");
        n.ret = of + "(p + " + amt + " * w)";
        return true;
    }
    bool ramp(Node& n, const std::string&)
    {
        bool co;
        const std::string of = child(n.d, "of", 0, co);
        n.colour = true;
        std::vector<std::pair<double, std::array<double, 4>>> st;
        for (const J& x : n.d.value("stops", J::array())) {
            std::array<double, 4> c{};
            if (!(x.is_array() && x.size() == 2 && x[1].is_string() && parseColour(x[1].get<std::string>(), c))) return failed("ramp: a stop is [position, colour]");
            st.push_back({ x[0].get<double>(), c });
        }
        if (st.empty()) return failed("ramp: no stops");
        n.body += let("t", wgsl ? "f32" : "float", of + "(p).x");
        n.body += "    if (t <= " + lit(st.front().first) + ") { return " + colourLit(st.front().second) + "; }\n";
        for (size_t q = 1; q < st.size(); ++q)
            n.body += "    if (t <= " + lit(st[q].first) + ") { return mix(" + colourLit(st[q - 1].second) + ", " + colourLit(st[q].second) + ", (t - " + lit(st[q - 1].first) + ") / " +
                      lit(std::max(1e-12, st[q].first - st[q - 1].first)) + "); }\n";
        n.ret = colourLit(st.back().second);
        return true;
    }
    // (the author's own: js compiled, or this shading language as written - its source before the node's function)
    bool code(Node& n, const std::string&)
    {
        const std::string lang = n.d.value("lang", "js"), pre = "c" + std::to_string(n.k) + "_";
        std::string src;
        if (lang == "js") {
            if (!codeJs(n, pre, src)) return false;
        } else if (lang == (wgsl ? "wgsl" : "glsl")) {
            if (!codeNative(n, pre, src)) return false;
        } else return failed("code: " + lang + " is translated to this shading language by the runtime (naga), not here");
        out += src;
        n.ret = pre + "field(p)";
        if (!n.colour) n.ret = v4() + "(" + n.ret + ".x)";   // (a number: in every channel, as the reference's)
        return true;
    }
    // (js: compiled; pre the prefix of this node's names)
    bool codeJs(Node& n, const std::string& pre, std::string& src)
    {
        const Compiled c = compileJs(n.d.value("source", ""), n.d.value("params", J::object()));
        if (c.error.set()) return failed("code: " + c.error.what + " (line " + std::to_string(c.error.line) + ", column " + std::to_string(c.error.column) + ")");
        n.colour = c.colour;
        src = wgsl ? c.wgsl : c.glsl;
        if (!wgsl) src = src.substr(src.find('\n') + 1);   // (fields_rem: the library's, once)
        // (its parameters: constants of this node's; its functions: this node's names)
        for (const Param& pm : c.params) {
            std::string v = pm.size == 1 ? lit(pm.value[0]) : (wgsl ? "vec" + std::to_string(pm.size) + "f(" : "vec" + std::to_string(pm.size) + "(");
            if (pm.size > 1) {
                for (int q = 0; q < pm.size; ++q) v += (q ? ", " : "") + lit(pm.value[q]);
                v += ")";
            }
            src = std::regex_replace(src, std::regex("\\bu\\.p_" + pm.name + "\\b"), "(" + v + ")");
        }
        src = std::regex_replace(src, std::regex("\\bf_"), pre + "f_");
        src = std::regex_replace(src, std::regex("\\bfield_value\\b"), pre + "value");
        src = std::regex_replace(src, std::regex("\\bfield\\("), pre + "field(");
        return true;
    }
    // (the author's own shading language: as written, its names this node's - its parameters from "params" as constants)
    bool codeNative(Node& n, const std::string& pre, std::string& src)
    {
        src = n.d.value("source", "");
        n.colour = true;
        std::string consts;
        const J params = n.d.value("params", J::object());   // (kept: its items refer to it)
        for (const auto& [name, v] : params.items()) {
            std::string val, ty;
            if (!constParam(v, val, ty)) return failed("code: parameter " + name);
            consts += wgsl ? "const " + pre + "u_" + name + ": " + ty + " = " + val + ";\n" : "const " + ty + " " + pre + "u_" + name + " = " + val + ";\n";
            src = std::regex_replace(src, std::regex("\\bu\\." + name + "\\b"), pre + "u_" + name);
        }
        src = consts + std::regex_replace(src, std::regex("\\bfield\\("), pre + "field(");
        return true;
    }
    // (a parameter of the author's shading language: its constant's value and type - false when it is none of them)
    bool constParam(const J& v, std::string& val, std::string& ty) const
    {
        std::array<double, 4> c{};
        if (v.is_number()) {
            val = lit(v.get<double>());
            ty = wgsl ? "f32" : "float";
        } else if (v.is_string() && parseColour(v.get<std::string>(), c)) {
            ty = v4();
            val = colourLit(c);
        } else if (v.is_array() && v.size() >= 2 && v.size() <= 4) {
            ty = (wgsl ? "vec" + std::to_string(v.size()) + "f" : "vec" + std::to_string(v.size()));
            val = ty + "(";
            for (size_t q = 0; q < v.size(); ++q) val += (q ? ", " : "") + lit(v[q].get<double>());
            val += ")";
        } else return false;
        return true;
    }
};
}

Shader compileShader(const J& d)
{
    Shader s;
    for (bool w : { false, true }) {
        Gen g;
        g.wgsl = w;
        bool colour = false;
        int root = 0;
        root = g.node(d, colour);
        if (!g.err.empty()) {
            (w ? s.wgslError : s.glslError) = g.err;
            continue;
        }
        const std::string r = "n" + std::to_string(root) + "(p)";
        g.out += w ? "fn field(p: vec3f) -> vec4f { let v = " + r + "; return " + (colour ? "v" : "vec4f(v.x, v.x, v.x, 1.0)") + "; }\n" :
                     "vec4 field(vec3 p) { vec4 v = " + r + "; return " + (colour ? "v" : "vec4(v.x, v.x, v.x, 1.0)") + "; }\n";
        (w ? s.wgsl : s.glsl) = g.out;
        s.colour = colour;
    }
    return s;
}

namespace { GpuEvaluator* gEvaluator = nullptr; }
void setGpuEvaluator(GpuEvaluator* e) { gEvaluator = e; }
GpuEvaluator* gpuEvaluator() { return gEvaluator; }

bool render(const J& d, int w, int h, double x0, double y0, double step, double z0, bool gpu, std::vector<float>& rgba, std::string& how, std::string& error)
{
    if (gpu && gEvaluator) {
        const Shader s = compileShader(d);
        if (s.glslError.empty() && gEvaluator->raster(s.glsl, w, h, (float)x0, (float)y0, (float)step, (float)z0, rgba, &error)) {
            how = "gpu";
            return true;
        }
        // (no GPU form - a program's own type - or the GPU failed: the CPU's, below)
    }
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
    try {
        const FieldPtr f = Registry::standard().make(d);
        rgba = raster(*f, w, h, x0, y0, step, z0);
        how = "cpu";
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
#else
    const FieldPtr f = Registry::standard().make(d);
    rgba = raster(*f, w, h, x0, y0, step, z0);
    how = "cpu";
    (void)error;
    return true;
#endif
}

const std::string& glslLibrary()
{
#ifdef OOIDGET_FIELDS_INC
    static const std::string lib = std::string(kFieldsInc) + "float fields_rem(float a, float b) { return a - b * trunc(a / b); }\n";
#else
    static const std::string lib;
#endif
    return lib;
}

}
