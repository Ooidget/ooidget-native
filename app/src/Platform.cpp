#include "Platform.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <vector>
#if defined(__linux__)
#include <dbus/dbus.h>
#endif

namespace ooidget_app {
using json = nlohmann::json;

namespace {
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
// a string the desktop's settings portal holds (org.freedesktop.portal.Settings.Read) - every desktop's portal answers
// GNOME's window-manager keys; empty when there is no session bus or no answer
std::string portalSetting(const char* group, const char* key)
{
    DBusError err;
    dbus_error_init(&err);
    DBusConnection* bus = dbus_bus_get_private(DBUS_BUS_SESSION, &err);
    if (!bus) {
        dbus_error_free(&err);
        return {};
    }
    dbus_connection_set_exit_on_disconnect(bus, FALSE);
    std::string value;
    DBusMessage* call = dbus_message_new_method_call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "Read");
    if (call && dbus_message_append_args(call, DBUS_TYPE_STRING, &group, DBUS_TYPE_STRING, &key, DBUS_TYPE_INVALID)) {
        constexpr int kTimeoutMs = 500;   // (at start-up: a missing portal must not hold the window back)
        if (DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, call, kTimeoutMs, &err)) {
            DBusMessageIter it, variant;
            dbus_message_iter_init(reply, &it);
            // (the answer is a variant, older portals a variant in a variant)
            while (dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_VARIANT) {
                dbus_message_iter_recurse(&it, &variant);
                it = variant;
            }
            if (dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_STRING) {
                const char* s = nullptr;
                dbus_message_iter_get_basic(&it, &s);
                if (s) value = s;
            }
            dbus_message_unref(reply);
        }
    }
    if (call) dbus_message_unref(call);
    dbus_error_free(&err);
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
    return value;
}

std::string linuxDesktop()
{
    const char* d = std::getenv("XDG_CURRENT_DESKTOP");
    std::string first = d ? split(d, ':').front() : std::string();
    std::transform(first.begin(), first.end(), first.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return first;
}
#endif

json detect()
{
#if defined(__APPLE__)
    return { { "platform", "macos" }, { "desktop", "" }, { "windowButtons", { { "side", "left" }, { "order", { "close", "minimise", "maximise" } } } } };
#elif defined(_WIN32)
    return { { "platform", "windows" }, { "desktop", "" }, { "windowButtons", { { "side", "right" }, { "order", { "close", "maximise", "minimise" } } } } };
#elif defined(__linux__)
    json env = { { "platform", "linux" }, { "desktop", linuxDesktop() } };
    if (json buttons = buttonsFromLayout(portalSetting("org.gnome.desktop.wm.preferences", "button-layout")); !buttons.is_null()) env["windowButtons"] = buttons;
    return env;
#else
    return { { "platform", "" }, { "desktop", "" } };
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

const json& systemEnvironment()
{
    static const json env = detect();
    return env;
}

}
