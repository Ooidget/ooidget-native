## What and why

<!-- One or two sentences: what changes, and the problem it solves. -->

## Checks

- [ ] Built and ran the tests (`ctest --test-dir build --output-on-failure`), or say what could not run here
- [ ] `ooidget_ui_format_check` and `ooidget_ui_complexity_check` pass (the complexity baseline in `tests/complexity.baseline` was lowered, never raised)
- [ ] `reuse lint` passes; a new vendored file has its licence text in `LICENSES/` and an annotation in `REUSE.toml`
- [ ] Generated files (`kit/*Bundle.inc`, `kit/*.kit.json`, `kit/*.tokens.json`) regenerated if their sources changed
- [ ] `CHANGELOG.md` updated for a user-visible change
- [ ] No private names or personal data (`perl tools/check-personal-data.pl`)
