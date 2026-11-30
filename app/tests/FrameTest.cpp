// A window's own frame (oo_app_use_own_frame): what its root is told, what of the window its points are, and the look
// it copies from the desktop - corners, outline and shadow tiles. Headless windows: nothing shown.
#include "DesktopFrame.h"
#include "Headless.h"
#if defined(__linux__)
#include "win32ui_wayland.h"
#endif
#include <cstdlib>
#include <string>

using namespace headless;
using ooidget_app::DesktopFrame;
using ooidget_app::ShadowSize;
using win32ui::Shadow;

namespace {
// a root with a title bar that moves the window, a button in it, and a page below
constexpr const char* kBundle = R"({"components":{
  "knob":{"widget":{"size":[20,20],"layers":[{"shape":"rect","effects":[{"type":"fill","color":"#ffffff"}]}]}},
  "page":{"widget":{"size":[400,300],"minSize":[200,150],"regions":{"drag":[0,0,400,40]},"layers":[],
    "children":[{"use":"knob","frame":{"l":360,"t":10,"w":20,"h":20}}]}}}})";

OoWindow* open(OoApp* app)
{
    OoWindow* window = oo_window_new_headless(app, 400, 300, kBundle, "page");
    check(window != nullptr, "a headless page");
    if (!window) std::exit(1);
    layOut(app, window);
    return window;
}
// what of the window is at x, y (design units), as the window system asks
LRESULT partAt(OoWindow* window, float x, float y)
{
    const float s = GetDpiForWindow(window->hwnd) / 96.f;
    POINT p{ (LONG)std::lround(x * s), (LONG)std::lround(y * s) };
    ClientToScreen(window->hwnd, &p);
    return SendMessageW(window->hwnd, WM_NCHITTEST, 0, MAKELPARAM(p.x, p.y));
}

void systemFrameByDefault()
{
    OoApp* app = oo_app_new("frame", OOIDGET_APP_FONT);
    OoWindow* window = open(app);
    check(window->host.hostEnv.value("windowFrame", "") == "system", "by default the system's frame");
    check(!window->host.hostEnv.contains("windowActive"), "and nothing said of the window's state");
    check(partAt(window, 2, 150) == HTCLIENT, "its edges the system's");
    check(partAt(window, 100, 20) == HTCAPTION, "a drag region moves it");
    check(!oo_app_use_own_frame(app, 40), "an own frame refused with a window open");
    oo_window_close(window);
    check(!oo_app_use_own_frame(app, 0) && !oo_app_use_own_frame(nullptr, 40), "no title bar, or no app: refused");
    oo_app_free(app);
}

void ownFrame()
{
    OoApp* app = oo_app_new("frame", OOIDGET_APP_FONT);
    check(oo_app_use_own_frame(app, 40) != 0, "an own frame");
#if defined(__APPLE__)
    constexpr const char* kFrame = "overlay";
#else
    constexpr const char* kFrame = "app";
#endif
    check(std::string(oo_app_environment(app)).find(std::string("\"windowFrame\":\"") + kFrame) != std::string::npos, "the app's environment says so");
    OoWindow* window = open(app);
    const auto& env = window->host.hostEnv;
    check(env.value("windowFrame", "") == kFrame, "the root told it draws the title bar");
    check(env.value("windowActive", false) && !env.value("windowMaximised", true), "active, not maximised");
    SendMessageW(window->hwnd, WM_ACTIVATE, WA_INACTIVE, 0);
    check(!window->host.hostEnv.value("windowActive", true), "told it is inactive");
    SendMessageW(window->hwnd, WM_ACTIVATE, WA_ACTIVE, 0);
    check(window->host.hostEnv.value("windowActive", false), "and active again");
#if defined(__linux__)
    check(SendMessageW(window->hwnd, WM_NCCALCSIZE, TRUE, 0) == 0, "the whole window its client area");
    check(partAt(window, 2, 150) == HTLEFT && partAt(window, 398, 150) == HTRIGHT, "its side edges resize it");
    check(partAt(window, 200, 2) == HTTOP && partAt(window, 200, 298) == HTBOTTOM, "its top and bottom");
    check(partAt(window, 2, 2) == HTTOPLEFT && partAt(window, 398, 298) == HTBOTTOMRIGHT, "its corners");
    check(partAt(window, 100, 20) == HTCAPTION, "its title bar moves it");
    check(partAt(window, 370, 20) == HTCLIENT, "a button in the title bar is the root's");
    check(partAt(window, 200, 150) == HTCLIENT, "and the page");
#endif
    oo_window_close(window);
    check(oo_app_set_environment(app, R"({"windowFrame":"system"})") != 0, "an override");
    window = open(app);
    check(window->host.hostEnv.value("windowFrame", "") == "system", "the app's override over its own frame");
    oo_window_close(window);
    oo_app_free(app);
}

