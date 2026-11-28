// SPDX-FileCopyrightText: The OoidOS Contributors
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "Rect.h"
#include <array>
#include <cstdint>

namespace ooidget_ui::prim {
using ooidget::Rect;
enum class Kind { Quad, Shadow, Glyph };

// Ordered paint in canvas units. Glyph source rectangles are in atlas texels.
struct Primitive {
    Rect box;
    std::array<float, 4> radii{};
    std::array<float, 4> color{};   // Premultiplied RGBA.
    Rect source;
    float outer = 0, inner = 0;   // Signed distances delimiting a border.
    float sigma = 0;
    Kind kind = Kind::Quad;
    bool border = false;
};

inline std::array<float, 4> color(uint32_t rgb, float alpha) { return { ((rgb >> 16) & 255) / 255.f * alpha, ((rgb >> 8) & 255) / 255.f * alpha, (rgb & 255) / 255.f * alpha, alpha }; }
}
