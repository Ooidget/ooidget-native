#include "Grid.h"
#include "Widgets.h"
#include <algorithm>
#include <cmath>

namespace ooidget_ui {
namespace {
uint32_t mix(uint32_t a, uint32_t b, float t)   // a towards b by t
{
    uint32_t o = 0;
    for (int s = 0; s < 24; s += 8) o |= (uint32_t)std::lround(((a >> s) & 255) + ((((b >> s) & 255) - (float)((a >> s) & 255)) * t)) << s;
    return o;
}
constexpr uint32_t kSlot = 0x0c0b10, kTile = 0x25222d, kTileHot = 0x2d2a36;
}

void gridSlot(Canvas& c, Rect r, bool hot, bool dropHere, uint32_t dropColour)
{
    c.fill(r, kSlot, 1, 3);
    c.outline(r, 0xffffff, 1, 3, hot ? .10f : .035f);
    if (dropHere) {
        c.fill(r, dropColour, .16f, 3);
        c.outline(r, dropColour, 1.5f, 3, .95f);
        return;
    }
    if (hot) {   // a + : add a module here
        const float cx = std::round(r.x + r.w / 2) + .5f, cy = std::round(r.y + r.h / 2) + .5f, s = std::min(5.f, r.h * .18f);
        c.line(cx - s, cy, cx + s, cy, theme::dim, 1.5f);
        c.line(cx, cy - s, cx, cy + s, theme::dim, 1.5f);
    }
}

Rect tileMuteRect(Rect t) { return { t.x + t.w - 18, t.y + 3, 15, 15 }; }

void moduleTile(Canvas& c, Rect r, std::wstring_view name, std::wstring_view type, const TileLook& k)
{
    if (k.ghost) {
        c.dashedOutline(r, k.colour, 1, 3, .45f, 3, 3, 0);
        return;
    }
    const float a = k.muted ? .45f : 1.f;
    c.fill(r, k.hot ? kTileHot : kTile, 1, 3);
    if (k.selected) c.fill(r, k.colour, .13f, 3);
    c.fill({ r.x + 1, r.y + 1, r.w - 2, 2 }, k.colour, k.muted ? .35f : .95f, 1);   // the category rule
    c.outline(r, k.selected ? k.colour : 0x000000, k.selected ? 1.25f : 1.f, 3, k.selected ? .9f : .45f);
    const Rect led = tileMuteRect(r);
    ooidget_ui::led(c, led.x + led.w / 2, led.y + led.h / 2, 3, !k.muted, k.colour);
    const bool two = r.h >= 34;
    const float ty = two ? r.y + (r.h - 27) / 2 + 1 : r.y + 2;
    c.text({ r.x + 7, ty, r.w - 26, 15 }, name, 11, mix(0x6a6676, theme::text, a), true);
    if (two && !type.empty()) c.text({ r.x + 7, ty + 14, r.w - 10, 13 }, type, 9.5f, mix(0x4a4754, 0x8a8698, a));
}

void gridWire(Canvas& c, float x0, float y0, float x1, float y1, float gutterY, uint32_t colour, bool dim)
{
    const float alpha = dim ? .22f : .55f;
    if (std::abs(x0 - x1) < .5f) c.line(x0, y0, x1, y1 - 3, colour, 1.25f, alpha);
    else c.polyline({ x0, y0, x0, gutterY, x1, gutterY, x1, y1 - 3 }, colour, 1.25f, alpha);
    c.polygon({ x1 - 3.5f, y1 - 5, x1 + 3.5f, y1 - 5, x1, y1 }, colour, dim ? .35f : .85f);
}

void gridRail(Canvas& c, Rect r, std::wstring_view label, bool hot)
{
    c.fill(r, hot ? kTileHot : 0x1d1b23, 1, 3);
    c.outline(r, 0xffffff, 1, 3, .05f);
    c.text(r, label, 9.5f, 0x8a8698, true, true);
}

ScrollbarGeometry scrollbarGeometry(Rect area, float content, float view, float scroll)
{
    ScrollbarGeometry g;
    g.shown = content > view + .5f && view > 8;
    g.track = { area.x + area.w - 7, area.y + 2, 5, area.h - 4 };
    if (!g.shown) return g;
    const float th = std::max(24.f, g.track.h * view / content), travel = g.track.h - th;
    const float t = std::clamp(scroll / (content - view), 0.f, 1.f);
    g.thumb = { g.track.x, g.track.y + travel * t, g.track.w, th };
    return g;
}

void scrollbar(Canvas& c, const ScrollbarGeometry& g, bool hot, bool dragging)
{
    if (!g.shown) return;
    const float grow = hot || dragging ? 1.5f : 0.f;
    const Rect t{ g.thumb.x - grow, g.thumb.y, g.thumb.w + grow, g.thumb.h };
    if (hot || dragging) c.fill({ g.track.x - grow, g.track.y, g.track.w + grow, g.track.h }, 0xffffff, .04f, 3);
    c.fill(t, 0xffffff, dragging ? .42f : hot ? .30f : .16f, 3);
}

float scrollForThumb(const ScrollbarGeometry& g, float content, float view, float thumbTop)
{
    const float travel = g.track.h - g.thumb.h;
    if (travel <= 0) return 0;
    return std::clamp((thumbTop - g.track.y) / travel, 0.f, 1.f) * (content - view);
}

Rect scrollThumb(Rect track, double total, double start, double length, bool vertical, float minLength)
{
    if (total <= 0) return track;   // (nothing to scroll)
    const float from = vertical ? track.y : track.x, size = vertical ? track.h : track.w;
    minLength = std::min(minLength, size);
    float a = from + (float)(start / total) * size, b = from + (float)((start + length) / total) * size;
    if (b - a < minLength) {
        const float c = (a + b) / 2;
        a = std::clamp(c - minLength / 2, from, from + size - minLength);
        b = a + minLength;
    }
    const float len = std::min(b, from + size) - a;
    return vertical ? Rect{ track.x, a, track.w, len } : Rect{ a, track.y, len, track.h };
}

void gripScrollbar(Canvas& c, Rect well, Rect t, bool hot, bool vertical, const GripScrollbarLook& look)
{
    c.fill(well, look.well, .35f, 5);
    c.outline(well.inset(-.5f), look.wellEdge, 1, 5.5f);
    c.gradient(t, look.thumb, look.thumb, hot ? .42f : .28f, hot ? .26f : .16f, 5);
    c.outline(t.inset(.5f), hot ? look.thumbEdgeHot : look.thumbEdge, 1, 4.5f);
    if (vertical)
        for (float y : { t.y + 6, t.y + t.h - 6 }) c.line(t.x + 2.5f, y, t.x + t.w - 2.5f, y, look.grip, 1.5f, .55f);
    else
        for (float x : { t.x + 6, t.x + t.w - 6 }) c.line(x, t.y + 2.5f, x, t.y + t.h - 2.5f, look.grip, 1.5f, .55f);
}

}   // namespace ooidget_ui
