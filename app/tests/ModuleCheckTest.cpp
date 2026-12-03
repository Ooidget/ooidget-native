// A module compiled and not run (oo_check_module): what compiles, a syntax error's line and UTF-16 column, and that
// nothing of a module runs. No window, no app.
#include "ooidget_app.h"
#include <chrono>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>

namespace {
using json = nlohmann::json;

int failures = 0;
void check(bool ok, const char* what, const std::string& got = {})
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s %s\n", what, got.c_str());
        ++failures;
    }
}

// the check's answer; null when source compiles
json problem(const std::string& source, const char* name = "m")
{
    const char* out = oo_check_module(name, source.c_str());
    return out ? json::parse(out) : json();
}

void compiles(const std::string& source, const char* what)
{
    const json found = problem(source);
    check(found.is_null(), what, found.dump());
}

void fails(const std::string& source, const char* message, int line, int column, const char* what)
{
    const json found = problem(source);
    const bool ok = found.is_object() && found.value("message", "").find(message) != std::string::npos && found.value("line", 0) == line && found.value("column", 0) == column;
    check(ok, what, found.dump());
}

void good()
{
    compiles("", "an empty module");
    compiles("export function f(x) { return x + 1; }\nexport const k = await Promise.resolve(1);\n", "exports, a top-level await");
    compiles("#!/usr/bin/env qjs\nexport default 1;\n", "a shebang");
}

// an import is neither looked for nor an error, nor are the names it takes
void imports()
{
    compiles("import { g } from \"./nowhere.js\";\nimport d, * as all from \"../../above.js\";\nimport \"bare\";\n"
             "export * from \"./other.js\";\nexport { h as i } from \"./third.js\";\nexport const k = () => g(d, all);\n",
             "imports of modules nothing has");
    compiles("import { f } from \"./m.js\";\nexport function g() { return f; }\n", "a module that imports itself");
}

// nothing of a module runs
void nothingRuns()
{
    const auto start = std::chrono::steady_clock::now();
    compiles("while (true) {}\n", "a loop that never ends, not run");
    compiles("for (;;);\nthrow new Error(\"boom\");\n", "a throw, not run");
    compiles("import { g } from \"./x.js\";\ng.forever();\nconst s = \"x\".repeat(1e12);\n", "no call, no allocation");
    check(std::chrono::steady_clock::now() - start < std::chrono::seconds(2), "a check returns at once");
}

void syntaxErrors()
{
    fails("export function f(x) {\n  return x +;\n}\n", "SyntaxError: unexpected token in expression: ';'", 2, 13, "line and column");
    fails("x +;", "SyntaxError", 1, 4, "the first line");
    fails("import { g } from \"./o.js\";\n\nexport function f(x) {\n  return x +;\n}\n", "SyntaxError", 4, 13, "after an import");
    fails("export const a = 1;\r\nexport const b = ;\r\n", "SyntaxError", 2, 18, "CRLF line ends");
    fails("let a;\rlet b = ;", "SyntaxError", 2, 9, "CR line ends");
    fails("let x = 1;\nlet x = 2;\n", "redefinition", 2, 7, "a name declared twice");
    fails("const s = \"open;\n", "SyntaxError", 1, 11, "a string left open");
    fails("const t = `a\nb`; x +;\n", "SyntaxError", 2, 8, "after a template over two lines");
    fails("let a = 1; /* never closed\n", "SyntaxError", 1, 12, "a comment left open");
}

// the column counts UTF-16 units: two bytes, three bytes and a surrogate pair before the error
void columns()
{
    fails("const a = \"\xC3\xA9\xC3\xA9\"; x +;", "SyntaxError", 1, 20, "two-byte characters before it");
    fails("const a = \"\xE2\x82\xAC\"; x +;", "SyntaxError", 1, 19, "a three-byte character");
    fails("const a = \"\xF0\x9F\x99\x82\"; x +;", "SyntaxError", 1, 20, "an emoji is two units");
    fails("// \xF0\x9F\x99\x82\xF0\x9F\x99\x82\n/* \xF0\x9F\x99\x82 */ x +;", "SyntaxError", 2, 13, "emoji in comments, on its line and before");
    fails("let \xC3\xA9t\xC3\xA9 = ;", "SyntaxError", 1, 11, "letters beyond ASCII in a name");
}

void noPlace()
{
    const json found = problem("export { nothing };\n");
    check(found.is_object() && found.value("message", "").find("nothing") != std::string::npos && !found.contains("line") && !found.contains("column"),
          "an export of a name nothing declares has no place", found.dump());
    const json unchecked = json::parse(oo_check_module("m", nullptr));
    check(unchecked.contains("message") && std::string(oo_app_last_error()).find("needs") != std::string::npos, "a check not made is never a module that compiles", unchecked.dump());
    const json deep = problem("let a = " + std::string(1'000'000, '(') + "1" + std::string(1'000'000, ')') + ";");
    check(deep.is_object() && deep.value("message", "").find("stack") != std::string::npos, "nesting past the stack is told", deep.dump().substr(0, 200));
    compiles("export const after = 1;", "and the next check works");
}

// a name with a colon in it, or a path, does not confuse the place
void names()
{
    for (const char* name : { "controls/fader", "a:1:2", "m.js" }) {
        const json found = problem("\n x +;", name);
        check(found.value("line", 0) == 2 && found.value("column", 0) == 5, name, found.dump());
    }
}

void threads()
{
    std::vector<std::thread> running;
    std::vector<int> good(4, 0);
    for (size_t k = 0; k < good.size(); ++k)
        running.emplace_back([k, &good] {
            for (int n = 0; n < 20; ++n) good[k] += problem(std::string(k, '\n') + "x +;").value("line", 0) == static_cast<int>(k) + 1;
        });
    for (auto& t : running) t.join();
    for (const int n : good) check(n == 20, "checks from several threads at once");
}
}

int main()
{
    good();
    imports();
    nothingRuns();
    syntaxErrors();
    columns();
    noPlace();
    names();
    threads();
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures ? 1 : 0;
}
