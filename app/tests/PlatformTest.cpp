// Platform.h: the system's window buttons from GNOME's button-layout setting, the environment's shape, the desktop's
// settings as the environment's members - reduced motion decided by several -, and (--watch, on a private session bus:
// dbus-run-session, with a settings portal of the test's own) read at start and their changes heard.
#include "Platform.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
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

// settings a desktop holds, by "group key"
static ooidget_app::SettingRead desktopWith(std::map<std::string, json> held)
{
    return [held = std::move(held)](const std::string& group, const std::string& key) {
        const auto at = held.find(group + " " + key);
        return at == held.end() ? json() : at->second;
    };
}
constexpr const char* kStandardMotion = "org.freedesktop.appearance reduced-motion";
constexpr const char* kKdeSpeed = "org.kde.kdeglobals.KDE AnimationDurationFactor";
constexpr const char* kGnomeAnimations = "org.gnome.desktop.interface enable-animations";

static void reducedMotion()
{
    const auto less = [](std::map<std::string, json> held) { return ooidget_app::reducedMotionOf(desktopWith(std::move(held))); };
    check(less({}).is_null(), "a desktop that says nothing of motion");
    check(less({ { kStandardMotion, 1u } }) == json(true), "the portal's reduced motion");
    check(less({ { kStandardMotion, 0u }, { kKdeSpeed, "0" }, { kGnomeAnimations, false } }) == json(false), "the standard setting decides over the desktops' own");
    check(less({ { kKdeSpeed, "0" } }) == json(true), "KDE's animations off");
    check(less({ { kKdeSpeed, "0.25" }, { kGnomeAnimations, false } }) == json(false), "KDE's animations quick, not off - and KDE's word before GNOME's");
    check(less({ { kGnomeAnimations, false } }) == json(true), "GNOME's animations off");
    check(less({ { kGnomeAnimations, true } }) == json(false), "GNOME's animations on");
    check(less({ { kKdeSpeed, "" }, { kGnomeAnimations, false } }) == json(true), "an empty speed says nothing");
    check(less({ { kKdeSpeed, "0 quickly" } }).is_null() && less({ { kKdeSpeed, "-1" } }).is_null(), "nor one that is no factor");
    check(less({ { kStandardMotion, "1" }, { kKdeSpeed, 0u }, { kGnomeAnimations, 0u } }).is_null(), "values of other types say nothing");
}

static void settings()
{
    using ooidget_app::SettingRead;
    const SettingRead none = desktopWith({});
    const auto settingPatch = [&none](const char* group, const char* key, const json& value) { return ooidget_app::settingPatch(group, key, value, none); };
    check(ooidget_app::settingPatch("org.freedesktop.appearance", "reduced-motion", 1u, desktopWith({ { kStandardMotion, 0u } })) == json{ { "reducedMotion", true } },
          "reduced motion changed: as the change says it");
    check(ooidget_app::settingPatch("org.kde.kdeglobals.KDE", "AnimationDurationFactor", "0", desktopWith({ { kStandardMotion, 0u } })) == json{ { "reducedMotion", false } },
          "a desktop's own changed: the standard one still decides");
    check(ooidget_app::settingPatch("org.gnome.desktop.interface", "enable-animations", false, none) == json{ { "reducedMotion", true } }, "animations turned off: reduced motion");
    check(settingPatch("org.gnome.desktop.interface", "enable-animations", nullptr) == json{ { "reducedMotion", nullptr } }, "nothing says any more: reducedMotion gone");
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
    check(!env.contains("reducedMotion") || env["reducedMotion"].is_boolean(), "reducedMotion a boolean when the system tells it");
#if defined(__linux__)
    check(env["platform"] == "linux", "linux here");
#endif
    if (!failures) std::printf("platform: all passed (%s)\n", env.dump().c_str());
}

#if defined(__linux__)
// a setting's value (a uint32 or a boolean) appended as the portal's variant
static bool appendValue(DBusMessageIter& it, const json& value)
{
    const bool flag = value.is_boolean();
    const dbus_bool_t b = flag && value.get<bool>();
    const dbus_uint32_t u = flag ? 0 : value.get<dbus_uint32_t>();
    DBusMessageIter variant;
    return dbus_message_iter_open_container(&it, DBUS_TYPE_VARIANT, flag ? "b" : "u", &variant) &&
           dbus_message_iter_append_basic(&variant, flag ? DBUS_TYPE_BOOLEAN : DBUS_TYPE_UINT32, flag ? static_cast<const void*>(&b) : &u) && dbus_message_iter_close_container(&it, &variant);
}

// the portal's SettingChanged signal, as a desktop's portal sends it: (group, key, variant)
static bool sendSetting(DBusConnection* bus, const char* group, const char* key, const json& value)
{
    DBusMessage* m = dbus_message_new_signal("/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "SettingChanged");
    if (!m) return false;
    DBusMessageIter it;
    dbus_message_iter_init_append(m, &it);
    const bool ok =
        dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &group) && dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &key) && appendValue(it, value) && dbus_connection_send(bus, m, nullptr);
    dbus_connection_flush(bus);
    dbus_message_unref(m);
    return ok;
}

// a connection of the test's own to the session bus, closed with it; null when there is none
struct TestBus {
    DBusConnection* bus = dbus_bus_get_private(DBUS_BUS_SESSION, nullptr);
    TestBus()
    {
        if (bus) dbus_connection_set_exit_on_disconnect(bus, FALSE);
    }
    ~TestBus()
    {
        if (!bus) return;
        dbus_connection_close(bus);
        dbus_connection_unref(bus);
    }
    TestBus(const TestBus&) = delete;
    TestBus& operator=(const TestBus&) = delete;
};

