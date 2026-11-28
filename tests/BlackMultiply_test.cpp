#include "BlackMultiply.h"
#include "Core.h"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
using namespace ooidget_ui;
using json = nlohmann::json;
static void check(bool b)
{
    if (!b) throw std::runtime_error("black multiply regression");
}
TEST_CASE("multiply: only single black shape effects bypass compositing; exhaustive alpha identity", "[blend][black-multiply]")
{
    ooidget::DrawOp op;
    op.blend = (unsigned char)blend::Mode::Multiply;
    ooidget::ShapeOp s;
    s.effects = json::array({ { { "type", "dropShadow" }, { "color", "#000000" }, { "opacity", .48 }, { "blur", 3 }, { "y", 3 } } });
    op.as = s;
    check(blackMultiplySourceOver(op));
    s.effects[0]["blurExpr"] = "3*scale";
    s.effects[0]["yExpr"] = "3*scale";
    op.as = s;
    check(blackMultiplySourceOver(op));
    s.effects[0].erase("blur");
    op.as = s;
    check(!blackMultiplySourceOver(op));
    for (auto type : { "fill", "stroke", "dropShadow" }) {
        s.effects = json::array({ { { "type", type }, { "color", "#000000" } } });
        op.as = s;
        check(blackMultiplySourceOver(op));
    }
    for (auto bad : { json{ { "type", "fill" }, { "color", "#505050" } }, json{ { "type", "fill" }, { "color", "#000000" }, { "linear", json::object() } },
                      json{ { "type", "fill" }, { "color", "#000000" }, { "grain", json::object() } }, json{ { "type", "adjust" }, { "color", "#000000" } },
                      json{ { "type", "fill" }, { "color", "#000000" }, { "opacity", 2 } }, json{ { "type", "fill" }, { "color", "#000000" }, { "unknown", true } } }) {
        s.effects = json::array({ bad });
        op.as = s;
        check(!blackMultiplySourceOver(op));
    }
    s.effects = json::array({ { { "type", "fill" }, { "color", "#000000" } }, { { "type", "fill" }, { "color", "#000000" } } });
    op.as = s;
    check(!blackMultiplySourceOver(op));
    op.as = ooidget::SvgOp{};
    check(!blackMultiplySourceOver(op));
    json raw = { { "shape", "ellipse" }, { "blend", "multiply" }, { "effects", json::array({ { { "type", "dropShadow" }, { "color", "#000000" }, { "blurExpr", "3*scale" } } }) } };
    check(blackMultiplyLayer(raw));
    for (auto key : { "effectsExpr", "styleExpr", "svg", "svgExpr", "text", "image", "use", "primitive", "blendExpr" }) {
        auto bad = raw;
        bad[key] = "unknown";
        check(!blackMultiplyLayer(bad));
    }
    raw["effects"][0]["colorExpr"] = "color";
    check(!blackMultiplyLayer(raw));
    unsigned long long count = 0;
    for (int sa = 0; sa < 256; sa++)
        for (int ba = 0; ba < 256; ba++)
            for (int v = 0; v <= ba; v++) {
                uint8_t src[4] = { 0, 0, 0, (uint8_t)sa }, dst[4] = { (uint8_t)v, (uint8_t)(ba - v), (uint8_t)(v / 2), (uint8_t)ba }, a[4], b[4];
                blend::pixel(blend::Mode::Normal, src, dst, a);
                blend::pixel(blend::Mode::Multiply, src, dst, b);
                for (int k = 0; k < 4; k++) check(a[k] == b[k]);
                ++count;
            }
    uint8_t gray[4] = { 80, 80, 80, 255 }, clear[4] = { 0, 0, 0, 0 }, black[4] = { 0, 0, 0, 175 }, a[4], z[4];
    blend::pixel(blend::Mode::Multiply, gray, clear, a);
    blend::pixel(blend::Mode::Normal, black, clear, z);
    check(a[0] != z[0] && a[3] != z[3]);
    CHECK(count == 8421376);
}

TEST_CASE("black multiply: Core cache keeps authored blend and invalidates changed paint", "[core][blend][black-multiply]")
{
    json face = { { "size", { 20, 20 } },
                  { "state", { { "amount", .4 }, { "tinted", false } } },
                  { "layers", json::array({ { { "shape", "rect" },
                                              { "box", { 0, 0, 20, 20 } },
                                              { "blend", "multiply" },
                                              { "effects", json::array({ { { "type", "fill" }, { "color", "#000000" }, { "opacityExpr", "s.amount" } } }) } } }) } };
    json root = { { "size", { 50, 25 } },
                  { "children", json::array({ { { "use", "face" }, { "props", { { "amount", .25 } } } }, { { "use", "face" }, { "x", 25 }, { "props", { { "amount", .75 } } } } }) } };
    ooidget::Core core;
    auto resolve = [&](const std::string&) -> const json* { return &face; };
    double now = 0;
    auto frame = [&]() { return core.frame(root, { 0, 0, 50, 25 }, resolve, 1, 1, now += 16); };
    ooidget::Frame f;
    for (int i = 0; i < 4; i++) f = frame();
    REQUIRE(f.roots.size() == 1);
    REQUIRE(f.roots[0].kids.size() == 2);
    for (const auto& child : f.roots[0].kids) {
        CHECK_FALSE(child.isolated);
        REQUIRE(child.body);
        bool saw = false;
        for (const auto& seg : *child.body)
            for (const auto& op : *seg.ops) {
                if (auto shape = std::get_if<ooidget::ShapeOp>(&op.as)) {
                    CHECK(op.blend == (uint8_t)blend::Mode::Multiply);
                    CHECK(blackMultiplySourceOver(op));
                    saw = true;
                }
            }
        CHECK(saw);
    }
    // Authored child replacement uses the public forget hook to discard resolved definitions.
    face["layers"][0]["effects"][0]["color"] = "#505050";
    core.forget();
    f = frame();
    for (const auto& child : f.roots[0].kids) CHECK(child.isolated);
    face["layers"][0]["effects"][0]["colorExpr"] = "s.tinted?'#00ffff':'#000000'";
    face["layers"][0]["effects"][0]["color"] = "#000000";
    core.forget();
    f = frame();
    root["children"][0]["props"]["tinted"] = true;
    root["children"][0]["props"]["amount"] = .1;
    root["children"][1]["props"]["tinted"] = false;
    root["children"][1]["props"]["amount"] = .9;
    f = frame();
    CHECK(f.roots[0].kids[0].isolated);
    CHECK(f.roots[0].kids[1].isolated);   // computed color stays conservative, even at black.
    for (size_t i = 0; i < 2; i++) {
        const auto& child = f.roots[0].kids[i];
        for (const auto& seg : *child.body)
            for (const auto& op : *seg.ops)
                if (auto shape = std::get_if<ooidget::ShapeOp>(&op.as)) {
                    CHECK(shape->effects[0]["opacity"].get<double>() == (i == 0 ? .1 : .9));
                    CHECK(shape->effects[0]["color"] == (i == 0 ? "#00ffff" : "#000000"));
                }
    }
    root["clip"] = true;
    f = frame();
    CHECK(f.roots[0].clip);
    root["children"][1]["opacity"] = .5;
    f = frame();
    CHECK(f.roots[0].kids[0].isolated);
}
