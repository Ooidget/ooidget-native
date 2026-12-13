# Changelog

All notable changes to this project are recorded here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and the project follows [Semantic Versioning](https://semver.org/) once it is released.

## [Unreleased]

### Added

- Layer surfaces: `oo_app_use_layer`'s anchors take 16 (over everything: the overlay layer, the screen's own edges), and a
  root with `"pointerIn": "children"` takes the pointer only where its children are (the surface's input region), so a
  full-screen overlay leaves the rest of the screen to the windows under it.
- `oo_app_use_layer` is for the windows opened after it, so an app can have an ordinary window beside a layer.
- Layer surfaces with the keyboard on demand take it at their first press, not as they appear (KWin focused them).
- README: requirements, build and test steps, documentation index; CONTRIBUTING, SECURITY, `.editorconfig`, issue and pull request templates.
- `ci.yml`: Linux build, tests and checks (format, complexity, REUSE, generated-file freshness) on push and pull request.
- Thread and ownership notes at the top of `Canvas.h` and `OoidgetHost.h`.
- `LICENSES/LicenseRef-Provenance-Unclear.txt`: marks the seven capture archives in `ooidget-cortex` whose provenance is unclear (not MIT).

### Changed

- `core-alone.yml` checks out `Ooidget/ooidget-spec` and `Ooidget/ooidget-core` beside this repository.
- Regenerated `kit/chrome.kit.json` and `kit/KitBundle.inc` with LF line endings, as `.gitattributes` stores them.
- Comments and documentation name no private application.

### Fixed

- Linux GPU frames: a window repaints after a failed EGL swap (seen on NVIDIA during a fast resize) instead of staying
  frozen, and the failure is logged.

### Removed

- Two unreferenced capture archives from `ooidget-cortex/cortex-redmond` (`native-runtime.json.gz`,
  `native-checkbox-drawcalls-100.json.gz`) and the `runtime` entry in `look.json`; they stay in git history.

## [0.1.0] - unreleased

First public state of the repository: the canvas, host, toolkit, application host, kit and fields as described in the README.
