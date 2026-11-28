// ooidget-ui's module grid (after Zebra 3's) and scrollbars.
//   - The grid: a field of slots, lanes side by side, signal running down. An empty slot is a recessed square (a + under
//     the pointer: add a module there); a module tile fills its slot - its category colour as a top rule, its name, its
//     type when there is room, a mute LED at its top right. Muted: the tile fades. Dragged: a ghost where it was, the
//     tile under the pointer, the slot it would land on outlined.
//   - Wires: lane links straight down between tiles; links across lanes along the gutters.
//   - A scrollbar: a thin rounded thumb in its track at a list's right edge, only when the content is taller than the
//     view; wider under the pointer.
#pragma once
#include "Canvas.h"
#include <string_view>

namespace ooidget_ui {

// --- Module grid -----------------------------------------------------------------------------------------------------
struct TileLook {
    uint32_t colour = theme::accent;   // the module's category colour
    bool selected = false, hot = false, muted = false;
    bool ghost = false;   // the place a dragged tile left (drawn faint, dashed)
};
void gridSlot(Canvas&, Rect r, bool hot, bool dropHere = false, uint32_t dropColour = theme::accent);
void moduleTile(Canvas&, Rect r, std::wstring_view name, std::wstring_view type, const TileLook&);
Rect tileMuteRect(Rect tile);   // the mute LED's click area (top right)
// A wire from (x0, y0) to (x1, y1): straight when they share x, else down a little, across along the gutter at `gutterY`,
// down again; an arrowhead at the end
void gridWire(Canvas&, float x0, float y0, float x1, float y1, float gutterY, uint32_t colour, bool dim = false);
// A full-width rail with a label: the voices' sum, the output
void gridRail(Canvas&, Rect r, std::wstring_view label, bool hot = false);

// --- Scrollbar -------------------------------------------------------------------------------------------------------
struct ScrollbarGeometry {
    Rect track, thumb;
    bool shown = false;
};
// The bar for a view `view` tall showing content `content` tall from `scroll`: at the right edge of `area`
ScrollbarGeometry scrollbarGeometry(Rect area, float content, float view, float scroll);
void scrollbar(Canvas&, const ScrollbarGeometry&, bool hot, bool dragging);
// A long bar's thumb in its track, either way: what is in view of all there is, never shorter than minLength
Rect scrollThumb(Rect track, double total, double start, double length, bool vertical, float minLength = 28);
// That bar drawn: a well, a lit thumb, a grip at each of its ends. Its colours are the app's
struct GripScrollbarLook { uint32_t well, wellEdge, thumb, thumbEdge, thumbEdgeHot, grip; };
void gripScrollbar(Canvas&, Rect well, Rect thumb, bool hot, bool vertical, const GripScrollbarLook&);
// The scroll that puts the thumb's top at `thumbTop` (a drag), and the scroll for a click on the track at y (a page)
float scrollForThumb(const ScrollbarGeometry&, float content, float view, float thumbTop);

}   // namespace ooidget_ui
