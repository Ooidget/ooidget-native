#pragma once
// Painters on Skia (OOIDGET_UI_SKIA): a painter layer drawn on Skia's CPU raster - the pixels CanvasKit draws on the web
// (ooidget-ui-widgets.js paintCanvasKit: this mapping of each call, line for line; held by the editor's own tests). Its bitmap is then shown by the Canvas.
#include "PaintTarget.h"
#include <cstdint>
#include <functional>
#include <vector>

namespace ooidget_ui {

// A layer's pixels: its box in device pixels - (x, y) the whole pixel it starts at, w x h - premultiplied BGRA (as
// Direct2D takes them)
struct PaintedPixels {
    int x = 0, y = 0, w = 0, h = 0;
    std::vector<uint32_t> px;
};

// draw(target) painted on Skia into the device pixels of box (in device pixels: the layer's box times the scale), its
// units scaled by k (device pixels a unit). The box's fraction of a pixel is kept: drawn where the window would draw it.
// Pictures (target.image) by name from asset.
bool paintSkia(Rect deviceBox, float k, const std::function<void(PaintTarget&)>& draw, const std::function<const std::vector<unsigned char>*(const std::string&)>& asset, PaintedPixels& out);

// the pixels as RGBA, unpremultiplied (Skia's own conversion) - what the web's CanvasKit reads back, to compare
std::vector<uint8_t> rgbaOf(const PaintedPixels& p);

bool skiaAvailable();   // (built with Skia: OOIDGET_UI_SKIA)

}
