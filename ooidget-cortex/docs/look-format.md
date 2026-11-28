# Look format proposal for ooidget-spec

Cortex owns the role system and look implementations. Propose a versioned
Cortex look registry in ooidget-spec, alongside the existing component and token
formats. Keep this manifest experimental until the registry, primitive contracts
and portability tests are reviewed. look.json is data, not an API registration.

A look maps semantic roles to shared components and supplies visual parameters,
tokens by theme/state, parts, motion and Nucleus behaviour parameters. It links
the native symbolic definition, resolved runtime evidence and fidelity thresholds.
Use stable role identifiers; missing implementations must be null with a reason.
A SelectorBar is not an implementation of TabView.

textAntialias is a per-layer renderer parameter implemented in ooidget-core:
auto preserves the host's policy; grayscale suppresses colour subpixel text;
cleartype permits the existing ClearType path where the host supports it. The
global Core.clearText=false and transparent/composited render targets can still
require grayscale. Unknown enum values throw rather than silently falling back.
This parameter affects visuals only; a look supplies no keyboard algorithm.

The registry should validate paths, unique roles, token types, Nucleus parameter
names, native provenance and evidence completeness. Source definitions retain
lexical scopes, resource aliases and unresolved external references. A native
spec version is not interchangeable with an OS version. Runtime specs identify
the actual toolkit and OS build.

A certified look needs complete role/state/theme/scale coverage plus geometry,
colour, pixel and behaviour conformance. experimental-not-certified cannot be
promoted automatically when an individual image passes. The current Redmond
manifest and baseline archive explicitly retain this status.
