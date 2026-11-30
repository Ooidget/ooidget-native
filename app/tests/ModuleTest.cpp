// A bundle's module called through the app (oo_app_call): the fixtures' line parser (lines.js) from the UI thread and
// from others at once, a large text within the script's limits, and every failure told. No window.
#include "App.h"
#include "Fixtures.h"
#include "ooidget_app.h"
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace {
using json = nlohmann::json;

int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s - %s\n", what, oo_app_last_error());
        ++failures;
    }
}

// the parsed result of lines' parse of text; null when the call failed
json parse(OoApp* app, const std::string& text)
{
    const char* out = oo_app_call(app, "lines", "parse", json(text).dump().c_str());
    return out ? json::parse(out) : json();
}

bool fails(OoApp* app, const char* module, const char* fn, const char* argument, const char* because)
{ return !oo_app_call(app, module, fn, argument) && std::string(oo_app_last_error()).find(because) != std::string::npos; }

void parses(OoApp* app)
{
    const json out = parse(app, "## A *b*\n\n\xF0\x9F\x99\x82 `c`");
    check(out.is_object() && out["blocks"].size() == 2, "two blocks");
    if (!out.is_object() || out["blocks"].size() != 2) return;
    check(out["blocks"][0]["type"] == "heading" && out["blocks"][0]["level"] == 2, "a heading");
    // (ranges in UTF-16 units: the emoji is two)
    const json& code = out["blocks"][1]["children"][1];
    check(code["type"] == "code" && code["from"] == 13 && code["to"] == 16, "a code span's range in UTF-16 units");
}

void threads(OoApp* app)
{
    std::vector<std::thread> running;
    std::vector<int> good(4, 0);
    for (size_t k = 0; k < good.size(); ++k)
        running.emplace_back([app, k, &good] {
            for (int n = 0; n < 5; ++n) good[k] += parse(app, std::string(k + 1, '#') + " heading")["blocks"][0]["level"] == (int)k + 1;
        });
    for (auto& t : running) t.join();
    for (const int n : good) check(n == 5, "calls from several threads at once");
}

// a call that takes its time holds up no other module's: each module runs in a runtime of its own
void others(OoApp* app)
{
    constexpr int kBusy = 2000;
    std::thread busy([app] { check(oo_app_call(app, "busy", "wait", std::to_string(kBusy).c_str()) != nullptr, "the long call"); });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));   // (under way)
    const auto start = std::chrono::steady_clock::now();
    parses(app);
    const auto took = std::chrono::steady_clock::now() - start;
    check(took < std::chrono::milliseconds(kBusy / 2), "a call while another module's runs");
    busy.join();
}

// more than the memory limit holds: told as such, and the next call works
void tooLarge(OoApp* app)
{
    check(fails(app, "lines", "hoard", "null", "out of memory: the text needs more than the 512 MB"), "a call past the memory limit");
    parses(app);
}

// a large document (about 2 MB of headings, paragraphs and code spans) parses within the limits
void largeText(OoApp* app)
{
    std::string text;
    while (text.size() < 2'000'000) text += "## A heading\n\nA paragraph with `code` and `more of it` in a line of prose that goes on for a while, as long lines do.\n\n";
    const auto start = std::chrono::steady_clock::now();
    const json out = parse(app, text);
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
    check(out.is_object() && out["blocks"].size() > 1000, "a 2 MB text");
    std::printf("a %zu byte text parsed in %.1f ms\n", text.size(), took.count());
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    if (!app) return 1;
    check(fails(app, "lines", "parse", "\"x\"", "oo_app_add_modules comes first"), "a call before any module");
    const std::string bundle = fixtures::bundle();
    check(oo_app_add_modules(app, bundle.c_str()), "the bundle's modules");
    parses(app);
    threads(app);
    others(app);
    largeText(app);
    tooLarge(app);
    check(fails(app, "nothing", "parse", "\"x\"", "no module nothing"), "an unknown module");
    check(fails(app, "lines", "nothing", "\"x\"", "exports no function nothing"), "an unknown function");
    check(fails(app, "lines", "parse", "{", ""), "an argument that is not JSON");
    check(fails(app, "lines", "parse", "null", "lines#parse"), "a call that throws");
    parses(app);   // (a failed call leaves the module usable)
    oo_app_free(app);
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures ? 1 : 0;
}
