// ooidget::fields - author fields: the "field subset" of ECMAScript (Procedural fields, "Author fields") compiled,
// not interpreted - to GLSL (a shader the GPU's driver compiles: native), to WGSL (WebGPU's), and to a tree of closures for the
// CPU (the reference, and where there is no GPU). Its source checked when it is compiled: a value's type (a number, a bool,
// a vector of 2 to 4) fixed where it is first bound; anything outside the subset an error naming its line and column.
#pragma once
#include "Fields.h"
#include <stdexcept>
#include <string>

namespace ooidget::fields {

struct CodeError : std::runtime_error {
    int line, column;
    CodeError(const std::string& what, int l, int c) : std::runtime_error(what + " (line " + std::to_string(l) + ", column " + std::to_string(c) + ")"), line(l), column(c) {}
};

// A parameter's type, from its value in "params": a number; an array of 2 to 4 numbers; a colour (a CSS string) - a vec4
struct Param {
    std::string name;
    int size = 1;
    std::array<double, 4> value{};
};

// (what is wrong with a source: the first error, its line and column - empty when it compiled)
struct Failure {
    std::string what;
    int line = 0, column = 0;
    bool set() const { return !what.empty(); }
    void at(const std::string& w, int l, int c)
    {
        if (what.empty()) {
            what = w.empty() ? "error" : w;
            line = l;
            column = c;
        }
    }
};

struct Compiled {
    Failure error;   // (set: nothing else is)
    std::vector<Param> params;   // (in their order: the uniform block's members)
    bool colour = false;   // (its value a colour - else a number)
    std::string glsl;   // (GLSL ES 3.00 / 4.50: "vec4 field(vec3 p)" and its helpers, the library's declared before it)
    std::string wgsl;   // (WGSL: "fn field(p: vec3f) -> vec4f", the parameters as u: Params)
    std::string glslParams, wgslParams;   // (the parameters' block / struct members)
    FieldPtr cpu;   // (the closures: the reference)
};

// The source of "lang": "js" with its "params" (an object), compiled - or its error (Compiled::error); never throws
Compiled compileJs(const std::string& source, const nlohmann::json& params);

// The registry's "code" type: { "field": "code", "lang": "js", "source": ..., "params": {...} } - evaluated by its closures
// here; the GPU path compiles the same source (shaders: compiled.glsl / compiled.wgsl)
void addCode(Registry& r);

}
