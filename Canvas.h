#pragma once
// Canvas: a small vector drawing library over Direct2D / DirectWrite (off Windows, compat/'s stand-ins over Cairo, Core
// Graphics or OpenGL ES): one Canvas draws one window or one offscreen picture.
//
// Threads: a Canvas and every drawing, measuring, caching and window call on it belong to one thread, the UI thread
// (the one that called initialise); it has no lock of its own to share it. The exceptions are the async rasters:
// rasterImageAsync and rasterPixelsAsync run their `make` on library worker threads (a queue behind one mutex), so `make`
// must own everything it reads (capture by value), and onAsyncReady is called from such a worker and must be thread-safe
// (invalidate the window, nothing more). lifetime() is the weak handle for a callback that may outlive the canvas.
// Ownership: the Canvas owns its device, its surfaces and every cache (images, pictures, blurs, rasters); caches are
// keyed by the caller's std::wstring keys, so a key must name its content, and discardCachedDrawing evicts one. Arguments
// (references, spans, std::function painters) are borrowed for the call only: a painter passed to cachedAt, keptAt,
// blurred and the like runs inside that call, on the calling thread. A RasterPixels a call returns is shared and const.
// Errors: a drawing call that cannot draw says so by returning false (see each call); the callers here do not rely on exceptions.
#include <span>
#include "Rect.h"
#include <windows.h>
#include <d2d1_3.h>
#include <d3d11.h>
#ifdef _WIN32
#include <dcomp.h>
#endif
#include <dxgi1_2.h>
#include <dwrite_3.h>
#include <wrl/client.h>
#include <string_view>
#include <string>
#include <vector>
#include <array>
#include <span>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <map>
#include <optional>

#include <memory>

namespace ooidget { class FontOutlines; }
namespace ooidget::render3d { struct Rig; }
namespace ooidget_ui::skf {
struct Frame;
struct Font;
struct FileTypeface;
}   // (CanvasSkia.h: the frame drawn by Skia, and a font it draws text in)   // (the renderer's lights: a baked part relit by them)

