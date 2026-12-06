# Ooidget Cortex (draft module)

Cortex is Ooidget's portable library of looks. Start inside ooidget-native:
reuse its kit compiler, components and shot pipeline without another repository.
The look and Nucleus formats are proposals for ooidget-spec, not registered yet.
Nucleus implementation belongs in ooidget-core.

cortex-redmond holds native definitions and checked bindings. Visuals and motion
belong here; interaction algorithms belong in Nucleus. An unmeasured case is
missing, never a passing baseline. Symbolic XAML is not resolved runtime proof.
See docs/architecture.md for contracts, migration and remaining surfaces.

Licensing note: native-definition.json.gz, the behaviour sources and the WinUI
source copy derive from Microsoft's MIT-licensed WinUI and keep its notice. The
seven native capture archives listed in THIRD-PARTY.md have unclear provenance and
are not licensed under MIT (see LICENSES/LicenseRef-Provenance-Unclear.txt).
