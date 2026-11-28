// Platform.h: the system's window buttons from GNOME's button-layout setting, and the environment's shape.
#include "Platform.h"
#include <cstdio>

using nlohmann::json;
static int failures = 0;
static void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

int main()
{
    using ooidget_app::buttonsFromLayout;
    check(buttonsFromLayout("appmenu:minimize,maximize,close") == json{ { "side", "right" }, { "order", { "close", "maximise", "minimise" } } },
          "GNOME with all three on the right: close at the edge");
    check(buttonsFromLayout("appmenu:close") == json{ { "side", "right" }, { "order", { "close" } } }, "GNOME's default: close alone");
    check(buttonsFromLayout("close,minimize,maximize:") == json{ { "side", "left" }, { "order", { "close", "minimise", "maximise" } } },
          "on the left, as macOS");
    check(buttonsFromLayout("icon:").is_null(), "no buttons: none said");
    check(buttonsFromLayout("").is_null(), "no layout: none said");
    const json& env = ooidget_app::systemEnvironment();
    check(env.contains("platform") && env.contains("desktop"), "the environment names the platform and the desktop");
#if defined(__linux__)
    check(env["platform"] == "linux", "linux here");
#endif
    if (!failures) std::printf("platform: all passed (%s)\n", env.dump().c_str());
    return failures ? 1 : 0;
}
