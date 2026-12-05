# Third-party material: Ooidget native

Everything first-party here is MIT (`LICENSE`), copyright (c) 2026 Ooidget Contributors. What follows is not, or not only: it keeps
its own licence. `REUSE.toml` says which file is under which, `LICENSES/` holds the texts.

| What | Where | Copyright | Licence |
|---|---|---|---|
| NanoVG and fontstash (vendored, changed) | `compat/nanovg/nanovg.c`, `compat/nanovg/nanovg.h`, `compat/nanovg/nanovg_gl.h`, `compat/nanovg/fontstash.h` | 2009-2013 Mikko Mononen | Zlib |
| MetalNanoVG (vendored, changed) | `compat/nanovg/nanovg_mtl*` | 2017 Ollix | MIT |
| stb_image, stb_truetype | `compat/nanovg/stb_*.h` | 2017 Sean Barrett | MIT OR Unlicense |
| NanoSVG | `compat/nanosvg.h` | 2013-14 Mikko Mononen; 2002-2004 Maxim Shemanarev | Zlib |
| wlr layer-shell protocol | `compat/wayland/wlr-layer-shell-unstable-v1.xml` | 2017 Drew DeVault | HPND-sell-variant |
| Fluent UI System Icons glyphs | `kit/icons/fluent.glyphs.json` | 2020 Microsoft Corporation | MIT |
| Inter | `kit/fonts/InterVariable.ttf` | 2016 The Inter Project Authors (https://github.com/rsms/inter) | OFL-1.1 |
| Lato 2.015 | `kit/fonts/lato/**` | 2010-2015 Lukasz Dziedzic | OFL-1.1 |
| Source Sans 3 (tests) | `tests/fonts/SourceSans3.ttf` | 2010-2020 Adobe, Reserved Font Name 'Source' | OFL-1.1 |
| Tektur (tests) | `tests/fonts/Tektur.ttf` | 2023 The Tektur Project Authors | OFL-1.1 |
| JetBrains Mono subsets (tests) | `tests/fonts/JetBrainsMono-*.ttf` | 2020 The JetBrains Mono Project Authors (https://github.com/JetBrains/JetBrainsMono) | OFL-1.1 |
| WinUI (microsoft-ui-xaml) sources and notice | `ooidget-cortex/cortex-redmond/behavior-sources.tar.gz`, `ooidget-cortex/cortex-redmond/AnimatedAcceptVisualSource.cpp.gz`, `ooidget-cortex/cortex-redmond/LICENSE.WinUI` | Microsoft Corporation | MIT |
| Definitions derived from WinUI (ooidget-cortex/THIRD-PARTY.md) | `ooidget-cortex/cortex-redmond/brushes.json`, `ooidget-cortex/cortex-redmond/controls.json`, `ooidget-cortex/cortex-redmond/geometry.json`, `ooidget-cortex/cortex-redmond/glyph.json` ... | Microsoft Corporation | MIT |
| ooi kit, after shadcn/ui (component set, token scale) | `kit/ooi/**` | 2023 shadcn | MIT |
| Lucide icon paths | `kit/ooi/components/ooi_icons.js`, `kit/build.mjs`, `kit/chrome.kit.json`, `kit/KitBundle.inc` | Lucide Icons and Contributors; 2013-present Cole Bemis | MIT AND ISC |

Licence files kept beside what they cover: `compat/nanovg/LICENSE-*.txt`, `compat/wayland/LICENSE-wlr-layer-shell.txt`,
`kit/icons/FluentSystemIcons-LICENSE.txt`, `kit/fonts/Inter-OFL-LICENSE.txt`, `kit/fonts/lato/OFL.txt`,
`tests/fonts/*OFL*`, `ooidget-cortex/cortex-redmond/LICENSE.WinUI`.

## shadcn/ui, MIT

```
MIT License

Copyright (c) 2023 shadcn

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## Lucide icons (ISC; the Feather-derived ones MIT)

```
ISC License

Copyright (c) 2026 Lucide Icons and Contributors

Permission to use, copy, modify, and/or distribute this software for any
purpose with or without fee is hereby granted, provided that the above
copyright notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

---

The following Lucide icons are derived from the Feather project:

airplay, alert-circle, alert-octagon, alert-triangle, aperture, arrow-down-circle, arrow-down-left, arrow-down-right, arrow-down, arrow-left-circle, arrow-left, arrow-right-circle, arrow-right, arrow-up-circle, arrow-up-left, arrow-up-right, arrow-up, at-sign, calendar, cast, check, chevron-down, chevron-left, chevron-right, chevron-up, chevrons-down, chevrons-left, chevrons-right, chevrons-up, circle, clipboard, clock, code, columns, command, compass, corner-down-left, corner-down-right, corner-left-down, corner-left-up, corner-right-down, corner-right-up, corner-up-left, corner-up-right, crosshair, database, divide-circle, divide-square, dollar-sign, download, external-link, feather, frown, hash, headphones, help-circle, info, italic, key, layout, life-buoy, link-2, link, loader, lock, log-in, log-out, maximize, meh, minimize, minimize-2, minus-circle, minus-square, minus, monitor, moon, more-horizontal, more-vertical, move, music, navigation-2, navigation, octagon, pause-circle, percent, plus-circle, plus-square, plus, power, radio, rss, search, server, share, shopping-bag, sidebar, smartphone, smile, square, table-2, tablet, target, terminal, trash-2, trash, triangle, tv, type, upload, x-circle, x-octagon, x-square, x, zoom-in, zoom-out

The MIT License (MIT) (for the icons listed above)

Copyright (c) 2013-present Cole Bemis

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Fetched at build time (not kept here)

JSON for Modern C++ (MIT), Catch2 (BSL-1.0, tests only), and what ooidget-core fetches (see its THIRD-PARTY.md).