// Small vector drawing library. No JUCE types or platform-independent GUI framework.
namespace ooidget_ui {
namespace prim { struct Primitive; }
namespace bake { struct GBuffer; }
using ooidget::Rect;
// The colours, as the chosen themes set them (Settings > Appearance; see Themes.h): the defaults are the original look.
namespace theme {
inline constexpr uint32_t background = 0x15131a, panel = 0x1e1c25, well = 0x0f0e14;
inline constexpr uint32_t border = 0x2e2b37, text = 0xece8f4, dim = 0x9a94aa;
inline uint32_t accent = 0xf4b43c;   // the interface theme's
inline constexpr uint32_t purple = 0xb878f2, cyan = 0x52b4ff;
inline constexpr uint32_t green = 0x3fd6a8, red = 0xf2566c;
inline uint32_t haze = 0x6b3fa0;   // an ambient glow's colour, behind the content (the interface theme's)
// A meter's colours along its scale (0 empty .. 1 full - a level meter's -48 .. 0 dBFS, a CPU's load): the meter theme's.
struct MeterStop {
    float at;
    uint32_t c;
};
inline MeterStop meter[6] = { { 0, 0x2fd4c0 }, { .45f, 0x6f8cff }, { .72f, 0xc77dff }, { .86f, 0xff8fb8 }, { .94f, 0xffb547 }, { 1, 0xff4d5e } };
// The highlight round a hovered or held control - every kind alike (knob, fader, key, lamp, jack, switch): its colour,
// opacity and stroke width (in the drawing's own units; a caller drawing in pixels scales it by its zoom)
struct Highlight {
    uint32_t colour;
    float alpha, width;
};
inline Highlight highlight{ 0xffffff, .6f, 3.f };
}
class Canvas {
public:
    // Profiling (an app turns it on): time spent in, and calls of, each drawing primitive since the last reset. (Some
    // slots are an app's own drawings': a subclass's waveforms.)
    static constexpr const char* kProfNames[] = { "fill",     "outline",  "line",          "text",     "textWidth",    "icon",       "graphic",   "image",        "polygon",   "polygonGradient",
                                                  "polyline", "waveform", "waveformBands", "gradient", "raised",       "softGlow",   "knob",      "clipRounded",  "levelBar",  "well",
                                                  "diamond",  "circle",   "shadow",        "glow",     "wave:zooming", "wave:build", "wave:tile", "wave:noimage", "wave:first" };
    static constexpr int kProfCount = (int)(sizeof(kProfNames) / sizeof(kProfNames[0]));
    bool profiling = false;
    double profMs[kProfCount]{};
    long long profCalls[kProfCount]{};
    bool initialise(HWND);
#ifdef _WIN32
    // Use a transparent DirectComposition surface over the window's DWM backdrop.
    void enableWindowComposition() { composition = true; }
    bool windowComposition() const { return composition; }
#endif
    bool initialiseText();   // (text measured, nothing drawn: no window, no device - a headless app's layout)
    // (expires as this canvas goes: one kept beyond a frame - a host's measure, for input between frames - is kept weakly)
    std::weak_ptr<const void> lifetime() const { return alive_; }
    // drawn into a picture of its own, w x h device pixels at dpi: no window, nothing shown - read back by captureNext
    // (a headless render, a test's); resizeOffscreen to another size
    // skiaFrame (set before initialiseOffscreen): its frame drawn by Skia (CanvasSkia.h) - as Chrome draws the web - not by
    // Direct2D; where the build has no Skia frame, Direct2D as before
    bool skiaFrame = false;
    bool initialiseOffscreen(unsigned w, unsigned h, float dpi = 96, bool alpha = false);   // (alpha: kept - premultiplied, read back as drawn: a sprite)
    bool resizeOffscreen(unsigned w, unsigned h);
    void resize(unsigned width, unsigned height);
    bool begin();
    bool end();
    // UI tests: the next frame end()s into `captured` too (BGRA, capturedW x capturedH device pixels), read back before it is shown.
    bool captureNext = false;
    std::vector<uint32_t> captured;
    unsigned capturedW = 0, capturedH = 0;
    float forcedDpi = 0;   // > 0: render at this DPI whatever the window's (UI tests: "scale")
    // The interface larger (or smaller) than the system's scale asks (set before initialise): drawn at that resolution,
    // so every edge still lands on device pixels. A window's DIPs are then its pixels / (dpi / 96 * uiZoom).
    float uiZoom = 1;
    // A flip-model swap chain (set before initialise): for a child window inside another program's (a plugin's view in a
    // host), where the blt model's frames never reached the screen. The app keeps the blt model (its native edit boxes).
    bool flip = false;
    // Drawn without the graphics card (Windows' software renderer, WARP): set before initialise when the driver froze
    // the app last time, or set by end() itself after kFailLimit frames in a row that could not be drawn or shown
    // (a driver that fails every Present: the device was rebuilt every frame, nothing ever reached the screen).
    static constexpr int kFailLimit = 3;
    bool software = false, fellBack = false;   // fellBack: end() switched to software this run (the app tells, and remembers it)
    int failures = 0;
    long lastError = 0;   // frames in a row that failed, and the last failure's HRESULT
    // Clips left pushed when a frame (or a sprite) ended, popped then so its EndDraw can't fail on them, and pops with
    // none pushed, ignored: how often since the start (0: the drawing code is balanced; the diagnostics tell).
    int clipLeaks = 0, strayPops = 0;
    unsigned strayFrom = 0;   // the first stray pop's caller, as an offset into the program (diagnostics: a source line from symbols)
    unsigned presented = 0;   // frames shown so far
    long lastWindowPresent = 1;   // last swapchain HRESULT; S_FALSE when end() did not call Present
    double lastWindowPresentMs = 0;   // Present call only; excludes EndDraw and sprite/cache housekeeping
    int failNext = 0;   // UI tests: this many coming frames fail as if Present did
    void failed(long hr);
    bool givenUp() const { return software && failures >= kFailLimit; }   // even the software renderer fails: no more retrying every frame
    void grayscaleText();
    struct LargeGray {
        Canvas& c;
        bool on = false;
        LargeGray(Canvas& c, float size);
        ~LargeGray();
    };   // (a text's size past ClearType's: grey while it is drawn)
    // text drawn live in ClearType, onto what is under it, while set (and not grey): a component's text, as Chrome draws it;
    // unset, text is a kept grey picture each (the immediate-mode chrome's)
    bool clearType = false;
    float textAlpha = 1;   // (text's own alpha - a fill-opacity: in its colour, not a layer, which would take its ClearType)
    bool textGray(bool on);   // (grey text for a while - the previous setting back from it)   // text antialiased in grey, not ClearType (the same pixels on any display)
    bool grayText = false, grayAlways = false;   // (grayAlways: grayscaleText() - no text in ClearType, whatever textGray asks)
    unsigned fontGen = 0;   // (the text formats' generation: made again when a font file is added or the installed fonts change - in the caches' keys with their address)
    void clear(uint32_t);
    void clearTransparent();   // (every pixel transparent: what is drawn next comes out with its alpha - a sprite)
    bool spritesMadeOnly = false;   // (while set: a cached drawing is made - for what reads it later - but not drawn)
    void fill(Rect, uint32_t, float alpha = 1, float radius = 0);
    void outline(Rect, uint32_t, float thickness = 1, float radius = 0, float alpha = 1);
    // The same, dashed: `dash` on, `gap` off (px), starting `offset` px along it (moved over time: marching ants).
    void dashedOutline(Rect, uint32_t, float thickness, float radius, float alpha, float dash, float gap, float offset);
    void line(float x1, float y1, float x2, float y2, uint32_t, float thickness = 1, float alpha = 1);
    void text(Rect, std::wstring_view, float size = 12, uint32_t colour = theme::text, bool bold = false, bool centred = false);
    // text drawn from here to endTextGroup as one picture, `version` naming it (what it draws from its first text's
    // whole-DIP corner: the same group moved by whole DIPs is the same picture) - a paragraph's glyphs, drawn on the
    // graphics card one draw instead of one each (ooidget-native's d2dshim: DrawTextLayouts). Elsewhere - Windows'
    // Direct2D, a Skia frame - each is drawn as ever
    // (nothing where no picture of it would be kept: keepsTextPictures.) `corner`: where its places are counted from
    void beginTextGroup(uint64_t version, D2D1_POINT_2F corner);
    // the group `version` drawn again from `corner`, when it was drawn lately: its texts are not asked for again
    bool drawTextGroup(uint64_t version, D2D1_POINT_2F corner);
    void endTextGroup();
    void dropTextGroup() noexcept;   // (a group abandoned, an exception's way out: what it collected is not drawn)
    bool keepsTextPictures();   // (whether a text group drawn now is kept as its picture: on the graphics card)
    // A font weight for the text drawn until it is set back to 0 (DirectWrite's 100..950; 0: normal / bold's semi-bold)
    void weight(int w) { weightOverride = w; }
    // italic for the text that follows (CSS font-style: italic): a face of the family so styled - a file's added under its
    // name, or an installed one - where there is one
    void italic(bool on) { italicOverride = on; }
    // and its width, CSS's font-stretch as a number (1 ultra-condensed .. 3 condensed, 4 semi-condensed, 5 normal .. 9; 0: normal)
    void stretch(int s) { stretchOverride = s; }
    // A variable font's axis values (a tag as four chars - "wght", "wdth" - and its value) for the text that follows; {} for none.
    void fontAxes(std::vector<std::pair<std::string, float>> a) { axesOverride = std::move(a); }
    // A font file (.ttf/.otf) added to the faces text can name; true once it is there.
    bool addFontFile(const std::wstring& path);
    // A Canvas-local family for a single-face file. The face's style and weight range come from the file;
    // upright faces are preferred when present, then the closest weight. Replaces the same style and weight range.
    // Explicit axes can affect Skia drawing without affecting layout or cap height. On macOS, alias drawing ignores
    // explicit axes and stretch to match layout.
    // May be called before initialising the Canvas. False leaves the family unchanged.
    bool addFontFile(const std::wstring& path, const std::wstring& alias);
    // The current face's line at a size (its baseline below the line's top, the line's height) and its cap height, DIPs.
    struct LineMetrics { float baseline = 0, height = 0, cap = 0, central = 0; };   // (central: the baseline below the face's middle - (ascent - descent) / 2, SVG's dominant-baseline central)
    LineMetrics lineMetrics(float size, bool bold = false);
    // Text centred optically in a box: how far below its box text(r) draws it to put the face's caps, not its line box,
    // in the middle - the cap height from the face's outlines when its file is here (GlyphInk.h). Any face, size, box.
    float opticalShift(float size, bool bold = false);
    // A text's ink across, from its pen start: where the glyphs' ink begins and ends (DIPs) and its advance.
    struct Ink { float left = 0, right = 0, advance = 0; };
    Ink ink(std::wstring_view s, float size, bool bold = false);
    float pixelScale() const { return scale; }   // (device pixels per DIP)
    void face(const std::wstring& family) { familyOverride = family; }   // a built-in face for what follows (L"Permanent Marker"); {} back to the UI's
    bool hasFace(const std::wstring& family) const;
    // The built-in faces (Assets.h) by the families their own files name: the interface's - text's unless face() says
    // otherwise - and the display face's ("" when none is built in), for face(displayFace()). A component names its own
    // through the theme's tokens instead (font.family.label, font.family.title).
    const std::wstring& uiFace() const { return uiFamily; }
    const std::wstring& displayFace() const { return displayFamily; }
    std::wstring firstFace(const std::wstring& list) const;   // (a CSS font-family list: its first face here)   // (a face the built-in collection holds - built in, or from a font file added)
    size_t fontFileCount() const { return fontFiles.size(); }
    // wrapped onto as many lines as the box holds; centred in it up and down, or from its top (top)
    void paragraph(Rect, std::wstring_view, float size = 12, uint32_t colour = theme::text, bool top = false);
    float paragraphHeight(std::wstring_view, float width, float size = 12);
    float textWidth(std::wstring_view, float size = 12, bool bold = false);
    // the caret stops of s on one line, as text() lays it out: for each UTF-16 offset 0..n its x from the line's start, from
    // one layout's clusters (a cluster's inner offsets spread evenly across it); none when the layout gives no clusters
    // (macOS' shim for now)
    std::vector<float> caretStops(std::wstring_view s, float size = 12, bool bold = false);
    bool graphic(Rect, std::wstring_view name, float viewW, float viewH);   // full-colour SVG asset
    bool icon(Rect, std::wstring_view name, uint32_t colour = theme::text);
    // A built-in SVG drawn as vectors at its own proportions (vw x vh: its viewBox), stretched to r - a font's glyph;
    // stroked in colour, no sprite (crisp at any size)
    bool glyph(Rect, std::wstring_view name, uint32_t colour, float vw, float vh);
    // Any SVG document given as text (full colour, viewport vw x vh), parsed once per key and drawn as vectors into r,
    // turned by angle degrees (clockwise) about its centre - a widget model a Front brings with it
    bool svg(Rect r, const std::wstring& key, std::string_view text, float vw, float vh, float angle = 0, float alpha = 1);
    // what is drawn until popOpacity, faded as a whole (a layer)
    void pushOpacity(float alpha);
    // A group (layers.md, Blending): what is drawn between pushGroup and popGroup goes into a transparent surface of its own,
    // then is composited onto what was under it - source-over (mode 0: an isolated group), or by a blend mode (Blend.h's
    // Mode), over area r (layout units: all it can reach) - with the W3C formulas: on the backdrop read back (Direct2D), or
    // Skia's own blend modes (the Skia frame, as Chrome). false: no group here - drawn straight; popGroup is then not called.
    bool pushGroup(uint8_t mode, Rect r);
    void popGroup();
    // A filtered group (effects.md, Filters on the layer): what is drawn until popGroup, blurred by sigma (layout units) and put
    // through the colour matrix, over area r (all it can reach); clip (points, or empty): the result kept inside that outline
    bool pushFilter(float sigma, const std::array<float, 20>& matrix, const std::vector<float>& clip, Rect r);
    // A backdrop (effects.md, Backdrop and glass): what is drawn so far under the outline (points, layout units) - and as far
    // round it as the blur reaches - blurred by sigma (layout units), put through the colour matrix (4 x 5, straight sRGB
    // RGBA, Backdrop.h) and laid back inside the outline. The Skia frame blurs with Skia's own blur, as Chrome does.
    // refract, refractWidth (layout units, 0 none): refraction's displacement within that width of the outline (BackdropFilter.h)
    void backdrop(const std::vector<float>& outline, float sigma, const std::array<float, 20>& matrix, float refract = 0, float refractWidth = 0);
    void popOpacity();
    // An SVG sprite font: each glyph a filled outline (SVG path data) in units where the cap height is 100 and the
    // baseline y = 100 (y down), with its advance. Each glyph is drawn once per colour and pixel size into a sprite.
    struct SvgFont {
        struct Glyph {
            float advance = 0;
            std::string path;
        };
        std::unordered_map<wchar_t, Glyph> glyphs;
    };
    void addFont(const std::wstring& name, SvgFont font);
    bool hasFont(const std::wstring& name) const { return svgFonts.contains(name); }
    // text from x (align 'l', 'c' or 'r') on a baseline; cap: the cap height in px; tracking in font units.
    // Characters the font lacks fall back to the UI font. Returns the width drawn.
    // cached=false: drawn as vectors where it falls (sub-pixel), not as whole-pixel sprites - a grid whose cells must match
    // hscale: the letters condensed (< 1) or widened horizontally - a title squeezed to fit its space, as printed
    // snap: the baseline put on a whole device pixel row (off by default) - flat feet land on a row, crisp at any scaling;
    //   the cap height and the width are untouched, and a turned or skewed view has no rows, so it is left as it falls
    float fontText(float x, float baseline, std::wstring_view text, const std::wstring& font, float cap, uint32_t colour, char align = 'l', float tracking = 0, bool cached = true, float hscale = 1,
                   bool snap = false);
    float fontTextWidth(std::wstring_view text, const std::wstring& font, float cap, float tracking = 0) const;
    void circle(float x, float y, float radius, uint32_t, float alpha = 1);
    // Anti-aliased polygon fill and polyline stroke (points as x,y pairs).
    void polygon(const std::vector<float>& xy, uint32_t, float alpha = 1);
    void polygonGradient(const std::vector<float>& xy, float y0, float y1, uint32_t top, uint32_t bottom, float topAlpha = 1, float bottomAlpha = 1);
    void polyline(const std::vector<float>& xy, uint32_t, float width = 1, float alpha = 1, bool roundCaps = false);
    void strokeClosed(const std::vector<float>& xy, uint32_t, float width = 1,
                      float alpha = 1);   // (a closed outline stroked, its corners round - as SVG strokes a closed path with stroke-linejoin round)
    // Rotating 270-degree arc; phase in turns (advance with time).
    void spinner(float cx, float cy, float radius, uint32_t colour, float phase);
    // Glassy rhombus: vertical gradient top->bottom, dark outline, light rim.
    void diamond(float cx, float cy, float halfWidth, float halfHeight, uint32_t top, uint32_t bottom);
    void knob(Rect, float value, uint32_t colour, bool bipolar = false);   // normalised -1..1
    // A gradient ring knob (first drawn for the application): a thick ring (a dark track, the value as an arc shading purple, pink, amber along the way), a dark
    // body inside it and a short pointer in the colour the arc has reached. value 0..1; glow 0..1 lifts the arc (the beat).
    // solid: one colour for the arc instead (0: the shading); ring: its thickness against the default.
    void ringKnob(Rect, float value, float glow = 0, uint32_t solid = 0, float ring = 1);
    static uint32_t ringColour(float t);   // the arc's colour at t (0..1 of its sweep)
    // Shaded vector art: vertical gradient, soft drop shadow, radial glow and
    // a glass panel (translucent tint + top sheen + light rim).
    void gradient(Rect, uint32_t top, uint32_t bottom, float topAlpha = 1, float bottomAlpha = 1, float radius = 0);
    // A gradient through `colours` (evenly spaced) along the line (x0, y0) - (x1, y1), filling r. Its brush is cached by
    // its colours: animate it by moving the line, never by changing the colours.
    void gradientLine(Rect r, const std::vector<uint32_t>& colours, float alpha, float x0, float y0, float x1, float y1);
    void shadow(Rect, float radius, float spread = 14, float alpha = .45f);
    void glow(float x, float y, float radius, uint32_t, float alpha = .35f);
    // A wide, faint glow over r, centred at (x, y): computed per device pixel in full precision and dithered as it is
    // rounded to 8 bits, so it shows no rings (a radial gradient brush that faint does). Cached; rebuilt only when r's
    // size changes by more than a few percent (stretched until then).
    void softGlow(Rect r, float x, float y, float radius, uint32_t, float alpha);
    void glass(Rect, float radius, uint32_t tint = theme::panel, float alpha = .82f);
    // Slightly raised button face: soft shadow, gentle top-to-bottom shade,
    // top highlight and darker bottom lip. The only "3D" element in the UI.
    void raised(Rect, float radius, uint32_t face, bool hover = false, bool active = false);
    // The face inside a raised button's dark ring, and its corner radius: where a fill
    // (a level, progress) goes so it sits within the button's rim.
    static Rect raisedBody(Rect r, float* radius = nullptr)
    {
        const float k = r.h / 40;
        if (radius) *radius = std::max(0.f, 10 * k);
        return r.inset(2 * k);
    }
    // The centre line of that dark ring (to stroke over it), its radius and thickness.
    static Rect raisedRim(Rect r, float* radius, float* thickness)
    {
        const float k = r.h / 40;
        *radius = 11 * k;
        *thickness = 2 * k;
        return r.inset(k);
    }
    // Inset field (Pro-Q style well): darker top, shadowed upper edge, faint light rim.
    void well(Rect, float radius = 6);
    // --- Procedural hardware: arcs, ellipses, gradients, rotation, textures made in code -----------------------------
    struct Stop {
        float pos;
        uint32_t rgb;
        float alpha;
    };
    void arc(float cx, float cy, float radius, float fromDeg, float toDeg, uint32_t c, float width, float alpha = 1, bool roundCaps = false);   // 0 deg = up, clockwise
    void ellipse(float cx, float cy, float rx, float ry, uint32_t c, float alpha = 1);
    void ellipseOutline(float cx, float cy, float rx, float ry, uint32_t c, float width = 1, float alpha = 1);
    // an ellipse filled with a radial gradient whose centre sits at (fx,fy) (a highlight off-centre: domes, bakelite)
    void radial(float cx, float cy, float rx, float ry, float fx, float fy, const std::vector<Stop>& stops);
    // a rectangle (or rounded) filled with a linear gradient between two points, any number of stops
    void linearFill(Rect r, float x0, float y0, float x1, float y1, const std::vector<Stop>& stops, float radius = 0);
    void pushRotation(float deg, float cx, float cy);   // everything drawn until popTransform() is rotated about (cx,cy)
    void pushView(float zoom, float ox, float oy);   // a pan / zoom: what is drawn at p lands at p * zoom + (ox, oy), until popTransform()
    void pushView(float zoomX, float zoomY, float ox, float oy);   // the same, each axis its own (a plane tilted away: y foreshortened)
    // any affine map (x' = m11 x + m21 y + dx, y' = m12 x + m22 y + dy), over the current one, until popTransform()
    void pushAffine(float m11, float m12, float m21, float m22, float dx, float dy);
    // a flat picture of a drawing: painted once into a bitmap (res: its pixels a unit, at the screen's DPI), cached by key,
    // then drawn under whatever transform is current - turned, sheared, foreshortened (a layer seen in 3D)
    bool flatLayer(const std::wstring& key, Rect r, float res, const std::function<void(Rect)>& paint, float alpha = 1);
    // A baked part relit on the graphics card: its geometry (a bake::GBuffer, made by `geometry` once a key and pixel size)
    // uploaded once, then shaded for each light by a compute shader - the physically based model of bake::shade, a key
    // light and a fill - straight into a bitmap on the card, drawn turned by angle (degrees). false: no GPU path here (no
    // device, no compute shaders, compile failed) - the caller shades on the CPU as before.
    bool relit(const std::wstring& key, Rect r, const std::function<const bake::GBuffer*(int, int)>& geometry, const ooidget::render3d::Rig& rig, float angle = 0,
               float alpha = 1);   // (rig: up to four lights, as bake::shade's)
    // A part's shadow from its shape: its height field (a G-buffer's `height`, over r) cast onto the panel by a light toward
    // (lx, ly) on the panel, `rise` units up per unit across (its elevation) - each point of the panel marched toward the
    // light, in shadow where the shape stands above that line; its edge widening by `soft` per unit it falls (the light's
    // size). Drawn black into `area` (r and the room its shadow falls in), on the graphics card; false: no GPU path.
    bool shapeShadow(const std::wstring& key, Rect r, Rect area, const std::function<const bake::GBuffer*(int, int)>& geometry, float lx, float ly, float rise, float soft, float alpha,
                     float blur = 0);   // (blur: a Gaussian over it, its sigma in units - diffuse)
    // An extension point: the GPU pass behind relit and shapeShadow, a renderer's to provide (an app's renderer may register one). The core
    // has none of its own: without one both say no, and the caller shades on the CPU. The pass is given the surface drawn
    // on, its device, the frame and a slot for its own resources on that device.
    struct GpuTarget {
        ID2D1DeviceContext5* target;
        ID3D11Device* device;
        uint64_t frame;
        std::shared_ptr<void>& state;
    };
    struct RelightPass {
        virtual ~RelightPass() = default;
        virtual bool relit(GpuTarget& t, const std::wstring& key, Rect r, const std::function<const bake::GBuffer*(int, int)>& geometry, const ooidget::render3d::Rig& rig, float angle,
                           float alpha) = 0;
        virtual bool shapeShadow(GpuTarget& t, const std::wstring& key, Rect r, Rect area, const std::function<const bake::GBuffer*(int, int)>& geometry, float lx, float ly, float rise, float soft,
                                 float alpha, float blur) = 0;
    };
    static void setRelightPass(std::shared_ptr<RelightPass> pass);   // (null: none - every canvas back on the CPU path)
    static bool hasRelightPass();
    static std::shared_ptr<RelightPass>& relightPass();   // (the one registered: CanvasRelightPass.cpp, apart from the canvas)
    void popTransform();
    // While a window is being resized: a cached drawing missing at the new size draws its last bitmap stretched instead of
    // being made again (one per size per frame is what makes a live resize stutter); clear it once the size settles and
    // repaint: everything is made sharp at the final size
    bool preferStale = false;
    size_t spriteCount() const { return sprites.size(); }
    // Protections for a steady frame rate on any machine: the cached bitmaps' memory is capped (least recently drawn go
    // first), and only so many new ones are made a frame - past that, a sprite draws directly this frame and is cached on
    // a later one (a page full of new widgets fills in over a few frames instead of stalling one)
    size_t spriteBudgetBytes = 384ull << 20;
    float rasterStep = 1;   // (> 1: an async bake's pixel size rounded up to a power of this - a resize within a step keeps its bake, drawn scaled)
    int newPictureBudget = 1 << 30;   // (pictures decoded a frame, at most; one past it is drawn in a later frame - picturesPending says there is one)
    bool picturesPending() const { return picturesLeft; }
    int newSpriteBudget = 24;
    size_t spriteBytes() const { return spriteBytesNow; }
    uint64_t spriteBudgetSkips() const { return budgetSkips; }
    int spritesMadeThisFrame() const { return newSpritesThisFrame; }   // (the frame's new cached drawings, so far)
    Rect snapToPixels(Rect r) const;   // (r grown to whole device pixels through the current transform - a picture laid down unresampled)
    float zoomNow() const;   // the current transform's scale (1: none) - a cached drawing made at it stays sharp
    // raw premultiplied BGRA pixels (a procedurally made texture), uploaded once per key, drawn stretched into r
    bool texture(Rect r, const std::wstring& key, unsigned w, unsigned h, const std::function<void(uint32_t* px)>& make, float alpha = 1);
    void discardTexture(const std::wstring& key) { textures.erase(key); }   // (one replaced every frame - a progressive render's - dropped as the next comes)
    void clip(Rect);
    bool drawScene(std::span<const prim::Primitive>);   // Linux primitive renderer, when active.
    static bool sceneSelected();   // (whether that renderer is the one drawing: none, false)
    struct SceneTextCounts { size_t drawn = 0, fallback = 0; };
    static SceneTextCounts sceneTextCounts();   // (its texts so far: drawn by it, left to the fallback - a host's coverage log)
    void clipRounded(Rect, float radius);   // anti-aliased rounded clip (layer)
    void clipPath(const std::vector<float>& xy);   // anti-aliased clip to a closed polygon - a mask for a texture (layer)
    void fade(Rect, float opacity);   // what is drawn until unclip() shows at this opacity, clipped to the rect (layer)
    // what is drawn until unclip() shows only where a tiled mask is opaque (its alpha: 1 kept, 0 cut through - a worn print);
    // the tile made once by make (premultiplied BGRA, size x size), anchored at the rect (layer)
    bool maskPattern(Rect r, const std::wstring& key, int size, const std::function<void(uint32_t*, int)>& make);
    // The frame as shown, kept: keepFrameNext makes the next end() copy it (on the card, before it goes to the screen).
    bool keepFrameNext = false;
    bool hasKeptFrame() const { return kept != nullptr; }
    void dropKeptFrame()
    {
        kept.Reset();
        dust.clear();
        oldKept.Reset();
        oldDust.clear();
    }
    // Disintegration of the kept frame's `r` (drawn over whatever is under it now): a burning edge sweeps across it -
    // left to right, ragged with noise - and lets it go as `cell`-sized grains in their own colours; they swirl on a curl-
    // noise wind, fall to `floorY`, bounce, settle and fade while their glow cools. dissolveStart() once, then
    // dissolve(seconds since the start) every frame (as fast as the screen can: it wants every frame) until it is false.
    void dissolveStart(Rect r, float floorY, float cell = 3);
    bool dissolve(double seconds);
    void unclip();   // pops the most recent clip of either kind
    void clipNative(const D2D1_RECT_F&);   // an axis-aligned clip as given (unsnapped), on the same stack (unclip pops it)
    // Encoded image (JPEG/PNG bytes), decoded once and cached under `key`.
    // Cached decoded image, centre-cropped to r; radius > 0 rounds the corners
    // with a bitmap brush (no clip layer: layers are expensive per frame).
    bool image(Rect, const std::wstring& key, const std::vector<unsigned char>& bytes, float alpha = 1, float radius = 0);
    // An image at its full resolution (a skin's rendered faceplate), stretched to r with high-quality filtering; decoded
    // once per key and kept (image() above downscales to cover size)
    // (frames > 1: the picture a filmstrip - that many frames stacked top to bottom, frame the one drawn)
    bool picture(Rect, const std::wstring& key, const std::vector<unsigned char>& bytes, float alpha = 1, int frame = 0, int frames = 1);
    // that picture's size in its own pixels, the whole strip's for a filmstrip (decoded once, kept under key as picture keeps it);
    // false when its bytes are no picture
    bool pictureSize(const std::wstring& key, const std::vector<unsigned char>& bytes, float& w, float& h);
    // A caller-owned drawing cached at device resolution. Include content identity in key; call discardCachedDrawing
    // when evicting it from the caller's memory budget. Device loss rebuilds it through paint on the next use.
    // the same, painted at its own coordinates (no offset to apply): paint() draws exactly as it would directly. Inside
    // another cached drawing it returns false - the caller draws directly - so a painter can wrap itself in it
    bool cachedAt(const std::wstring& key, Rect box, const std::function<void()>& paint);
    // a picture kept under one key and painted again in place when its version changes - a part that changes often
    // (no new picture each time it does)
    // (opaque: the paint covers the box - its text then ClearType, as drawn straight to the window, not greyscale)
    bool keptAt(const std::wstring& key, uint64_t version, Rect box, const std::function<void()>& paint, bool opaque = false);
    // a kept picture's version where it is drawn: the same version at another place another (the Skia frame's pictures
    // play back where they were recorded - ooidget-core's DrawList.h: a kept hash names a drawing relative to its box)
    static uint64_t placedVersion(uint64_t version, Rect box);
    bool cachedDrawing(const std::wstring& key, Rect, const std::function<void(Rect)>& paint);
    // a cached drawing's pixels read back (as drawn at r under the current view: premultiplied 0xAARRGGBB, W x H) - for
    // what its own pixels are needed as data: a reflection of the panel. Slow (a copy off the card): once, not a frame.
    // false: not cached at that size
    bool readCachedDrawing(const std::wstring& key, Rect r, std::vector<uint32_t>& px, int& W, int& H);
    // (blurred / shadowOf: the API is the portable part - Direct2D's Gaussian blur and shadow effects here; a macOS backend
    //  gives the same calls with Core Image / Core Graphics: CIGaussianBlur, a CGContext shadow)
    // A drawing blurred (a Gaussian of sigma layout units), made once per key and size and blitted after: soft shadows,
    // glows, a photograph's depth. paint draws into r (its own coordinates); the result spills sigma * 3 round it. Works
    // inside a cached drawing too (its own context). false: not possible here (a turned view) - draw something else.
    // (version: one picture kept under the key and painted again in place when it changes - a part whose shape moves
    // every frame, no new bitmaps each time)
    bool blurred(const std::wstring& key, Rect r, float sigma, const std::function<void(Rect)>& paint, float alpha = 1, const uint64_t* version = nullptr);
    // A drawing's shadow, as an image editor's drop shadow: its shape (alpha) in colour, blurred by sigma - any drawing
    // (an SVG model, shapes); made once per key and size, then blitted (alpha: its opacity). Drawn where paint drew it
    // (offset it by drawing it offset).
    bool shadowOf(const std::wstring& key, Rect r, float sigma, uint32_t colour, const std::function<void(Rect)>& paint, float alpha = 1, const uint64_t* version = nullptr);
    // An image computed pixel by pixel (make(pixels, W, H): premultiplied BGRA, W x H device pixels - a lit surface, a
    // material), made once per key and size and blitted after; r in layout units. false: a turned view.
    bool rasterImage(const std::wstring& key, Rect r, const std::function<void(uint32_t*, int, int)>& make, float alpha = 1, float angle = 0);   // (angle: degrees, drawn turned about r's centre)
    // The same, its pixels made on a worker thread: never a stall. Until they are ready it draws the key's last image (any
    // size, stretched) or nothing (false); once they are, onAsyncReady asks for a frame. make runs off the UI thread: it
    // must own everything it reads (capture by value). A cached drawing painted while one was pending is remade when it lands.
    // family: images of one thing as it changes (a component edited live) - each stands in for the next while that is made,
    // and a newer one supersedes the family's queued ones (a slider dragged bakes only where it stops, never every step)
    bool rasterImageAsync(const std::wstring& key, Rect r, std::function<void(uint32_t*, int, int)> make, float alpha = 1, float angle = 0, const std::wstring& family = {});
    // The same pixels, made on a worker thread, given rather than drawn - for another renderer to draw (Skia's SVG): the
    // key's at r's size once landed, else the family's newest landed (stood in), else null while the first is made
    struct RasterPixels {
        std::vector<uint32_t> px;
        int W = 0, H = 0;
    };
    std::shared_ptr<const RasterPixels> rasterPixelsAsync(const std::wstring& key, Rect r, std::function<void(uint32_t*, int, int)> make, const std::wstring& family = {});
    std::function<void()> onAsyncReady;   // (called from a worker: must be thread-safe - e.g. invalidate the window)
    size_t asyncPending() const;
    std::wstring rasterShown(const std::wstring& family) const
    {
        const auto it = rasterLatest.find(family);
        return it == rasterLatest.end() ? std::wstring() : it->second;
    }   // (the family's picture shown last: its key)
    // r filled with a repeating tile (a texture: grain, noise), made once per key by make(pixels, size) - size x size
    // premultiplied BGRA, one pixel a unit - and drawn as one fill (a bitmap brush), never per element
    bool fillPattern(Rect r, const std::wstring& key, int size, const std::function<void(uint32_t*, int)>& make, float alpha = 1, float patternScale = 1);
    void discardCachedDrawing(const std::wstring& key);
    // a texture: w x h premultiplied BGRA pixels (made once a key, kept), repeated over the rect from its top left - a
    // surface's grain or noise drawn in one fill
    void texture(Rect, const std::wstring& key, int w, int h, const std::vector<uint32_t>& pixels, float alpha = 1);
    // r through the current transform, in device pixels (false: turned or skewed - not a box any more)
    bool deviceRect(Rect r, Rect& out) const;
    // premultiplied BGRA pixels exactly on device pixels (x, y): one texel each, nothing resampled - a painter's layer as
    // Skia drew it. key: its bitmap, kept and refilled while the size holds
    void devicePixels(int x, int y, int w, int h, const std::wstring& key, const uint32_t* px);
    bool moreFrames = false;   // this frame drew something provisional (a drawing mid-zoom): paint another, it sharpens
protected:
    // An app's own drawings on the canvas (a subclass of it, reaching its Direct2D state below) keep their caches here:
    // trimCaches every 120 frames (drop what was not drawn for a while: frameNo says when), deviceLost when the render
    // target is made anew (everything device-bound goes)
    virtual void trimCaches() {}
    virtual void deviceLost() {}
    std::vector<bool> clipLayers;
    // UI typeface: Inter loaded privately from <exe dir>\Fonts, else Segoe UI.
    Microsoft::WRL::ComPtr<IDWriteInMemoryFontFileLoader> fontLoader;   // keeps the built-in Inter readable
    Microsoft::WRL::ComPtr<IDWriteFontCollection1> uiFonts;
    std::wstring uiFamily = L"Segoe UI", displayFamily;
    bool uiTypographic = false;   // (the built-in faces in the typographic model: a variable one family, its axes set by format)
    void loadFonts();
    D2D1_RECT_F snapped(Rect) const;   // rect with edges on whole device pixels
    float scale = 1;   // device pixels per DIP, for pixel snapping
    std::map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap1>> images;   // per render target
    struct SoftGlow {
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
        UINT w = 0, h = 0;
        float x = 0, y = 0, radius = 0, alpha = 0;
        uint32_t colour = 0;
    };
    SoftGlow glowCache;   // softGlow()'s image (per render target)
    HWND window = nullptr;
    bool offscreen = false, offAlpha = false;
    unsigned offW = 0, offH = 0;
    float offDpi = 96;   // (initialiseOffscreen's)
    bool attachOffscreen();
    Microsoft::WRL::ComPtr<ID2D1Factory1> factory;
    Microsoft::WRL::ComPtr<ID3D11Device> gpu;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapchain;
#ifdef _WIN32
    bool composition = false;
    Microsoft::WRL::ComPtr<IDCompositionDevice> compositor;
    Microsoft::WRL::ComPtr<IDCompositionTarget> compositionTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> compositionVisual;
#endif
    Microsoft::WRL::ComPtr<ID2D1DeviceContext5> target;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> output;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> kept;   // keepFrameNext's copy
    // the dissolve's grains (positions in DIPs; src in the kept frame's pixels), and its two batches: grains, glows
    struct Grain {
        float x, y, vx, vy, rot, spin, release, landed, hue, ink;
        int bounces;
        D2D1_RECT_U src;
    };   // ink: content 1, background 0
    std::vector<Grain> dust;
    Rect dustRect{};
    float dustFloor = 0, dustCell = 3;
    double dustLast = 0;
    // a dissolve still going when the next began (switched back mid-way): its grains go on, fading out fast, over the new
    std::vector<Grain> oldDust;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> oldKept;
    Rect oldRect{};
    float oldFloor = 0, oldCell = 3;
    double oldLast = 0, oldOffset = 0;
    bool runDust(std::vector<Grain>& grains, ID2D1Bitmap1* bmp, Rect rect, float floor, float cell, double& last, double sec, float fade);
    Microsoft::WRL::ComPtr<ID2D1SpriteBatch> grainBatch, glowBatch;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> glowDot;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    std::map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap1>> textures;
    std::vector<D2D1_MATRIX_3X2_F> transforms;
    Microsoft::WRL::ComPtr<IDWriteFactory> fonts;
    struct TextStyle {
        float size;
        bool bold, centred;
        Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
        Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis;
        int weight = 0;
        std::wstring family;
        int stretch = 0;
        std::vector<std::pair<std::string, float>> axes;
        bool italic = false;
    };
    int weightOverride = 0, stretchOverride = 0;
    bool italicOverride = false;
    std::vector<std::pair<std::string, float>> axesOverride;
    std::vector<std::wstring> fontFiles;   // (added by addFontFile: loaded with the built-in faces)
    struct FontAlias {
        Microsoft::WRL::ComPtr<IDWriteFontCollection1> collection;
        std::wstring family, path;
        DWRITE_FONT_STYLE style = DWRITE_FONT_STYLE_NORMAL;
        int minWeight = 0, maxWeight = 0;
        std::shared_ptr<ooidget::FontOutlines> outlines;
        std::shared_ptr<skf::FileTypeface> skia;
        bool identifyFace();
        bool readTraits(const std::vector<unsigned char>& bytes);
        bool sameStyle(const FontAlias&) const;
        int nearestWeight(int weight) const;
    };
    std::unordered_map<std::wstring, std::vector<FontAlias>> fontAliases;
    bool ensureTextFactory();
    bool ensureFontLoader(IDWriteFactory5*);
    bool loadFontAlias(FontAlias&);
    int fontWeight(bool bold) const;
    const FontAlias* fontAlias(const std::wstring& name, int weight) const;
    const FontAlias* selectedAlias(int weight) const;
    std::wstring familyOverride;
    // Laid-out text reused across frames. Text that fits its box is keyed without the box's width (a name shown whole
    // is laid out once, however its region is zoomed); trimmed text by the width in 2 px steps. Entries unused for a
    // few seconds go; widths are kept by format and string.
    struct CachedLayout {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        uint64_t frame = 0;
    };
    using Layouts = std::unordered_map<std::wstring, CachedLayout>;
    Layouts layouts;
    std::unordered_map<std::wstring, float> widths;
    float naturalWidth(IDWriteTextFormat* f, std::wstring_view s);
    std::vector<TextStyle> styles;
    IDWriteTextFormat* format(float size, bool bold, bool centred);
    unsigned installedFontsSeen = 0;   // (the installed fonts' generation the styles were made in: followInstalledFonts')
    void followInstalledFonts();
    std::unordered_map<std::wstring, Microsoft::WRL::ComPtr<ID2D1SvgDocument>> icons;
    std::unordered_map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap1>> patterns;   // (fillPattern's tiles)
    struct LoadedFont {
        SvgFont font;
        std::unordered_map<wchar_t, Microsoft::WRL::ComPtr<ID2D1SvgDocument>> docs;
    };
    std::unordered_map<std::wstring, LoadedFont> svgFonts;
    // Gradient brushes reused across frames, one per set of stops (creating them was a large share of each frame);
    // their end points are set at each use. Per render target.
    std::unordered_map<std::string, Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush>> gradients;
    ID2D1LinearGradientBrush* linear(const D2D1_GRADIENT_STOP* stops, int count, D2D1_POINT_2F from, D2D1_POINT_2F to);
    bool spriteStretched(const std::wstring& keyWithSize, Rect dest);   // an image already made, drawn into dest (scaled)
    // the sprite's bitmap, made if needed at W x H device pixels by paint (not drawn); null inside another sprite
    ID2D1Bitmap1* spriteBitmap(const std::wstring& key, UINT W, UINT H, const std::function<void(Rect)>& paint);
    uint64_t frameNo = 0;
    // Small things drawn the same way frame after frame (icons, the knob) rendered once into a bitmap at device
    // resolution and blitted: by a second context on the same device, so the frame's clips and layers are untouched.
    // Key: what and how (name, colour, value) plus the size. Unused ones are dropped.
    std::shared_ptr<void> gpuPassState;   // (the relight pass's own resources on this device: dropped with the target)
    struct Sprite {
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
        uint64_t frame = 0;
        uint64_t version = 0;
        bool provisional = false;
        uint64_t gen = 0;
        float fx = 1, fy = 1;
        uint64_t painted = 0;
        bool lacksPicture = false;   // (painted without a picture that was over its frame's budget: painted again)
    };   // (painted: how often - its read-back pixels, the Skia frame's, kept while it is the same)   // (fx, fy: the share of its pixels its drawing fills - the rest the rounding up)   // (provisional: painted with a bake still pending - remade once one lands)
    struct AsyncBakes;
    std::shared_ptr<AsyncBakes> async;
    bool asyncMissed = false;
    void asyncUpkeep();
    std::unordered_map<std::wstring, std::wstring> rasterLatest;
    std::unordered_map<std::wstring, uint64_t> rasterShownSeq;   // (each family's image shown: its count - never one older after it)
    struct KeptPixels {
        std::shared_ptr<const RasterPixels> px;
        uint64_t frame = 0;
    };
    std::unordered_map<std::wstring, KeptPixels> pixelsKept;   // (rasterPixelsAsync's landed: by key and size; dropped unused after a while)
    int newPicturesThisFrame = 0;
    bool picturesLeft = false, picturesLeftNow = false;   // (of the last frame; of this one)
    bool spriteLacksPicture = false;   // (the one being painted)
    int newSpritesThisFrame = 0;
    uint64_t budgetSkips = 0;
    size_t spriteBytesNow = 0, spritesAtBudget = 0;
    std::unordered_map<std::wstring, Sprite> sprites;
    std::unordered_map<std::wstring, std::wstring> spriteLatest;   // (a key's newest bitmap, any size: stretched while resizing)
    Microsoft::WRL::ComPtr<ID2D1Device> d2dDevice;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext5> spriteContext;
    bool filtered(const std::wstring& key, Rect r, float sigma, const std::function<void(Rect)>& paint, float alpha, bool asShadow, uint32_t colour, const uint64_t* version = nullptr);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> blurScratch;
    UINT blurScratchW = 0, blurScratchH = 0;   // (the sharp drawing a blur is made from: one, reused)
    Microsoft::WRL::ComPtr<ID2D1Effect> blurFx, shadowFx;   // (the blur and shadow effects: made once)
    struct Group {
        Microsoft::WRL::ComPtr<ID2D1DeviceContext5> context;
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
        uint8_t mode = 0;
        Rect r{};
        bool skia = false;
        bool filter = false;
        float sigma = 0;
        std::array<float, 20> matrix{};
        std::vector<float> clip;
    };
    bool targetBitmap(Microsoft::WRL::ComPtr<ID2D1Bitmap1>& out) const;   // (what the target draws into, as a bitmap)
    bool readBack(ID2D1Bitmap1* from, int x0, int y0, UINT w, UINT h, std::vector<uint8_t>& out);
    std::vector<Group> groups;
    size_t groupDepth = 0;   // (pushGroup's: one context and surface a nesting level, kept)
    Microsoft::WRL::ComPtr<ID2D1DeviceContext5> blurContext;   // (blurred(): its own, so it works inside a sprite's drawing)
    bool sprite(const std::wstring& key, Rect r, const std::function<void(Rect)>& paint, const uint64_t* version = nullptr);
    bool inSprite = false;
    bool grouping = false;   // (text collected for one DrawTextLayouts: beginTextGroup's)
    static uint64_t nextSerial();
    const uint64_t serial_ = nextSerial();   // (in a group's version: another canvas's layouts may come at these addresses)
    uint64_t groupVersion = 0;
    std::vector<Microsoft::WRL::ComPtr<IDWriteTextLayout>> groupLayouts;   // (held until the group is drawn)
    std::vector<std::pair<D2D1_POINT_2F, D2D1_COLOR_F>> groupPlaces;
    D2D1_POINT_2F groupCorner{};
    // (a group as it was drawn: its layouts, and where from its corner - each in its colour)
    struct KeptGroup {
        std::vector<Microsoft::WRL::ComPtr<IDWriteTextLayout>> layouts;
        std::vector<std::pair<D2D1_POINT_2F, D2D1_COLOR_F>> places;
        uint64_t version = 0;   // (its picture's)
        unsigned fontGen = 0;
        uint64_t frame = 0;
    };
    std::unordered_map<uint64_t, KeptGroup> keptGroups;
    size_t keptGroupTexts = 0;   // (in all of them since the last clearing: a fade makes a new group each frame)
    bool spriteOpaque = false;   // (the sprite being made is covered by its paint: ClearType text in it)
    void glowShape(float x, float y, float radius, uint32_t c, float alpha);   // glow / raised: what their sprites hold
    void raisedShape(Rect r, float radius, uint32_t face, bool hover, bool active);
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> roundStroke;   // round caps and joins
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> roundJoin;   // flat caps, round joins: strokeClosed's
    void knobBody(Rect r);   // what never moves (one sprite a size)
    void knobArc(float x, float y, float fromDeg, float toDeg, float radius, uint32_t col, float width);
    void knobGlow(Rect r);   // the indicator's soft glow, centred in r (a sprite too)
    void iconShape(Rect r, ID2D1SvgDocument* svg, uint32_t c);
    bool createTarget();
#ifdef _WIN32
    bool composeWindow(IDXGIDevice* dxgi);
#endif
    bool attachSurface();
    void colour(uint32_t, float alpha = 1);
    skf::Frame* skFrame = nullptr;   // (the Skia frame: drawn into instead of the target while there is one)
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> skShown;   // (a window's Skia frame, uploaded to be shown: one bitmap, refilled each frame)
    bool sk() const { return skFrame != nullptr; }
    void skSync();   // (the current transform handed to it, before a drawing)
    std::vector<bool> skOpacity;   // (pushOpacity's layers: popped by popOpacity)
    // a Direct2D bitmap's pixels on the Skia frame: read back once (premultiplied BGRA) and kept by key while its paint count holds
    struct SkPixels {
        std::vector<uint32_t> px;
        unsigned w = 0, h = 0;
        uint64_t painted = 0;
        const void* bitmap = nullptr;
        uint64_t frame = 0;
    };
    std::unordered_map<std::wstring, SkPixels> skPixels;
    const SkPixels* skRead(const std::wstring& key, ID2D1Bitmap1* bitmap, uint64_t painted);
    bool readBitmap(ID2D1Bitmap1* bitmap, std::vector<uint32_t>& px, unsigned& w, unsigned& h);
    std::unordered_map<const void*, uint64_t> bitmapGen;   // (a bitmap painted again in place: its count - its read-back pixels then stale)
    // a bitmap drawn: Direct2D's DrawBitmap, or on the Skia frame its pixels (read back once a painting) drawn by Skia
    void drawBitmap(ID2D1Bitmap1* bitmap, const D2D1_RECT_F& dest, float alpha, D2D1_INTERPOLATION_MODE mode, const D2D1_RECT_F* src = nullptr);
    std::unordered_map<std::wstring, std::vector<uint32_t>> patternPixels;   // (fillPattern's tiles' pixels: the Skia frame's)
private:
    // The stages of the larger drawing calls above (Canvas.cpp, beside each), and the state some of them share.
    std::wstring addFaces(IDWriteFontSetBuilder1* builder, std::string_view inter);   // (loadFonts')
    bool collectFaces(IDWriteFactory5* f5, IDWriteFontSet* set);
#ifdef _WIN32
    void faceMetrics(IDWriteTextFormat* f, float size, LineMetrics& out);   // (lineMetrics')
#endif
    bool createDevice(Microsoft::WRL::ComPtr<IDXGIDevice>& dxgi);   // (createTarget's)
    bool createSwapChain(IDXGIDevice* dxgi, const RECT& r);
    void releaseTarget();
    void budgetSprites();   // (end()'s)
    void trimStale();
    void showSkiaFrame();
    void captureFrame();
    void keepFrame();
    HRESULT present(HRESULT result);
    IDWriteRenderingParams* textParams(bool gray);   // (textGray's)
    struct RasterBake;   // (rasterImageAsync's)
    bool rasterSize(RasterBake& b) const;
    void rasterTake(RasterBake& b, std::function<void(uint32_t*, int, int)> make);
    bool rasterAdopt(RasterBake& b, Sprite& sp);
    bool rasterStandIn(RasterBake& b);
    void drawTurned(ID2D1Bitmap1* bitmap, Rect r, float alpha, float angle, const D2D1_MATRIX_3X2_F& old);
    std::shared_ptr<RasterPixels> pixelsTake(const std::wstring& full, UINT W, UINT H, std::function<void(uint32_t*, int, int)> make, const std::wstring& family);   // (rasterPixelsAsync's)
    struct FilterBake;   // (filtered's)
    bool filterReady(Sprite& sp, const FilterBake& f, const uint64_t* version);
    bool filterMake(const FilterBake& f, Microsoft::WRL::ComPtr<ID2D1Bitmap1>& dst);
    bool blurReady(UINT W, UINT H);
    void filterPaint(const FilterBake& f, ID2D1Bitmap1* src);
    bool filterBlur(const FilterBake& f, const Microsoft::WRL::ComPtr<ID2D1Bitmap1>& src, ID2D1Bitmap1* dst);
    void unclipTo(size_t depth);   // (a picture's painting's leaked clips popped)
    struct SpriteAt;   // (sprite's)
    SpriteAt spriteAt(const std::wstring& key, Rect r, const D2D1_MATRIX_3X2_F& view) const;
    bool spriteSkia(const std::wstring& key, Rect r, const std::function<void(Rect)>& paint, const uint64_t* version);
    bool spriteNested(const SpriteAt& at, const uint64_t* version);
    bool spriteStale(const std::wstring& key, const SpriteAt& at);
    bool spriteOutdated(const Sprite& sp) const;
    bool spriteReady(Sprite& sp, const std::wstring& key, const SpriteAt& at, const std::function<void(Rect)>& paint, const uint64_t* version);
    bool spritePaint(Sprite& sp, const std::wstring& key, const SpriteAt& at, const std::function<void(Rect)>& paint, const uint64_t* version);
    bool spriteAllocate(Sprite& sp, const std::wstring& key, const SpriteAt& at, float dpiX, float dpiY);
    HRESULT spriteRender(Sprite& sp, const SpriteAt& at, const std::function<void(Rect)>& paint, float dpiX, float dpiY);
    bool faceHere(const std::wstring& n, IDWriteFontCollection* sys) const;   // (firstFace's)
    IDWriteTextFormat* madeFormat(float size, bool bold, bool centred) const;   // (format's)
    IDWriteFontCollection* formatCollection(const std::wstring& pick, std::wstring& family) const;
    IDWriteTextFormat* keepFormat(TextStyle&& style);
#ifdef _WIN32
    bool axisFormat(TextStyle& style, const std::wstring& pick, const std::wstring& family, IDWriteFontCollection* from, DWRITE_FONT_WEIGHT w);
    bool variableFormat(TextStyle& style, const std::wstring& pick, DWRITE_FONT_WEIGHT w);
    bool builtInFormat(TextStyle& style, const std::wstring& family, IDWriteFontCollection* from, DWRITE_FONT_WEIGHT w);
    void applyAxes(const Microsoft::WRL::ComPtr<IDWriteTextFormat>& format, DWRITE_FONT_WEIGHT w) const;
#endif
    Layouts::iterator lineLayout(std::wstring key, std::wstring_view s, IDWriteTextFormat* format, float lw, float h);   // (text's)
    void skiaLine(IDWriteTextLayout* lay, const skf::Font& f, std::wstring_view s, uint32_t c, float x, float y, float lw, bool centred);
    void drawLine(IDWriteTextLayout* lay, const std::wstring& key, Rect box, uint32_t c);
    skf::Font skFont(IDWriteTextFormat* format, float size, int weight) const;
    bool liveClearType() const;
    void skiaParagraph(IDWriteTextLayout* lay, const skf::Font& f, std::wstring_view s, Rect r, uint32_t c);   // (paragraph's)
    Group& groupAt(uint8_t mode, Rect r, bool skia, bool filter);   // (pushGroup's and popGroup's)
    bool groupSurface(Group& g, D2D1_SIZE_U size, float dx, float dy);
    void popFiltered(const Group& g, const D2D1_MATRIX_3X2_F& view, float dx, float dy);
    void popBlended(const Group& g, const D2D1_MATRIX_3X2_F& view, float dx, float dy);
    struct SvgDraw;   // (svg's)
    ID2D1SvgDocument* svgDocument(const std::wstring& k, std::string_view text, float vw, float vh);
    bool svgPicture(SvgDraw& d);
    bool svgTurned(const SvgDraw& d, ID2D1Bitmap1* bmp);
    ID2D1SvgDocument* glyphDocument(const std::wstring& key, std::wstring_view name, float vw, float vh);   // (glyph's)
    struct FontRun;   // (fontText's)
    float rowBaseline(float baseline, float& k) const;
    bool fontLabel(const FontRun& run);
    void fontGlyphs(LoadedFont& lf, const FontRun& run, bool cached);
    ID2D1SvgDocument* fontGlyphDocument(LoadedFont& lf, wchar_t ch, const SvgFont::Glyph& g);
    void paintGlyph(ID2D1SvgDocument* svg, Rect at, uint32_t c, float adv);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> coverBitmap(const std::vector<unsigned char>& bytes);   // (image's)
    bool roundedImage(ID2D1Bitmap1* bitmap, const D2D1_RECT_F& src, Rect r, float alpha, float radius);
    ID2D1Bitmap1* stripFrame(const std::wstring& k, ID2D1Bitmap1* strip, int frame, int frames);   // (picture's)
    ID2D1Bitmap1* decodedPicture(const std::wstring& k, const std::vector<unsigned char>& bytes);   // (picture's, pictureSize's)
    struct DustRun;   // (runDust's)
    void drawDust(const DustRun& run, ID2D1Bitmap1* bmp);
    HRESULT paintFlat(ID2D1Bitmap1* bitmap, Rect r, float z, const std::function<void(Rect)>& paint);   // (flatLayer's)
    std::shared_ptr<const void> alive_ = std::make_shared<char>();   // (lifetime()'s)
public:
    virtual ~Canvas();   // (it has virtual functions: one destroyed through a base pointer is destroyed whole)
};
// An image file's pixels: premultiplied BGRA (0xAARRGGBB), width x height, row by row
struct DecodedImage {
    unsigned width = 0, height = 0;
    std::vector<uint32_t> pixels;
};
// an encoded image's bytes (any format the platform's codec reads - PNG, JPEG -: its first frame) decoded, as the
// canvas decodes an image layer's; none when it reads none
std::optional<DecodedImage> decodedImage(const std::vector<unsigned char>& bytes);
}
