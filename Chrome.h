// ooidget_ui::chrome - a frameless window's own chrome: the header (48 high, its gradient and edge line), the
// group separators (three small dots), the hatched spacers (faint diagonals - the window is dragged by them), the
// caption buttons (46 x 48 at the right edge, Windows 11's: the maximise / restore square drawn by hand, close red on
// hover), the status bar (30 high, raised: a lit top edge, a dot and the message; on the right the CPU chip), the
// window's raised edge and its resize grip. Immediate-mode, as ooidget-ui's widgets: drawn each frame, the app keeps the
// hits. On whole device pixels (dpi: device pixels a unit), so icons and edges stay crisp at any display scale.
#pragma once
#include "Canvas.h"
#include <string>

namespace ooidget_ui::chrome {

constexpr float kHeader = 48, kStatus = 30, kCaption = 46;

Rect onPixels(Rect r, float dpi);   // (a button's face: its edges on device pixels)
Rect iconBox(Rect face, float size, float dpi);   // (an icon centred in a face on device pixels, even gaps)
float iconSize(Rect face);   // (18 at most)

void header(Canvas& c, float width, uint32_t top = 0x24212c, uint32_t bottom = 0x1a1820);
void separator(Canvas& c, float x, float cy);
void hatchSpacer(Canvas& c, Rect r);   // (the app adds r to what drags the window)

// the three caption buttons at the right edge of the header; pointer at px, py. Returns what each is
struct Caption {
    Rect minimise, maximise, close;
    float left = 0;
};   // (left: where they start)
Caption captionButtons(Canvas& c, float width, float dpi, bool zoomed, float px, float py, uint32_t ink = theme::text, bool canMaximise = true,
                       float height = kHeader);   // (canMaximise false: a fixed-size window's - no maximise button; maximise left empty. height: as tall as the app's header)

// the status bar at the window's foot: its strip, the dot (the accent: news; grey: a hint) and the message
// (bad: in red, no dot). Returns its rect
Rect statusBar(Canvas& c, float width, float height, const std::wstring& message, bool hint = false, bool bad = false);
Rect statusStrip(Canvas& c, float width, float height,
                 bool inset = false);   // (inset: sunk into the window - flat and dark, an inner shadow under its top edge)   // (the strip alone: an app placing its own text)
// the CPU chip, ending at right in the strip: its die filling with load (0..1) in the meters' colours. Returns where it
// starts
float cpuMeter(Canvas& c, float right, Rect strip, float load, float dpi);

void windowEdge(Canvas& c, float width, float height);   // (not maximised: a raised edge and the resize grip)

// what a frameless window is at a point (Win32's hit codes: HTLEFT, HTCAPTION...): its edges resize (not maximised);
// in the header, anything not the app's (the app's own rects: notCaption) moves it
int hitTest(float x, float y, float width, float height, bool maximised, bool inHeaderCaption);

}
