// The app's own files, built into its program as resources (the app provides these - its build writes the resource
// script and its index): its icons, its wordmark and its fonts. Nothing installed beside the program, nothing to lose.
#pragma once
#include <string_view>

namespace assets {
/// An SVG by its file name without `.svg` ("repeat", "wordmark"); empty when it isn't built in.
std::string_view svg(std::wstring_view name);
/// InterVariable.ttf; empty when it isn't built in (a test or tool without the resources).
std::string_view font();
/// the handwritten face for labels (Permanent Marker); empty when it isn't built in.
std::string_view labelFont();
/// a squared display face for devices' screens (Michroma: face(L"Michroma")); empty when it isn't built in.
std::string_view displayFont();
/// a built-in image (a front's picture: "<name>" PNG bytes); empty when it isn't built in.
std::string_view image(std::wstring_view name);
}
