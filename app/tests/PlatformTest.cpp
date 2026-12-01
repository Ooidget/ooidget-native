// Platform.h: the system's window buttons from GNOME's button-layout setting, the environment's shape, the desktop's
// settings as the environment's members, and (--watch, on a private session bus: dbus-run-session) their changes heard.
#include "Platform.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>
#if defined(__linux__)
#include <dbus/dbus.h>
#endif

using nlohmann::json;
static int failures = 0;
static void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

static void layouts()
{
    using ooidget_app::buttonsFromLayout;
    check(buttonsFromLayout("appmenu:minimize,maximize,close") == json{ { "side", "right" }, { "order", { "close", "maximise", "minimise" } } },
          "GNOME with all three on the right: close at the edge");
    check(buttonsFromLayout("appmenu:close") == json{ { "side", "right" }, { "order", { "close" } } }, "GNOME's default: close alone");
    check(buttonsFromLayout("close,minimize,maximize:") == json{ { "side", "left" }, { "order", { "close", "minimise", "maximise" } } }, "on the left, as macOS");
    check(buttonsFromLayout("icon:").is_null(), "no buttons: none said");
    check(buttonsFromLayout("").is_null(), "no layout: none said");
}

static void settings()
{
    using ooidget_app::settingPatch;
    const char* wm = "org.gnome.desktop.wm.preferences";
    const char* look = "org.freedesktop.appearance";
    check(settingPatch(wm, "button-layout", "icon:minimize,maximize,close") == json{ { "windowButtons", { { "side", "right" }, { "order", { "close", "maximise", "minimise" } } } } },
          "a button layout: windowButtons");
    check(settingPatch(wm, "button-layout", "icon:") == json{ { "windowButtons", nullptr } }, "a layout naming none: windowButtons gone");
    check(settingPatch(look, "color-scheme", 1u) == json{ { "dark", true } }, "color-scheme 1: dark");
    check(settingPatch(look, "color-scheme", 2u) == json{ { "dark", false } }, "color-scheme 2 (light): not dark");
    check(settingPatch(look, "color-scheme", 0u) == json{ { "dark", false } }, "color-scheme 0 (no preference): not dark");
    check(settingPatch(look, "accent-color", 1u).empty(), "a setting not followed: nothing");
    check(settingPatch(wm, "button-layout", 3u).empty(), "a value of another type: nothing");
}

// a window of 1180 x 780 design units made at each DPI a display has: its pixels that many units at that scale (the
// window opened at 590 x 390 units on a 1.25 display when its units were taken as pixels)
static void windowPixels()
{
    using ooidget_app::clientPixels;
    using P = ooidget_app::ClientPixels;
    check(clientPixels(1180, 780, 96) == P{ 1180, 780 }, "96 DPI: a pixel a unit");
    check(clientPixels(1180, 780, 120) == P{ 1475, 975 }, "120 DPI (1.25): 1475 x 975");
    check(clientPixels(1180, 780, 144) == P{ 1770, 1170 }, "144 DPI (1.5): 1770 x 1170");
    check(clientPixels(1180, 780, 192) == P{ 2360, 1560 }, "192 DPI (2): 2360 x 1560");
    check(clientPixels(1001, 1, 120) == P{ 1251, 1 }, "rounded to the nearest pixel");
    using U = ooidget_app::ClientUnits;
    using ooidget_app::coveringUnits;
    check(coveringUnits({ 1475, 975 }, 120) == U{ 1180, 780 }, "a whole number of units: those");
    check(coveringUnits({ 1251, 1 }, 120) == U{ 1001, 1 }, "a part of a unit: a whole one more");
    check(coveringUnits({ 7680, 0 }, 96) == U{ 7680, 0 }, "96 DPI, and an empty client");
}

static void environment()
{
    const json& env = ooidget_app::systemEnvironment();
    check(env.contains("platform") && env.contains("desktop"), "the environment names the platform and the desktop");
    check(env.value("windowFrame", "") == "system", "the system draws a window's frame and buttons (env.windowFrame)");
#if defined(__linux__)
    check(env["platform"] == "linux", "linux here");
#endif
    if (!failures) std::printf("platform: all passed (%s)\n", env.dump().c_str());
}

#if defined(__linux__)
// the portal's SettingChanged signal, as a desktop's portal sends it: (group, key, variant of a uint32)
static bool sendSetting(DBusConnection* bus, const char* group, const char* key, dbus_uint32_t value)
{
    DBusMessage* m = dbus_message_new_signal("/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "SettingChanged");
    if (!m) return false;
    DBusMessageIter it, variant;
    dbus_message_iter_init_append(m, &it);
    bool ok = dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &group) && dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &key) &&
              dbus_message_iter_open_container(&it, DBUS_TYPE_VARIANT, "u", &variant) && dbus_message_iter_append_basic(&variant, DBUS_TYPE_UINT32, &value) &&
              dbus_message_iter_close_container(&it, &variant) && dbus_connection_send(bus, m, nullptr);
    dbus_connection_flush(bus);
    dbus_message_unref(m);
    return ok;
}

// A change sent on the session bus reaches SettingsWatch as the environment's patch. Only on a private bus: a signal on
// the desktop's own bus would reach every app on it, so a bus with a settings portal on it is refused.
static int watch()
{
    DBusError err;
    dbus_error_init(&err);
    DBusConnection* bus = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    dbus_error_free(&err);
    if (!bus) {
        std::fprintf(stderr, "FAILED: no session bus (run under dbus-run-session)\n");
        return 1;
    }
    dbus_connection_set_exit_on_disconnect(bus, FALSE);
    if (dbus_bus_name_has_owner(bus, "org.freedesktop.portal.Desktop", nullptr)) {
        std::fprintf(stderr, "FAILED: this is a desktop's bus (a settings portal is on it): run under dbus-run-session\n");
        dbus_connection_close(bus);
        dbus_connection_unref(bus);
        return 1;
    }
    std::mutex lock;
    std::vector<json> heard;
    {
        ooidget_app::SettingsWatch watching([&](const json& patch) {
            std::lock_guard g(lock);
            heard.push_back(patch);
        });
        // (sent again until heard: the watch's match may not be on the bus yet when the first goes)
        using namespace std::chrono_literals;
        const auto until = std::chrono::steady_clock::now() + 5s;
        for (bool got = false; !got && std::chrono::steady_clock::now() < until; std::this_thread::sleep_for(50ms)) {
            check(sendSetting(bus, "org.freedesktop.appearance", "accent-color", 7), "an unfollowed setting sent");
            check(sendSetting(bus, "org.freedesktop.appearance", "color-scheme", 1), "a setting sent");
            std::lock_guard g(lock);
            got = !heard.empty();
        }
    }   // (the watch stopped: nothing heard after this)
    check(!heard.empty() && heard.front() == json{ { "dark", true } }, "the change heard as the environment's patch, the unfollowed one not");
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
    if (!failures) std::printf("platform --watch: all passed (%zu heard)\n", heard.size());
    return failures ? 1 : 0;
}
#endif

int main(int argc, char** argv)
{
#if defined(__linux__)
    if (argc > 1 && std::strcmp(argv[1], "--watch") == 0) return watch();
#else
    (void)argc;
    (void)argv;
#endif
    layouts();
    settings();
    windowPixels();
    environment();
    return failures ? 1 : 0;
}
