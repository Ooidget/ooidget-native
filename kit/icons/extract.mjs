// The WinUI kit's glyphs as path data, taken from Fluent UI System Icons (github.com/microsoft/fluentui-system-icons,
// MIT - kit/icons/FluentSystemIcons-LICENSE.txt), pinned to one release: the stand-ins for Segoe Fluent Icons' glyphs,
// which we may not ship. Each glyph by our name: the icon, its size (its SVG's viewBox: 12, 16, 20) and its paths' data.
//   node kit/icons/extract.mjs   -> kit/icons/fluent.glyphs.json (fetched from the pinned commit; run again only to re-pin)
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
const RELEASE = '1.1.347', COMMIT = '6c2c9075cf8952ef48369b2475233b6e9761efed'
// our name -> [the icon's folder in assets/, its file's name less ic_fluent_ and .svg], and what Segoe Fluent Icons glyph it stands for
const GLYPHS = {
  check: ['Checkmark', 'checkmark_12_regular'],                       // (E73E CheckMark: a check box's, a menu's)
  dismiss: ['Dismiss', 'dismiss_12_regular'],                         // (E711 Cancel: a text box's clear button)
  chevronDown: ['Chevron Down', 'chevron_down_12_regular'],           // (E70D ChevronDown: a combo box, an expander, a number box)
  chevronUp: ['Chevron Up', 'chevron_up_12_regular'],                 // (E70E ChevronUp)
  chevronRight: ['Chevron Right', 'chevron_right_12_regular'],        // (E974 ChevronRightMed: a submenu, a clickable card)
  chevronLeft: ['Chevron Left', 'chevron_left_12_regular'],           // (E973 ChevronLeftMed)
  caretUp: ['Caret Up', 'caret_up_12_filled'],                        // (EDDB CaretUpSolid8: a scroll bar's arrows)
  caretDown: ['Caret Down', 'caret_down_12_filled'],                  // (EDDC CaretDownSolid8)
  caretLeft: ['Caret Left', 'caret_left_12_filled'],                  // (EDD9 CaretLeftSolid8)
  caretRight: ['Caret Right', 'caret_right_12_filled'],               // (EDDA CaretRightSolid8)
  close: ['Dismiss', 'dismiss_16_regular'],                           // (E8BB ChromeClose: a caption button; an info bar's close)
  minimise: ['Subtract', 'subtract_16_regular'],                      // (E921 ChromeMinimize)
  maximise: ['Square', 'square_16_regular'],                          // (E922 ChromeMaximize)
  restore: ['Square Multiple', 'square_multiple_16_regular'],         // (E923 ChromeRestore)
  search: ['Search', 'search_16_regular'],                            // (E721 Search)
  more: ['More Horizontal', 'more_horizontal_16_regular'],            // (E712 More)
  add: ['Add', 'add_16_regular'],                                     // (E710 Add)
  menu: ['Line Horizontal 3', 'line_horizontal_3_16_regular'],        // (E700 GlobalNavigationButton)
  back: ['Arrow Left', 'arrow_left_16_regular'],                      // (E72B Back)
  settings: ['Settings', 'settings_16_regular'],                      // (E713 Setting)
  info: ['Info', 'info_16_filled'],                                   // (an info bar's severities: F13F, F13E, F13C, F13D -
  success: ['Checkmark Circle', 'checkmark_circle_16_filled'],        //  each a filled circle, its mark cut out)
  warning: ['Error Circle', 'error_circle_16_filled'],
  error: ['Dismiss Circle', 'dismiss_circle_16_filled']
}

const raw = p => `https://raw.githubusercontent.com/microsoft/fluentui-system-icons/${COMMIT}/${p.split('/').map(encodeURIComponent).join('/')}`
const glyphs = {}
for (const [name, [folder, file]] of Object.entries(GLYPHS)) {
  const res = await fetch(raw(`assets/${folder}/SVG/ic_fluent_${file}.svg`))
  if (!res.ok) throw new Error(`${name}: ${folder}/${file} - ${res.status}`)
  const svg = await res.text()
  const size = +/viewBox="0 0 (\d+) \1"/.exec(svg)[1]
  const d = [...svg.matchAll(/<path d="([^"]+)"/g)].map(m => m[1])
  if (!d.length) throw new Error(`${name}: no path in ${file}`)
  glyphs[name] = { icon: `ic_fluent_${file}`, size, d: d.join(' ') }
}
const out = { source: 'https://github.com/microsoft/fluentui-system-icons', release: RELEASE, commit: COMMIT, licence: 'MIT (kit/icons/FluentSystemIcons-LICENSE.txt)', glyphs }
fs.writeFileSync(path.join(here, 'fluent.glyphs.json'), JSON.stringify(out, null, 1) + '\n')
const lic = await fetch(raw('LICENSE'))
if (!lic.ok) throw new Error(`LICENSE - ${lic.status}`)
fs.writeFileSync(path.join(here, 'FluentSystemIcons-LICENSE.txt'), await lic.text())
console.log(`fluent: ${Object.keys(glyphs).length} glyphs from ${RELEASE} (${COMMIT.slice(0, 7)})`)
