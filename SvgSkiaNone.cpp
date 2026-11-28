// Built without Skia's SVG module: SVG layers drawn by the Canvas's own SVG (SvgSkia.h)
#include "SvgSkia.h"

namespace ooidget_ui {

bool svgSkia(std::string_view, float, float, float, float, uint32_t*, int, int, float) { return false; }
bool svgSkiaAvailable() { return false; }
void svgSkiaImage(const std::string&, const uint32_t*, int, int) {}
bool svgSkiaHasImage(const std::string&) { return false; }

}
