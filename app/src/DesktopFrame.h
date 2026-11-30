// What the desktop's own windows look like at their frame - corners, outline, shadow - for a window that draws its own on
// Linux (oo_app_use_own_frame): KDE's as Breeze is set (breezerc, kdeglobals), made into the corners' radius and the
// shadow tiles the compositor is given (compat/FrameShape.h).
#pragma once
#include "FrameShape.h"
#include <string>

namespace ooidget_app {

struct Colour {
    int r = 0, g = 0, b = 0;
    bool operator==(const Colour&) const = default;
};
// breezerc's ShadowSize, in its order
enum class ShadowSize { None, Small, Medium, Large, VeryLarge };
struct DesktopFrame {
    float radius = 0;   // (the corners')
    ShadowSize shadow = ShadowSize::None;
    int strength = 255;   // (the shadow's, 25 to 255)
    Colour shadowColour;
    bool outline = false;   // (a line 1 unit wide round the window)
    Colour outlineColour;
};

// KDE's: Breeze's settings (breezerc's [Common], its defaults where unset) and the colour scheme's window colours
// (kdeglobals' [Colors:Window], of which the outline is a mix) - each file's text, "" for none
DesktopFrame breezeFrame(const std::string& breezerc, const std::string& kdeglobals);
// the session's: desktop as env.desktop names it; KDE's from its files in the user's configuration folder, GNOME's
// corners (its shadow is its apps' own to draw: none here), else small corners
DesktopFrame desktopFrame(const std::string& desktop);
// the frame's corners and shadows, an inactive window's shadow half as strong (as Breeze's is)
win32ui::FrameShape frameShape(const DesktopFrame& frame);

}
