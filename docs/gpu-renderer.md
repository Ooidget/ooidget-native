<!-- SPDX-FileCopyrightText: The OoidOS Contributors -->
<!-- SPDX-License-Identifier: Apache-2.0 -->

# A portable primitive renderer

The C++ reference runtime and C ABI in spec plan §4.2 share their headless core with web Wasm. Native paints via Direct2D and DirectWrite on Windows. The compatibility layer paints with CoreGraphics on macOS and Cairo on Linux, with optional NanoVG on Metal or EGL/GLES3. Web keeps SVG and browser text, with WebGPU for procedural fields. The Embedded profile runs compiled bundles in a small runtime. The core-split survey proposes Core-lite with layout, a compact draw list, a bounded expression subset and an arena. Its script-free subset is narrower than the Embedded profile, which can compile scripts.

The core emits evaluated shape outlines and ordered effects, text boxes and styled runs, and image, SVG, host and group operations. Draw segments carry content hashes relative to their node, so moving a node can reuse its content. Corners supports circular, smooth, chamfered and notched geometry. Backdrop and BackdropFilter describe filters that read prior paint. GlyphInk supplies outline metrics for positioning; glyph shaping and rasterization still belong to the renderer.

## Scene and ordering

Put a portable scene between DrawList and the target. A classifier emits ordered quads, shadows, underlines, coverage and color sprites, and eventually paths. A quad carries bounds, circular radii, fill and border, and a shadow also carries blur and offset. A sprite carries a resource ID, atlas rectangle and placement. Store numeric records, indices and ranges in reusable arena storage. Keep API handles in the backend and translate separately to its buffer format.

Classify conservatively from evaluated geometry and effects. Admit source-over rectangles and verified circular rounded rectangles, including uniform borders and compatible drop shadows. Keep unsupported nodes on the existing path at their original paint position. If a node needs isolation, group opacity or backdrop access, let the host handle that scope, including descendants when required. Flush batches at clip, group, target, atlas and fallback boundaries. Keep the order of overlapping translucent paint. Start with adjacent compatible instances and measure draw calls before trying GPUI-style overlap analysis.

Keep complete retained segments under the core's hash. Store node-relative coordinates, or include position and device mapping in the key for absolute cached records. Include font and atlas generations for stored sprite references. Submit through the existing occlusion plan, and disable subtree culling when recording a complete picture. A revealed segment must be immediately paintable, and host callbacks and the logical accessibility tree keep their existing behavior.

Shape text with the platform's existing layout and fallback fonts. Rasterize glyph coverage into a padded atlas keyed by face, variation axes, glyph ID, device size, antialiasing and subpixel phase. Batch coverage sprites with tint and preserve color-font and complex-text fallback until parity is demonstrated. GPUI uses separate primitive arrays and draw-order batches, analytic quad coverage and soft shadows, and caches reusable atlas tiles. This design borrows those ideas and uses independently written code. [GPUI scene](https://github.com/zed-industries/zed/blob/main/crates/gpui/src/scene.rs), [WGSL](https://github.com/zed-industries/zed/blob/main/crates/gpui_wgpu/src/shaders.wgsl), [atlas](https://github.com/zed-industries/zed/blob/main/crates/gpui_wgpu/src/wgpu_atlas.rs).

## Targets

Choose WebGPU for the shared desktop and browser backend, with Dawn or wgpu-native on desktop and the browser implementation on web. Shared WGSL, instancing, texture uploads and explicit compositing reduce platform shader and buffer-layout divergence. Validate adapter availability and shader costs on older GPUs before making it the default. Separate D3D11, Metal and GLES3 backends can reach more legacy drivers at the cost of more shader variants, resource code and parity tests.

Prototype on Linux with `OOIDGET_UI_RENDERER=scene` using the existing EGL/GLES3 context and presentation path. Keep NanoVG and Cairo for ordered fallback as appropriate. Windows can attach to the native window and stage Direct2D fallback surfaces, and macOS can attach to a Metal-backed surface with CoreGraphics fallback. On web, Wasm can expose compact numeric records to a WebGPU canvas with the existing DOM for input and accessibility. Rasterize ordered SVG fallback into compositable surfaces and preserve backdrop order before enabling that path. Each platform can keep its current renderer when an adapter or surface cannot be created.

## Embedded

Produce the same primitive records from a compiled Core-lite bundle. Run a fixed-point CPU rasterizer in paint order over tiles or scanlines and stream tiles to the display. Use fixed-point rounded-box distance and integer coverage, a bounded shadow ramp, and an A8 glyph atlas and metrics compiled into flash. Compile permitted paths and images into bounded assets. Diagnose unsupported authored features and arena limits at bundle compile time where possible.

For a 320 × 240 RGB565 display, two 16 × 16 tiles use 1 KiB, versus 150 KiB for a full framebuffer. Budget 16 KiB for 256 primitive records at up to 64 bytes each, and 8 KiB for clip, tile and raster scratch. A 256 × 256 A8 atlas uses 64 KiB of flash plus glyph metadata. This is a renderer budget estimate against the profile's 256 KiB RAM and 1 MiB flash envelope. Layout, expressions, state, display drivers and assets each need separate measurements.

## Validation

Compare identical-size premultiplied outputs at matched scale and fonts. Initial parity gate per image is mean absolute channel error at most 2/255 and at most 2% of pixels differing by more than 24/255 in any channel. Inspect localized failures at glyph placement, corner coverage, borders and shadow bounds. Include ordered fallback, clipping, translucent overlap, occlusion reveal and retained segments moved between frames. Track scene-eligible and submitted ops separately from cache hits, and report draw calls, frame timings and adapter identity.

