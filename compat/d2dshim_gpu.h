// The GPU path under d2dshim (macOS: NanoVG on Metal, d2dshim_gpu.mm): a window's frame drawn on the graphics card - the
// swap chain's buffer a Metal texture - while every other bitmap (the canvas's sprites, caches, bakes) stays a CPU one,
// drawn by CoreGraphics and uploaded once as it is drawn. d2dshim_cg.cpp sends a call here when its target is a frame.
//
// Coordinates here are the frame's pixels: each call carries its transform (DIPs, the world's, the DPI's) as Xf.
// Clips and layers are a stack per frame; what the GPU lacks is drawn by CoreGraphics into a patch and drawn as an image.
#pragma once
#include "win32/d2dshim.h"
#include <CoreGraphics/CoreGraphics.h>

namespace d2dshim::gpu {
struct Target;
struct Xf { float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0; };   // (CoreGraphics' order: x' = a x + c y + tx, y' = b x + d y + ty)
struct Brush {   // a brush as it was used
    enum Kind { Solid, Linear, Radial, Bitmap } kind = Solid;
    D2D1_COLOR_F colour;
    float opacity = 1;
    Xf transform;
    D2D1_POINT_2F from, to;
    D2D1_POINT_2F centre, offset;
    float rx = 0, ry = 0;
    ID2D1GradientStopCollection* stops = nullptr;
    ID2D1Bitmap1* bitmap = nullptr;
    bool wrap = false, nearest = false;
};
bool enabled();   // (OOIDGET_UI_GPU=0: never - everything on the CPU, as before)
Target* create(void* metalLayer, unsigned width, unsigned height);   // null: no Metal here
// A bitmap target drawn on the graphics card (a canvas's sprite): its own texture in the window target's context, drawn
// into between (or in the middle of) the window's frames, and drawn from as a texture - never through the CPU.
Target* createSub(Target* window, unsigned width, unsigned height);
bool alive(Target*);   // (a window target not destroyed since)
bool isSub(Target*);
void destroy(Target*);
void resize(Target*, unsigned width, unsigned height);
void beginFrame(Target*);
void endFrame(Target*);
bool present(Target*);   // the frame to the window (its drawable)
void read(Target*, uint32_t* bgraPremultiplied);   // the frame's pixels, back from the card
// drawing: blend 0 normal, 1 add, 2 copy; aa: antialiased
void clear(Target*, const D2D1_COLOR_F& c);
struct Shape {
    enum Kind { Rect, RoundedRect, Ellipse, Line } kind;
    float x = 0, y = 0, w = 0, h = 0, r = 0;
};   // (a line: from x, y to w, h; an ellipse: its box)
void fill(Target*, const Shape& s, const Brush& b, Xf xf, bool aa, int blend);   // (as fill and stroke a path: no CGPath made)
void stroke(Target*, const Shape& s, float width, CGLineCap cap, CGLineJoin join, float miter, const Brush& b, Xf xf, bool aa, int blend);
void fill(Target*, CGPathRef path, const Brush& b, Xf xf, bool aa, int blend);   // (non-zero: an even-odd one comes as a patch)
void stroke(Target*, CGPathRef path, float width, CGLineCap cap, CGLineJoin join, float miter, const Brush& b, Xf xf, bool aa, int blend);
void image(Target*, ID2D1Bitmap1* bmp, CGRect dest, const CGRect* srcPixels, float opacity, bool nearest, Xf xf, int blend, const D2D1_COLOR_F* tint = nullptr);
struct Sprite {
    CGRect dest, src;
    D2D1_COLOR_F colour;
    Xf xf;
};   // (src: the bitmap's pixels; xf: to the frame's)
void sprites(Target*, ID2D1Bitmap1* bmp, const std::vector<Sprite>& s, bool nearest, int blend);   // all in one draw, each tinted
void pushClip(Target*, CGRect devicePixels, float radius = 0);   // (radius: also a rounded rectangle's, the rectangle's own - one such at a time)
bool roundClipped(Target*);   // (a rounded clip pushed already)
void popClip(Target*);
void pushLayer(Target*, CGPathRef maskDevice, CGRect boundsDevice, float opacity);   // (mask, bounds: null / CGRectNull for none)
void popLayer(Target*);
CGRect clipBounds(Target*);   // what can show now, in its pixels
void bitmapGone(ID2D1Bitmap1* b);   // (its textures freed)
void rampGone(const ID2D1GradientStopCollection* s);
}
