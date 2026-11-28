// A PNG of BGRA pixels, with no image library: the same bytes on every platform (snapshots compared in tests).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ooidget_app {

// width x height pixels, each 0xAARRGGBB as the canvas reads them back (premultiplied by alpha); written as RGBA
std::string encodePng(const std::vector<uint32_t>& pixels, unsigned width, unsigned height);

}
