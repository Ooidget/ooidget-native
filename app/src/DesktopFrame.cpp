#include "DesktopFrame.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>

namespace ooidget_app {
namespace {
// (Breeze's corner radius at the default interface font, and libadwaita's)
constexpr float kBreezeRadius = 8, kGnomeRadius = 12, kOtherRadius = 8;
constexpr float kOutlineMix = .2f;   // (Breeze's medium outline: that much of the text colour over the window's)
// Breeze casts its shadow from a box this far inside the window
constexpr float kShadowOverlap = 3;
constexpr float kInactive = .5f;

// a key's value in an INI file's group ("[Common]"), "" when it has none
std::string setting(const std::string& ini, std::string_view group, std::string_view key)
{
    bool inGroup = false;
    for (size_t from = 0; from < ini.size();) {
        size_t end = ini.find('\n', from);
        if (end == std::string::npos) end = ini.size();
        std::string_view line(ini.data() + from, end - from);
        from = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty() && line.front() == '[') inGroup = line == group;
        else if (inGroup && line.size() > key.size() && line.starts_with(key) && line[key.size()] == '=') return std::string(line.substr(key.size() + 1));
    }
    return {};
}
Colour colourOr(const std::string& text, Colour otherwise)
{
    Colour c;
    return std::sscanf(text.c_str(), "%d,%d,%d", &c.r, &c.g, &c.b) == 3 ? Colour{ std::clamp(c.r, 0, 255), std::clamp(c.g, 0, 255), std::clamp(c.b, 0, 255) } : otherwise;
}
ShadowSize shadowSizeOf(const std::string& name)
{
    static constexpr std::pair<std::string_view, ShadowSize> kSizes[] = { { "ShadowNone", ShadowSize::None },
                                                                          { "ShadowSmall", ShadowSize::Small },
                                                                          { "ShadowMedium", ShadowSize::Medium },
                                                                          { "ShadowLarge", ShadowSize::Large },
                                                                          { "ShadowVeryLarge", ShadowSize::VeryLarge } };
    for (const auto& [n, size] : kSizes)
        if (n == name) return size;
    return ShadowSize::Large;
}

// Breeze's shadows (its decoration's table): two Gaussians, each a box moved down and blurred to half its radius
struct Cast { float down, radius, opacity; };
struct Casts {
    float offset;   // (both moved down this much)
    std::array<Cast, 2> casts;
};
constexpr Casts kCasts[] = { { 0, { { { 0, 0, 0 }, { 0, 0, 0 } } } },
                             { 4, { { { 0, 16, 1.f }, { -2, 8, .4f } } } },
                             { 8, { { { 0, 32, .9f }, { -4, 16, .3f } } } },
                             { 12, { { { 0, 48, .8f }, { -6, 24, .2f } } } },
                             { 16, { { { 0, 64, .7f }, { -8, 32, .1f } } } } };

float normalBelow(float t) { return .5f * std::erfc(-t / std::sqrt(2.f)); }
// how much of a pixel centred (x, y) lies inside the box 0, 0, side, side with corners of radius r, grown by `grown`
float inside(float x, float y, float side, float r, float grown)
{
    const float half = side / 2 + grown, round = r > 0 ? r + grown : 0;
    const float qx = std::abs(x - side / 2) - (half - round), qy = std::abs(y - side / 2) - (half - round);
    const float outside = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - round;
    return std::clamp(.5f - outside, 0.f, 1.f);
}

// The picture a shadow's tiles are cut from: round a square window of `side` units - corners deep enough that its middle
// row and column are as any longer edge's - reaching left, top, right and bottom past it
struct Picture {
    const DesktopFrame& frame;
    float strength;
    int side = 0, left = 0, top = 0, right = 0, bottom = 0;

    // a pixel, premultiplied ARGB, its centre at (x, y) from the window's top left
    uint32_t pixel(float x, float y) const
    {
        const float window = inside(x, y, (float)side, frame.radius, 0);
        const float edged = frame.outline ? inside(x, y, (float)side, frame.radius, 1) : window;
        float clear = 1;
        const Casts& casts = kCasts[(int)frame.shadow];
        for (const Cast& c : casts.casts) {
            if (!c.opacity) continue;
            const float sigma = c.radius / 2, from = kShadowOverlap, to = side - kShadowOverlap, down = casts.offset + c.down;
            const float across = normalBelow((x - from) / sigma) - normalBelow((x - to) / sigma);
            const float along = normalBelow((y - from - down) / sigma) - normalBelow((y - to - down) / sigma);
            clear *= 1 - strength * c.opacity * across * along;
        }
        const float shade = (1 - clear) * (1 - edged), line = edged - window;
        auto channel = [&](int shadow, int outline) { return (uint32_t)std::lround(shadow * shade + outline * line); };
        const Colour& s = frame.shadowColour;
        const Colour& o = frame.outlineColour;
        return channel(255, 255) << 24 | channel(s.r, o.r) << 16 | channel(s.g, o.g) << 8 | channel(s.b, o.b);
    }
    win32ui::ShadowTile cut(int x, int y, int w, int h) const
    {
        win32ui::ShadowTile tile{ w, h, {} };
        tile.pixels.reserve((size_t)w * h);
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) tile.pixels.push_back(pixel(x + i - left + .5f, y + j - top + .5f));
        return tile;
    }
};