#if defined(__linux__)
// KWin says it frames a full screen window (xdg-decoration's server side), drawing nothing: an own frame's stays the
// root's, with its buttons and its title bar; out of full screen, a frame the compositor insists on is its own
void compositorsWord()
{
    OoApp* app = oo_app_new("frame", OOIDGET_APP_FONT);
    check(oo_app_use_own_frame(app, 40) != 0, "an own frame");
    OoWindow* window = open(app);
    win32ui::frameConfigured(window->hwnd, true, true);
    window->refreshEnvironment();
    check(window->host.hostEnv.value("windowFrame", "") == "app", "full screen: the root still draws its title bar");
    check(!win32ui::windowState(window->hwnd).compositorFrame, "no frame of the compositor's: its window menu the app's to ask");
    check(partAt(window, 2, 150) == HTCLIENT, "full screen: no edge resizes it");
    check(partAt(window, 100, 20) == HTCAPTION, "full screen: its title bar as ever");
    win32ui::frameConfigured(window->hwnd, true, false);
    window->refreshEnvironment();
    check(window->host.hostEnv.value("windowFrame", "") == "system", "a frame insisted on is the system's");
    oo_window_close(window);
    oo_app_free(app);
}
#endif

void breezeSettings()
{
    const DesktopFrame plain = ooidget_app::breezeFrame("", "");
    check(plain.radius > 0 && plain.shadow == ShadowSize::Large && plain.strength == 255 && plain.outline, "Breeze's defaults");
    check(plain.shadowColour == ooidget_app::Colour{ 0, 0, 0 }, "a black shadow");
    const DesktopFrame set =
        ooidget_app::breezeFrame("[Windeco]\nShadowSize=ShadowNone\n[Common]\r\nShadowSize=ShadowSmall\r\nShadowStrength=128\nShadowColor=1,2,3\nOutlineEnabled=false\nRoundedCorners=false\n",
                                 "[Colors:View]\nBackgroundNormal=1,1,1\n[Colors:Window]\nBackgroundNormal=32,35,38\nForegroundNormal=252,252,252\n");
    check(set.shadow == ShadowSize::Small && set.strength == 128 && set.shadowColour == ooidget_app::Colour{ 1, 2, 3 }, "the shadow as set, from [Common]");
    check(!set.outline && set.radius == 0, "no outline, square corners");
    check(set.outlineColour == ooidget_app::Colour{ 76, 78, 81 }, "the outline a fifth of the text colour over the window's");
    check(ooidget_app::breezeFrame("[Common]\nShadowStrength=3\nShadowSize=Huge\n", "").strength == 25, "a strength held to Breeze's range");
}

uint32_t alpha(uint32_t pixel) { return pixel >> 24; }
// a tile's pixel
uint32_t at(const Shadow& s, Shadow::Tile tile, int x, int y) { return s.tiles[tile].pixels[(size_t)y * s.tiles[tile].width + x]; }

