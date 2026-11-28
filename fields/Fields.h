// ooidget::fields - procedural fields, as the Ooidget Component Format's "Procedural fields" defines them: a value
// (a number, or a colour in linear sRGB) at every point, from a JSON description - gradient noise (Perlin's improved noise,
// his own permutation), its fractal sums, cellular noise, operations combining them, and the author's own fields. Types are
// found by name in a registry; a program adds its own with Registry::add. This is the reference: a CPU evaluator, exact;
// the GPU's (shaders/Fields.inc, and author code compiled to it) is checked against it.
#pragma once
#include <nlohmann/json.hpp>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
#define FIELDS_THROW(e) throw e
#else
#include <cstdlib>
#define FIELDS_THROW(e) std::abort()   // (no exceptions (WebAssembly): the registry's errors stop; compileJs / compileShader return theirs)
#endif

namespace ooidget::fields {

// ---- the noises (as the specification states them)
double noise(double x, double y, double z);   // (improved gradient noise, about -1..1)
double fbm(double x, double y, double z, int octaves = 5, double lacunarity = 2, double gain = .5);
double turbulence(double x, double y, double z, int octaves = 5, double lacunarity = 2, double gain = .5);
enum class Cell { F1, F2, F2MinusF1 };
double cellular(double x, double y, double z, Cell r = Cell::F1);
extern const std::array<int, 512> kPermutation;   // (the paper's, repeated: P[i + 256] = P[i])

// ---- values: a number, or a colour (linear sRGB, straight alpha)
struct Value {
    std::array<double, 4> c{};   // (a number: its value in every channel)
    bool colour = false;
    static Value number(double v) { return { { v, v, v, v }, false }; }
    double n() const { return c[0]; }
    std::array<double, 4> rgba() const { return colour ? c : std::array<double, 4>{ c[0], c[0], c[0], 1 }; }
};
using Point = std::array<double, 3>;

// ---- a field: evaluated at points
struct Field {
    virtual ~Field() = default;
    virtual Value at(const Point& p) const = 0;
};
using FieldPtr = std::shared_ptr<const Field>;

// A field's type, by name: given its description (and the registry, for the fields it contains), the field - or an exception
// with what is wrong
class Registry;
using Factory = std::function<FieldPtr(const nlohmann::json& description, const Registry&)>;
class Registry {
public:
    // (the built-in types: noise, fbm, turbulence, cellular, the operations, ramp, warp, code)
    static Registry standard();
    void add(const std::string& name, Factory f) { types[name] = std::move(f); }   // (a program's own type - or one replaced)
    bool has(const std::string& name) const { return types.count(name) > 0; }
    // A description as a field: its type's, then its scale and offset; a number, a field of that value everywhere
    FieldPtr make(const nlohmann::json& description) const;

private:
    std::map<std::string, Factory> types;
};

// A CSS colour (#rgb, #rrggbb, #rrggbbaa, rgb(), rgba(), a few names) in linear sRGB - false when it is none of them
bool parseColour(const std::string& css, std::array<double, 4>& out);

// The field over a grid: w x h points, the first at (x0, y0) and a step apart (z = z0); RGBA, 4 floats a point
std::vector<float> raster(const Field& f, int w, int h, double x0, double y0, double step, double z0 = 0);

}
