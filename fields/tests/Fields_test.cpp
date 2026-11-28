#include "Fields.h"
#include "FieldCode.h"
#include "FieldShader.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>

using namespace ooidget::fields;
using Catch::Matchers::WithinAbs;
using J = nlohmann::json;

TEST_CASE("fields: improved noise - the reference implementation's value, zero at lattice points, within about -1..1", "[fields]")
{
    CHECK_THAT(noise(3.14, 42, 7), WithinAbs(0.13691995878400012, 1e-12));   // (Perlin's reference implementation's widely quoted value)
    CHECK_THAT(noise(1, 2, 3), WithinAbs(0, 1e-12));
    double lo = 1e9, hi = -1e9;
    for (int k = 0; k < 20000; ++k) {
        const double v = noise(k * .173, k * .071 + 3, k * .029);
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    CHECK(lo > -1.1);
    CHECK(hi < 1.1);
    CHECK(hi - lo > 1.0);
}

TEST_CASE("fields: fractal sums and cellular noise, as defined", "[fields]")
{
    const double x = .37, y = 1.91, z = .5;
    double s = 0;
    for (int o = 0; o < 4; ++o) s += std::pow(.5, o) * noise(x * std::pow(2, o), y * std::pow(2, o), z * std::pow(2, o));
    CHECK_THAT(fbm(x, y, z, 4), WithinAbs(s, 1e-12));
    double t = 0;
    for (int o = 0; o < 3; ++o) t += std::pow(.6, o) * std::abs(noise(x * std::pow(3, o), y * std::pow(3, o), z * std::pow(3, o)));
    CHECK_THAT(turbulence(x, y, z, 3, 3, .6), WithinAbs(t, 1e-12));
    // (cellular: the point of its own cell given by the permutation - at it, distance 0; F2 >= F1)
    const int h = kPermutation[kPermutation[kPermutation[2] + 5] + 1];
    const double px = 2 + kPermutation[h] / 256.0, py = 5 + kPermutation[h + 1] / 256.0, pz = 1 + kPermutation[h + 2] / 256.0;
    CHECK_THAT(cellular(px, py, pz), WithinAbs(0, 1e-12));
    CHECK(cellular(.3, .8, .1, Cell::F2) >= cellular(.3, .8, .1, Cell::F1));
}

TEST_CASE("fields: descriptions - types by name, scale and offset, operations, a ramp to colours", "[fields]")
{
    const Registry R = Registry::standard();
    const auto f = R.make(J::parse(R"({ "field": "noise", "scale": 10, "offset": [3.14, 42, 7] })"));
    CHECK_THAT(f->at({ 0, 0, 0 }).n(), WithinAbs(noise(3.14, 42, 7), 1e-12));
    const auto g = R.make(J::parse(R"({ "field": "mul", "a": 2, "b": { "field": "add", "a": 1, "b": 0.5 } })"));
    CHECK_THAT(g->at({ 0, 0, 0 }).n(), WithinAbs(3, 1e-12));
    const auto r = R.make(J::parse(R"({ "field": "ramp", "of": 0.5, "stops": [[0, "#000"], [1, "#fff"]] })"));
    const auto c = r->at({ 0, 0, 0 });
    CHECK(c.colour);
    CHECK_THAT(c.c[0], WithinAbs(.5, 1e-12));
    CHECK_THAT(c.c[3], WithinAbs(1, 1e-12));
    std::array<double, 4> mid{};
    REQUIRE(parseColour("#808080", mid));
    CHECK_THAT(mid[1], WithinAbs(std::pow((128 / 255.0 + .055) / 1.055, 2.4), 1e-12));
    CHECK_THROWS(R.make(J::parse(R"({ "field": "nonesuch" })")));
}

TEST_CASE("fields: a program's own type, registered by name", "[fields]")
{
    Registry R = Registry::standard();
    R.add("stripes", [](const J& d, const Registry&) {
        const double w = d.value("width", 1.0);
        struct S : Field {
            double w;
            Value at(const Point& p) const override { return Value::number(std::fmod(std::floor(p[0] / w), 2.0)); }
        };
        auto s = std::make_shared<S>();
        s->w = w;
        return FieldPtr(s);
    });
    const auto f = R.make(J::parse(R"({ "field": "mix", "a": "#000", "b": "#fff", "t": { "field": "stripes", "width": 2 } })"));
    CHECK_THAT(f->at({ 1, 0, 0 }).c[0], WithinAbs(0, 1e-12));
    CHECK_THAT(f->at({ 3, 0, 0 }).c[0], WithinAbs(1, 1e-12));
    const auto img = raster(*f, 4, 1, .5, 0, 1);
    CHECK(img[0] == 0.f);
    CHECK(img[2 * 4] == 1.f);
}

TEST_CASE("fields: author code in ECMAScript - compiled; its value the library's, the reference's", "[fields]")
{
    const char* src = R"(
      // a stone: veins where a sine bent by turbulence peaks
      const vein = (x, k) => Math.pow(0.5 + 0.5 * Math.sin(x), k)
      export default (p, u) => {
        const t = turbulence(p.x / 60, p.y / 60, 0, 6)
        let s = 0
        for (let i = 0; i < 3; i++) { if (i == 2) break; s += noise(p.x + i, p.y, 0.5) }
        return mix(u.base, u.veinc, clamp(vein(u.k * p.x / 60 + u.amp * t, 8) + s * 0, 0, 1))
      })";
    const auto params = J::parse(R"({ "base": "#dbdbd9", "veinc": "#4d4f53", "k": 7, "amp": 5.5 })");
    const Compiled c = compileJs(src, params);
    CHECK(c.colour);
    REQUIRE(c.params.size() == 4);
    // (the reference: the same computed here)
    std::array<double, 4> base{}, veinc{};
    parseColour("#dbdbd9", base);
    parseColour("#4d4f53", veinc);
    for (const Point p : { Point{ 13, 71, 0 }, Point{ 140.5, -20.25, 0 } }) {
        const double t = turbulence(p[0] / 60, p[1] / 60, 0, 6), k = std::clamp(std::pow(.5 + .5 * std::sin(7 * p[0] / 60 + 5.5 * t), 8), 0.0, 1.0);
        const Value v = c.cpu->at(p);
        for (int q = 0; q < 4; ++q) CHECK_THAT(v.c[q], WithinAbs(base[q] + (veinc[q] - base[q]) * k, 1e-12));
    }
    CHECK(c.glsl.find("vec4 field(vec3 p)") != std::string::npos);
    CHECK(c.glsl.find("turbulence(") != std::string::npos);
    CHECK(c.wgsl.find("fn field(p: vec3f) -> vec4f") != std::string::npos);
    CHECK(c.wgslParams.find("p_base: vec4f") != std::string::npos);
    // (in a description: the registry's "code")
    const auto f = Registry::standard().make(J{ { "field", "code" }, { "lang", "js" }, { "source", "export default (p) => noise(p.x, p.y, p.z)" } });
    CHECK_THAT(f->at({ 3.14, 42, 7 }).n(), WithinAbs(noise(3.14, 42, 7), 1e-12));
    // (several bindings in one declaration, each seeing the one before)
    CHECK_THAT(compileJs("export default (p) => { const a = 2, b = a * 3\n  let c = 1, d = c + b\n  return d }", J::object()).cpu->at({ 0, 0, 0 }).n(), WithinAbs(7, 1e-12));
    // (ECMAScript's remainder: truncated)
    CHECK_THAT(compileJs("export default (p) => p.x % 3", J::object()).cpu->at({ -7, 0, 0 }).n(), WithinAbs(-1, 1e-12));
}

TEST_CASE("fields: outside the subset - rejected where it is, line and column", "[fields]")
{
    auto err = [](const char* src) {
        const Compiled c = compileJs(src, J::object());
        return std::make_pair(c.error.line, c.error.column);
    };
    CHECK(err("export default (p) => {\n  const o = { a: 1 }\n  return 0 }") == std::make_pair(2, 13));   // (an object)
    CHECK(err("export default (p) => \"x\"").first == 1);   // (a string)
    CHECK(err("const f = (x) => f(x)\nexport default (p) => f(p.x)").first == 1);   // (recursion)
    CHECK(err("export default (p) => { let a = 1\n  a = vec2(1, 2)\n  return a }").first == 2);   // (a type changed)
    CHECK(err("export default (p) => Math.random()").first == 1);   // (not in the subset)
    CHECK(err("export default (p) => { for (let i = 0; i < p.x; i++) {} return 0 }").first == 1);   // (an unbounded loop)
}
