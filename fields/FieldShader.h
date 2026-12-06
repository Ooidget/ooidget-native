// ooidget::fields - a whole field description as one shader function: the built-in types and the author's code
// (compiled, its parameters made constants) as GLSL and WGSL - "vec4 field(vec3 p)" / "fn field(p: vec3f) -> vec4f", the
// library (shaders/Fields.inc; for WGSL its translation) to be declared before it. Its values those of the reference
// (Registry::make) at binary32 precision. A type a program registered in C++ has no GPU form: such a description is
// evaluated on the CPU (its error says so). Never throws: what is wrong is returned, per language.
#pragma once
#include "Fields.h"
#include <stdexcept>

namespace ooidget::fields {

struct Shader {
    std::string glsl, wgsl;
    bool colour = false;
    std::string glslError, wgslError;
};   // (a language it has no form in: empty, and why)
Shader compileShader(const nlohmann::json& description);

// A GPU that evaluates fields: a program registers one (a Vulkan one, say, the GLSL compiled at run time); none, and fields
// are evaluated on the CPU. raster: "vec4 field(vec3 p)" (compileShader's GLSL) over the grid - RGBA, 4 floats a point
struct GpuEvaluator {
    virtual ~GpuEvaluator() = default;
    virtual bool raster(const std::string& fieldGlsl, int w, int h, float x0, float y0, float step, float z0, std::vector<float>& rgba, std::string* error) = 0;
};
void setGpuEvaluator(GpuEvaluator* e);   // (nullptr: none - the CPU's)
GpuEvaluator* gpuEvaluator();

// The field over a grid (w x h points from (x0, y0), step apart, at z0) - RGBA, linear, 4 floats a point: on the GPU when one is
// registered and gpu is asked for, else on the CPU (the reference); how: "gpu" or "cpu"; false and why when the description is
// wrong
bool render(const nlohmann::json& description, int w, int h, double x0, double y0, double step, double z0, bool gpu, std::vector<float>& rgba, std::string& how, std::string& error);

// The GPU's library, as GLSL (Fields.inc, embedded) - and GLSL's own, "fields_rem" (ECMAScript's remainder)
const std::string& glslLibrary();

}
