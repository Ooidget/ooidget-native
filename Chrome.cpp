#include "Chrome.h"
#include <algorithm>
#include <cmath>
#if defined(_WIN32) || defined(__linux__)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace ooidget_ui::chrome {

Rect onPixels(Rect r, float dpi)
{
    auto px = [&](float v) { return std::round(v * dpi) / dpi; };
    return { px(r.x), px(r.y), px(r.x + r.w) - px(r.x), px(r.y + r.h) - px(r.y) };
}

Rect iconBox(Rect face, float size, float dpi)
{
    const int fw = (int)std::lround(face.w * dpi), fh = (int)std::lround(face.h * dpi);
    int sd = (int)std::lround(size * dpi);
    if ((fw - sd) % 2) --sd;
    const float x = std::round(face.x * dpi) + (fw - sd) / 2, y = std::round(face.y * dpi) + std::floor((fh - sd) / 2.f);
    return { x / dpi, y / dpi, sd / dpi, sd / dpi };
}

float iconSize(Rect face) { return std::min(18.f, face.h - 8); }

void header(Canvas& c, float width, uint32_t top, uint32_t bottom)
{
    c.gradient({ 0, 0, width, kHeader }, top, bottom);
    c.line(0, kHeader - .5f, width, kHeader - .5f, 0x000000, 1, .5f);
}

void separator(Canvas& c, float x, float cy)
{
    for (int k = -1; k <= 1; ++k) c.circle(x, cy + k * 5.f, 1.3f, 0x8a8794, .55f);
}

void hatchSpacer(Canvas& c, Rect hr)
{
    if (hr.w < 12) return;
    c.clip(hr);
    for (float hx = hr.x - hr.h; hx < hr.x + hr.w; hx += 7) {   // (faint diagonals, fading in and out at its ends)
        const float mid = hx + hr.h / 2, edge = std::min(mid - hr.x, hr.x + hr.w - mid);
        const float a = .08f * std::clamp(edge / 40.f, 0.f, 1.f);
        if (a > .002f) c.line(hx, hr.y + hr.h, hx + hr.h, hr.y, 0xffffff, 1, a);
    }
    c.unclip();
}

Caption captionButtons(Canvas& c, float width, float dpi, bool zoomed, float px, float py, uint32_t inkIn, bool canMaximise, float height)
{
    Caption cap;
    Rect* rs[3] = { &cap.minimise, &cap.maximise, &cap.close };
    const int n = canMaximise ? 3 : 2;   // (a fixed-size window: no maximise button at all - minimise and close only)
    for (int k = 0; k < 3; ++k) {
        if (k == 1 && !canMaximise) continue;
        const int slot = k == 2 ? n - 1 : k;
        const Rect b = onPixels({ width - kCaption * (n - slot), 0, kCaption, height }, dpi);
        *rs[k] = b;
        const uint32_t ink = inkIn;
        if (b.contains(px, py)) c.fill(b, k == 2 ? theme::red : 0xffffff, k == 2 ? .8f : .08f, 0);
        const float size = iconSize(b);
        if (k == 1) {   // maximise / restore, drawn: a tad taller than close's x (which fills 12 of Lucide's 24 units), its lines as thick
            const float side = size * 12 / 24 + 1, w = size * 2 / 24, h2 = w / 2;
            if (!zoomed) {
                const Rect q = iconBox(b, side, dpi);
                c.outline({ q.x + h2, q.y + h2, q.w - w, q.h - w }, ink, w, 1.5f);
            } else {   // restore: a square in front, bottom-left; the one behind showing above and right of it - one joined path
                const Rect q = iconBox(b, side + 1, dpi);
                const float o = std::round(2.f * dpi) / dpi;
                c.outline({ q.x + h2, q.y + o + h2, q.w - o - w, q.h - o - w }, ink, w, .75f);
                c.polyline({ q.x + o + h2, q.y + o, q.x + o + h2, q.y + h2, q.x + q.w - h2, q.y + h2, q.x + q.w - h2, q.y + q.h - o - h2, q.x + q.w - o, q.y + q.h - o - h2 }, ink, w);
            }
        } else c.icon(iconBox(b, size, dpi), k == 0 ? L"minus" : L"x", ink);
    }
    cap.left = cap.minimise.x;
    return cap;
}

Rect statusStrip(Canvas& c, float width, float height, bool inset)
{
    const Rect strip{ 0, height - kStatus, width, kStatus };
    if (inset) {   // (sunk: a dark, flat well - its top edge a hard dark line, a shadow falling inside from it; a faint light along its foot)
        c.fill(strip, 0x111015, 1);
        for (int i = 0; i < 6; ++i) c.fill({ 0, strip.y + 1 + i, width, 1 }, 0x000000, .42f * (1 - i / 6.f) * (1 - i / 6.f), 0);
        c.line(0, strip.y + .5f, width, strip.y + .5f, 0x050407, 1, 1);
        c.line(0, strip.y + strip.h - .5f, width, strip.y + strip.h - .5f, 0xffffff, 1, .05f);
        return strip;
    }
    c.gradient(strip, 0x2a2931, 0x16151a);   // (lighter at the top, into the window's dark at the bottom)
    c.line(0, strip.y + .5f, width, strip.y + .5f, 0x45434e, 1, 1);
    c.line(0, strip.y + 1.5f, width, strip.y + 1.5f, 0xffffff, 1, .05f);
    return strip;
}

