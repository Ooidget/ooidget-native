# Cortex / Nucleus draft and reconstruction work

Decision proposed: keep ooidget-cortex inside ooidget-native for this first
implementation. It owns look definitions and pipeline tooling; existing kit/*
continues to own the single shared renderer. Do not fork a renderer for Windows.
Promote the versioned look schema and role registry to ooidget-spec after review.
Nucleus state machines and accessibility/positioning algorithms belong in
ooidget-core. A Cortex look supplies tokens, parts, motion and behaviour parameters;
it cannot install an input handler or carry a second state machine.

## Pipeline and evidence boundaries

1. Import a pinned toolkit definition: preserve XML structure, resource scope,
theme dictionaries, references, templates, transitions and easing objects.
Resolve aliases and external resources only with recorded evidence. The Windows
offline package is the pinned reference, not an assertion about every Windows app.
2. The owned reference harness applies visual states and dumps actual XAML trees.
Capture actual rasterization scale. System focus visuals, rich text and
Composition effects require additional evidence. A successful GoToState call
alone does not prove the final rendering or interaction state.
3. Compare generated geometry/tokens against resolved definitions and runtime
parts. Bind resources to kit tokens instead of writing the native value again.
Do not infer glyph ink or text baseline from a bounding rectangle.
4. Render through the shared Ooidget shot path, then compare pixels without
spatial tolerance. Native | Ooidget | 4x error heat map at 4x magnification.
MAE <= 1 and max channel error <= 16 (0..255); local luminance SSIM >= .98;
geometry <= .5 physical pixels, resolved token CIE76 delta-E < 1. These are
proposals, not a waiver of visible defects. Missing geometry/colour/behaviour
evidence prevents a fidelity pass even if pixel metrics pass.
5. Commit native captures with toolkit package, source hash, OS build, actual
DPI, theme/accent, state-API results, capture method, font identities and hashes.
Re-derive on OS or toolkit changes. A new baseline needs explicit provenance and
visual inspection, never automatic replacement because a test failed.

The comparison tool measures pixels; a separate colour check measures bound runtime brushes. Geometry/token bindings
cover seven shared constants. Runtime colour checks cover bound button brushes using CIE76 and exact RGBA.
Glyph-ink measurements and runtime geometry matching are not implemented. This is an incomplete reconstruction
pipeline, not a certified Redmond look.

## Nucleus contract

nucleus-contract.json is a draft normative interface: states, parts, events and
per-role keyboard semantics. Its key mappings are test requirements, not proof
of implementation. Contract tests must drive the core's event dispatch, never
synthetic desktop input. Required conformance scenarios:

| Primitive | Test stimulus | Observable assertion |
| --- | --- | --- |
| Every focusable | Tab then Shift+Tab | order, disabled skipped, focus-visible modality |
| Button | Space down/up; Enter; disable while down | press lifetime; one activate; cancellation |
| Checkbox/toggle | Space; focus and blur | checked change once, aria-checked matches |
| Radio | arrows across disabled neighbour | roving stop and selected item agree |
| Textbox | selection, arrows, edit, Enter | caret/selection and commit, readonly guard |
| Combo | F4, arrows, typeahead, Enter, Escape | popup selection/commit/cancel and restore |
| Slider | arrows, PageUp, Home/End | step, clamp, input/change emission |
| Menu | access key, arrows, submenu delay, Escape | roving index, measured timer, restore |
| Context menu | pointer anchor and Shift+F10 | distinct anchors; flip/slide at four edges |
| List/tabs | arrows, Home/End, Ctrl+Tab | selection policy, one active panel |
| Tooltip | focus/hover, measured delays, Escape | no focus transfer; correct dismissal |
| Scrollbar | hover then leave, drag | expand timing, thumb bounds, cancellation |
| Chrome/caption | service events | one host request, no look-owned window logic |
| Progress | value and state updates | accessibility values; no sequential focus stop |

Focus traps/restore must also cover dialogs in layer B. Test reduced motion and
RTL at the primitive boundary. Redmond behavioural parameters with unknown
native timings stay null; symbolic VSM durations stay attached to their actual
transitions, not replaced by a guessed global motion token.

## Migration for the orchestrator (do not perform here)

1. Inventory desktop kit/*.mjs, desktop.kit.json, themes.mjs and
toolkits/generate.mjs against Ooidget kit definitions. Record hashes and public
role names. Risk: undocumented desktop-only expression extensions.
2. Add the reviewed look registry/manifest to ooidget-spec and Ooidget Cortex.
Expose a stable resolver from native/core consumers. Keep current desktop
outputs until golden and behaviour tests prove parity. Risk: token precedence
and platform font fallback alter layout.
3. Move existing Redmond/Cupertino/Coyoacan/Tubingen tokens and role mappings
to Cortex, retaining notices. Make the desktop generator consume Cortex by
version, and delete duplicate definitions in the same migration commit.
Risk: distro build snapshots must pin matching core/native/desktop versions.
4. Decide whether the earthy OoidOS look is cortex-ooidos or a desktop extension.
Keep OS services and shell composition in desktop. Risk: shell-specific roles
must not become hidden cross-platform assumptions.
5. Rebuild the affected OSB package in an isolated OSB_WORK, run desktop and
shared kit regressions, and only then remove legacy adapters. No existing
desktop look is moved by native-fidelity.

## Layers B, C and D reuse the same pipeline

B begins with extracted ContentDialog, InfoBar, TeachingTip, CommandBar,
NavigationView and TabView templates. Next: nonactivating owned popup harness;
window chrome/DWM introspection and capture by HWND; actual Composition trees,
Mica, shadow, dialogs and file-open/save layouts. Never call a flat RTB image a
capture of the full DWM effect. Do not ship a substitute effect as an exact match.

C: own reference instances of taskbar/Start/tray/flyouts/notifications/Snap/
Alt+Tab/Task View only where public APIs permit. Never inspect or hook explorer
or shell processes in the user's session. Published guidance and our own
reference builds must be labelled as such, not native introspection.

D: Settings and File Explorer layouts from published patterns and owned builds,
without inspecting running user apps. Structure tree, layout constraints,
semantic tokens, motion, primitive references and evidence use the same schema.

Future adapters: AppKit NSView/CALayer/NSAppearance/NSColor on the M2, then
libadwaita SCSS/GTK tree and Breeze sources/Qt tree in VMs. Keep an adapter's
source licence and version separate from Cortex's own code. Review LGPL/GPL
derivation obligations before importing definitions; no proprietary icons,
fonts or wallpaper are distributed.
