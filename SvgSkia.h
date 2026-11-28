#pragma once
// SVG layers drawn by Skia's SVG module (SvgSkia.cpp, OOIDGET_UI_SKIA_SVG) - masks, patterns, images, <use> as the
// browser draws them; without it (SvgSkiaNone.cpp) the Canvas's own SVG.
#include <cstdint>
#include <string>
#include <string_view>

namespace ooidget_ui {

// doc (an SVG document, its viewBox vw x vh) into W x H premultiplied BGRA pixels, k device pixels a unit, its origin
// (ox, oy) device pixels into them - a box's fraction of a pixel kept, drawn where the window would draw it
bool svgSkia(std::string_view doc, float vw, float vh, float ox, float oy, uint32_t* px, int W, int H, float k);
bool svgSkiaAvailable();
// an image (W x H premultiplied BGRA) named for documents to draw - <image href="name"> - as it is, no codec; kept until
// released (or 64 more are named)
void svgSkiaImage(const std::string& name, const uint32_t* px, int W, int H);
bool svgSkiaHasImage(const std::string& name);

}
