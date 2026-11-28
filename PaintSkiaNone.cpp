// PaintSkia.h without Skia (OOIDGET_UI_SKIA off): painters draw on the Canvas instead
#include "PaintSkia.h"

namespace ooidget_ui {
bool skiaAvailable() { return false; }
bool paintSkia(Rect, float, const std::function<void(PaintTarget&)>&, const std::function<const std::vector<unsigned char>*(const std::string&)>&, PaintedPixels&) { return false; }
std::vector<uint8_t> rgbaOf(const PaintedPixels&) { return {}; }
}
