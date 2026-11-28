#include "Peaks.h"
#include <algorithm>
#include <cmath>

namespace ooidget_ui::waveform {

Pyramid::Pyramid(std::span<const float> p)
{
    if (p.empty()) return;
    levels.emplace_back(p.begin(), p.end());
    while (levels.back().size() > 1) {
        const auto& a = levels.back();
        std::vector<float> b((a.size() + 1) / 2);
        for (size_t i = 0; i < b.size(); ++i) b[i] = std::max(a[2 * i], 2 * i + 1 < a.size() ? a[2 * i + 1] : a[2 * i]);
        levels.push_back(std::move(b));
    }
}

float peakOver(std::span<const float> p, const Pyramid& pyramid, double a, double e)
{
    if (p.empty() || pyramid.empty()) return 0;
    const double n = (double)p.size();
    if (e - a < 1) {
        const double m = std::clamp((a + e) / 2 - .5, 0., n - 1);
        const size_t i = (size_t)m;
        const double f = m - i;
        return (float)(p[i] * (1 - f) + p[std::min(p.size() - 1, i + 1)] * f);
    }
    const size_t lo = std::min(p.size() - 1, (size_t)a), hi = std::min(p.size(), std::max(lo + 1, (size_t)e));
    size_t L = 0;
    while (L + 1 < pyramid.depth() && ((size_t)2 << L) <= hi - lo) ++L;   // 2^L <= span
    const auto& level = pyramid.level(L);
    float peak = 0;
    for (size_t i = lo >> L, m = (hi - 1) >> L; i <= m && i < level.size(); ++i) peak = std::max(peak, level[i]);
    return peak;
}

float signature(std::span<const float> p)
{
    float sig = 0;
    for (size_t i = 0; i < p.size(); i += std::max<size_t>(1, p.size() / 16)) sig += p[i] * (float)(i + 1);
    return sig;
}

const Pyramid& PyramidCache::of(std::span<const float> p, uint64_t frame)
{
    struct Key {
        const void* data;
        size_t n;
        double sig;
    } k{ p.data(), p.size(), signature(p) };   // (no padding: every byte is set)
    auto& e = entries[std::string(reinterpret_cast<const char*>(&k), sizeof k)];
    e.frame = frame;
    if (e.pyramid.empty()) e.pyramid = Pyramid(p);
    return e.pyramid;
}

void PyramidCache::trim(uint64_t frame, uint64_t maxAge)
{
    for (auto it = entries.begin(); it != entries.end();) it = frame - it->second.frame > maxAge ? entries.erase(it) : std::next(it);
}

double wholeWidth(float boxWidth, float scale, double from, double to)
{
    if (!(to > from)) return 0;
    const double w = std::round(boxWidth * scale / (to - from) * 16) / 16;
    return w > 0 && w <= 1e9 ? w : 0;
}

TileRange tilesFor(double width, double from, double to, int tileSize)
{
    const double x0 = from * width, x1 = std::min(to, 1.) * width;
    return { std::max(0, (int)std::floor(x0 / tileSize)), (int)std::floor(std::max(x0, x1 - 1e-6) / tileSize) };
}

bool Settle::held(const std::string& key, uint64_t frame)
{
    auto& v = views[key];
    if (!(v.used + 1 >= frame && v.used > 0)) v.since = frame;
    v.used = frame;
    return v.since != frame;
}

void Settle::trim(uint64_t frame, uint64_t maxAge)
{
    for (auto it = views.begin(); it != views.end();) it = frame - it->second.used > maxAge ? views.erase(it) : std::next(it);
}

}
