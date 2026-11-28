// A window with no display (its frames drawn and read back, never shown), for a canvas's swap chain without a
// compositor: the library's tests on Linux's GPU path.
#pragma once
#include "Canvas.h"

namespace offscreen {
// a window of w x h pixels that shows nothing: the canvas's swap chain on it, its frames drawn (on the GPU or not) and dropped
struct OffscreenWindow final : HWND__ {
    unsigned w, h;
    OffscreenWindow(unsigned width, unsigned height) : w(width), h(height) {}
    unsigned pixelWidth() const override { return w; }
    unsigned pixelHeight() const override { return h; }
    void present(const uint32_t*, unsigned, unsigned, size_t) override {}
};

}
