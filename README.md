# ooidget-native

The native desktop host of [Ooidget](https://ooidget.org): a vector canvas that draws the core's draw list on Windows (Direct2D / DirectWrite), macOS (Core Graphics, Metal) and Linux (Cairo, OpenGL ES, Wayland), the widgets, grid, window chrome and themes an application builds with, and the application host (`ooidget_app`), a C API that opens windows of Ooidget components.

## Where it fits

[ooidget-core](https://github.com/Ooidget/ooidget-core) is the headless reference implementation: it reads components, runs their scripts and produces a draw list. This repository paints that draw list on a window and feeds the window's input back. It is a reference host, not part of the specification: what a renderer must do is the draw list's ([draw-list](https://ooidget.org/spec/draw-list)) and the rendering tests'. The `Canvas` is a library interface of this repository only.

How the repositories fit together, the build order and the old names this tree still carries are in [ARCHITECTURE.md](https://github.com/Ooidget/ooidget-spec/blob/main/ARCHITECTURE.md). Build this one with `ooidget-core` and (for the conformance tests) [ooidget-spec](https://github.com/Ooidget/ooidget-spec) checked out beside it:

```text
<folder>/
  ooidget-native/   this repository
  ooidget-core/     required (override with -D OOIDGET_CORE_DIR=<path>)
  ooidget-spec/     for the conformance suite; the tests skip it when it is missing (OOIDGET_CONFORMANCE=<spec>/conformance names another)
```

| Target | What | Platform code |
|---|---|---|
| `ooidget_canvas` | `Canvas` and its platforms: Direct2D's calls drawn by CoreGraphics or Metal (macOS), Cairo or OpenGL ES (Linux); windows, input and files (`compat/`) | all of it |
| `ooidget_host` | Ooidget components on the canvas: the core's draw list painted (`OoidgetHost.h`), painters, SVG layers | none |
| `ooidget_toolkit` | C++ drawn on the canvas, immediate-mode: widgets, grid, roll, bench, chrome, dialogs, text field | none |
| `ooidget_app` | the application host, a shared library behind a C API ([app/](app/README.md)); built with `-D OOIDGET_APP=ON` | none: through the canvas |

A program that only shows components links `ooidget_host`; `ooidget_ui_kit` (the chrome as components) links the host and the toolkit. `ooidget_ui` (canvas and toolkit) and `ooidget_ui_widgets` (host and toolkit) are the names programs linked before the split; the old names are listed in ARCHITECTURE.md. The canvas calls a program's own assets (`Assets.h`): on Linux link the library that has them into `ooidget_canvas` (the old names are INTERFACE libraries: nothing can be linked into them). A Skia frame (`OOIDGET_UI_SKIA_FRAME`) is the host's: a program with it links `ooidget_host`.

The core depends on no extension. A renderer that relights on the GPU registers its pass with the canvas (`Canvas::RelightPass`); `tools/independent.mjs` checks the sources name no extension, and `.github/workflows/core-alone.yml` builds and tests with none beside it.

## Requirements

A C++20 compiler, CMake 3.22 or newer, Git (CMake fetches Catch2, nlohmann/json and the core's own pinned dependencies) and, for the checks below, Node.js (CI uses 24), Python 3, Perl, `clang-format` and [lizard](https://github.com/terryyin/lizard).

**Linux** (the platform these steps were run on). Wayland only; there is no X11 backend. Development packages of:

| Needed | pkg-config name | Notes |
|---|---|---|
| Wayland client | `wayland-client` >= 1.23, `wayland-cursor` | Ubuntu 24.04 has 1.22: see below |
| Wayland protocols | `wayland-protocols` >= 1.36, `wayland-scanner` | 1.37 or later adds window icons (`oo_app_set_icon`); older builds leave them out |
| Keyboard | `xkbcommon` | |
| Drawing | `cairo`, `cairo-ft`, `freetype2`, `fontconfig`, `libpng`, `harfbuzz` | |
| Application host | `dbus-1`, zlib | `ooidget_app`: portals, file manager, settings |
| GPU frames (optional) | `egl`, `glesv2`, `wayland-egl` | without them every frame is drawn on the CPU |
| Build | `pkg-config` | |

A host with an older wayland (Ubuntu 24.04) builds a newer one and configures with `PKG_CONFIG_PATH=<prefix>/lib/pkgconfig:<prefix>/share/pkgconfig`; configuring stops with that message otherwise, and the program links that one copy (the GPU path's too).

**Windows** (Visual Studio 2022) and **macOS** (Xcode command line tools; Core Graphics and Metal) have their own canvases (`compat/`, `platform/`). They are not built or run by the checks that produced this README.

## Build

With `ooidget-core` beside this folder (see above):

```sh
cmake -S ooidget-native -B build -D CMAKE_BUILD_TYPE=Release -D OOIDGET_APP=ON
cmake --build build
```

`-D OOIDGET_APP=ON` also builds the application host and its tests. Other switches: `OOIDGET_UI_SCRIPT` (the core and its widget scripts, QuickJS), `OOIDGET_SHARED=ON` (one `libooidget-ui.so.0`, below), `OOIDGET_UI_SKIA_FRAME` (a Skia frame; needs a Skia build, see [tools/skia-spike](tools/skia-spike/README.md)), `OOIDGET_FIDELITY_TESTS` (the opt-in fidelity gate, see [ooidget-cortex](ooidget-cortex/README.md)). Build trees go in `build*/` (ignored by git).

The host's installable part (`ooidget_app`, its header and `ooidget-app.pc`):

```sh
cmake --install build --component ooidget_app --prefix <prefix>
```

## Test

```sh
ctest --test-dir build --output-on-failure
```

runs the canvas, toolkit, kit and application-host tests, the core's own tests (this build includes them) and three checks:

| Test | What it checks |
|---|---|
| `ooidget_ui_format_check` | every tracked C++ / Objective-C++ source is as `clang-format` writes it (`.clang-format`; vendored and generated files are listed in `.clang-format-ignore`). Apply with `clang-format -i --style=file <files>` |
| `ooidget_ui_complexity_check` | the number of functions over cyclomatic complexity 15 or 150 lines (lizard) is no higher than `tests/complexity.baseline`. A ratchet: lower the number when a function is split, never raise it |
| `ooidget_cortex_pipeline` | the `ooidget-cortex` derivations (Python `unittest`) |
| the rest | rendering, input, golden images (`tests/golden.hashes.json`), the application host's windows driven headless. Two need `ooidget-spec`: the Acid test in `ooidget_ui_kit_tests` (`../ooidget-spec/acid`, or `OOIDGET_SPEC=<spec folder>`) and `ooidget_app_case_tests` (`../ooidget-spec/conformance/app`, or `-D OOIDGET_SPEC_DIR=<spec folder>` at configure time; skipped when absent) |

Tests draw offscreen or on a headless window; none needs a display (run them with `WAYLAND_DISPLAY` and `DISPLAY` unset to be sure none opens a window). Outside CTest:

```sh
node tools/independent.mjs                  # the sources name no extension
node --test tools/independent.test.mjs
perl tools/check-personal-data.pl           # no personal data in the tree
reuse lint                                  # licences (pip install reuse)
node --test kit/ooi/tests/ooi.test.mjs      # needs ooidget-swift's tools/pack.mjs beside this repository, or OOIDGET_PACK (test O8)
```

`OOIDGET_UI_GPU=0` keeps every frame on the CPU; the golden tests compare the card's frames with Cairo's (`[gpu]`). CI ([.github/workflows/ci.yml](.github/workflows/ci.yml)) runs the Linux build, the tests and these checks. See [CONTRIBUTING.md](CONTRIBUTING.md) for what a change must pass.

### Complexity

C++ is held by the ratchet above. Two kinds of code are outside it today and over the limits (CCN 15, 150 lines); they are listed, not refactored:

- JavaScript (`lizard -l javascript`): `tools/paintc.mjs` (`ex` CCN 48, `tokens` 33, `stmt` 30, `call` 31, `st` 26, `primary` 17), `kit/winui.mjs` (`menu` 31, `key` 24, `selector` 23, `comboList` 19, `captionButton` 17, `toggle` 17), `kit/build.mjs` (`status`, `caption`, `button`, each 16), `kit/shell-titlebar.mjs` (`drawControls` 16) and `kit/webparity.mjs` (`readPng` 17).
- Objective-C (`.m`, `.mm` as lizard reads them): `compat/win32ui_mac.mm` (`DefWindowProcW` CCN 45, `vkOf` 38, `CreateWindowExW` 35 and 136 lines, `IFileDialog::Show` 28, `ShowWindow` 26 and others), `compat/d2dshim_gpu.mm` (`imageOf`, `destroy`, `present`), `platform/mac/View.mm` (`vkOf`) and `kit/reference-mac/MacRef.mm` (`build` 32, `runCase` 21). The `.mm` files are in the C++ ratchet's count.

## Generated files

Committed, so a build needs no Node: **edit the source, run the generator, commit both**. CI regenerates them and fails when the result differs.

| Generated | By | From |
|---|---|---|
| `kit/chrome.kit.json`, `kit/KitBundle.inc` | `node kit/build.mjs` | `kit/build.mjs` |
| `kit/winui.kit.json`, `kit/winui.tokens.json`, `kit/WinuiBundle.inc` | `node kit/winui.mjs` | `kit/winui.mjs`, `ooidget-cortex/cortex-redmond/*.json` |
| `kit/macos.kit.json`, `kit/macos.tokens.json`, `kit/MacosBundle.inc` | `node kit/macos.mjs` | `kit/macos.mjs`, `kit/macos.ref.json` (measured by `kit/reference-mac`) |
| `compat/nanovg/nanovg_mtl_shaders.inc` | `python3 compat/nanovg/make_shader_inc.py` | `nanovg_mtl_shaders.metal` |

`fields/shaders/Fields.inc` is hand-written GLSL (the procedural fields' GPU library), not generated; `fields/tools/web_fields.py` makes the web's WGSL copy from it (needs zig, glslang and naga; not run by CI). `kit/ooi/build.mjs` packs the `ooi` kit into a bundle in a folder you name; it uses ooidget-swift's `tools/pack.mjs` (`../../ooidget-swift/tools/pack.mjs` from the kit, or `OOIDGET_PACK`), so ooidget-swift must be checked out beside this repository for that step only. No file listed above needs it.

## Usage

A program links `ooidget_host` (and `ooidget_toolkit` for the chrome kit), creates a `Canvas` for a window and draws a widget document with `OoidgetHost`:

```cpp
OoidgetHost host;
host.draw(canvas, widget, area, resolver);   // the widget fitted into area; pointer, key and edit calls go to the host
```

`kit/sample/KitSample.cpp` is a whole window of chrome components, built as `ooidget_ui_kit_sample` (Windows and macOS: a window; not run by the checks above). An application that is not written in C++ uses `ooidget_app` through its C header, [`app/include/ooidget_app.h`](app/include/ooidget_app.h), and tests its screens with `ooidget_app_drive` ([app/README.md](app/README.md)). The headers say which thread each call belongs to (`Canvas.h`, `OoidgetHost.h`, `ooidget_app.h`).

## Notes

**Off Windows** the Direct2D calls are drawn by `compat/`'s shims: CoreGraphics on macOS, Cairo on Linux. A window's frames go to the graphics card when there is one: NanoVG on Metal (macOS), on OpenGL ES 3 through EGL and wayland-egl (Linux: `compat/d2dshim_gl.cpp`; built when EGL, GLES 3 and wayland-egl are found). `OOIDGET_UI_GPU=0` keeps every frame on the CPU; on Linux a software OpenGL (llvmpipe) counts as none unless `OOIDGET_UI_GPU=1`, and `OOIDGET_UI_GPU_LOG=1` says what drew. A window can be given its own icon (`oo_app_set_icon`: a PNG, decoded by the host itself within a bound its header sets) when wayland-protocols is 1.37 or later (xdg-toplevel-icon); a build against an older one leaves that out (`OOIDGET_UI_WINDOW_ICONS` 0: the function says it cannot, and windows show their desktop entry's icon).

On Linux, `OOIDGET_UI_RENDERER=scene` enables the experimental GLES3 primitive renderer on the existing EGL target. It batches solid quads, borders, analytic shadows and glyph atlas sprites, and uses the existing painter for other operations. `OOIDGET_UI_SCENE_LOG=1` reports submitted DrawList ops and GLES target calls separately. See [the design and measurement commands](docs/gpu-renderer.md).

**Occlusion.** The native host uses the core's conservative render-only 2D occlusion plan (see ooidget-core). Covered draw nodes retain their state, hit testing and keyboard behavior; retained pictures remain complete when an occluder moves.

**Tooltips.** Native tooltips use `OoidgetHost::tooltipLayout` to measure wrapped text and choose an onscreen rectangle. Footer help opens above its control when there is no room below; beside-control help can switch sides. Both axes stay within the supplied window bounds. `Canvas::paragraphHeight` caches the DirectWrite measurement used for the tooltip's wrapped paragraph. This is host rendering of the existing tooltip expression, without a document-format addition. Native canvas tests cover explicit lines, wrapping, cached measurements and edge placement with nonzero window origins.

**Shared, as a framework** (Linux only for now): by default every library is static and each program builds it in. `-D OOIDGET_SHARED=ON` builds `ooidget_ui`, `ooidget_ui_win32ui`, `ooidget_ui_widgets`, `ooidget_ui_kit`, `ooidget_fields` and `ooidget_ui_waveform` as one `libooidget-ui.so.0` (`Ooidget::ui`; `Ooidget::shell` adds an app's `main()`), on the core's `libooidget-core.so.0`, so several programs can share them. `cmake --install <build> --component Ooidget --prefix <dir>/Ooidget.framework` lays the framework out (`Versions/A/{Libraries,Headers,Resources}`, `Versions/Current -> A`), the CMake package with it: `find_package(Ooidget CONFIG PATHS <framework>/Resources/CMake)`, then `Ooidget::shell`, `Ooidget::ui` and `ooidget_ui_resources`. Ooidget's own symbols are exported (the C++ API is its headers, the Win32 / Direct2D stand-ins included); vendored code compiled in (nanovg, nanosvg) is hidden. A program on the framework gives its own `assets::` functions (`Assets.h`), as every app does. The option and its helpers are the core's (`cmake/OoidgetShared.cmake` in ooidget-core); the tests link the shared libraries when it is on.

## Documentation

| | |
|---|---|
| [app/README.md](app/README.md) | the application host: frames, closing, timers, file dialogs, focus, installing |
| [docs/widgets.md](docs/widgets.md) | widget components: state, layers, behaviours, tooltips |
| [docs/gpu-renderer.md](docs/gpu-renderer.md) | the GLES3 scene renderer: design and measurement |
| [kit/README.md](kit/README.md) | the chrome kit and the WinUI 3 component set |
| [kit/ooi/README.md](kit/ooi/README.md), [kit/tonal/README.md](kit/tonal/README.md) | the `ooi` and `tonal` component kits |
| [ooidget-cortex/README.md](ooidget-cortex/README.md) | looks as data, measured against the platform's own controls (draft) |
| [compat/nanovg/README.md](compat/nanovg/README.md) | the vendored GPU vector renderer and what was changed |
| [tools/skia-spike/README.md](tools/skia-spike/README.md) | the Skia experiment (and the optional Skia build's helper) |
| [CONTRIBUTING.md](CONTRIBUTING.md), [SECURITY.md](SECURITY.md), [CHANGELOG.md](CHANGELOG.md) | contributing, reporting vulnerabilities, changes |
| [ARCHITECTURE.md](https://github.com/Ooidget/ooidget-spec/blob/main/ARCHITECTURE.md) | the repositories together, build order, legacy names |

## Licence

MIT (`LICENSE`), copyright (c) 2026 Ooidget Contributors; vendored code, fonts, icons and WinUI-derived definitions keep their own licences (`THIRD-PARTY.md`, `REUSE.toml`, `LICENSES/`): NanoVG and NanoSVG (Zlib), MetalNanoVG (MIT), stb (MIT OR Unlicense), the wlr layer-shell protocol (HPND-sell-variant), Fluent UI System Icons (MIT), WinUI (MIT), Lucide (ISC), the fonts (OFL-1.1). Seven capture archives in `ooidget-cortex/cortex-redmond` have unclear provenance and are **not** licensed under MIT (`LICENSES/LicenseRef-Provenance-Unclear.txt`).
