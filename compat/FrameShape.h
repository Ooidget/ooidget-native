// The shape of a window that draws its own frame on Linux: its rounded corners, cut out of its frames, and the shadow
// the compositor draws around it from tiles the window gives (KWin's org_kde_kwin_shadow). Plain data and pixels: used
// by compat/win32ui_wayland.cpp, made by an app (app/src/DecorationShadow.cpp), tested with no display.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace win32ui {

// premultiplied ARGB (a uint32_t a pixel), a pixel a surface unit
struct ShadowTile {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;
};
// A shadow: its eight tiles in the protocol's order, and how far it reaches past each of the window's edges (surface
// units). The corners lie at the outer box's corners, the edges stretched between them.
struct Shadow {
    enum Tile { Left, TopLeft, Top, TopRight, Right, BottomRight, Bottom, BottomLeft, Count };
    std::array<ShadowTile, Count> tiles;
    int left = 0, top = 0, right = 0, bottom = 0;
};
// A frame's shape while the window floats: neither maximised, full screen nor tiled (then square and without a shadow).
// Its corners' radius (surface units), and its shadow while it is active and while it is not (null: none).
struct FrameShape {
    float radius = 0;
    std::shared_ptr<const Shadow> active, inactive;
};

// how much of the pixel whose centre is (dx, dy) from a corner's circle centre, both towards that corner, lies inside a
// circle of radius r: 1 inside, 0 outside, the edge's pixels by their distance
inline float cornerCoverage(float dx, float dy, float r) { return std::clamp(r + .5f - std::hypot(dx, dy), 0.f, 1.f); }

// the corners of a w x h frame of premultiplied pixels rounded to a radius (pixels): each pixel there faded by how much of it
// lies inside the corner's circle
inline void cutCorners(uint32_t* pixels, unsigned w, unsigned h, float radius)
{
    const float r = std::min({ radius, w / 2.f, h / 2.f });
    if (!(r > 0)) return;
    const unsigned n = (unsigned)std::ceil(r);
    for (unsigned y = 0; y < n; ++y)
        for (unsigned x = 0; x < n; ++x) {
            const float cover = cornerCoverage(std::max(0.f, r - x - .5f), std::max(0.f, r - y - .5f), r);
            if (cover >= 1) continue;
            const uint32_t k = (uint32_t)std::lround(cover * 255);
            for (const size_t at : { (size_t)y * w + x, (size_t)y * w + (w - 1 - x), (size_t)(h - 1 - y) * w + x, (size_t)(h - 1 - y) * w + (w - 1 - x) }) {
                const uint32_t p = pixels[at];
                auto faded = [&](int shift) { return ((((p >> shift) & 0xff) * k + 127) / 255) << shift; };
                pixels[at] = faded(24) | faded(16) | faded(8) | faded(0);
            }
        }
}

}
