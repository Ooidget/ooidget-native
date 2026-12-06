# ooidget-native

The vector UI for desktop applications and the editor (Direct2D / DirectWrite): the canvas, widgets, grid, window chrome (toolbars, menus, captions), bench, themes and widget scripts. Three libraries, the host and the toolkit each on the canvas, neither on the other:

| Target | What | Platform code |
|---|---|---|
| `ooidget_canvas` | `Canvas` and its platforms: Direct2D's calls drawn by CoreGraphics or Metal (macOS), Cairo or OpenGL ES (Linux); windows, input and files (`compat/`) | all of it |
| `ooidget_host` | Ooidget components on the canvas: the core's draw list painted (`OoidgetHost.h`), painters, SVG layers | none |
| `ooidget_toolkit` | C++ drawn on the canvas, immediate-mode: widgets, grid, roll, bench, chrome, dialogs, text field | none |
| `ooidget_app` | the application host, a shared library behind a C API ([app/](app/README.md)); built with `-D OOIDGET_APP=ON` | none: through the canvas |

A program that only shows components links `ooidget_host`; `ooidget_ui_kit` (the chrome as components) links the host and the toolkit. `ooidget_ui` (canvas and toolkit) and `ooidget_ui_widgets` (host and toolkit) are the names apps linked before the split. The canvas calls a program's own assets (`Assets.h`): on Linux link the library that has them into `ooidget_canvas` (the old names are INTERFACE libraries: nothing can be linked into them). A Skia frame (`OOIDGET_UI_SKIA_FRAME`) is the host's: a program with it links `ooidget_host`. The canvas is a library interface, not part of the Ooidget specification: what a renderer must do is the draw list's ([draw-list](https://ooidget.org/spec/draw-list)) and the rendering tests'.

The core depends on no extension. A program that links the baker gets its GPU relight, which the baker registers with the canvas (`Canvas::RelightPass`). `tools/independent.mjs` checks the core names no extension, and `.github/workflows/core-alone.yml` builds and tests it with none beside it.

The native Ooidget host uses the core's conservative render-only [2D occlusion plan](../ooidget-core/Occlusion.md). Covered draw nodes retain their state, hit testing and keyboard behavior; retained pictures remain complete when an occluder moves. The dynamic browser SVG renderer shares the plan and retains complete markup while suppressing covered paint.

Native tooltips use `OoidgetHost::tooltipLayout` to measure wrapped text and choose an onscreen rectangle. Footer help opens above its control when there is no room below; beside-control help can switch sides. Both axes stay within the supplied window bounds. `Canvas::paragraphHeight` caches the DirectWrite measurement used for the tooltip's wrapped paragraph. This is host rendering of the existing tooltip expression, without a document-format addition. Native canvas tests cover explicit lines, wrapping, cached measurements and edge placement with nonzero window origins.

Off Windows the Direct2D calls are drawn by `compat/`'s shims: CoreGraphics on macOS, Cairo on Linux; a window's frames go to the graphics card when there is one - NanoVG on Metal (macOS), on OpenGL ES 3 through EGL and wayland-egl (Linux: `compat/d2dshim_gl.cpp`; built when EGL, GLES 3 and wayland-egl are found). The Linux build needs wayland-client 1.23 or newer (`pkg-config --modversion wayland-client`); a host with an older one (Ubuntu 24.04 has 1.22) builds a newer wayland and runs `PKG_CONFIG_PATH=<prefix>/lib/pkgconfig:<prefix>/share/pkgconfig cmake ...` - configuring stops with that message otherwise, and the program links that one copy (the GPU path's too). wayland-protocols 1.36 is the floor; with 1.37 or later (xdg-toplevel-icon) a window can be given its own icon (`oo_app_set_icon`: a PNG, decoded by the host itself within a bound its header sets), and a build against an older one leaves that out (`OOIDGET_UI_WINDOW_ICONS` 0: the function says it cannot, and windows show their desktop entry's icon). `OOIDGET_UI_GPU=0` keeps every frame on the CPU; on Linux a software OpenGL (llvmpipe) counts as none unless `OOIDGET_UI_GPU=1`, and `OOIDGET_UI_GPU_LOG=1` says what drew. The kit tests' `[gpu]` case compares the card's frames with Cairo's.

On Linux, `OOIDGET_UI_RENDERER=scene` enables the experimental GLES3 primitive renderer on the existing EGL target. It batches solid quads, borders, analytic shadows and glyph atlas sprites, and uses the existing painter for other operations. `OOIDGET_UI_SCENE_LOG=1` reports submitted DrawList ops and GLES target calls separately. See [the design and measurement commands](docs/gpu-renderer.md).

Shared, as a framework (Linux only for now): by default every library is static and each program builds it in (the desktop's dev builds). `-D OOIDGET_SHARED=ON` builds `ooidget_ui`, `ooidget_ui_win32ui`, `ooidget_ui_widgets`, `ooidget_ui_kit`, `ooidget_fields` and `ooidget_ui_waveform` as one `libooidget-ui.so.0` (`Ooidget::ui`; `Ooidget::shell` adds an app's `main()`), on the core's `libooidget-core.so.0`: OoidOS's system apps share them from `/System/Library/Frameworks/Ooidget.framework`, built together in one system image. `cmake --install <build> --component Ooidget --prefix <dir>/Ooidget.framework` lays the framework out (`Versions/A/{Libraries,Headers,Resources}`, `Versions/Current -> A`), the CMake package with it: `find_package(Ooidget CONFIG PATHS <framework>/Resources/CMake)`, then `Ooidget::shell`, `Ooidget::ui` and `ooidget_ui_resources`. Ooidget's own symbols are exported (the C++ API is its headers, the Win32 / Direct2D stand-ins included); vendored code compiled in (nanovg, nanosvg) is hidden. A program on the framework gives its own `assets::` functions (`Assets.h`), as every app does. The option and its helpers are the core's (`../ooidget-core/cmake/OoidgetShared.cmake`); the tests link the shared libraries when it is on.

Part of ../ooidget-ui.

Plugins: `plugin/ooidget_plugin.h` is the C ABI a plugin implements, natively as a shared library and on the web as its own WebAssembly module (`wasm/build-plugin.mjs`, `wasm/plugins.mjs`). `plugin/Plugins.h` loads plugins and resolves them by their extensions' dependencies. The plugin interface and the runtime are MIT licensed, so a plugin may take any licence.

## Personal data

No personal data in the tree: `perl tools/check-personal-data.pl` fails on a maintainer's name, account, host name or home path (hashed, so the check carries none) and on private LAN addresses in docs; examples use fictional names and placeholder paths.

## Licence

MIT (`LICENSE`), copyright (c) 2026 Ooidget Contributors; vendored code, fonts, icons and WinUI-derived definitions keep their own licences
(`THIRD-PARTY.md`, `REUSE.toml`, `LICENSES/`): NanoVG and NanoSVG (Zlib), MetalNanoVG (MIT), stb (MIT OR Unlicense), the
wlr layer-shell protocol (HPND-sell-variant), Fluent UI System Icons (MIT), WinUI (MIT), Lucide (ISC), the fonts (OFL-1.1).
