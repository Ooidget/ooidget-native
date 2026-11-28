// ooidget-ui's own tests have no built-in icons or font (a project's assets::svg and assets::font give its own).
#include "Assets.h"

namespace assets {
std::string_view svg(std::wstring_view) { return {}; }
std::string_view font() { return {}; }
std::string_view labelFont() { return {}; }
std::string_view displayFont() { return {}; }
std::string_view image(std::wstring_view) { return {}; }
}
