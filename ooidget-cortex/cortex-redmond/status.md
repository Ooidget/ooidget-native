# native-fidelity status

Layer A remains incomplete. No role is certified and no remaining discrepancy
has been accepted as a waiver.

The reconstruction pipeline retains the WinUI 1.6 theme definitions, historical
capture sources, XAML trees and public Composition descendants/rounded clips.
Elevation brushes and background sizing are generated from the native resources;
the shared border follows the native centre-radius rule. The owned reference can
render real 100%, 150% and 200% XAML rasterization scales without display changes.
The same DPI cases run through Ooidget's shared shot pipeline. An optional,
process-local Direct2D tracer records selected paths, fills, clips, glyph metrics
and optical-size axes. It installs nothing and attaches to no other process.

Button pixel passes: 6/16 at 100%, 6/16 at 150%, 0/16 at 200%. These are pixel-only
results. RTB/PrintWindow disagree on corners and text; native traces expose the
RTB clip polygon and border radii. The 200% glyph-rasterization mismatch is still
open. The complete 648-coordinate gate fails, separately from normal tests.
Enable OOIDGET_FIDELITY_TESTS and run ctest -L fidelity; see docs/reproduce.md.

Remaining: all other roles, safe focus/popups, complete physical glyph geometry,
native final-surface capture, all resolved per-state tokens, Nucleus behaviour
implementation/conformance, motion/placement/keyboard tests and broader trace
coverage. No screenshots-only or font-unavailable waiver covers these failures
on this Windows PC. Existing licensed font/icon substitutes remain deliberate
cross-platform differences, not evidence of Windows equivalence.

Cortex stays inside ooidget-native. Core's Round 1 grayscale parameter is still
a dependency. No existing desktop look was moved, no OS package recipe changed,
and nothing is landed. Architecture, migration risks and B/C/D follow-ups remain
in docs/architecture.md.


Round 3 is a landable pipeline with a red clinical gate. Select the explicit
round3 profile for the six-control scope; successful native captures or pixel
passes are not full certification. No difference is accepted or waived. System
focus, nonclient caption states/DPI, physical glyph geometry, Nucleus keyboard
release phases, access keys, motion and popup placement still require complete
conformance evidence. See the external Round 3 report for each coordinate.
