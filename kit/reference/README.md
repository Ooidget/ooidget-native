# Owned WinUI 3 reference

The offline reference uses Microsoft.WindowsAppSDK 1.6.250205002. It consumes
KIT_SHOTS cases from the shared renderer, builds real WinUI controls and
requests hover/press through VisualStateManager.GoToState. It records API results and checks live visual-state groups before and after
each snapshot; no mouse, keyboard, Activate or actual focus call is used.

The owned window is moved off-screen before AppWindow.Show(false). System-focus and focused-selection cases are explicitly unsupported; the
native system focus ring remains unverified.
Popup cases (menus, dialogs and open combo lists) are explicitly unsupported
until their separate HWND activation can be isolated. Unmapped cases are logged.

Per-control RenderTargetBitmap captures are paired with live XAML part trees:
hierarchy, bounds, hidden parts, brushes, radii, stroke thickness, margin,
padding, font, weight and text baseline. ElementCompositionPreview supplies
public visual size, offset, scale, rotation and opacity. The public Composition subtree now includes child visuals, rounded clips and
mask/color brush structure, with traversal limits. Private effects and complete
glyph-ink bounds remain unmeasured.

The harness also calls PrintWindow(PW_RENDERFULLCONTENT) on its own HWND only,
checking process ownership. It uses an owned memory bitmap, never screen pixels.
Success and channel range are recorded; complete DWM/Composition content is
unverified. A single final window image supplements the RTB control captures.

Capture keys include the reference executable, native WinUI DLL and case
content. Actual XamlRoot scale is recorded. OOIDGET_REFERENCE_SCALE=1.5 or 2 uses a genuine WinUI island with a per-island
OverrideScale; each case must declare the matching scale. Crops retain physical
pixel dimensions. No Windows display setting is changed and no image is resized. The app pins only
its own accent resources to default Windows blue, without changing settings.

Build with --no-restore, Release, Platform=x64, in an owned output directory.
Run hidden with an outer timeout and closed stdin; capture only that process.
See ../../ooidget-cortex/docs/reproduce.md for generation and comparison.

Every RenderAsync call has a three-second timeout. Unstable states are rejected
and logged, with stale per-case outputs removed. Repeated-frame captures on the
off-screen window were unreliable; repeatability is checked across independent
owned process runs instead.

The optional trace/ target builds a process-local Direct2D tracer. It is disabled
unless OOIDGET_REFERENCE_TRACE names an output file. It exports selected native
paths, clipping, glyph metrics and font axes; it never exports glyph outlines.
See the Cortex reproduction guide for lifecycle, coverage and neutrality checks.
Historical capture archives retain the exact reference sources that produced
them; they do not require today's harness to remain byte-identical forever.
