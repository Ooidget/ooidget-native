// Motion (Motion.h) against the spec's conformance suite: its motion cases (tests/motion.json) - each a spec, steps of
// [time ms, target] and what each step leaves, [value, moving] - as the web runtime's motion.js and the Rust core pass them.
//   OOIDGET_CONFORMANCE=<Ooidget spec>/conformance (default: spec/conformance beside this checkout)
#include <catch2/catch_test_macros.hpp>
#include "Motion.h"
#include <nlohmann/json.hpp>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

TEST_CASE("motion: the conformance suite's motion cases", "[motion]")
{
    namespace fs = std::filesystem;
    const char* env = std::getenv("OOIDGET_CONFORMANCE");
    const fs::path dir = env ? fs::path(env) : fs::path(OOIDGET_UI_SOURCE_DIR) / ".." / "ooidget-spec" / "conformance";
    std::ifstream f(dir / "tests" / "motion.json");
    if (!f) SKIP("no conformance suite at " + dir.string());
    const auto suite = nlohmann::json::parse(f);
    int ran = 0;
    for (const auto& c : suite["cases"]) {
        if (c.value("kind", std::string()) != "motion") continue;
        INFO(c.value("name", std::string()));
        const auto& sp = c["spec"];
        ooidget_ui::motion::Spec spec;
        spec.duration = sp.value("duration", 300.0);
        spec.easing = sp.value("easing", std::string("ease"));
        if (sp.contains("spring")) {
            spec.spring = true;
            spec.stiffness = sp["spring"].value("stiffness", 170.0);
            spec.damping = sp["spring"].value("damping", 26.0);
        }
        ooidget_ui::motion::State m;
        const auto& steps = c["steps"];
        const auto& expect = c["expect"];
        for (size_t i = 0; i < steps.size(); ++i) {
            const bool moving = ooidget_ui::motion::moveTo(m, spec, steps[i][1].get<double>(), steps[i][0].get<double>());
            if (i >= expect.size() || expect[i].is_null()) continue;
            INFO("step " << i << ": got " << m.value << (moving ? " moving" : " still"));
            CHECK(std::abs(m.value - expect[i][0].get<double>()) < 1e-6);   // (the suite's values written to six decimals)
            CHECK(moving == expect[i][1].get<bool>());
        }
        ++ran;
    }
    CHECK(ran > 0);
}
