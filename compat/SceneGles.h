// SPDX-FileCopyrightText: The OoidOS Contributors
// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../PrimitiveScene.h"
#include <GLES3/gl3.h>
#include <array>
#include <span>

namespace d2dshim::gpu {
struct SceneInstance {
    ooidget::Rect box, clip;
    std::array<float, 4> radii, color;
    ooidget::Rect source;
    std::array<float, 4> effect;   // Outer, inner, sigma, kind (3 is a border).
};

class SceneGles {
public:
    bool ready();
    void draw(std::span<const SceneInstance>, int width, int height) const;
    void upload(int x, int y, int width, int height, int stride, const unsigned char*) const;
    static constexpr int atlasSize = 1024;

private:
    bool attempted = false;
    GLuint program = 0, vao = 0, buffer = 0, atlas = 0;
    GLint viewport = -1;
};
}