The checked-in spec conformance suite is headless and asserts state, geometry and draw-list subsets. Run it unchanged and use its drawable scene steps as inputs to a separate pixel comparison against Cairo, with SVG comparison where a matched fixture is available. The conformance plan envisages SVG reference PNGs. Proposal for the specification report is to add versioned visual fixtures with font assets, device scale and explicit edge tolerances independently of the document format.


## Linux measurements

Configure a Release build of native with EGL, GLES3, wayland-egl and Wayland 1.23 or newer. Set `OOIDGET_CORE_DIR` to the matching core checkout. Build the kit tests, then run these commands in the build directory on the Air. The renderer log should identify the actual Mesa adapter. Use 1440 × 900 for the internal display and the same dimensions for all modes.

```sh
timeout 900s nice -n 19 cmake --build . --config Release -j4 --target ooidget_ui_kit_tests </dev/null
timeout 120s env OOIDGET_UI_RENDERER=scene OOIDGET_UI_GPU=1 OOIDGET_UI_GPU_LOG=1 ./ooidget_ui_kit_tests '[gpu]' </dev/null
timeout 120s env OOIDGET_CONFORMANCE=/path/to/spec/conformance OOIDGET_UI_GPU=1 OOIDGET_UI_RENDERER=scene ./ooidget_ui_kit_tests '[.scene-visual]' </dev/null
```

Capture kit images with `OOIDGET_GOLDEN_CAPTURE_ONLY=1 OOIDGET_GOLDEN_GPU=1 OOIDGET_GOLDEN=<empty-output-directory>` and the `[.golden]` test, once for each renderer. Use `OOIDGET_GPU_OUT=<empty-output-directory>` to save the paired synthetic and conformance captures.

What the card lacks on Linux (`compat/d2dshim_cairo.cpp`'s `cpuPatch`): a text layout or SVG document is drawn by Cairo into a patch, kept by the layout or document and its transform and drawn whole. A kept patch is at most `kMostKeptSide` (4096 px, 64 MB of pixels: the cache's own bound on one picture) a side, and never more than the card's `GL_MAX_TEXTURE_SIZE` (`gpu::Target::maxImageSide`, asked when the device is made: a card that gives none gets no GPU path; GLES 3.0 promises 2048). A bigger one, such as an editor's whole chapter wrapped in one text, is drawn within the clip in tiles the card takes, and those tiles are kept while the text is drawn again with the same transform and clip, so a still frame draws them again and a scrolled one draws them anew. With the default renderer such a picture was once not drawn at all, so the chapter was blank; the scene renderer draws text as glyph sprites and never had that fault. Tests (`[gpu]`): "a wrapped text taller than the largest kept picture", and "a wrapped text too big to keep drawn in tiles the card takes", which forces a 512 px side (`gpu::forceMaxImageSideForTests`) so that it draws 4 x 3 tiles on any card; both compare with Cairo's frame, still and scrolled.

A paragraph's glyphs as one picture: a runs op - Ooidget's styled runs, each glyph placed by the core - is drawn a glyph at a time, each a text layout of its own. On the default GPU renderer every one was a patch and an image draw of its own, so the app's reader, whose page is runs layers, drew some 2000 a frame while a window was resized or a page turned (7.9 ms a resize frame on main's page, 20.3 with the runs layers, on an RTX 5080). Now `OoidgetHost::paintRunsOp` draws a runs op of 32 glyphs or more between `Canvas::beginTextGroup` and `endTextGroup`: the canvas collects its layouts and hands them to `ID2D1DeviceContext::DrawTextLayouts` (d2dshim's own), which on the card draws them all into one Cairo patch - their glyphs in a `cairo_show_glyphs` call a font and colour at a time - kept by a version: the glyphs, their places from the first's whole-DIP corner, colours, faces and the layouts themselves. The same paragraph moved by whole DIPs, as a resize moves a column, is the same patch. A segment holding such paragraphs alone is not also drawn into a picture of its own while the canvas keeps text pictures (`Canvas::keepsTextPictures`: on the card), since that picture was made again whenever the paragraph moved or its box changed. A group's glyphs are not clipped to each glyph's box, as one-glyph layouts were (an overhang, such as a serif's past its advance, now shows: tens of pixels in the app's reader snapshots). Windows' Direct2D and a Skia frame draw each glyph as before; on a CPU canvas a group is drawn directly. macOS's CoreGraphics path has the same call, not built or checked on a Mac.

The cost (`[.gpu-tall-cost]`, a text 20 000 px tall, NVIDIA RTX 5080, Release, the default renderer): still, about 1 ms a frame at 2360 x 1560, 3840 x 2160 and 5120 x 2880 px; scrolled a unit a frame, 3.4 ms at 2360 x 1560 in a 720-unit column, 3.9 and 9.0 ms at 3840 x 2160 (720 units, and across the window), 5.4 and 15.3 ms at 5120 x 2880. The scene renderer: 3 to 3.5 ms in every case.

macOS is not covered: its Metal path has a target of its own (`compat/d2dshim_gpu.h`, `d2dshim_gpu.mm`) with no `maxImageSide`, and no Cairo patches. Its CoreGraphics patches (`d2dshim_cg.cpp`'s `cpuPatch`) still skip a kept one over 4096 px a side, as Linux's did, so a text that tall is likely not drawn there; not changed, and not checked on a Mac.

`OOIDGET_UI_SCENE_LOG=1` counts encountered leaf DrawList operations and admitted shape/text ops during a host paint. It also counts target painting calls, including calls issued by app callbacks and fallback composites. A text operation can expand to many sprite instances. Keep logging off for timing.
