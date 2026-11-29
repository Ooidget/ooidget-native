// A bundle's module called through the app (oo_app_call): the app's Markdown grammar parsing from the UI thread and from
// others at once, a large chapter within the script's limits, and every failure told. No window.
#include "App.h"
#include "ooidget_app.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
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

std::string readText(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// the parsed result of markdown's parse of text; null when the call failed
json parse(OoApp* app, const std::string& text)
{
    const char* out = oo_app_call(app, "markdown", "parse", json(text).dump().c_str());
    return out ? json::parse(out) : json();
}

bool fails(OoApp* app, const char* module, const char* fn, const char* argument, const char* because)
{ return !oo_app_call(app, module, fn, argument) && std::string(oo_app_last_error()).find(because) != std::string::npos; }

void grammar(OoApp* app)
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

// far more than the limits hold (3 MB of the densest Markdown): told as such, and the next call works
void tooLarge(OoApp* app)
{
    std::string text;
    while (text.size() < 3'000'000) text += "*a*\n";
    check(fails(app, "markdown", "parse", json(text).dump().c_str(), "out of memory: the text needs more than the 512 MB"), "a text past the memory limit");
    grammar(app);
}

// a chapter far longer than any book's (about 2 MB of paragraphs, lists, quotes and code) parses within the limits
void largeChapter(OoApp* app)
{
    std::string text;
    while (text.size() < 2'000'000)
        text += "## A heading\n\nA paragraph with *emphasis*, **strong** words, `code` and a [link](other.md) in a line of prose "
                "that goes on for a while, as a book's lines do.\n\n- one\n- two\n\n> quoted\n\n```c\nint x = 0;\n```\n\n";
    const auto start = std::chrono::steady_clock::now();
    const json out = parse(app, text);
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
    check(out.is_object() && out["blocks"].size() > 1000, "a 2 MB chapter");
    std::printf("a %zu byte chapter parsed in %.1f ms\n", text.size(), took.count());
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    if (!app) return 1;
    check(fails(app, "markdown", "parse", "\"x\"", "oo_app_add_modules comes first"), "a call before any module");
    const std::string bundle = readText(OOIDGET_APP_BUNDLE);
    check(oo_app_add_modules(app, bundle.c_str()), "the bundle's modules");
    grammar(app);
    threads(app);
    largeChapter(app);
    tooLarge(app);
    check(fails(app, "nothing", "parse", "\"x\"", "no module nothing"), "an unknown module");
    check(fails(app, "markdown", "nothing", "\"x\"", "exports no function nothing"), "an unknown function");
    check(fails(app, "markdown", "parse", "{", ""), "an argument that is not JSON");
    check(fails(app, "markdown", "parse", "null", "markdown#parse"), "a call that throws");
    grammar(app);   // (a failed call leaves the module usable)
    oo_app_free(app);
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures ? 1 : 0;
}
