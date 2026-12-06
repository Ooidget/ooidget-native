# Third-party derivations

cortex-redmond/native-definition.json.gz is generated from
Microsoft.WindowsAppSDK **1.6.250205002**, shipped
Microsoft.WinUI/Themes/generic.xaml. The input's SHA-256 is recorded in the
generated provenance. This is the locally cached offline SDK version, not a
claim that every app on Windows build 26300 uses that toolkit release.

WinUI source: https://github.com/microsoft/microsoft-ui-xaml
Package: https://www.nuget.org/packages/Microsoft.WindowsAppSDK/1.6.250205002
Copyright (c) Microsoft Corporation. All rights reserved.
License: MIT; full notice in cortex-redmond/LICENSE.WinUI.
The notice was retrieved from the upstream LICENSE; SHA-256:
27ebda9d51f0a56b7e281ccd8230a27236dcb51c05f64b07869ecf6e965d68b0.

brushes.json and metrics.json are generated projections of native-definition.json.gz. Shared kit
tokens use these derived metrics. No proprietary fonts or icon files are
included. Font family names select installed fonts; A system without them
resolves its own substitutes. Existing kit icon and font notices continue to apply.

Native capture archives (native-buttons.tar.gz, native-button-probes.tar.gz,
native-round3.tar.gz, native-input-drawcalls.json.gz, native-input-tree.json.gz,
native-drawcalls-100.json.gz, native-drawcalls-200.json.gz)
contain pictures of controls rendered by a WinUI reference process, plus draw
calls and runtime part properties. They are measurement evidence, not
distributable substitutes for Microsoft font or icon assets. Their provenance
and redistribution terms are NOT established: REUSE.toml marks them
LicenseRef-Provenance-Unclear and no licence is granted for them (they are not
MIT). tests/test_pipeline.py reads them, so they stay until the owner decides
to remove them or replace them with captures of known terms. Keep the capture
manifest with them. No user windows or shell processes were captured.

The shared border construction follows the centre-radius rule documented in
WinUI's MIT geometry implementation, CGeometryBuilder::CalculateRoundedCornersRectangle,
dxaml/xcp/core/core/elements/geometry.cpp at commit
ef54062a8f9b5dbf4d3d37ad9356977f5e0e9346:
https://github.com/microsoft/microsoft-ui-xaml/blob/ef54062a8f9b5dbf4d3d37ad9356977f5e0e9346/dxaml/xcp/core/core/elements/geometry.cpp
This source is newer than the cached 1.6 runtime; native runtime captures remain
the validation of applicability to that release. No upstream C++ is bundled.

Round 3 projections: controls.json and geometry.json come from the same pinned
generic.xaml, including ToggleMenuFlyoutItem's separate state groups. type.json
is generated from native-input-drawcalls.json.gz, an owned-process observation
of a text editor's optical-size axis. These observations are not font outlines.

AnimatedAcceptVisualSource.cpp.gz retains Microsoft's MIT source and copyright
header. glyph.json is generated from that source's path, transform stack and
stroke properties, plus the cached template's CheckBoxSize and glyph margins.
Source revision: ef54062a8f9b5dbf4d3d37ad9356977f5e0e9346, file
controls/dev/AnimatedIcon/AnimatedVisuals/AnimatedAcceptVisualSource.cpp:
https://github.com/microsoft/microsoft-ui-xaml/blob/ef54062a8f9b5dbf4d3d37ad9356977f5e0e9346/controls/dev/AnimatedIcon/AnimatedVisuals/AnimatedAcceptVisualSource.cpp
This revision is newer than the cached runtime. Its applicability must be
validated against that runtime; deriving a path does not certify its pixels.
It replaces an approximate check silhouette with open-source geometry and does
not reproduce or distribute proprietary Segoe Fluent Icons font outlines.
The menu's existing licensed equivalent icon remains visibly different.


The AnimatedAccept source is byte-identical to the 1.6-stable branch revision
da699b040bddc2a6adf660512a7c6db8a96bfbe3 at
src/controls/dev/AnimatedIcon/AnimatedVisuals/AnimatedAcceptVisualSource.cpp.
SHA-256: 3568eee3be6edd333f315fde77c75a87001fd24f93e819fe56f055418fb20d85.
Composition runtime matrices and round stroke properties corroborate the source;
the remaining pixel difference is not waived.

behavior-sources.tar.gz contains four upstream MIT control behavior sources at
ef54062a8f9b5dbf4d3d37ad9356977f5e0e9346, with the license notice retained.
Paths and file hashes are in docs/nucleus-redmond-source.json. These inform a
parameter draft and failing conformance tests, not a completed Nucleus behavior
implementation. Copyright (c) Microsoft Corporation. All rights reserved.
