// The GPU path under d2dshim on Linux (NanoVG on OpenGL ES 3 through EGL, d2dshim_gl.cpp): d2dshim_gpu.h's contract, as
// macOS has it on Metal - a window's frame drawn on the graphics card (a framebuffer, presented through wayland-egl),
// while every other bitmap (the canvas's sprites aside: bitmap targets of a window drawing on the card are drawn there
// too) stays a CPU one, drawn by Cairo and uploaded once as it is drawn; px read back on demand. d2dshim_cairo.cpp sends
// a call here when its target is such a frame. OOIDGET_UI_GPU=0: everything on the CPU, as before.
//
// Coordinates here are the frame's pixels: each call carries its transform (DIPs, the world's, the DPI's) as Xf. Clips
// and layers are a stack per frame; what the GPU lacks (text, SVG, an even-odd fill of several figures, dashes) is drawn
// by Cairo into a patch and drawn as an image. A Target is an interface - a build without EGL / GLES (OOIDGET_UI_GL off)
// has no GPU path and makes none.
#pragma once
#include "win32/d2dshim.h"
#include "../PrimitiveScene.h"
#include <span>
#include <cstdint>
#include <vector>

namespace d2dshim::gpu {
struct Xf {
    // x' = a x + c y + tx, y' = b x + d y + ty.
    float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    bool positiveUniformScale() const { return b == 0 && c == 0 && a == d && a > 0; }
};
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool empty() const { return !(w > 0 && h > 0); }
};
struct Brush {   // a brush as it was used
    enum Kind { Solid, Linear, Radial, Bitmap } kind = Solid;
    D2D1_COLOR_F colour;
    float opacity = 1;
    Xf transform;
    D2D1_POINT_2F from, to;
    D2D1_POINT_2F centre;
    float rx = 0, ry = 0;
    ID2D1GradientStopCollection* stops = nullptr;
    ID2D1Bitmap1* bitmap = nullptr;
    bool wrap = false, nearest = false;
};
struct Shape {
    enum Kind { Rect, RoundedRect, Ellipse, Line } kind;
    float x = 0, y = 0, w = 0, h = 0, r = 0;
};   // (a line: from x, y to w, h; an ellipse: its box)
// A path as the Cairo shim keeps one: its ops, and their points (x, y: one a Move or a Line, three a Curve)
enum class Op : uint8_t { Move, Line, Curve, Close };
struct Path {
    const Op* ops = nullptr;
    size_t count = 0;
    const double* pts = nullptr;
};
struct Stroke {
    enum class Cap { Butt, Round, Square } cap = Cap::Butt;
    enum class Join { Miter, Round, Bevel } join = Join::Miter;
    float width = 1, miter = 10;
};
struct Sprite {
    Rect dest, src;   // (src: the bitmap's pixels)
    D2D1_COLOR_F colour;
    Xf xf;   // (to the frame's pixels)
};
// drawing: blend 0 normal, 1 add, 2 copy; aa: antialiased
struct GlyphKey {
    uint64_t font;
    uint32_t glyph, scaleBits;
    uint8_t xPhase, yPhase;
    bool operator==(const GlyphKey&) const = default;
};

struct GlyphTile {
    Rect source;
    int left, top;
};

class Target {
public:
    virtual ~Target() = default;
    // A bitmap target drawn on the graphics card (a canvas's sprite): its own texture in the window target's context, drawn
    // into between (or in the middle of) the window's frames, and drawn from as a texture - never through the CPU
    virtual Target* createSub(unsigned width, unsigned height) = 0;
    virtual bool isSub() const = 0;
    virtual bool live() const = 0;   // (false: a bitmap target whose window target is gone - its bitmap drawn on the CPU)
    virtual void resize(unsigned width, unsigned height) = 0;
    virtual void beginFrame() = 0;
    virtual void endFrame() = 0;
    virtual bool present() = 0;   // the frame to the window (false: it cannot be shown - the window's frames go to the CPU)
    virtual void read(uint32_t* bgraPremultiplied) = 0;   // the frame's pixels, back from the card
    virtual void clear(const D2D1_COLOR_F& c) = 0;
    virtual void fill(const Shape& s, const Brush& b, Xf xf, bool aa, int blend) = 0;   // (as fill and stroke a path: no path made)
    virtual void stroke(const Shape& s, const Stroke& st, const Brush& b, Xf xf, bool aa, int blend) = 0;
    virtual void fill(const Path& p, const Brush& b, Xf xf, bool aa, int blend) = 0;   // (non-zero: an even-odd one comes as a patch)
    virtual void stroke(const Path& p, const Stroke& st, const Brush& b, Xf xf, bool aa, int blend) = 0;
    virtual void image(ID2D1Bitmap1* bmp, Rect dest, const Rect* srcPixels, float opacity, bool nearest, Xf xf, int blend) = 0;
    virtual void sprites(ID2D1Bitmap1* bmp, const std::vector<Sprite>& s, bool nearest, int blend) = 0;   // all in one draw, each tinted
    virtual bool sceneReady() const = 0;
    virtual bool primitives(std::span<const ooidget_ui::prim::Primitive>, Xf) = 0;
    virtual const GlyphTile* glyph(const GlyphKey&) const = 0;
    virtual const GlyphTile* addGlyph(const GlyphKey&, int left, int top, int width, int height, int stride, const unsigned char*) = 0;
    virtual void pushClip(Rect devicePixels, float radius = 0) = 0;   // (radius: also a rounded rectangle's, the rectangle's own - one such at a time)
    virtual bool roundClipped() const = 0;   // (a rounded clip pushed already)
    virtual void popClip() = 0;
    virtual void pushLayer(const Path* maskDevice, const Rect* boundsDevice, float opacity) = 0;   // (null: none)
    virtual void popLayer() = 0;
    virtual Rect clipBounds() const = 0;   // what can show now, in its pixels
    virtual int maxImageSide() const = 0;   // the largest image the card takes, a side (GL_MAX_TEXTURE_SIZE: always asked, > 0)
};
#if OOIDGET_UI_GL
bool sceneSelected();
struct SceneTextCounts { size_t drawn = 0, fallback = 0; };
SceneTextCounts sceneTextCounts();
// Tests: every target's maxImageSide this many px - a small side, so that what is drawn in tiles of it can be checked on any
// card; 0: the card's own again
void forceMaxImageSideForTests(int side);
bool drawScene(ID2D1DeviceContext&, std::span<const ooidget_ui::prim::Primitive>);
Target* create(HWND window, unsigned width, unsigned height);   // null: no GPU here (OOIDGET_UI_GPU=0, no EGL / GLES 3, a software renderer)
bool alive(Target* t);   // (a window target not destroyed since)
void bitmapGone(ID2D1Bitmap1* b);   // (its textures freed)
void rampGone(const ID2D1GradientStopCollection* s);
#else   // (built without EGL / GLES: no GPU path)
inline Target* create(HWND, unsigned, unsigned) { return nullptr; }
inline bool alive(Target*) { return false; }
inline void bitmapGone(ID2D1Bitmap1*) {}
inline void rampGone(const ID2D1GradientStopCollection*) {}
inline void forceMaxImageSideForTests(int) {}
#endif
}
