#pragma once
// The Canvas's frame drawn by Skia (CanvasSkia.cpp, OOIDGET_UI_SKIA_FRAME): the renderer Chrome draws the web with - its
// blending, its anti-aliasing, its text (DirectWrite's faces, HarfBuzz's shaping, Skia's LCD filter) - on its CPU raster,
// as the parity tests run Chrome. The Canvas keeps its own state (transforms, clips, text formats) and hands each drawing
// here; without it (CanvasSkiaNone.cpp) the Canvas draws with Direct2D as before.
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ooidget_ui::skf {

struct Frame;
bool available();
Frame* create(int w, int h, bool alpha);   // (alpha: kept - premultiplied, read back as drawn; else opaque)
void destroy(Frame*);
void resize(Frame*, int w, int h);

// the current transform: a DIP to device map - m11 m12 m21 m22 dx dy (Direct2D's order) - times the device pixels a DIP
void matrix(Frame*, const float m[6], float scale);
void clear(Frame*, uint32_t rgb, float alpha);

void rect(Frame*, float x, float y, float w, float h, uint32_t rgb, float alpha, float radius);
void strokeRect(Frame*, float x, float y, float w, float h, uint32_t rgb, float alpha, float width, float radius);
void line(Frame*, float x0, float y0, float x1, float y1, uint32_t rgb, float alpha, float width);
void polygon(Frame*, const std::vector<float>& xy, uint32_t rgb, float alpha);
void polyline(Frame*, const std::vector<float>& xy, uint32_t rgb, float alpha, float width, bool roundCaps);
void ellipse(Frame*, float cx, float cy, float rx, float ry, uint32_t rgb, float alpha);
struct Stop {
    float pos;
    uint32_t rgb;
    float alpha;
};
void radial(Frame*, float cx, float cy, float rx, float ry, float fx, float fy, const std::vector<Stop>& stops);
void linear(Frame*, float x, float y, float w, float h, float x0, float y0, float x1, float y1, const std::vector<Stop>& stops, float radius);
void polygonLinear(Frame*, const std::vector<float>& xy, float x0, float y0, float x1, float y1, const std::vector<Stop>& stops);
void strokePolygon(Frame*, const std::vector<float>& xy, uint32_t rgb, float alpha, float width, bool roundJoins = false);   // (closed; roundJoins: as SVG's stroke-linejoin round)
void strokeEllipse(Frame*, float cx, float cy, float rx, float ry, uint32_t rgb, float alpha, float width);
void arc(Frame*, float cx, float cy, float radius, float fromDeg, float toDeg, uint32_t rgb, float alpha, float width, bool roundCaps);   // (0 up, clockwise)
void dashedRect(Frame*, float x, float y, float w, float h, uint32_t rgb, float alpha, float width, float radius, float dash, float gap, float offset);

// clips and layers, one stack: each push popped by pop()
void clipRect(Frame*, float x, float y, float w, float h, bool aa);
void clipRounded(Frame*, float x, float y, float w, float h, float radius);
void clipPath(Frame*, const std::vector<float>& xy);
void layer(Frame*, float alpha, const float* bounds /* x y w h, or null - clipped to it */);
// a group (layers.md, Blending): drawn into a transparent layer, then composited onto what is under it by a blend mode
// (Blend.h's Mode as a number; 0 source-over: an isolated group) - Skia's own, the W3C formulas Chrome blends with
void group(Frame*, int mode, const float* bounds /* x y w h, or null - clipped to it */);
// a backdrop (effects.md): the frame's pixels under the closed outline xy - and as far round it as the blur reaches - blurred
// by sigma device pixels (Skia's blur, Chrome's), put through the 4 x 5 colour matrix, laid back inside the outline. Not
// while a picture is recorded (it has no pixels): drawn straight then
void backdrop(Frame*, const std::vector<float>& xy, float sigma, const float matrix[20], float refract = 0, float refractWidth = 0);
// a filtered group (effects.md, Filters on the layer): what is drawn until pop, blurred by sigma device pixels and put through
// the matrix as one; clip (an outline, or empty): kept inside it
void filterGroup(Frame*, float sigma, const float matrix[20], const std::vector<float>& clip);   // (refraction in device pixels, 0 none)
void pop(Frame*);
void reset(Frame*);   // (a frame begun: its stack empty, no transform)
// a part's picture kept under a key: drawn when its version is the same (true), else recorded - what is drawn between
// beginKept and endKept - and drawn, kept for next time
bool drawKept(Frame*, const std::wstring& key, uint64_t version);
void beginKept(Frame*);
void endKept(Frame*, const std::wstring& key, uint64_t version, bool keep = true);   // (keep false: drawn, not kept - provisional)

// premultiplied BGRA pixels on device pixels (x, y), one texel each, nothing resampled
void devicePixels(Frame*, int x, int y, int w, int h, const uint32_t* px);
// premultiplied BGRA pixels stretched into a DIP rect (an image, a cached drawing's picture)
void image(Frame*, const uint32_t* px, int w, int h, float x, float y, float dw, float dh, float alpha, bool smooth);
// the part (sx sy sw sh, in its pixels) of an image into a DIP rect
void imagePart(Frame*, const uint32_t* px, int w, int h, float sx, float sy, float sw, float sh, float x, float y, float dw, float dh, float alpha, bool smooth);
// a rect filled with a tile repeated (size x size pixels, scale DIPs a pixel), anchored at (ax, ay)
void pattern(Frame*, const uint32_t* px, int size, float x, float y, float w, float h, float ax, float ay, float scale, float alpha);

// A privately loaded face for an alias, independent of the frame renderer's shared family cache.
struct FileTypeface;
std::shared_ptr<FileTypeface> loadFileTypeface(const void* bytes, size_t size);
// a font (a family name, a file added, its weight, width and variation axes) and a line of text on a baseline at (x, y)
struct Font {
    std::wstring family;
    int weight = 400;
    int stretch = 5;
    std::vector<std::pair<std::string, float>> axes;
    float size = 12;
    const FileTypeface* fileTypeface = nullptr;
    bool italic = false;   // (asked of a system family; a file typeface is the face it is)
};
void addFontFile(const std::wstring& path);
void addFontData(const void* bytes, size_t size, const std::vector<std::wstring>& aliases = {});   // (aliases: other names it answers to)
void defaultFamily(const std::wstring& family);   // (an added face drawn for a family neither added nor installed: the interface's)
void text(Frame*, const Font&, std::wstring_view s, float x, float baseline, uint32_t rgb, float alpha, bool lcd);
float advance(const Font&, std::wstring_view s);   // (its width as shaped here)

// the frame's pixels (BGRA, premultiplied or opaque)
void read(Frame*, std::vector<uint32_t>& out, unsigned& w, unsigned& h);
const uint32_t* pixels(Frame*, unsigned& w, unsigned& h);   // (the frame's pixels, in place: to be shown)

}
