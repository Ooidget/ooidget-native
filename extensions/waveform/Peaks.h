// ooidget_ui::waveform - what a waveform's drawing reads, with no Canvas and nothing of the OS: a peaks array's pyramid,
// the peak over any span of it, and which tiles a zoom shows. Plain data: no clock, no global state (a frame number or a
// time comes in as an argument). Build and read on one thread at a time, never the audio thread: a pyramid allocates.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace ooidget_ui::waveform {

// Level k holds the max of every 2^k values, so a pixel spanning many of them reads a few numbers, however far out.
class Pyramid {
public:
    Pyramid() = default;
    explicit Pyramid(std::span<const float> peaks);
    bool empty() const { return levels.empty(); }
    size_t depth() const { return levels.size(); }
    const std::vector<float>& level(size_t k) const { return levels[k]; }

private:
    std::vector<std::vector<float>> levels;
};

// The peak over [a, e) of the array, in fractional positions. Narrower than a value: interpolated, so no staircase when
// there are more pixels than values. Wider: the max, read from the pyramid level about as wide as the span.
float peakOver(std::span<const float> peaks, const Pyramid&, double a, double e);

// A cheap sample of an array's content: with its address and size, what tells a freed buffer reused at the same address
// from the array it held.
float signature(std::span<const float> peaks);

// Pyramids per array, dropped when not read for a while. Holds no device resources.
class PyramidCache {
public:
    const Pyramid& of(std::span<const float> peaks, uint64_t frame);
    void trim(uint64_t frame, uint64_t maxAge);
    void clear() { entries.clear(); }
    size_t size() const { return entries.size(); }

private:
    struct Entry {
        Pyramid pyramid;
        uint64_t frame = 0;
    };
    std::unordered_map<std::string, Entry> entries;
};

// The tiles of tileSize device pixels a span of the whole [0, 1] shows.
struct TileRange { int first = 0, last = 0; };
// The whole's width in device pixels at this zoom, to 1/16 px so every frame of a scroll gives the same tiles (0: none).
double wholeWidth(float boxWidth, float scale, double from, double to);
TileRange tilesFor(double width, double from, double to, int tileSize);

// Has a view (any key: a zoom, a height) been asked for on consecutive frames? False on its first frame: it's on the move,
// so draw cheaply; true once it holds.
class Settle {
public:
    bool held(const std::string& key, uint64_t frame);
    void trim(uint64_t frame, uint64_t maxAge);
    size_t size() const { return views.size(); }

private:
    struct View { uint64_t since = 0, used = 0; };
    std::unordered_map<std::string, View> views;
};

}