Rect statusBar(Canvas& c, float width, float height, const std::wstring& message, bool hint, bool bad)
{
    const Rect strip = statusStrip(c, width, height);
    if (!bad) c.circle(16, strip.y + strip.h / 2 + .5f, 3, hint ? 0x8f8c98 : theme::accent, hint ? .7f : 1);
    c.text({ 28, strip.y, width - 300, strip.h }, message, 12, bad ? 0xff8a96 : hint ? 0xa8a5b2 : 0xe6e4ec);
    return strip;
}

float cpuMeter(Canvas& c, float right, Rect strip, float load, float dpi)
{
    const float u = 1 / dpi;   // (one device pixel)
    const int B = std::max(8, (int)std::lround(10 * dpi)), P = std::max(2, (int)std::lround(2 * dpi)), total = B + 2 * P;   // (body, pins)
    const int x0 = (int)std::floor(right * dpi) - total, y0 = (int)std::lround((strip.y + strip.h / 2) * dpi) - total / 2;
    const int bx = x0 + P, by = y0 + P, D = B - 4;   // (the die: inside the rim and a pixel's gap)
    auto px = [&](int x, int y, int w, int h, uint32_t col, float a = 1) { c.fill({ x * u, y * u, w * u, h * u }, col, a); };
    constexpr uint32_t rim = 0x8f8c98;
    for (int k = 0; k < 3; ++k) {   // (three pins a side, at the die's edges and middle)
        const int o = bx + 2 + (int)std::lround(k * (D - 1) / 2.0), oy = by + 2 + (int)std::lround(k * (D - 1) / 2.0);
        px(o, y0, 1, P, rim);
        px(o, by + B, 1, P, rim);
        px(x0, oy, P, 1, rim);
        px(bx + B, oy, P, 1, rim);
    }
    px(bx, by, B, 1, rim);
    px(bx, by + B - 1, B, 1, rim);
    px(bx, by + 1, 1, B - 2, rim);
    px(bx + B - 1, by + 1, 1, B - 2, rim);
    px(bx + 1, by + 1, B - 2, B - 2, 0x000000, .45f);
    const float l = std::clamp(load, 0.f, 1.f);
    const int h = (int)std::lround(D * l);
    if (h > 0) {   // (the die's fill in the meters' colours, by how loaded)
        const auto& st = theme::meter;
        uint32_t col = st[5].c;
        for (size_t i = 1; i < 6; ++i)
            if (l <= st[i].at) {
                const float t = (l - st[i - 1].at) / (st[i].at - st[i - 1].at);
                col = 0;
                for (int sh = 0; sh < 24; sh += 8) col |= (uint32_t)std::lround(((st[i - 1].c >> sh) & 255) + (((st[i].c >> sh) & 255) - (double)((st[i - 1].c >> sh) & 255)) * t) << sh;
                break;
            }
        px(bx + 2, by + 2 + D - h, D, h, col);
    }
    return x0 * u;
}

void windowEdge(Canvas& c, float width, float height)
{
    c.line(0, height - .5f, width, height - .5f, 0x000000, 1, .45f);
    c.line(width - .5f, 0, width - .5f, height, 0x000000, 1, .35f);
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3 - row; ++col) {   // (the resize grip: a triangle of dots in the corner)
            const float gx = width - 6.f - col * 4.f, gy = height - 6.f - row * 4.f;
            c.circle(gx + .6f, gy + .6f, 1.1f, 0x000000, .5f);
            c.circle(gx, gy, 1.1f, theme::dim, .85f);
        }
}

#if defined(_WIN32) || defined(__linux__)
namespace {
// The resize edge or corner (x, y) is on - the grip's corner square, then a 5-pixel band - or HTNOWHERE.
int edgeHit(float x, float y, float width, float height)
{
    if (x > width - 16 && y > height - 16) return HTBOTTOMRIGHT;
    const bool left = x<5, right = x> width - 5, top = y<5, bottom = y> height - 5;
    if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
    if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
    return HTNOWHERE;
}
}
#endif

int hitTest(float x, float y, float width, float height, bool maximised, bool inHeaderCaption)
{
#if defined(_WIN32) || defined(__linux__)   // (a frameless window's edges are the app's to report; macOS's system resizes them)
    if (!maximised)
        if (const int edge = edgeHit(x, y, width, height); edge != HTNOWHERE) return edge;
    return inHeaderCaption ? HTCAPTION : HTCLIENT;
#else
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    (void)maximised;
    return inHeaderCaption ? 2 : 1;
#endif
}

}
