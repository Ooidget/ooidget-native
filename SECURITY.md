# Security policy

## Reporting a vulnerability

Please report security problems privately, through GitHub's security advisories: open the repository's **Security** tab and choose
**Report a vulnerability** (<https://github.com/Ooidget/ooidget-native/security/advisories/new>). Do not open a public issue for it.

Include what you found, how to reproduce it (a document, a call sequence or a file that triggers it) and the commit or version you
tried. We will acknowledge a report within a few working days and tell you what we decide.

## What is in scope

This repository is a desktop host: a canvas, a toolkit and the application host (`ooidget_app`) that draw Ooidget documents and call
the core. Input that matters most:

- documents, SVG and image files, fonts and PNG window icons given to the host (the icon decoder is bounded by its header; see `app/include/ooidget_app.h`);
- the C API of `ooidget_app` (`app/include/ooidget_app.h`) called with hostile arguments;
- the vendored code under `compat/` (NanoVG, NanoSVG, stb): report bugs in the upstream project too.

Widget scripts run in the core's sandbox (QuickJS); a sandbox escape belongs to [ooidget-core](https://github.com/Ooidget/ooidget-core).

## Supported versions

Only the latest commit of `main` is supported until there are tagged releases.
