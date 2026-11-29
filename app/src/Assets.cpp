// The canvas's assets (Assets.h), as an app of ooidget_app gives them: its UI face, and the few icons the kit's chrome
// draws by name (Lucide's minus, x, check).
#include "Assets.h"
#include "App.h"
#include <string>

namespace assets {
namespace {
constexpr const char* kHead = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" "
                              "stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">";
}
std::string_view svg(std::wstring_view name)
{
    static const std::string minus = std::string(kHead) + "<path d=\"M5 12h14\" /></svg>";
    static const std::string x = std::string(kHead) + "<path d=\"M18 6 6 18\" /><path d=\"m6 6 12 12\" /></svg>";
    static const std::string check = std::string(kHead) + "<path d=\"M20 6 9 17l-5-5\" /></svg>";
    if (name == L"minus") return minus;
    if (name == L"x") return x;
    if (name == L"check") return check;
    return {};
}
std::string_view font() { return OoApp::current ? std::string_view(OoApp::current->uiFont) : std::string_view(); }
std::string_view labelFont() { return {}; }
std::string_view displayFont() { return {}; }
std::string_view image(std::wstring_view) { return {}; }
}
