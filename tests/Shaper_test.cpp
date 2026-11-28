// A real adaptive component, swept through window sizes: laid out headless, each size's boxes written out for comparing with
// the web runtime, growing back held to shrinking, and some sizes drawn. Run by hand: the component is not in this repository.
//   OOIDGET_RVSHAPER=<its folder> OOIDGET_CONTROLS=<the controls library> OOIDGET_SHAPER_OUT=<a folder for what is written>
//   OOIDGET_SHAPER_SWEEP=<a JSON list of [w, h], the same forward and back> [OOIDGET_TOKENS=<a W3C token set>] [OOIDGET_SHAPER_SHOTS=<a JSON list of [w, h]>]
//   ooidget_ui_kit_tests [.shaper]
#include <catch2/catch_test_macros.hpp>
#include "Kit.h"
#include "Core.h"
#include "TokenResolve.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

using namespace ooidget_ui;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {
std::string readAll(const fs::path& p)
{
    std::ifstream i(p, std::ios::binary);
    std::stringstream s;
    s << i.rdbuf();
    return s.str();
}
json readJson(const fs::path& p) { return json::parse(readAll(p)); }
void loadFolder(const fs::path& dir, const std::string& prefix, json& components, std::map<std::string, std::string>& modules)
{
    for (const auto& e : fs::directory_iterator(dir)) {
        const std::string stem = e.path().stem().string(), ext = e.path().extension().string();
        if (ext == ".json") {
            const json j = json::parse(readAll(e.path()), nullptr, false);
            if (j.is_object() && j.contains("widget")) components[prefix + stem] = j;
        } else if (ext == ".js" && stem != "audio") modules[prefix + stem] = readAll(e.path());
    }
}
// a module asked for by the name the runtime gives it: its folder's prefix and any extension off (none: "")
std::string moduleFor(const std::map<std::string, std::string>& modules, const std::string& asked)
{
    std::string n = asked;
    if (n.rfind("components/", 0) == 0) n = n.substr(11);
    if (const size_t q = n.find('?'); q != std::string::npos) n.resize(q);
    if (n.size() > 3 && n.compare(n.size() - 3, 3, ".js") == 0) n.resize(n.size() - 3);
    const auto it = modules.find(n);
    return it == modules.end() ? std::string() : it->second;
}
// each component file as the runtime takes it, by name
std::map<std::string, json> runtimeWidgets(json& files, const std::map<std::string, std::string>& modules)
{
    const ooidget::Core::ModuleOf moduleOf = [&](const std::string& asked) { return moduleFor(modules, asked); };
    std::map<std::string, json> widgets;
    std::vector<std::string> names;
    for (const auto& [m, src] : modules) names.push_back(m);
    for (auto& [n, f] : files.items()) widgets[n] = ooidget::Core::runtimeWidget(f, n, moduleOf, names);
    return widgets;
}
// the app laid out headless at each size of the sweep, a second apart: [{ size, boxes }]
json sweepBoxes(const json& app, const json& sweep, const OoidgetHost::Resolve& resolve, const json& tokens)
{
    json frames = json::array();
    ooidget::Core core;
    core.fillArea = true;
    core.tokens = tokens;
    double now = 0;
    for (const auto& s : sweep) {
        now += 1000;   // (past any motion)
        core.stepHeadless(app, { 0, 0, s[0].get<float>(), s[1].get<float>() }, resolve, 0, 1, now);
        frames.push_back({ { "size", s }, { "boxes", core.boxes() } });
    }
    return frames;
}
// growing back retraces shrinking: each size the sweep comes back to laid out as it was on the way
void checkRetraced(const json& frames)
{
    size_t retraced = 0;
    for (size_t i = 0, j = frames.size() - 1; i < j; ++i, --j)
        if (frames[i]["size"] == frames[j]["size"]) {
            CHECK(frames[i]["boxes"] == frames[j]["boxes"]);
            ++retraced;
        }
    CHECK(retraced > 0);
}
// the shots' canvas sized W x H - first readied (ready), the component's fonts (dir/fonts.json) added to it
void sizeShotCanvas(Canvas& c, bool& ready, unsigned W, unsigned H, const char* dir)
{
    if (!ready) {
        ready = c.initialiseOffscreen(W, H, 96);
        REQUIRE(ready);
        if (const fs::path list = fs::path(dir) / "fonts.json"; fs::exists(list))
            for (const auto& f : readJson(list)) c.addFontFile((fs::path(dir) / "assets" / f["src"].get<std::string>()).wstring());
    } else c.resizeOffscreen(W, H);
}
// the app drawn at each size of shots, its pixels written to out/native-<w>x<h>.bgra (w, h as uint32, then BGRA rows)
void writeShots(const json& shots, const char* dir, const char* out, const json& app, const OoidgetHost::Resolve& resolve, const json& tokens)
{
    static Canvas c;
    static bool ready = false;
    for (const auto& s : shots) {
        const unsigned W = s[0].get<unsigned>(), H = s[1].get<unsigned>();
        sizeShotCanvas(c, ready, W, H, dir);
        OoidgetHost host;
        host.fillArea = true;
        host.tokens = tokens;
        host.caretBlinkMs = 1000000;
        for (int pass = 0; pass < 3; ++pass) {
            c.captureNext = pass == 2;
            c.begin();
            c.fill({ 0, 0, (float)W, (float)H }, 0x0b090f, 1);
            host.draw(c, app, { 0, 0, (float)W, (float)H }, resolve);
            c.end();
        }
        std::ofstream o(fs::path(out) / ("native-" + std::to_string(W) + "x" + std::to_string(H) + ".bgra"), std::ios::binary);
        o.write((const char*)&c.capturedW, 4);
        o.write((const char*)&c.capturedH, 4);
        o.write((const char*)c.captured.data(), (std::streamsize)c.captured.size() * 4);
    }
    c.resizeOffscreen(320, 240);
}
}

TEST_CASE("an adaptive component swept through window sizes: boxes written, growing back retraces shrinking", "[.shaper]")
{
    const char* dir = std::getenv("OOIDGET_RVSHAPER");
    const char* controls = std::getenv("OOIDGET_CONTROLS");
    const char* out = std::getenv("OOIDGET_SHAPER_OUT");
    const char* sweepAt = std::getenv("OOIDGET_SHAPER_SWEEP");
    if (!dir || !controls || !out || !sweepAt) SKIP("OOIDGET_RVSHAPER, OOIDGET_CONTROLS, OOIDGET_SHAPER_OUT, OOIDGET_SHAPER_SWEEP");
    json files = json::object();
    std::map<std::string, std::string> modules;
    loadFolder(controls, "controls/", files, modules);
    loadFolder(dir, "", files, modules);
    const std::map<std::string, json> widgets = runtimeWidgets(files, modules);
    const OoidgetHost::Resolve resolve = [&](const std::string& n) -> const json* {
        const auto it = widgets.find(n);
        return it == widgets.end() ? nullptr : &it->second;
    };
    json tokens = json::object();
    if (const char* t = std::getenv("OOIDGET_TOKENS")) tokens = resolveTokens(json{ { "theme", readJson(t) } }, { "theme" }).values;
    const json& app = widgets.at("shaper_app");

    const json frames = sweepBoxes(app, readJson(sweepAt), resolve, tokens);
    std::ofstream(fs::path(out) / "native-boxes.json") << frames.dump();
    checkRetraced(frames);

    if (const char* shots = std::getenv("OOIDGET_SHAPER_SHOTS")) writeShots(readJson(shots), dir, out, app, resolve, tokens);
}
