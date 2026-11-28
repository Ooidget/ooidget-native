// resolveTokens and applyTokens against the cases the web runtime is held to as well (tests/tokens.cases.json).
#include "OoidgetHost.h"
#include "TokenResolve.h"
#include <catch2/catch_test_macros.hpp>
#include <fstream>

using nlohmann::json;

TEST_CASE("tokens: W3C sets resolved, references applied, as on the web", "[tokens]")
{
    std::ifstream f(OOIDGET_KIT_TESTS "/tokens.cases.json");
    const json cases = json::parse(f);
    REQUIRE(cases.size() >= 6);
    for (const auto& c : cases) {
        INFO(c["name"].get<std::string>());
        if (c.value("markup", false)) {
            CHECK(ooidget_ui::OoidgetHost::tokenMarkup(c["in"].get<std::string>(), c["tokens"]) == c["out"].get<std::string>());
            continue;
        }
        if (c.value("apply", false)) {
            CHECK(ooidget_ui::OoidgetHost::applyTokens(c["in"], c["tokens"]) == c["out"]);
            continue;
        }
        const auto r = ooidget_ui::resolveTokens(c["file"], c["sets"].get<std::vector<std::string>>());
        CHECK(r.values == c["want"]);
        json names = json::array();
        for (const auto& e : r.errors) names.push_back(e["token"]);
        CHECK(names == c["errors"]);
    }
}

// styles-tokens.md, Themes: sets in $metadata.tokenSetOrder's order, else in the order the file writes them - not by name
TEST_CASE("tokens: theme sets in tokenSetOrder's order, else as written", "[tokens]")
{
    const std::string text = R"({ "tokens": { "zeta": { "c": { "$value": "#000001" } }, "alpha": { "c": { "$value": "#000002" } }, "$themes": [
        { "name": "both", "group": "Mode", "selectedTokenSets": { "alpha": "enabled", "zeta": "source", "none": "enabled" } },
        { "name": "off", "selectedTokenSets": { "alpha": "disabled" } } ] }, "other": { "x": 1 } })";
    CHECK(ooidget_ui::writtenKeys(text, "tokens") == std::vector<std::string>{ "zeta", "alpha", "$themes" });
    CHECK(ooidget_ui::writtenKeys(text, "other") == std::vector<std::string>{ "x" });
    CHECK(ooidget_ui::writtenKeys(text, "none").empty());
    json file = json::parse(text)["tokens"];
    const auto written = ooidget_ui::writtenKeys(text, "tokens");
    CHECK(ooidget_ui::themeSets(file, { "Mode/both" }, written) == std::vector<std::string>{ "zeta", "alpha" });
    CHECK(ooidget_ui::themeSets(file, { "both" }, written) == std::vector<std::string>{ "zeta", "alpha" });   // (a grouped theme by its name alone)
    CHECK(ooidget_ui::themeSets(file, { "off" }, written).empty());
    CHECK(ooidget_ui::resolveTokens(file, ooidget_ui::themeSets(file, { "both" }, written)).values["c"] == "#000002");   // (the later set, as written, wins)
    file["$metadata"] = { { "tokenSetOrder", { "alpha", "zeta" } } };
    CHECK(ooidget_ui::themeSets(file, { "both" }, written) == std::vector<std::string>{ "alpha", "zeta" });
    file["$metadata"]["activeThemes"] = { "Mode/both" };
    CHECK(ooidget_ui::themeSets(file, {}, written) == std::vector<std::string>{ "alpha", "zeta" });   // (none named: $metadata.activeThemes)
    json plain = json::parse(R"({ "b": { "c": { "$value": 1 } }, "a": { "c": { "$value": 2 } } })");
    CHECK(ooidget_ui::themeSets(plain, {}, { "b", "a" }) == std::vector<std::string>{ "b", "a" });   // (no $themes: every set, as written)
}
