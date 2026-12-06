// The app's icon read from its file (oo_app_set_icon), checked before it is decoded: a regular file of a few MiB, a square
// PNG no bigger than a compositor shows - so a wrong path (a FIFO, a device, a huge picture) is refused at once,
// not read or decoded on the UI thread.
#pragma once
#include "Canvas.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

namespace ooidget_app {

// Why 4 MiB: an icon's PNG is some KiB; KWin asks for 96 x 96.
constexpr std::uintmax_t kMaxIconFileBytes = std::uintmax_t(4) << 20;
// Why 512: the largest side a desktop shows an app's icon at; 512 x 512 x 4 bytes is 1 MiB of pixels.
constexpr unsigned kMaxIconSide = 512;

// a PNG's width and height, from its header alone; none: no PNG, or a header cut short
std::optional<std::pair<unsigned, unsigned>> imageHeaderSize(const std::vector<unsigned char>& bytes);

// the icon at path, decoded; throws std::invalid_argument saying what it is not - a regular file, at most
// kMaxIconFileBytes, a PNG, square, at most kMaxIconSide a side - before any pixel is decoded; then decoded here alone
// (8 bits a channel, not interlaced), its output bounded by its header: the canvas' decoder never sees it
ooidget_ui::DecodedImage readIcon(const std::filesystem::path& path);

}