// A settings portal of the test's own, on the private bus: answers Read with what it holds, an error for the rest. On a
// connection of its own, which its thread alone reads and writes.
class FakePortal {
public:
    explicit FakePortal(std::map<std::string, json> settings) : held(std::move(settings))
    {
        if (!bus) return;
        owns = dbus_bus_request_name(bus, "org.freedesktop.portal.Desktop", DBUS_NAME_FLAG_DO_NOT_QUEUE, nullptr) == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER;
        serving = std::thread([this] {
            while (!stopping && dbus_connection_read_write(bus, 20))
                while (DBusMessage* m = dbus_connection_pop_message(bus)) {
                    answer(m);
                    dbus_message_unref(m);
                }
        });
    }
    ~FakePortal()
    {
        stopping = true;
        if (serving.joinable()) serving.join();
    }
    bool owns = false;

private:
    void answer(DBusMessage* call)
    {
        const char *group = nullptr, *key = nullptr;
        if (!dbus_message_is_method_call(call, "org.freedesktop.portal.Settings", "Read") || !dbus_message_get_args(call, nullptr, DBUS_TYPE_STRING, &group, DBUS_TYPE_STRING, &key, DBUS_TYPE_INVALID))
            return;
        const auto at = held.find(std::string(group) + " " + key);
        DBusMessage* reply = at == held.end() ? dbus_message_new_error(call, "org.freedesktop.portal.Error.NotFound", "not held") : dbus_message_new_method_return(call);
        if (at != held.end()) {
            DBusMessageIter it;
            dbus_message_iter_init_append(reply, &it);
            check(appendValue(it, at->second), "a held setting appended");
        }
        dbus_connection_send(bus, reply, nullptr);
        dbus_connection_flush(bus);
        dbus_message_unref(reply);
    }
    const TestBus connection;
    DBusConnection* const bus = connection.bus;
    const std::map<std::string, json> held;
    std::atomic<bool> stopping{ false };
    std::thread serving;
};

// the changes SettingsWatch tells of while `changes` are sent: sent again until the last one's patch is heard (the
// watch's match may not be on the bus yet when the first goes)
struct Change {
    const char* group;
    const char* key;
    json value;
};
static std::vector<json> heardWhile(DBusConnection* bus, const std::vector<Change>& changes, const json& last)
{
    std::mutex lock;
    std::vector<json> heard;
    {
        ooidget_app::SettingsWatch watching([&](const json& patch) {
            std::lock_guard g(lock);
            heard.push_back(patch);
        });
        using namespace std::chrono_literals;
        const auto until = std::chrono::steady_clock::now() + 5s;
        for (bool got = false; !got && std::chrono::steady_clock::now() < until; std::this_thread::sleep_for(50ms)) {
            for (const Change& c : changes) check(sendSetting(bus, c.group, c.key, c.value), "a setting sent");
            std::lock_guard g(lock);
            got = std::find(heard.begin(), heard.end(), last) != heard.end();
        }
    }   // (the watch stopped: nothing heard after this)
    return heard;
}

// The settings read at start from a portal, and a change sent on the session bus reaching SettingsWatch as the
// environment's patch. Only on a private bus: a signal on the desktop's own bus would reach every app on it, so a bus
// with a settings portal on it is refused.
static int watch()
{
    dbus_threads_init_default();   // (the test's portal answers on a thread of its own)
    const TestBus sender;
    DBusConnection* const bus = sender.bus;
    if (!bus) {
        std::fprintf(stderr, "FAILED: no session bus (run under dbus-run-session)\n");
        return 1;
    }
    if (dbus_bus_name_has_owner(bus, "org.freedesktop.portal.Desktop", nullptr)) {
        std::fprintf(stderr, "FAILED: this is a desktop's bus (a settings portal is on it): run under dbus-run-session\n");
        return 1;
    }
    size_t count = 0;
    {
        // (a desktop with GNOME's animations off and no standard motion setting)
        const FakePortal portal({ { "org.freedesktop.appearance color-scheme", 1u }, { "org.gnome.desktop.interface enable-animations", false } });
        check(portal.owns, "the test's portal on the private bus");
        const json& env = ooidget_app::systemEnvironment();
        check(env.value("dark", false) && env.value("reducedMotion", false), "read at start: dark, and reduced motion");
        const std::vector<json> heard = heardWhile(bus, { { "org.freedesktop.appearance", "accent-color", 7u }, { "org.freedesktop.appearance", "color-scheme", 2u } }, json{ { "dark", false } });
        check(!heard.empty() && heard.front() == json{ { "dark", false } }, "the change heard as the environment's patch, the unfollowed one not");
        const std::vector<json> motion = heardWhile(bus, { { "org.gnome.desktop.interface", "enable-animations", true } }, json{ { "reducedMotion", false } });
        check(!motion.empty() && motion.back() == json{ { "reducedMotion", false } }, "animations turned on: motion again");
        const std::vector<json> standard = heardWhile(bus, { { "org.freedesktop.appearance", "reduced-motion", 1u } }, json{ { "reducedMotion", true } });
        check(!standard.empty() && standard.back() == json{ { "reducedMotion", true } }, "the standard setting turned on");
        count = heard.size() + motion.size() + standard.size();
    }
    if (!failures) std::printf("platform --watch: all passed (%zu heard)\n", count);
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
    reducedMotion();
    windowPixels();
    environment();
    return failures ? 1 : 0;
}