std::shared_ptr<const win32ui::Shadow> shadowOf(const DesktopFrame& frame, float strength)
{
    if (frame.shadow == ShadowSize::None && !frame.outline) return nullptr;
    const Casts& casts = kCasts[(int)frame.shadow];
    // (how far the wider Gaussian can be seen from its box: two and a half sigmas)
    const int reach = std::max(1, (int)std::ceil(1.25f * casts.casts[0].radius)), offset = (int)casts.offset;
    const int corner = std::max(reach + offset + (int)kShadowOverlap, (int)std::ceil(frame.radius) + 1);
    Picture p{ frame, strength, 2 * corner + 1, reach, std::max(1, reach - offset), reach, reach + offset };
    const int xs[] = { 0, p.left + corner, p.left + corner + 1, p.left + p.side + p.right };
    const int ys[] = { 0, p.top + corner, p.top + corner + 1, p.top + p.side + p.bottom };
    // each tile's column and row of three, in the protocol's order
    static constexpr std::pair<int, int> kAt[win32ui::Shadow::Count] = { { 0, 1 }, { 0, 0 }, { 1, 0 }, { 2, 0 }, { 2, 1 }, { 2, 2 }, { 1, 2 }, { 0, 2 } };
    auto shadow = std::make_shared<win32ui::Shadow>();
    for (int i = 0; i < win32ui::Shadow::Count; ++i) {
        const auto [c, r] = kAt[i];
        shadow->tiles[i] = p.cut(xs[c], ys[r], xs[c + 1] - xs[c], ys[r + 1] - ys[r]);
    }
    shadow->left = p.left;
    shadow->top = p.top;
    shadow->right = p.right;
    shadow->bottom = p.bottom;
    return shadow;
}

std::string configFile(const char* name)
{
    const char* config = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    const std::string folder = config && *config ? config : home ? std::string(home) + "/.config" : std::string();
    std::ifstream in(folder + "/" + name, std::ios::binary);
    return in ? std::string(std::istreambuf_iterator<char>(in), {}) : std::string();
}
}

DesktopFrame breezeFrame(const std::string& breezerc, const std::string& kdeglobals)
{
    auto common = [&](const char* key) { return setting(breezerc, "[Common]", key); };
    DesktopFrame frame;
    frame.radius = common("RoundedCorners") == "false" ? 0 : kBreezeRadius;
    frame.shadow = shadowSizeOf(common("ShadowSize"));
    const std::string strength = common("ShadowStrength");
    if (!strength.empty()) frame.strength = std::clamp(std::atoi(strength.c_str()), 25, 255);
    frame.shadowColour = colourOr(common("ShadowColor"), {});
    frame.outline = common("OutlineEnabled") != "false";
    const Colour back = colourOr(setting(kdeglobals, "[Colors:Window]", "BackgroundNormal"), { 239, 240, 241 });
    const Colour text = colourOr(setting(kdeglobals, "[Colors:Window]", "ForegroundNormal"), { 35, 38, 41 });
    auto mix = [](int a, int b) { return (int)std::lround(a + (b - a) * kOutlineMix); };
    frame.outlineColour = { mix(back.r, text.r), mix(back.g, text.g), mix(back.b, text.b) };
    return frame;
}

DesktopFrame desktopFrame(const std::string& desktop)
{
    if (desktop == "kde") return breezeFrame(configFile("breezerc"), configFile("kdeglobals"));
    DesktopFrame frame;
    frame.radius = desktop == "gnome" ? kGnomeRadius : kOtherRadius;
    return frame;
}

win32ui::FrameShape frameShape(const DesktopFrame& frame)
{
    const float strength = frame.strength / 255.f;
    return { frame.radius, shadowOf(frame, strength), shadowOf(frame, strength * kInactive) };
}

}
