// The fields for the web, as WebAssembly - the same compiler native runs (core's fields/): a field description (with author code in the
// field subset of ECMAScript, or WGSL) to WGSL, which WebGPU compiles. Its result JSON: { wgsl, glsl, colour, error }.
#include "FieldShader.h"
#include <cstdlib>
#include <cstring>
#define FL_EXPORT(name) extern "C" __attribute__((export_name(#name)))

using namespace ooidget::fields;

namespace { std::string gLast; }

FL_EXPORT(fl_alloc) void* fl_alloc(int n) { return std::malloc((size_t)n); }
FL_EXPORT(fl_free) void fl_free(void* p) { std::free(p); }
// (the description's JSON, n bytes at text - the result's JSON at the pointer returned, its length in *len; kept till the next call)
FL_EXPORT(fl_compile) const char* fl_compile(const char* text, int n, int* len)
{
    const nlohmann::json d = nlohmann::json::parse(std::string(text, (size_t)n), nullptr, false);
    nlohmann::json r;
    if (d.is_discarded()) r = { { "error", "not JSON" } };
    else {
        const Shader s = compileShader(d);
        r = { { "wgsl", s.wgsl }, { "glsl", s.glsl }, { "colour", s.colour }, { "error", s.wgslError } };
    }
    gLast = r.dump();
    *len = (int)gLast.size();
    return gLast.c_str();
}
