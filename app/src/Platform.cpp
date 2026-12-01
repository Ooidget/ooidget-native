#include "Platform.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#if defined(__linux__)
#include <dbus/dbus.h>
#endif

namespace ooidget_app {
using json = nlohmann::json;

namespace {
constexpr const char* kWmGroup = "org.gnome.desktop.wm.preferences";
constexpr const char* kAppearanceGroup = "org.freedesktop.appearance";
constexpr unsigned kPrefersDark = 1;   // (the portal's color-scheme: 0 no preference, 1 dark, 2 light)

std::vector<std::string> split(const std::string& s, char by)
{
    std::vector<std::string> out;
    size_t from = 0;
    for (size_t at = s.find(by); at != std::string::npos; from = at + 1, at = s.find(by, from)) out.push_back(s.substr(from, at - from));
    out.push_back(s.substr(from));
    return out;
}
// (GNOME's names as the spec's)
std::string buttonName(const std::string& gnome)
{
    if (gnome == "close") return "close";
    if (gnome == "minimize") return "minimise";
    if (gnome == "maximize") return "maximise";
    return {};
}
json buttonsOf(const std::string& names)
{
    json out = json::array();
    for (const auto& n : split(names, ','))
        if (const std::string b = buttonName(n); !b.empty()) out.push_back(b);
    return out;
}

#if defined(__linux__)
constexpr const char* kPortalSettings = "org.freedesktop.portal.Settings";

// a private connection to the session bus, closed with it; null when there is none
struct SessionBus {
    DBusConnection* bus = nullptr;
    std::string why;   // (no bus: the reason)
    SessionBus()
    {
        // (libdbus's locks on before its first use: the app's thread reads settings here while SettingsWatch's listens)
        dbus_threads_init_default();
        DBusError err;
        dbus_error_init(&err);
        bus = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
        if (!bus) why = dbus_error_is_set(&err) ? err.message : "no session bus";
        dbus_error_free(&err);
        if (bus) dbus_connection_set_exit_on_disconnect(bus, FALSE);
    }
    ~SessionBus()
    {
        if (!bus) return;
        dbus_connection_close(bus);
        dbus_connection_unref(bus);
    }
    SessionBus(const SessionBus&) = delete;
    SessionBus& operator=(const SessionBus&) = delete;
};

// the value at it, its variants opened (the portal's Read answers a variant, older portals a variant in a variant): a
// string or an unsigned number - null for any other
json valueAt(DBusMessageIter it)
{
    while (dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_VARIANT) {
        DBusMessageIter inner;
        dbus_message_iter_recurse(&it, &inner);
        it = inner;
    }
    switch (dbus_message_iter_get_arg_type(&it)) {
    case DBUS_TYPE_STRING: {
        const char* s = nullptr;
        dbus_message_iter_get_basic(&it, &s);
        return s ? json(s) : json();
    }
    case DBUS_TYPE_UINT32: {
        dbus_uint32_t u = 0;
        dbus_message_iter_get_basic(&it, &u);
        return u;
    }
    default: return nullptr;
    }
}

// a setting the desktop's settings portal holds (org.freedesktop.portal.Settings.Read) - every desktop's portal answers
// GNOME's window-manager keys and the appearance group; null when there is no answer
json portalSetting(DBusConnection* bus, const char* group, const char* key)
{
    json value;
    DBusMessage* call = dbus_message_new_method_call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", kPortalSettings, "Read");
    if (call && dbus_message_append_args(call, DBUS_TYPE_STRING, &group, DBUS_TYPE_STRING, &key, DBUS_TYPE_INVALID)) {
        constexpr int kTimeoutMs = 500;   // (at start-up: a missing portal must not hold the window back)
        DBusError err;
        dbus_error_init(&err);
        if (DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, call, kTimeoutMs, &err)) {
            DBusMessageIter it;
            if (dbus_message_iter_init(reply, &it)) value = valueAt(it);
            dbus_message_unref(reply);
        }
        dbus_error_free(&err);
    }
    if (call) dbus_message_unref(call);
    return value;
}

std::string linuxDesktop()
{
    const char* d = std::getenv("XDG_CURRENT_DESKTOP");
    std::string first = d ? split(d, ':').front() : std::string();
    std::transform(first.begin(), first.end(), first.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return first;
}

json linuxEnvironment()
{
    json env = { { "platform", "linux" }, { "desktop", linuxDesktop() }, { "windowFrame", "system" } };
    if (const SessionBus session; session.bus) {
        env.merge_patch(settingPatch(kWmGroup, "button-layout", portalSetting(session.bus, kWmGroup, "button-layout")));
        env.merge_patch(settingPatch(kAppearanceGroup, "color-scheme", portalSetting(session.bus, kAppearanceGroup, "color-scheme")));
    }
    return env;
}

// SettingChanged (group, key, value) as the environment's patch: empty for another message, or a setting not followed
json changedSetting(DBusMessage* m)
{
    DBusMessageIter it;
    if (!dbus_message_is_signal(m, kPortalSettings, "SettingChanged") || !dbus_message_iter_init(m, &it)) return json::object();
    const json group = valueAt(it);
    if (!dbus_message_iter_next(&it)) return json::object();
    const json key = valueAt(it);
    if (!dbus_message_iter_next(&it) || !group.is_string() || !key.is_string()) return json::object();
    return settingPatch(group, key, valueAt(it));
}
#endif

json detect()
{
#if defined(__APPLE__)
    return { { "platform", "macos" }, { "desktop", "" }, { "windowFrame", "system" }, { "windowButtons", { { "side", "left" }, { "order", { "close", "minimise", "maximise" } } } } };
#elif defined(_WIN32)
    return { { "platform", "windows" }, { "desktop", "" }, { "windowFrame", "system" }, { "windowButtons", { { "side", "right" }, { "order", { "close", "maximise", "minimise" } } } } };
#elif defined(__linux__)
    return linuxEnvironment();
#else
    return { { "platform", "" }, { "desktop", "" }, { "windowFrame", "system" } };
#endif
}
}

json buttonsFromLayout(const std::string& layout)
{
    const size_t colon = layout.find(':');
    if (colon == std::string::npos) return nullptr;
    json left = buttonsOf(layout.substr(0, colon)), right = buttonsOf(layout.substr(colon + 1));
    if (!right.empty()) {
        std::reverse(right.begin(), right.end());   // (from the window's edge inwards)
        return { { "side", "right" }, { "order", right } };
    }
    if (!left.empty()) return { { "side", "left" }, { "order", left } };
    return nullptr;
}

json settingPatch(const std::string& group, const std::string& key, const json& value)
{
    if (group == kWmGroup && key == "button-layout" && value.is_string()) return { { "windowButtons", buttonsFromLayout(value.get<std::string>()) } };
    if (group == kAppearanceGroup && key == "color-scheme" && value.is_number_unsigned()) return { { "dark", value.get<unsigned>() == kPrefersDark } };
    return json::object();
}

ClientPixels clientPixels(int w, int h, unsigned dpi)
{
    const double k = dpi / 96.0;
    return { (int)std::lround(w * k), (int)std::lround(h * k) };
}

ClientUnits coveringUnits(ClientPixels client, unsigned dpi)
{
    // (in integers: a quotient that is whole stays so, which a float's may not)
    const auto up = [dpi](int pixels) { return (int)(((long long)pixels * 96 + dpi - 1) / dpi); };
    return { up(client.w), up(client.h) };
}

const json& systemEnvironment()
{
    static const json env = detect();
    return env;
}

#if defined(__linux__)
SettingsWatch::SettingsWatch(Patch onPatch) : patch(std::move(onPatch))
{
    thread = std::thread([this] { run(); });
}

namespace {
void cannotListen(const std::string& why) { std::fprintf(stderr, "ooidget_app: the desktop's settings are not followed while the app runs (%s)\n", why.c_str()); }
}

void SettingsWatch::run()
{
    const SessionBus session;
    if (!session.bus) return cannotListen(session.why);
    DBusError err;
    dbus_error_init(&err);
    dbus_bus_add_match(session.bus, "type='signal',interface='org.freedesktop.portal.Settings',member='SettingChanged'", &err);
    if (dbus_error_is_set(&err)) {
        cannotListen(err.message ? err.message : "its signal could not be matched");
        dbus_error_free(&err);
        return;
    }
    constexpr int kPollMs = 100;   // (how soon the watch sees it is to stop)
    while (!stopping && dbus_connection_read_write(session.bus, kPollMs)) {
        while (DBusMessage* m = dbus_connection_pop_message(session.bus)) {
            const json change = changedSetting(m);
            dbus_message_unref(m);
            if (!change.empty() && !stopping) patch(change);
        }
    }
}
#else
SettingsWatch::SettingsWatch(Patch onPatch) : patch(std::move(onPatch)) {}
void SettingsWatch::run() {}
#endif

SettingsWatch::~SettingsWatch()
{
    stopping = true;
    if (thread.joinable()) thread.join();
}

}
