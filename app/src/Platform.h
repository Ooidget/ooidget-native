// The system the app runs on, as the spec's environment gives it to components (expressions.md, "The environment"):
// env.platform, env.desktop, env.windowButtons, env.dark, env.reducedMotion and env.windowFrame - so a window follows
// the system's conventions - and, where the system says when its settings change, those changes as they come.
#pragma once
#include <nlohmann/json.hpp>
#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace ooidget_app {

// { platform, desktop, windowFrame, windowButtons?, dark?, reducedMotion? } for the system this build runs on, read once.
// windowFrame "system": the system draws the window's frame - its title bar, buttons, edges and shadow, as the user set
// them - so a window draws no buttons of its own ("app": it must; a window says so where its frame is bare)
const nlohmann::json& systemEnvironment();

// GNOME's button-layout setting ("appmenu:minimize,maximize,close") as windowButtons: the side with a button, and the
// buttons from the window's edge inwards; null when it names none
nlohmann::json buttonsFromLayout(const std::string& layout);

// A window's client area of w x h design units (DIPs) in pixels at dpi (96: one pixel a unit), rounded to the nearest
// whole pixel: the size a window is made with (Win32's CreateWindowEx takes pixels at the DPI it starts at)
struct ClientPixels {
    int w, h;
    bool operator==(const ClientPixels&) const = default;
};
ClientPixels clientPixels(int w, int h, unsigned dpi);

// The fewest whole design units that cover a client area of `client` pixels at dpi - the last column and row in part
// past its edges where the pixels are no whole number of units (125%). A root's area: the core lays it out in whole units
// and centres it in what is left, which would show a line of whatever lies under it along an edge. (A root that scales or
// keeps an aspect is still centred in that area as the core fits it.)
struct ClientUnits {
    int w, h;
    bool operator==(const ClientUnits&) const = default;
};
ClientUnits coveringUnits(ClientPixels client, unsigned dpi);

// a desktop's settings as they are read: the settings portal's value for a group and key, null where it has none
using SettingRead = std::function<nlohmann::json(const std::string& group, const std::string& key)>;

// Whether the desktop asks for less motion (env.reducedMotion): what the first of these that is set says - the
// portal's appearance reduced-motion (1: it does), KDE's animation speed (0: animations off), GNOME's
// enable-animations (false: off). null when the desktop says nothing.
nlohmann::json reducedMotionOf(const SettingRead& read);

// a desktop setting (the settings portal's group, key and value) as the environment's members it changes - an empty
// object for one the environment does not follow: button-layout as windowButtons (null: none said), color-scheme as
// dark, and the motion settings as reducedMotion, decided by all of them: `read` gives the others as they are now
nlohmann::json settingPatch(const std::string& group, const std::string& key, const nlohmann::json& value, const SettingRead& read);

// The desktop's settings as they change, while it lives: each change the environment follows, as settingPatch gives it,
// told to onPatch on the watch's own thread. On Linux the settings portal's SettingChanged (every desktop's portal sends
// it: KDE's for kdeglobals and kwinrc, GNOME's for its keys); elsewhere nothing is watched (nothing there is read from
// the desktop's settings). One that cannot listen (no session bus, its match refused) says why on stderr, once, and
// the environment stays as it was read at start.
class SettingsWatch {
public:
    using Patch = std::function<void(const nlohmann::json&)>;
    explicit SettingsWatch(Patch onPatch);
    ~SettingsWatch();   // (stopped and joined: onPatch is never called after this returns)
    SettingsWatch(const SettingsWatch&) = delete;
    SettingsWatch& operator=(const SettingsWatch&) = delete;

private:
    void run();
    Patch patch;
    std::atomic<bool> stopping{ false };
    std::thread thread;
};

}
