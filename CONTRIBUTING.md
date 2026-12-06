# Contributing

Thanks for helping. This repository is the native desktop host of Ooidget; read the [README](README.md) first for what is here, and
[ARCHITECTURE.md](https://github.com/Ooidget/ooidget-spec/blob/main/ARCHITECTURE.md) for how the repositories fit together.

## Set up

Clone this repository and [ooidget-core](https://github.com/Ooidget/ooidget-core) into one folder (native finds the core at
`../ooidget-core`, or at `OOIDGET_CORE_DIR`), and [ooidget-spec](https://github.com/Ooidget/ooidget-spec) beside them for the
conformance suite. Build and test as the README says; a change is ready when every check there passes.

## Checks a change must pass

- **Tests:** `ctest --test-dir build --output-on-failure`. A bug fix comes with a test that fails without it.
- **Format:** C++ and Objective-C++ are formatted by `clang-format` with the `.clang-format` here (`ooidget_ui_format_check`; apply with
  `clang-format -i --style=file <files>`). Vendored code (`compat/nanovg/`, `compat/nanosvg.h`) and generated files
  (`.clang-format-ignore`) are left as their authors and generators wrote them. JavaScript has no formatter configured yet: follow
  the file you edit (no semicolons, single quotes).
- **Complexity:** functions stay within cyclomatic complexity 15 and 150 lines (lizard). `ooidget_ui_complexity_check` counts the
  functions over those limits and compares it with `tests/complexity.baseline`. It is a ratchet: split a function and lower the
  baseline; never raise it for new code.
- **Licences:** `reuse lint` passes. A new file takes the default (MIT, Ooidget Contributors); vendored third-party files get their
  licence text in `LICENSES/` and an annotation in `REUSE.toml`.
- **Generated files** are regenerated, not edited (see the README's "Generated files"); CI fails when they are stale.
- **No personal data:** `perl tools/check-personal-data.pl` fails on a maintainer's name, account, host name or home path in any tracked
  file; examples use fictional names and placeholder paths. (The check carries only hashes, so it names none.)
- **The core names no extension:** `node tools/independent.mjs` (and `node --test tools/independent.test.mjs`).

## Style

Write comments that say why, not what. Platform-neutral code stays portable; platform code sits behind the existing abstractions
(`compat/`, `platform/`). Keep a change as small as it can be and say in the pull request what you did not verify, for instance a
platform you could not build on.

## Commits and pull requests

Small, logical commits with a message that says why. Update `CHANGELOG.md` for anything a user can see. Open pull requests against
`main`; the template lists the checks.

## Reporting security problems

Privately, as [SECURITY.md](SECURITY.md) says.