void shadowTiles()
{
    DesktopFrame frame = ooidget_app::breezeFrame("", "");
    const win32ui::FrameShape shape = ooidget_app::frameShape(frame);
    check(shape.radius == frame.radius && shape.active && shape.inactive, "a shape of two shadows");
    if (!shape.active || !shape.inactive) return;
    const Shadow& s = *shape.active;
    check(s.left == 60 && s.right == 60 && s.top == 48 && s.bottom == 72, "Large reaches 60 past the sides, 48 above, 72 below");
    for (const auto& tile : s.tiles) check(tile.width > 0 && tile.height > 0 && tile.pixels.size() == (size_t)tile.width * tile.height, "every tile filled");
    check(s.tiles[Shadow::Top].width == 1 && s.tiles[Shadow::Left].height == 1, "edges one unit long, stretched");
    check(s.tiles[Shadow::TopLeft].height == s.tiles[Shadow::Top].height && s.tiles[Shadow::TopLeft].width == s.tiles[Shadow::Left].width, "tiles meet");
    const int bottom = s.tiles[Shadow::Bottom].height, edge = bottom - s.bottom;   // (the window's edge in that tile)
    check(alpha(at(s, Shadow::Bottom, 0, edge - 2)) == 0, "nothing under the window");
    check(at(s, Shadow::Bottom, 0, edge) == 0xffc6c8c9u, "the outline next to it, opaque, in its colour (the light scheme's)");
}

void shadowStrength()
{
    const win32ui::FrameShape shape = ooidget_app::frameShape(ooidget_app::breezeFrame("", ""));
    if (!shape.active || !shape.inactive) return;
    const Shadow& s = *shape.active;
    const int bottom = s.tiles[Shadow::Bottom].height, edge = bottom - s.bottom;
    // (Breeze's own, measured in a KWin capture: its Large shadow's alpha at the first pixels below and beside a window)
    const int below = alpha(at(s, Shadow::Bottom, 0, edge + 1)), beside = alpha(at(s, Shadow::Left, s.left - 2, 0));
    check(below > 130 && below < 150 && beside > 90 && beside < 110, "as strong as Breeze's below and beside");
    for (int y = edge + 2; y < bottom; ++y) check(alpha(at(s, Shadow::Bottom, 0, y)) <= alpha(at(s, Shadow::Bottom, 0, y - 1)), "fading outwards");
    check(alpha(at(s, Shadow::Bottom, 0, bottom - 1)) <= 2, "gone at its reach");
    const int faint = alpha(at(*shape.inactive, Shadow::Bottom, 0, edge + 1));
    check(faint > below / 2 - 12 && faint < below / 2 + 12, "an inactive window's half as strong");
}

void outlineAlone()
{
    DesktopFrame frame = ooidget_app::breezeFrame("", "");
    frame.shadow = ShadowSize::None;
    const auto none = ooidget_app::frameShape(frame);
    check(none.active && none.active->left == 1 && alpha(at(*none.active, Shadow::Left, 0, 0)) == 255, "no shadow: the outline alone");
    frame.outline = false;
    check(!ooidget_app::frameShape(frame).active, "nor outline: nothing");
    DesktopFrame gnome = ooidget_app::desktopFrame("gnome");
    check(gnome.radius == 12 && !ooidget_app::frameShape(gnome).active, "GNOME's: corners, no shadow of ours");
}

void corners()
{
    std::vector<uint32_t> px(20 * 12, 0xff804020u);
    win32ui::cutCorners(px.data(), 20, 12, 5);
    check(px[0] == 0 && px[19] == 0 && px[11 * 20] == 0 && px[11 * 20 + 19] == 0, "the four corners cut");
    check(px[5] == 0xff804020u && px[5 * 20] == 0xff804020u && px[6 * 20 + 10] == 0xff804020u, "the rest kept");
    const uint32_t edge = px[1 * 20 + 1];
    check(alpha(edge) > 0 && alpha(edge) < 255 && ((edge >> 16) & 0xff) <= alpha(edge), "the circle's edge faded, premultiplied");
    check(px[20 + 1] == px[20 + 18] && px[20 + 1] == px[10 * 20 + 1], "alike in each corner");
    std::vector<uint32_t> square(4, 0xffffffffu);
    win32ui::cutCorners(square.data(), 2, 2, 0);
    check(square[0] == 0xffffffffu, "no radius: nothing cut");
}
}

int main()
{
    systemFrameByDefault();
    ownFrame();
#if defined(__linux__)
    compositorsWord();
#endif
    breezeSettings();
    shadowTiles();
    shadowStrength();
    outlineAlone();
    corners();
    if (!failures) std::printf("ooidget_app frame: all passed\n");
    return failures ? 1 : 0;
}
