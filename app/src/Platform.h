// The system the app runs on, as the spec's environment gives it to components (expressions.md, "The environment"):
// env.platform, env.desktop and env.windowButtons - so a window's own buttons follow the system's conventions.
#pragma once
#include <nlohmann/json.hpp>
#include <string>

namespace ooidget_app {

// { platform, desktop, windowButtons? } for the system this build runs on, read once
const nlohmann::json& systemEnvironment();

// GNOME's button-layout setting ("appmenu:minimize,maximize,close") as windowButtons: the side with a button, and the
// buttons from the window's edge inwards; null when it names none
nlohmann::json buttonsFromLayout(const std::string& layout);

}
