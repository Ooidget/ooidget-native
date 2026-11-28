# Native baselines: not certified

native-buttons.tar.gz contains 16 real Button captures: standard/accent,
Light/Dark, normal/hover/pressed/disabled, at actual native scale 1. The owned
process verifies live VSM groups before and after each snapshot. A second
independent process reproduced all 16 buffers byte-for-byte. System focus cases
are excluded; they require actual focus and this harness never requests it.

The package is Microsoft.WindowsAppSDK/1.6.250205002 on Windows 10.0.26300.0.
Application-local resources pin the default blue accent. Segoe UI Variable and
installed font hashes, reference source hashes, native runtime/assembly hashes,
case signatures and capture API are recorded in the archive manifest.

Per-control pictures use RenderTargetBitmap, which can omit Composition content.
The archive also contains one final PrintWindow capture of the owned HWND;
process ownership is checked, no screen pixels are read, and complete DWM
content remains unverified. Per-case HWND capture and draw-call tracing remain
open. These limitations prohibit certification even when pixels pass.

The fidelity gate remains red: only 3/16 sampled cases pass proposed pixel
thresholds. Corner/stroke differences and some dark-state fill differences
remain; do not fit values to RTB output without settling Composition evidence.
Per-case geometry/glyph-ink and complete colour/behaviour conformance are missing.
150% and 200% native DPI, menus/popups and keyboard focus remain unmeasured.
A TabView is not replaced with a SelectorBar.

All final 4x contact sheets were inspected for text alignment/baseline, centring,
glyph placement, corners/strokes, clipping, focus exclusion and spacing. They
are failed visual tests overall. Earlier captures with unstable VSM state are
diagnostic evidence only and are excluded from this baseline.

Do not replace captures merely to make comparisons pass. Regenerate only with
source/runtime identity and a repeatability check, and preserve failed evidence.


Round 3 supersedes the old coverage count above: native-round3.tar.gz contains
132 VSM-verified native captures at actual XAML rasterization scales 1 and 1.5,
180 requested case definitions, runtime trees, supplemental owned-HWND capture,
reference source snapshot and a SHA-256 manifest. It is captured-not-certified;
full-matrix repeatability is unverified. Composition getter properties may be
base values rather than evaluated animated output. System focus and nonclient
caption interaction states remain missing, never passes. Native menu captures
are direct MenuFlyoutPresenter probes, not opened popup-placement evidence.
