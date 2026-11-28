# Reproducing the evidence

Run commands with an outer timeout, stdin closed and low scheduling priority.
The Windows App SDK is already cached; do not restore from the network or install
an SDK as part of this procedure.

1. Run tools/extract.py on the cached package's
Microsoft.WinUI/Themes/generic.xaml, giving --package
Microsoft.WindowsAppSDK/1.6.250205002 and an output ending in .json.gz.
The tool retains symbolic unresolved references, including ResourceKey aliases.
2. Run tools/check_tokens.py --generate, then node ../kit/winui.mjs from this
module's directory. The generated metrics include the input SHA-256. Check that
the kit's generated bundle and token outputs have no unexpected drift.
3. Build kit/reference/WinuiRef.csproj with --no-restore, Release, x64, an owned
output directory and WindowsAppSDKSelfContained=true (already set in the project).
Start it hidden, giving the owned shot directory and optional component prefix.
Each native control is placed in an off-screen, non-activating window.
No live input is used. Hover and press use VisualStateManager.GoToState.
4. The WinUI-tagged shared kit tests use KIT_SHOTS to emit *.case.json and
*.kit.bgra. The native harness consumes those cases. For a Windows comparison,
use the Windows build of the shared renderer; Cairo/Inter shots are diagnostic
evidence and must not be treated as equivalent font/rasterizer conditions.
5. Run tools/join_runtime.py on signed native captures. It writes compressed JSON
part trees linked to the toolkit definition hash. The runtime signature includes
the reference executable, native WinUI runtime DLL and case content.
6. Run tools/measure.py on paired captures. Exit 1 is expected while any case is
missing or lacks full geometry/token/behaviour evidence. --images writes 4x
contact sheets; inspect every generated image before admitting it as evidence.
An identical pair alone does not establish full fidelity.
7. Run python3 -m unittest discover -s tests -v. CMake registers the same tests
as ooidget_cortex_pipeline, with a 30-second timeout.

The harness also attempts one final PrintWindow capture of its own HWND. It
checks that the HWND belongs to its process, reads no desktop pixels, and records
the capture API result and channel range. A nonblank image is still not proof of
complete DWM/Composition content. This supplements the per-control RTB captures.

Actual native DPI is now available without changing a display setting:
OOIDGET_REFERENCE_SCALE=1.5 or 2 hosts the same WinUI controls in an owned
DesktopWindowXamlSource and sets SiteBridge.OverrideScale. A case's optional
scale property must equal that requested host scale. XamlRoot.RasterizationScale
must report the same value; cropping uses physical pixel dimensions. These are
new native renders, never resized 1x screenshots. The default remains 1x.
The public API is documented at
https://learn.microsoft.com/windows/windows-app-sdk/api/winrt/microsoft.ui.content.desktopsitebridge.overridescale

The shared shot pipeline accepts KIT_SCALE=1, 1.5 or 2. The hidden Catch2 tag
[.fidelity-render] emits the existing fixtures without running the 1x pixel
assertions at the wrong scale. FIDELITY_COMPONENT can select winui_button.
KIT_SHOTS remains the output directory. Rendering success is not fidelity proof.

Optional owned-process draw tracing:
1. Build kit/reference/trace with the already installed Windows SDK and CMake,
   at most four compile jobs. Copy ooidget_winui_trace.dll beside WinuiRef.exe.
2. Set OOIDGET_REFERENCE_TRACE to a log filename in an owned evidence directory.
   Run the same off-screen reference with a timeout and closed stdin. Tracing
   disables capture reuse so each case is actually observed. No debugger attaches
   to another process and no global hook, setting, or service is installed.
3. Run tools/join_trace.py <log> <reference-output-directory> <output.json.gz>.
   It rejects failed hooks, incomplete logs and truncated observations and records
   the producer DLL hashes. Verify traced/untraced buffers from fresh runs.

The trace patches selected COM vtable slots in this process only. It records
path/curve geometry, fills, clipping, glyph-run baselines, transforms, DPI, font
axes and advances. It never exports proprietary glyph outlines. It observes
selected Direct2D methods, not every overload or D3D/Composition operation.
The host-name guard prevents accidental loading in another executable; the
reference launcher and recorded hashes establish ownership and provenance.

Full gate, separate from normal checks:
cmake -S . -B <build> -DOOIDGET_FIDELITY_TESTS=ON -DOOIDGET_FIDELITY_CASES=<captures>
ctest --test-dir <build> -L fidelity --output-on-failure
ctest --test-dir <build> -LE fidelity --output-on-failure

The option defaults OFF. The gate expects matrix.json: an array of entries with
id from tools/matrix.py, a local case stem, and evidence. Each case must identify
its fidelityCoordinate, match its signed native provenance and actual native
scale, and pass strict pixel thresholds. Evidence contains geometry pairs
(native/ooidget physical-pixel arrays for each required metric), resolved color
comparisons and keyboard/focus/motion/placement test records with native sources.
Missing matrix entries or evidence fail. No current sample is fully certified.

RTB and HWND captures disagree on corner clipping and glyph rasterization.
Native traces expose the RTB clip's polygon and the native border's different
inner/outer radii. Do not tune the shared component to erase an RTB-only artifact,
or waive its maximum-error failure without resolving final surface capture.
System focus, popup activation, full glyph-ink geometry and behaviour conformance
remain unverified. They need a verified nonactivating path or an isolated test
environment; never change the user's settings or interact with their desktop.


Round 3 profile:

    python3 ooidget-cortex/tools/matrix.py <matrix.json> --profile round3
    FIDELITY_MATRIX=<matrix.json> KIT_SCALE=1 KIT_SHOTS=<shots> <kit-tests> '[.fidelity-round3]'
    FIDELITY_MATRIX=<matrix.json> KIT_SCALE=1.5 KIT_SHOTS=<shots> <kit-tests> '[.fidelity-round3]'
    cmake -S . -B <build> -DOOIDGET_FIDELITY_TESTS=ON -DOOIDGET_FIDELITY_PROFILE=round3 -DOOIDGET_FIDELITY_CASES=<shots>
    ctest --test-dir <build> -L fidelity --output-on-failure
    ctest --test-dir <build> -LE fidelity --output-on-failure

The 180 coordinates retain normal/hover/pressed/focused/disabled for standard
and accent buttons, unchecked and checked checkboxes and switches, a filled
text box, a menu with ordinary/checked/disabled items, and a title bar with
caption buttons, in both themes at both requested scales. This exceeds the
approximate 100-case estimate to preserve checked hover/press combinations.
The full 648-coordinate profile remains the default. Missing or unsupported
observations fail both profiles. No acceptance exceptions have been added.

The scoped shared capture emits kit-frame.json alongside each buffer: evaluated
shared drawing operations, SVG geometry and text runs. These are diagnostic
geometry inputs, not native measurements. Native controls.json contains named
template parts, exact symbolic assignments and animation keyframes; regenerate
with derive_controls.py. derive_glyph.py and derive_type.py regenerate the
check's open-source shape and the editor's observed optical-size token.

The reference now attempts Focused through VSM without changing keyboard focus.
TextBox supports its focused template state. Other current templates reject it;
their system focus visuals live outside these VSM groups. A TextBox focused
capture proves its template visuals only, not caret, selection or actual focus.
The menu presenter uses native narrow/check-placeholder groups without opening
a popup. Its acrylic/composition completeness and popup placement remain gaps.
Owned HWND metadata records actual nonclient DPI; changing island DPI does not
change OS caption DPI. OS caption hover/press has no public XAML VSM API.
