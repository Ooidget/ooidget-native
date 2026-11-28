// SPDX-FileCopyrightText: The OoidOS Contributors
// SPDX-License-Identifier: Apache-2.0
#include "SceneGles.h"
#include <cstddef>
#include <cstdio>

namespace d2dshim::gpu {
namespace {
constexpr char vertex[] = R"(#version 300 es
layout(location=0) in vec4 box;
layout(location=1) in vec4 clipBox;
layout(location=2) in vec4 radii;
layout(location=3) in vec4 color;
layout(location=4) in vec4 source;
layout(location=5) in vec4 effect;
uniform vec2 viewport;
flat out vec4 bounds, clip, corners, ink, params;
out vec2 uv;
void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    float pad = effect.w == 2.0 ? 0.0 :
        1.0 + (effect.w == 1.0 ? 3.0 * effect.z : max(effect.x, 0.0));
    vec2 at = box.xy - pad + corner * (box.zw + 2.0 * pad);
    gl_Position = vec4(2.0 * at / viewport - 1.0, 0.0, 1.0);
    bounds = box;
    clip = clipBox;
    corners = radii;
    ink = color;
    params = effect;
    uv = source.xy + corner * source.zw;
})";

constexpr char fragment[] = R"(#version 300 es
precision highp float;
flat in vec4 bounds, clip, corners, ink, params;
in vec2 uv;
uniform highp sampler2D atlas;
out vec4 pixel;

float roundedBox(vec2 p, vec2 halfSize) {
    float radius = p.y < 0.0 ?
        (p.x < 0.0 ? corners.x : corners.y) :
        (p.x < 0.0 ? corners.w : corners.z);
    vec2 q = abs(p) - halfSize + radius;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

void main() {
    vec2 at = gl_FragCoord.xy;
    vec2 clipDistance = min(at - clip.xy, clip.xy + clip.zw - at);
    float mask = clamp(clipDistance.x + 0.5, 0.0, 1.0) *
                 clamp(clipDistance.y + 0.5, 0.0, 1.0);
    if (params.w == 2.0) {
        pixel = mask * ink * texelFetch(atlas, ivec2(uv), 0).r;
        return;
    }
    vec2 halfSize = bounds.zw * 0.5;
    float distance = roundedBox(at - bounds.xy - halfSize, halfSize);
    float coverage = clamp(0.5 + params.x - distance, 0.0, 1.0);
    if (params.w == 3.0)
        coverage -= clamp(0.5 + params.y - distance, 0.0, 1.0);
    if (params.w == 1.0) {
        // Approximate the Gaussian edge integral. Opposing edges bound the
        // coverage of small shapes, which cannot reach full shadow opacity.
        float scale = 1.7 / params.z;
        vec2 delta = abs(at - bounds.xy - halfSize);
        vec2 farEdge = halfSize + delta;
        coverage = 1.0 / (1.0 + exp(scale * distance));
        coverage *= 1.0 - exp(-scale * farEdge.x);
        coverage *= 1.0 - exp(-scale * farEdge.y);
    }
    pixel = mask * ink * coverage;
})";

GLuint compile(GLenum kind, const char* source)
{
    GLuint shader = glCreateShader(kind);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return shader;
    char log[1024]{};
    glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    std::fprintf(stderr, "ooidget-ui: scene shader compile failed: %s\n", log);
    glDeleteShader(shader);
    return 0;
}
}

bool SceneGles::ready()
{
    if (attempted) return program != 0;
    attempted = true;
    const GLuint v = compile(GL_VERTEX_SHADER, vertex), f = compile(GL_FRAGMENT_SHADER, fragment);
    GLuint linked = glCreateProgram();
    if (v && f) {
        glAttachShader(linked, v);
        glAttachShader(linked, f);
        glLinkProgram(linked);
    }
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(linked, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(linked);
        return false;
    }
    program = linked;
    viewport = glGetUniformLocation(program, "viewport");
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &buffer);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    const size_t offsets[] = { offsetof(SceneInstance, box),   offsetof(SceneInstance, clip),   offsetof(SceneInstance, radii),
                               offsetof(SceneInstance, color), offsetof(SceneInstance, source), offsetof(SceneInstance, effect) };
    for (GLuint i = 0; i < std::size(offsets); ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(SceneInstance), reinterpret_cast<void*>(offsets[i]));
        glVertexAttribDivisor(i, 1);
    }
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glGenTextures(1, &atlas);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlas);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, atlasSize, atlasSize);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (vao && buffer && atlas && glGetError() == GL_NO_ERROR) return true;
    std::fprintf(stderr, "ooidget-ui: scene GLES resources unavailable\n");
    glDeleteTextures(1, &atlas);
    glDeleteBuffers(1, &buffer);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(program);
    program = 0;
    return false;
}

void SceneGles::upload(int x, int y, int width, int height, int stride, const unsigned char* pixels) const
{
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlas);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, stride);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, GL_RED, GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void SceneGles::draw(std::span<const SceneInstance> instances, int width, int height) const
{
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(program);
    glUniform2f(viewport, (float)width, (float)height);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, atlas);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, instances.size_bytes(), instances.data(), GL_STREAM_DRAW);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)instances.size());
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
}
}
