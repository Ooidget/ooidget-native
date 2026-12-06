# Skia spike: one rasterizer, native and web

**An experiment, not part of the supported build.** It is kept because the optional Skia frame and Skia painters
(`-D OOIDGET_UI_SKIA_FRAME=ON`, `SKIA_DIR`; see the top-level `CMakeLists.txt`) build Skia with `build.sh native` and
`build.sh svg`. Results below are from 2026-10-27; nothing in CI builds or runs it (unrun).

Whether painters can draw **the same pixels** natively and on the web: each painter case (from a cases module)
recorded as its calls (record.mjs), replayed on Skia's CPU raster natively (native.cpp) and on
CanvasKit in the browser (web.html, the same mapping line for line), both built from one Skia checkout.

Result (2026-10-27, Skia chrome/m157 fa428e2, MSVC /MD natively, Emscripten 4.0.7): **all 11 cases identical, 0 pixels
differ** - antialiased curves, strokes, gradients (linear, two-point conical), clips, opacity layers, transforms, and
the 400-line case. Direct2D against the browser's SVG differed on the same cases by up to 90/255 at edges.

Build (it takes the CPU for a while): `SKIA=/path/to/skia bash build.sh all`, then serve
the folder that holds ooidget-native and open /ooidget-native/tools/skia-spike/web.html (window.spike).

Notes:
- m157's gradients are SkShaders::LinearGradient / TwoPointConicalGradient with an SkGradient; colours as CanvasKit
  passes them (8-bit values / 255, as floats).
- On Windows, CanvasKit's build needs one local change in the Skia checkout: third_party/freetype2/BUILD.gn's
  FT_CONFIG_MODULES_H / FT_CONFIG_OPTIONS_H defines in quotes, not <...> (cmd.exe takes < and > as redirection).
- Paths at m157 are immutable: CanvasKit's PathBuilder, native's SkPathBuilder.
