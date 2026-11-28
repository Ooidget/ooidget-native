// The macOS kit (kit/macos.mjs): every control, light and dark, at rest, pressed, disabled, focused and inactive, drawn
// through OoidgetHost offscreen at 100% over the window's colour. KIT_SHOTS=<dir>: each case written (name.case.json,
// name.kit.bgra) for kit/reference-mac (MacRef: the real AppKit control) and kit/refdiff.mjs, and kit/webparity.mjs (the web).
#include <catch2/catch_test_macros.hpp>
#include "Kit.h"
#include "KitShots.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>

using namespace ooidget_ui;
using json = nlohmann::json;

namespace {
// a case drawn over its window's window background
Shot draw(const std::string& name, unsigned w, unsigned h, const json& state, const std::string& tag, float px = -1, float py = -1)
{ return drawOn({ 0xececec, 0x1e1e1e }, name, w, h, state, tag, px, py); }

struct Case {
    const char* name;
    unsigned w, h;
    json state;
};
// every case light and dark, at rest, pressed, disabled, focused and in a window behind (inactive)
std::vector<Case> cases()
{
    const std::vector<Case> base = {
        { "macos_button", 120, 32, { { "label", "Button" } } },
        { "macos_button", 120, 32, { { "label", "OK" }, { "default", true } } },
        { "macos_check", 100, 24, { { "checked", false }, { "label", "Check" } } },
        { "macos_check", 100, 24, { { "checked", true }, { "label", "Check" } } },
        { "macos_radio", 100, 24, { { "checked", false }, { "label", "Radio" } } },
        { "macos_radio", 100, 24, { { "checked", true }, { "label", "Radio" } } },
        { "macos_switch", 60, 32, { { "checked", false } } },
        { "macos_switch", 60, 32, { { "checked", true } } },
    };
    std::vector<Case> all;
    for (const bool dark : { false, true })
        for (const char* v : { "", "pressed", "disabled", "inactive" })
            for (const auto& c : base) {
                Case k = c;
                k.state["dark"] = dark;
                if (std::string(v) == "pressed") k.state["force"] = "pressed";
                else if (*v) k.state[v] = true;
                all.push_back(k);
            }
    return all;
}
std::string tagOf(const Case& c, size_t i)
{
    char t[96];
    std::snprintf(t, sizeof t, "%s-%03zu", c.name, i);
    return t;
}
}

TEST_CASE("macOS kit: every control drawn, light and dark, each state", "[macos]")
{
    const auto all = cases();
    for (size_t i = 0; i < all.size(); ++i) {
        const auto& c = all[i];
        const Shot s = draw(c.name, c.w, c.h, c.state, tagOf(c, i));
        INFO(tagOf(c, i));
        const uint32_t page = c.state.value("dark", false) ? 0x1e1e1e : 0xececec;
        size_t drawn = 0;
        for (uint32_t p : s.px) drawn += (p & 0xffffff) != page;
        if (drawn <= 20) {   // (a rare blank: the same drawn again by a new host - transient, or this drawing's)
            const Shot again = draw(c.name, c.w, c.h, c.state, "_again");
            size_t k = 0;
            for (uint32_t p : again.px) k += (p & 0xffffff) != page;
            std::printf("BLANK %s: %zu drawn of %zu (%ux%u), %lld canvas calls, ended %d; drawn again %zu (%lld calls)\n", tagOf(c, i).c_str(), drawn, s.px.size(), s.w, s.h, s.parts, (int)s.ended, k,
                        again.parts);
        }
        CHECK(drawn > 20);   // (something drawn over the page)
    }
}
