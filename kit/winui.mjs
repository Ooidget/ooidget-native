// The WinUI 3 kit: Windows App SDK's controls - button (standard, accent, subtle), toggle switch, check box, radio button,
// slider, text box, number box, combo box and its open list, menu flyout (with submenus), navigation item (tabs), selector
// bar, list item, scroll bar, tooltip, content dialog, settings card and expander, info bar, progress bar and ring, and the
// Mica window - as Ooidget components, in light and dark, each state (rest, hover, pressed, disabled, focused). The colours
// are WinUI's own theme resources (microsoft-ui-xaml controls/dev/CommonStyles/Common_themeresources_any.xaml), the geometry
// its control templates' (corner radii 4 / 8, a 32 high control, the type ramp: 14 body, 12 caption, 20 subtitle), measured
// against WinUI itself (kit/reference: WinuiRef draws each case as the real control and dumps its layout).
//   node kit/winui.mjs   -> kit/winui.kit.json (the bundle, for the web), kit/WinuiBundle.inc (built into the library) and
//                           kit/winui.tokens.json (its tokens, W3C Design Tokens)
//
// Each component draws from its state: dark (the theme), disabled, focused (the keyboard focus rect), force ('hover' |
// 'pressed': a state shown without the pointer - a gallery, the tests) and its own (checked, value, text...); ui.hover
// and ui.down give the rest. accent: the accent colour (light: SystemAccentColorDark1, dark: Light2), WinUI's default
// blue unless set. Behaviours return the changed state, and a command for the host where WinUI raises an event.
//
// Type: installed Segoe UI Variable first on Windows; the open Selawik substitute on systems without Segoe,
// then Noto Sans and Inter (K.type.family). No proprietary font is bundled. Glyphs: Fluent UI System Icons' paths
// (MIT, kit/icons), never Segoe Fluent Icons' code points, which draw nothing where that font is not installed.
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { COLOUR, PAINT, PATH } from './kitlib.mjs'

const here = path.dirname(fileURLToPath(import.meta.url))
const NATIVE = JSON.parse(fs.readFileSync(path.join(here, '../ooidget-cortex/cortex-redmond/metrics.json'), 'utf8')).values
const CHECK_GLYPH = JSON.parse(fs.readFileSync(path.join(here, '../ooidget-cortex/cortex-redmond/glyph.json'), 'utf8'))
const TYPE = JSON.parse(fs.readFileSync(path.join(here, '../ooidget-cortex/cortex-redmond/type.json'), 'utf8')).values
const LAYOUT = JSON.parse(fs.readFileSync(path.join(here, '../ooidget-cortex/cortex-redmond/geometry.json'), 'utf8')).values
const ELEVATION = JSON.parse(fs.readFileSync(path.join(here, '../ooidget-cortex/cortex-redmond/brushes.json'), 'utf8'))
const FLUENT = JSON.parse(fs.readFileSync(path.join(here, 'icons', 'fluent.glyphs.json'), 'utf8'))

// --- WinUI's theme resources, light and dark (#aarrggbb in the XAML, #rrggbbaa here) ------------------------------------
const P = {
  light: {
    text: '#000000e4', text2: '#0000009e', text3: '#00000072', textOff: '#0000005c', onAccent: '#ffffff', onAccentOff: '#ffffff',
    fill: '#ffffffb3', fillHover: '#f9f9f980', fillDown: '#f9f9f94d', fillOff: '#f9f9f94d', fillInput: '#ffffff',
    stroke: '#0000000f', strokeBottom: '#00000029', strokeOnAccent: '#ffffff14', strokeOnAccentBottom: '#00000066',
    strong: '#00000072', strongOff: '#00000037', strongFill: '#00000072', strongFillOff: '#00000051',
    alt2: '#00000006', alt3: '#0000000f', alt4: '#00000018',
    subtle2: '#00000009', subtle3: '#00000006',
    accent: '#005fb8', accentOff: '#00000037', solid: '#ffffff', solidStroke: '#0000000f',
    flyout: '#f9f9f9', flyoutStroke: '#0000000f', divider: '#0000000f', mica: '#f3f3f3', card: '#ffffffb3',
    focusOuter: '#000000e4', focusInner: '#ffffffb3', shadow: '#00000024',
    // (the caption's close button under the pointer and pressed: the system's red, white ink - in both themes)
    close: '#c42b1c', closeDown: '#c42b1ce6', onClose: '#ffffff', onCloseDown: '#ffffffb3',
    // (cards, dialogs, info bars: CardStrokeColorDefault, CardBackgroundFillColorSecondary, LayerFillColorAlt,
    // SurfaceStrokeColorDefault, SolidBackgroundFillColorBase, SmokeFillColorDefault; the system's severity colours -
    // SystemFillColorAttention / Success / Caution / Critical and their backgrounds - and the ink on them)
    cardStroke: '#0000000f', cardSecondary: '#f6f6f680', layerAlt: '#ffffff', surfaceStroke: '#75757566', base: '#f3f3f3', smoke: '#0000004d',
    attention: '#0078d4', success: '#0f7b0f', caution: '#9d5d00', critical: '#c42b1c',
    attentionBg: '#f6f6f680', successBg: '#dff6dd', cautionBg: '#fff4ce', criticalBg: '#fde7e9', onSeverity: '#ffffff'
  },
  dark: {
    text: '#ffffff', text2: '#ffffffc5', text3: '#ffffff87', textOff: '#ffffff5d', onAccent: '#000000', onAccentOff: '#ffffff87',
    fill: '#ffffff0f', fillHover: '#ffffff15', fillDown: '#ffffff08', fillOff: '#ffffff0b', fillInput: '#1e1e1eb3',
    stroke: '#ffffff12', strokeBottom: '#ffffff12', strokeOnAccent: '#ffffff14', strokeOnAccentBottom: '#00000024',
    strong: '#ffffff8b', strongOff: '#ffffff28', strongFill: '#ffffff8b', strongFillOff: '#ffffff3f',
    alt2: '#00000019', alt3: '#ffffff0b', alt4: '#ffffff12',
    subtle2: '#ffffff0f', subtle3: '#ffffff0a',
    accent: '#60cdff', accentOff: '#ffffff28', solid: '#454545', solidStroke: '#ffffff12',
    flyout: '#2c2c2c', flyoutStroke: '#00000033', divider: '#ffffff15', mica: '#202020', card: '#ffffff0d',
    focusOuter: '#ffffff', focusInner: '#000000b3', shadow: '#00000042',
    close: '#c42b1c', closeDown: '#c42b1ce6', onClose: '#ffffff', onCloseDown: '#ffffffb3',
    cardStroke: '#00000019', cardSecondary: '#ffffff08', layerAlt: '#ffffff0d', surfaceStroke: '#75757566', base: '#202020', smoke: '#0000004d',
    attention: '#60cdff', success: '#6ccb5f', caution: '#fce100', critical: '#ff99a4',
    attentionBg: '#ffffff08', successBg: '#393d1b', cautionBg: '#433519', criticalBg: '#442726', onSeverity: '#000000e4'
  }
}
// Prefer the installed native font. A system without Segoe resolves the same list to its own substitutes.
const FAMILY = ['Segoe UI Variable Text', 'Segoe UI Variable', 'Segoe UI', 'Selawik', 'Noto Sans', 'Inter', 'sans-serif']
const INPUT_FAMILY = [...new Set([TYPE['input.family'], ...FAMILY])]
// WinUI's measures (its templates' and its theme resources'): corner radii, a control's height, the type ramp and how it is
// placed, the focus rect, motion - one set, given to every drawing as the palette is; kit/winui.tokens.json writes them out
const K = {
  radius: { control: NATIVE['radius.control'], overlay: NATIVE['radius.overlay'], pill: 1.5, toggle: 10, listItem: 3 },   // (ControlCornerRadius, OverlayCornerRadius; the selection pill's; a toggle's track; a combo box item's face)
  size: {
    control: 32, item: 36, itemCell: 40, box: 20, toggleTrack: [40, 20], thumb: 22, pill: [3, 16],
    card: 68, cardIcon: 20, expanderHeader: 48, chevronButton: 32, glyph: 12, comboItem: 37, selector: 40, selectorPill: [16, 3],
    infoBar: 48, infoIcon: 16, infoClose: 38, progress: 3, ring: 32, ringStroke: 3, spin: [32, 24]
  },
  pad: { button: NATIVE['pad.button'], textbox: NATIVE['pad.textbox'], item: 16, itemInset: 4, label: 8, card: 16, cardIcon: [2, 20], dialog: 24, selector: 12 },   // (ButtonPadding, TextControlThemePadding; an item's text and face inset; a check box's / radio's gap to its label; SettingsCardPadding, its icon's margin; ContentDialogPadding; a selector bar item's)
  check: { inset: 0, padding: LAYOUT['check.padding'], height: LAYOUT['check.height'], stroke: LAYOUT['check.stroke'], glyph: CHECK_GLYPH },
  dialog: { minWidth: NATIVE['dialog.minWidth'], maxWidth: NATIVE['dialog.maxWidth'], titleGap: 12, commands: 80, buttonGap: 8 },   // (ContentDialogMinWidth / MaxWidth, the title's bottom margin, the command area's height, ContentDialogButtonSpacing)
  // a menu's layout, as a host reads it to place and hit-test one (Kit.h's winuiMenuLayout): the main panel inset in its
  // box (16, 8), 3 of padding (its edge and 2) at its top and bottom; a row 32 high (33 with an accelerator), a separator
  // 3, a header 28; the text's lead 16, a check's and an icon's column 28 each; a submenu 4 over its parent panel's edge
  menu: { inset: [16, 8], pad: 3, row: 32, rowKey: 33, separator: 3, header: 28, lead: 16, column: 28, subOverlap: 4, shadow: 24 },
  caption: [46, 32],   // (a caption button: 46 wide, the title bar's height - 32, 48 tall)
  card: { title: 36, footer: 28 },   // (a group card's title over it - BodyStrong, 30 above and 6 under its line - and a footer's caption under it)
  list: { pad: 12, indent: 16, header: 32 },   // (a cell's text 12 in from its column's edge; a level's indent; the column header's height)
  type: { family: FAMILY, body: NATIVE['type.body'], caption: 12, subtitle: 20, strong: 600, opszPerPx: 0.75, inputOpsz: TYPE['input.opsz'], lineHeight: 19 },   // (the type ramp; opsz its size in points; a line's box, as layout rounds it)
  focus: { outer: 2, inner: 1, margin: 3 },                              // (FocusVisualPrimary / Secondary thickness, FocusVisualMargin -3)
  motion: { faster: 83, fast: 167, normal: 250, reposition: 367, fastOutSlowIn: 'cubic-bezier(0, 0, 0, 1)', reposition_easing: 'cubic-bezier(0.1, 0.9, 0.2, 1)' }
}
// where the font and the glyphs come from, pinned (the tokens' $extensions, the bundle's sources)
const SOURCES = {
  font: { name: 'Selawik', release: '1.01', tag: '1.01', commit: 'b65ff9ce7c4673e75ec5c622924a6b6f61f2f876', url: 'https://github.com/microsoft/Selawik', licence: 'OFL-1.1' },
  glyphs: { name: 'Fluent UI System Icons', release: FLUENT.release, commit: FLUENT.commit, url: FLUENT.source, licence: 'MIT', file: 'kit/icons/fluent.glyphs.json' }
}
// a glyph's ink: the box its outline covers, [x0, y0, x1, y1] in its own units - Fluent's paths are absolute M, L, H, V, C
// and Z, the curves sampled - so a glyph is placed by what it draws, not by its square (glyphAt)
const inkBox = d => {
  const t = d.match(/[A-Za-z]|-?(?:\d+\.?\d*|\.\d+)(?:e-?\d+)?/g), b = [Infinity, Infinity, -Infinity, -Infinity]
  const add = (x, y) => { b[0] = Math.min(b[0], x); b[1] = Math.min(b[1], y); b[2] = Math.max(b[2], x); b[3] = Math.max(b[3], y) }
  let i = 0, x = 0, y = 0, cmd = ''
  const num = () => +t[i++]
  while (i < t.length) {
    if (/[A-Za-z]/.test(t[i])) cmd = t[i++]
    if (cmd === 'Z') continue
    if (cmd === 'M' || cmd === 'L') { x = num(); y = num() } else if (cmd === 'H') x = num(); else if (cmd === 'V') y = num()
    else if (cmd === 'C') {
      const p = [x, y, num(), num(), num(), num(), num(), num()]
      for (let k = 1; k <= 32; k++) {   // (the cubic sampled: its bounds within a hundredth of a unit)
        const u = k / 32, v = 1 - u, w = [v * v * v, 3 * v * v * u, 3 * v * u * u, u * u * u]
        add(w[0] * p[0] + w[1] * p[2] + w[2] * p[4] + w[3] * p[6], w[0] * p[1] + w[1] * p[3] + w[2] * p[5] + w[3] * p[7])
      }
      x = p[6]; y = p[7]
    } else throw new Error(`inkBox: no ${cmd} in a glyph's path`)
    add(x, y)
  }
  return b.map(v => +v.toFixed(3))
}
// the glyphs by name, each { size, d, ink } (kit/icons/fluent.glyphs.json); an expression is given the ones it draws
const GLYPHS = Object.fromEntries(Object.entries(FLUENT.glyphs).map(([k, v]) => [k, { size: v.size, d: v.d, ink: inkBox(v.d) }]))

// text's width: the core's measure where the runtime has it, else an estimate (a layout - a selector bar's items, an info
// bar's message after its title - placed alike everywhere it is drawn and clicked)
const TEXT_WIDTH = `const FAMILY = ${JSON.stringify(FAMILY.join(', '))}
const tw = (t, size, strong) => (typeof measure === 'function' ? measure(String(t), size || 14, FAMILY) : String(t).length * (size || 14) * 0.5) * (strong ? 1.05 : 1)
`
// the shared drawing helpers, in every component's expression (an expression stands alone: no closures across them)
// (Segoe UI Variable's optical size: the size in points - 0.75 of it in px - as WinUI's automatic optical sizing sets it;
// measured against WinUI itself: 12 px text exact at opsz 9, every 14 px label too)
const OPSZ = 0.75
const lib = `
const K = KS, G = GL, E = ES
const T = s.dark === true || s.dark === 'Dark' || s.dark === 'dark' ? P.dark : P.light,   // (a theme's name too: 'Dark', a host's token)
  A = s.accent || T.accent, dark = T === P.dark
const st = s.disabled ? 'off' : s.force || (ui.down ? 'pressed' : ui.hover ? 'hover' : 'rest')
// the motions' values on their way (m - none in a frame drawn alone: the state's own values), and a colour between two
const M = typeof m === 'object' && m ? m : {}
const at = (k, end) => typeof M[k] === 'number' ? M[k] : end
${COLOUR}// a face's colour at rest, under the pointer, pressed - blended as WinUI's brush transitions blend them (83 ms, linear); k: a
// part's own state (a dialog's buttons), drawn as it ends
const tri = (rest, hover, pressed, k) => k ? (k === 'pressed' ? pressed : k === 'hover' ? hover : rest) : mix(mix(rest, hover, at('hov', st === 'hover' ? 1 : 0)), pressed, at('prs', st === 'pressed' ? 1 : 0))
// the ink on the accent: white or black, whichever has more contrast with it (WCAG's relative luminance) - WinUI's own on
// its accents (white on #005fb8, black on #60cdff), white on a look's darker one (Redmond's dark #1c76cc: 4.6:1)
const lum = c => { const v = rgba(c).slice(0, 3).map(x => (x /= 255) <= 0.04045 ? x / 12.92 : Math.pow((x + 0.055) / 1.055, 2.4)); return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2] }
const onAccent = (lum(A) + 0.05) / 0.05 > 1.05 / (lum(A) + 0.05) ? '#000000' : '#ffffff'
${PAINT}${TEXT_WIDTH}// a text cut to room at size, an ellipsis at its end (a combo box's, a cell's, a title's)
const elide = (t, size, room) => { const c = Array.from(String(t == null ? '' : t)); if (tw(c.join(''), size) <= room) return c.join(''); let n = c.length; while (n > 0 && tw(c.slice(0, n).join('') + '\\u2026', size) > room) n--; return c.slice(0, n).join('').trimEnd() + '\\u2026' }// (the Text instance at 14 px - opsz 10.5 itself, drawn alike by the browser and natively; another size the same family at
// its opsz - a face that has no such axis, Selawik, ignores it)
const face = size => size * ${OPSZ} === 10.5 ? 'font-family="' + FAMILY + '"' : 'font-family="' + FAMILY + '" style="font-variation-settings:\\'opsz\\' ' + size * ${OPSZ} + '"'
const txt = (x, y, t, c, size, anchor, weight) => '<text x="' + x + '" y="' + y + '" ' + face(size || 14) + ' font-size="' + (size || 14) + '"' + (weight ? ' font-weight="' + weight + '"' : '') + (anchor ? ' text-anchor="' + anchor + '"' : '') + ' ' + fl(c) + '>' + esc(t) + '</text>'
// a glyph (Fluent UI System Icons' path, kit/icons) drawn size across with its top left at x, y
const glyph = (name, x, y, size, c) => { const g = G[name]; return g ? '<path transform="translate(' + x + ' ' + y + ')' + (size === g.size ? '' : ' scale(' + size / g.size + ')') + '" d="' + g.d + '" ' + fl(c) + '/>' : '' }
// a glyph centred by its ink on cx, cy - the ink's top left on a whole pixel, so a 1 wide stroke stays sharp
const glyphAt = (name, cx, cy, size, c) => { const g = G[name]; if (!g) return ''; const k = size / g.size, b = g.ink; return glyph(name, Math.round(cx - (b[2] - b[0]) * k / 2) - b[0] * k, Math.round(cy - (b[3] - b[1]) * k / 2) - b[1] * k, size, c) }
// an icon: a glyph's name, or a 24-unit outline's path data (Lucide's, as an app's own) stroked, drawn size across
const icon = (d, x, y, size, c) => G[d] ? glyph(d, x, y, size, c) : '<path transform="translate(' + x + ' ' + y + ') scale(' + size / 24 + ')" d="' + d + '" fill="none" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" ' + sk(c) + '/>'
// Native absolute brush coordinates, including the theme's RelativeTransform.
// Keep this separate from edge(): fields have their own underline treatment.
const elevation = (x, y, w, h, r, kind, opacity) => {
  const brush = E.themes[dark ? 'dark' : 'light'][kind]
  const id = 'elev_' + x + '_' + y + '_' + kind
  const yy = v => y + (brush.reverseY ? h - v : v)
  const stops = brush.stops.map(stop => { const c = hex(stop.color); return '<stop offset="' + stop.offset + '" stop-color="' + c.rgb + '" stop-opacity="' + c.a * opacity + '"/>' }).join('')
  return '<defs><linearGradient id="' + id + '" gradientUnits="userSpaceOnUse" x1="' + (x + brush.start[0]) + '" y1="' + yy(brush.start[1]) + '" x2="' + (x + brush.end[0]) + '" y2="' + yy(brush.end[1]) + '">' + stops + '</linearGradient></defs><rect x="' + (x + 0.5) + '" y="' + (y + 0.5) + '" width="' + (w - 1) + '" height="' + (h - 1) + '" rx="' + r + '" fill="none" stroke="url(#' + id + ')"/>'
}
const edge = (x, y, w, h, r, top, bottom) => ring(x, y, w, h, r, top) + '<clipPath id="e' + x + '_' + y + '"><rect x="' + x + '" y="' + (y + h - 1) + '" width="' + w + '" height="1"/></clipPath><g clip-path="url(#e' + x + '_' + y + ')">' + ring(x, y, w, h, r, bottom) + '</g>'
// the keyboard focus rect: 2 outer (primary), 1 inner (secondary), 3 outside the control (FocusVisualMargin -3)
${PATH}// a rect rounded at its top corners only (a dialog's body, an expanded expander's header) - or, flipped, its bottom ones
const rhalf = (x, y, w, h, r, c, bottom) => { const e = bottom ? y : y + h, s = bottom ? -1 : 1, c0 = e - s * h; return '<path d="M' + x + ' ' + e + 'V' + (c0 + s * r) + 'A' + r + ' ' + r + ' 0 0 ' + (bottom ? 0 : 1) + ' ' + (x + r) + ' ' + c0 + 'H' + (x + w - r) + 'A' + r + ' ' + r + ' 0 0 ' + (bottom ? 0 : 1) + ' ' + (x + w) + ' ' + (c0 + s * r) + 'V' + e + 'Z" ' + fl(c) + '/>' }
// a fixed height centred in the box (a control's 32, an item's 36, a box's 20), on a whole pixel
const mid = h => Math.round((ui.h - h) / 2)
// the accent's fill by state - rest, hover 90%, pressed 80% (blended as its brush transitions blend), disabled AccentFillColorDisabled
const accentFill = k => (k || st) === 'off' ? T.accentOff : tri(A, accentA(0.9), accentA(0.8), k)
// WinUI's geometry builder treats CornerRadius as the border's centre radius:
// outer radius adds half the thickness, inner radius subtracts half.
const nativeBackground = (x, y, w, h, r, c, accent) => {
  const inner = E.backgroundSizing[accent ? 'accent' : 'control'] === 'InnerBorderEdge'
  return inner ? rr(x + 1, y + 1, w - 2, h - 2, Math.max(0, r - 0.5), c) : rr(x, y, w, h, r > 0 ? r + 0.5 : 0, c)
}
const nativeRing = (x, y, w, h, r, c) => ring(x, y, w, h, r > 0 ? r + 0.5 : 0.5, c)
// the standard control face (Button, ComboBox): its fill by state, the elevation edge - its bottom row darker - or, pressed
// or disabled, one colour all round
const controlFace = (x, y, w, h, k) => {
  const kk = k || st, pr = k ? (k === 'pressed' ? 1 : 0) : at('prs', st === 'pressed' ? 1 : 0), r = K.radius.control
  return nativeBackground(x, y, w, h, r, kk === 'off' ? T.fillOff : tri(T.fill, T.fillHover, T.fillDown, k), false) +
    (kk === 'off' || pr >= 1 ? nativeRing(x, y, w, h, r, T.stroke) : elevation(x, y, w, h, r, 'control', 1))
}
// a push button, 32 high, its label centred: the standard face, or the accent's (AccentButtonStyle) - k: its own state
const pushButton = (x, y, w, label, accentKind, k) => {
  const kk = k || st, pr = k ? (k === 'pressed' ? 1 : 0) : at('prs', st === 'pressed' ? 1 : 0)
  if (!accentKind) return controlFace(x, y, w, K.size.control, k) + txt(x + w / 2, y + 21, label, kk === 'off' ? T.textOff : tri(T.text, T.text, T.text2, k), 14, 'middle')
  let o = nativeBackground(x, y, w, K.size.control, K.radius.control, accentFill(k), true)
  if (kk !== 'off') o += elevation(x, y, w, K.size.control, K.radius.control, 'accent', 1 - pr)
  return o + txt(x + w / 2, y + 21, label, kk === 'off' ? T.onAccentOff : tri(onAccent, onAccent, onAccent === '#000000' ? '#00000080' : '#ffffffb3', k), 14, 'middle')
}
// a text field's face (TextBox, NumberBox): 32 high, 4 round, its bottom edge strong; focused (f), the input fill and a 2
// high accent line under it
const fieldFace = (x, y, w, f) => {
  const fill = st === 'off' ? T.fillOff : f ? T.fillInput : st === 'hover' ? T.fillHover : T.fill
  let o = nativeBackground(x, y, w, K.size.control, K.radius.control, fill, false) + (st === 'off' ? nativeRing(x, y, w, K.size.control, K.radius.control, T.stroke) : elevation(x, y, w, K.size.control, K.radius.control, 'input', 1))
  if (f) {
    const r = Math.min(K.radius.control, w / 2), b = y + K.size.control, t = Math.min(2, r)
    const dx = r - Math.sqrt(t * (2 * r - t)), right = x + w
    o += '<path d="M' + (x + dx) + ' ' + (b - t) + 'H' + (right - dx) +
      'A' + r + ' ' + r + ' 0 0 1 ' + (right - r) + ' ' + b + 'H' + (x + r) +
      'A' + r + ' ' + r + ' 0 0 1 ' + (x + dx) + ' ' + (b - t) + 'Z" ' + fl(A) + '/>'
  }
  return o
}
// an item's subtle fill (a list's, a menu's, a navigation pane's): none at rest, SubtleFillColorSecondary under the pointer,
// Tertiary pressed; selected, Secondary at rest and Tertiary under the pointer
const subtleFill = sel => st === 'off' ? null : sel ? (st === 'hover' || st === 'pressed' ? T.subtle3 : T.subtle2) : st === 'pressed' ? T.subtle3 : st === 'hover' ? T.subtle2 : null
// a flyout's panel (a menu's, a combo box's list): the acrylic's fallback colour, 8 round, a 1 edge and its shadow - the
// shadow's filter once (flyoutShadow), each panel naming it
const flyoutShadow = () => '<filter id="mfs" x="-20%" y="-20%" width="140%" height="160%"><feDropShadow dx="0" dy="8" stdDeviation="8" flood-color="#000000" flood-opacity="' + (dark ? 0.26 : 0.14) + '"/></filter>'
const flyoutPanel = (x, y, w, h) => '<rect x="' + x + '" y="' + y + '" width="' + w + '" height="' + h + '" rx="8" filter="url(#mfs)" ' + fl(T.flyout) + '/>' + ring(x, y, w, h, 8, T.flyoutStroke)
// (measure is the core's, not among the spec's globals: asked only for a focus rect, so every other state draws on any runtime)
const controlW = label => label ? 28 + Math.ceil(measure(label, 14, FAMILY)) : 20   // (a check box's / radio's whole width: box, gap, label)
// an unchecked box's face (check box, radio): rest alt2 / strong, hover alt3 / strong, pressed alt4 / strongOff, disabled none / strongOff
const blank = () => ({ fill: st === 'off' ? null : st === 'pressed' ? T.alt4 : st === 'hover' ? T.alt3 : T.alt2, edge: st === 'off' || st === 'pressed' ? T.strongOff : T.strong })
// (w: a number, or a function giving it - worked out only when the rect is drawn)
// (shown: the host's focused, or the core's own keyboard focus - ui.focusVisible, a Tab's - so a kit control the keyboard
// reaches shows it without the host's help)
const focusOn = !s.disabled && (!!s.focused || !!ui.focusVisible)
// a part's own state (a column of a header, a caption button): the pointer's over it, else force on the keyboard's current
// one (cur), else rest; disabled, rest
const partState = (x, w, cur) => st === 'off' ? 'rest' : ui.hover && ui.px >= x && ui.px < x + w ? (ui.down ? 'pressed' : 'hover') : cur && s.force ? s.force : 'rest'
const focus = (x, y, w, h, r) => { if (!focusOn) return ''; const W = typeof w === 'function' ? w() : w; return band(x - 1, y - 1, W + 2, h + 2, r + 1, 2, T.focusOuter) + band(x, y, W, h, r, 1, T.focusInner) }
`
const HELPERS = 'K, hex, fl, sk, accentA, rr, ring, txt, glyph, glyphAt, icon, edge, focus, band, rhalf, at, mix, tri, blank, mid, accentFill, controlFace, pushButton, fieldFace, subtleFill, flyoutShadow, flyoutPanel, controlW, tw, elide, onAccent, focusOn, partState, dark'
// a component's expression: its drawing fn given the state, the theme, the accent, its state's name and the helpers (g) -
// with the glyphs it draws (glyphs: their names) and the layouts it shares with its behaviour (fns: named functions)
const expr = (fn, { glyphs = [], fns = [] } = {}) => {
  const used = Object.fromEntries(glyphs.map(n => { if (!GLYPHS[n]) throw new Error(`no glyph ${n}`); return [n, GLYPHS[n]] }))
  const own = fns.map(f => `const ${f.name} = ${f}\n`).join('')
  return `((s, ui, P, KS, GL, ES) => { ${lib}; ${own}return (${fn})(s, ui, T, A, st, { ${HELPERS}${fns.map(f => ', ' + f.name).join('')} }) })(s, ui, ${JSON.stringify(P)}, ${JSON.stringify(K)}, ${JSON.stringify(used)}, ${JSON.stringify(ELEVATION)})`
}
// a component's behaviour sharing a layout with its drawing: make(...fns) returning the behaviour's object, given them -
// then the text's measure (text) and the kit's measures K (measures), when it asks for them
const behaviour = (make, fns = [], { text = false, measures = false } = {}) =>
  `(${make})(${[...fns.map(String), ...(text ? [`(() => { ${TEXT_WIDTH}; return tw })()`] : []), ...(measures ? [JSON.stringify(K)] : [])].join(', ')})`
// (controlled: the host owns the component's value - see owned, below)
const base = { dark: false, disabled: false, focused: false, force: '', accent: '', controlled: false }
// WinUI's motion resources (Common_themeresources_any.xaml): ControlFasterAnimationDuration 83 ms, Fast 167, Normal 250,
// ControlFastOutSlowInKeySpline 0,0,0,1; brushes change by BrushTransition / LinearColorKeyFrame over 83 ms, linearly
const FASTER = 83, NORMAL = 250, FAST_OUT_SLOW_IN = 'cubic-bezier(0, 0, 0, 1)'
const STATE = "(s.disabled ? 'off' : s.force || (ui.down ? 'pressed' : ui.hover ? 'hover' : 'rest'))"
const brushes = {   // (toward hover and toward pressed: a face's colour blended between its three)
  hov: { follow: `${STATE} === 'hover' ? 1 : 0`, duration: FASTER, easing: 'linear' },
  prs: { follow: `${STATE} === 'pressed' ? 1 : 0`, duration: FASTER, easing: 'linear' }
}
// the next item of a list that can be taken - from from by by (+1, -1), separators, headers and disabled ones passed; none: from
const step = (items, from, by) => { for (let i = from + by; i >= 0 && i < items.length; i += by) if (items[i] && !items[i].separator && items[i].header == null && !items[i].disabled) return i; return from }

// --- Button: 32 high, 4 round, padding 11,5,11,6; the accent kind (AccentButtonStyle) ------------------------------------
const button = (s, ui, T, A, st, g) => {
  const W = ui.w, y = g.mid(g.K.size.control)
  if (s.subtle) {   // (the subtle kind - AppBarButton, SubtleButtonStyle: no face at rest, the whole box; on: toggled, AppBarToggleButton's accent)
    const H = ui.h, on = !!s.on
    const fill = on ? (st === 'off' ? T.accentOff : st === 'pressed' ? g.accentA(0.8) : st === 'hover' ? g.accentA(0.9) : A) : st === 'pressed' ? T.subtle3 : st === 'hover' ? T.subtle2 : null
    let o = fill ? g.rr(0, 0, W, H, 4, fill) : ''
    if (s.label) o += g.txt(W / 2, H / 2 + 5, s.label, on ? g.onAccent : st === 'off' ? T.textOff : st === 'pressed' ? T.text2 : T.text, 14, 'middle')
    return o + g.focus(0, 0, W, H, 4)
  }
  return g.pushButton(0, y, W, s.label, s.accent_kind) + g.focus(0, y, W, 32, 4)
}
const buttonKit = {
  about: 'WinUI 3 Button: 32 high, 4 round, its label in the body type (14). accent_kind: the accent button (AccentButtonStyle); subtle: no face until hovered, the whole box (AppBarButton), on: toggled (the accent). Enter and Space press it. Sends "button" { cmd }.',
  widget: {
    size: [120, 32], fit: true, role: 'button', label: 's.label', focusable: true,
    state: { ...base, label: 'Button', accent_kind: false, subtle: false, on: false, cmd: '' },
    motions: brushes,
    layers: [{ svgExpr: expr(button) }],
    interaction: '({ click(s) { if (!s.disabled) return { $cmd: "button", $args: { cmd: s.cmd || s.label } } } })'
  }
}

// --- ToggleSwitch: laid out 40 high (top-aligned when its box is shorter): the 40 x 20 track 10 down; the knob 12 (14
// hovered, 17 x 14 pressed), 4 in from its end; its On / Off content at 52, its text 11 down
const toggle = (s, ui, T, A, st, g) => {
  const y = Math.max(0, Math.round((ui.h - 40) / 2)) + 10, on = !!s.checked
  const onA = g.at('onA', on ? 1 : 0), slide = g.at('slide', on ? 1 : 0)
  // off: its track's fill and ring (blended toward hover, pressed); on: the accent - the two crossed by onA
  const off = (st === 'off' ? '' : g.rr(0, y, 40, 20, 10, g.tri(T.alt2, T.alt3, T.alt4))) + g.ring(0, y, 40, 20, 10, st === 'off' ? T.strongOff : T.strong)   // (pressed too: unlike a check box's)
  const fill = g.accentFill()
  let o = (onA < 1 ? '<g opacity="' + (1 - onA).toFixed(3) + '">' + off + '</g>' : '') + (onA > 0 ? '<g opacity="' + onA.toFixed(3) + '">' + g.rr(0, y, 40, 20, 10, fill) + '</g>' : '')
  // the knob: 12, 14 under the pointer, 17 x 14 pressed; its outer edge 4 from the track's end (3 once it grows)
  const kw = g.at('kw', st === 'pressed' ? 17 : st === 'hover' ? 14 : 12), kh = g.at('kh', st === 'pressed' || st === 'hover' ? 14 : 12)
  const grow = Math.max(0, Math.min(1, (kh - 12) / 2)), left = 4 - grow, right = 36 + grow
  const kx = left + (right - kw - left) * slide, ky = y + (20 - kh) / 2
  const offInk = st === 'off' ? T.textOff : T.text2, onInk = st === 'off' ? T.onAccentOff : g.onAccent
  if (onA < 1) o += '<g opacity="' + (1 - onA).toFixed(3) + '">' + g.rr(kx, ky, kw, kh, 7, offInk) + '</g>'
  if (onA > 0) o += '<g opacity="' + onA.toFixed(3) + '">' + g.rr(kx, ky, kw, kh, 7, onInk) + '</g>'
  if (s.label) o += g.txt(52, y + 16, s.label, st === 'off' ? T.textOff : T.text, 14)
  return o + g.focus(3, y - 5, 74, 24, 4)   // (as WinUI draws it: 0..80 across, 8 above the track to 2 under its box)
}
const toggleKit = {
  about: 'WinUI 3 ToggleSwitch: laid out as WinUI lays it out (40 high, the 40 x 20 track 10 down), its knob growing under the pointer and stretching when pressed, the On/Off content at 52. Enter and Space toggle it. Sends "toggled" { checked }.',
  widget: {
    size: [154, 40], fit: true, role: 'switch', label: 's.name || s.label', focusable: true,
    state: { ...base, checked: false, label: 'Off', onLabel: 'On', offLabel: 'Off', name: '' },
    motions: {
      ...brushes,
      kw: { follow: `(st => st === 'pressed' ? 17 : st === 'hover' ? 14 : 12)(${STATE})`, duration: FASTER, easing: FAST_OUT_SLOW_IN },
      kh: { follow: `(st => st === 'pressed' || st === 'hover' ? 14 : 12)(${STATE})`, duration: FASTER, easing: FAST_OUT_SLOW_IN },
      // (RepositionThemeAnimation: the system's reposition - 367 ms on its 0.1, 0.9, 0.2, 1 curve)
      slide: { follow: 's.checked ? 1 : 0', duration: 367, easing: 'cubic-bezier(0.1, 0.9, 0.2, 1)' },
      onA: { follow: 's.checked ? 1 : 0', duration: FASTER, easing: 'linear' }
    },
    layers: [{ svgExpr: expr(toggle) }],
    interaction: '({ click(s) { if (s.disabled) return; const c = !s.checked; return { checked: c, label: c ? s.onLabel : s.offLabel, $cmd: "toggled", $args: { checked: c } } } })'
  }
}

// --- CheckBox and RadioButton: a 20 box (4 round) / circle, its content 8 to the right ------------------------------------
const check = (s, ui, T, A, st, g) => {
  const { inset } = g.K.check
  const box = g.K.size.box, r = g.K.radius.control, cy = ui.h / 2, y = cy - box / 2
  const labelX = inset + box + g.K.check.padding[0]
  const room = ui.w - labelX - inset
  const label = s.label && room >= g.tw('…', g.K.type.body) ? g.elide(s.label, g.K.type.body, room) : ''
  // A Shape's RadiusX/Y belongs to its centre path. Native drawing fills
  // that path, then strokes it; alpha overlaps are intentional (unlike a Border).
  const thickness = g.K.check.stroke, half = thickness / 2
  const face = (fill, stroke) => (fill ? g.rr(inset + half, y + half, box - thickness, box - thickness, r, fill) : '') + '<rect x="' + (inset + half) + '" y="' + (y + half) + '" width="' + (box - thickness) + '" height="' + (box - thickness) + '" rx="' + r + '" fill="none" ' + g.sk(stroke) + ' stroke-width="' + thickness + '"/>'
  let o
  if (s.checked === true || s.checked === null) {
    const accent = g.accentFill()
    o = face(accent, accent)
    const downInk = g.onAccent + (g.onAccent === "#000000" ? "80" : "b3")
    const ink = st === 'off' ? T.onAccentOff : g.tri(g.onAccent, g.onAccent, downInk)
    // WinUI's AnimatedAccept is MIT source geometry, rather than an
    // approximation of a proprietary font glyph. Preserve its transform stack.
    const glyph = g.K.check.glyph, t = glyph.transform, p = glyph.parentTransform, child = glyph.childTransform
    const points = s.checked === null ? glyph.mixed : st === 'pressed' ? glyph.pressed : glyph.normal
    const path = points.map((pt, i) => (i ? 'L' : 'M') + pt.join(' ')).join('')
    const k = box / glyph.viewport[0], margin = s.checked === null ? glyph.mixedMargin[0] : glyph.margin[1]
    o += '<g transform="translate(' + inset + ' ' + (y + margin) + ') scale(' + k + ')"><g transform="matrix(' + [p[0], p[1], p[4], p[5], p[12], p[13]].join(' ') + ')"><g transform="matrix(' + [child[0], child[1], child[4], child[5], child[12], child[13]].join(' ') + ')"><path d="' + path + '" transform="matrix(' + t.join(' ') + ')" fill="none" ' + g.sk(ink) + ' stroke-width="' + glyph.strokeWidth + '" stroke-linecap="' + glyph.lineCap + '" stroke-linejoin="' + glyph.lineJoin + '"/></g></g></g>' 
  } else {
    const b = g.blank()
    o = face(b.fill, b.edge)
  }
  // The native ContentPresenter is top-aligned using CheckBoxPadding, not
  // centred by the font's ink. The shared SVG host supports the same top edge.
  const labelTop = Math.round((ui.h - g.K.check.height) / 2) + g.K.check.padding[1]
  if (label) o += g.txt(labelX, labelTop, label, st === 'off' ? T.textOff : T.text, g.K.type.body).replace('<text ', '<text dominant-baseline="text-before-edge" ')
  // Keep the WinUI double ring inside the layer so clipping cannot cut it off.
  const margin = g.K.focus.margin, h = Math.min(ui.h, g.K.size.control) - 2 * margin
  const width = () => Math.min(ui.w, label ? labelX + Math.ceil(g.tw(label, g.K.type.body)) + inset : box + 2 * inset) - 2 * margin
  return o + g.focus(margin, cy - h / 2, width, h, r)
}
const checkKit = {
  about: 'WinUI 3 CheckBox: a 20 box, 4 round; checked: the accent with the check glyph, indeterminate (checked null): a dash. Its content 8 to its right. Enter and Space toggle it. Sends "checked" { checked }.',
  widget: {
    size: [160, 32], fit: true, role: 'checkbox', label: 's.label', focusable: true,
    state: { ...base, checked: false, label: 'Check box' },
    motions: brushes,
    layers: [{ svgExpr: expr(check) }],
    interaction: '({ click(s) { if (s.disabled) return; const c = s.checked !== true; return { checked: c, $cmd: "checked", $args: { checked: c } } } })'
  }
}
const radio = (s, ui, T, A, st, g) => {
  const y = g.mid(g.K.size.box), c = y + 10
  const dot = (d, f) => '<circle cx="10" cy="' + c + '" r="' + (d / 2) + '" ' + g.fl(f) + '/>'
  let o = ''
  if (s.checked) {   // (the glyph 12 across, 14 hovered, 10 pressed, 14 disabled - growing and shrinking over 250 ms)
    o += dot(20, g.accentFill())
    o += dot(g.at('gd', st === 'pressed' ? 10 : st === 'hover' || st === 'off' ? 14 : 12), g.onAccent)
  } else {
    const b = g.blank()
    if (b.fill) o += dot(20, b.fill)
    o += '<circle cx="10" cy="' + c + '" r="9.5" fill="none" ' + g.sk(b.edge) + '/>'
    if (st === 'pressed') o += dot(10, T.onAccent)
  }
  if (s.label) o += g.txt(28, y + 15, s.label, st === 'off' ? T.textOff : T.text, 14)
  return o + g.focus(-4, y - 6, () => g.controlW(s.label) + 8, 32, 4)   // (round the whole control, its label too: FocusVisualMargin -7,-3,-7,-3)
}
const radioKit = {
  about: 'WinUI 3 RadioButton: a 20 circle; checked: the accent with its glyph (12, 14 hovered, 10 pressed, eased over 250 ms). Enter and Space check it; Up/Left and Down/Right send "radio.step" { group, by } for the host to check the group\'s next. Sends "radio" { group, value }.',
  widget: {
    size: [160, 32], fit: true, role: 'radio', label: 's.label', focusable: true,
    state: { ...base, checked: false, label: 'Radio button', group: '', value: '' },
    motions: { ...brushes, gd: { follow: `(st => st === 'pressed' ? 10 : st === 'hover' || st === 'off' ? 14 : 12)(${STATE})`, duration: NORMAL, easing: FAST_OUT_SLOW_IN } },
    layers: [{ svgExpr: expr(radio) }],
    // (its own keys: so Enter and Space its click here, not the core's)
    interaction: '({ click(s) { if (!s.disabled) return { checked: true, $cmd: "radio", $args: { group: s.group, value: s.value || s.label } } }, key(s, k) { if (k.key === "Enter" || k.key === " ") return this.click(s); const by = { ArrowUp: -1, ArrowLeft: -1, ArrowDown: 1, ArrowRight: 1 }[k.key]; if (by && !s.disabled) return { $cmd: "radio.step", $args: { group: s.group, by } } } })'
  }
}

// --- Slider: a 4 high track, the accent up to the value; the thumb 18 (solid, an edge) with an accent dot ---------------
const slider = (s, ui, T, A, st, g) => {
  const W = ui.w, cy = Math.round(ui.h / 2), v = Math.max(0, Math.min(1, s.value)), tx = Math.round(v * (W - 18)), mx = tx + 9
  let o = g.rr(0, cy - 2, W, 4, 2, st === 'off' ? T.strongFillOff : T.strongFill)
  const fill = g.accentFill()
  o += g.rr(0, cy - 2, tx, 4, 2, fill)
  o += g.rr(tx - 2, cy - 11, 22, 22, 11, T.solid) + g.edge(tx - 2, cy - 11, 22, 22, 11, T.stroke, T.strokeBottom)
  const d = 12 * g.at('ds', st === 'off' ? 1.167 : 0.86)   // (SliderInnerThumb 12, scaled: 0.86, 1.167 under the pointer on the thumb, 0.71 pressed, 1.167 disabled)
  o += '<circle cx="' + mx + '" cy="' + cy + '" r="' + (d / 2) + '" ' + g.fl(fill) + '/>'
  // (ticks: TickPlacement Outside's marks under the thumb, 1 x 4, the strong fill - one per value it snaps to)
  for (let i = 0; s.ticks > 1 && i < s.ticks; i++) o += g.rr(9 + Math.round(i * (W - 18) / (s.ticks - 1)) - 0.5, cy + 13, 1, 4, 0, st === 'off' ? T.strongFillOff : T.strongFill)
  return o + g.focus(-4, cy - 13, W + 8, s.ticks > 1 ? 32 : 26, 1)   // (the whole control, 7 past its sides: FocusVisualMargin -7,0,-7,0; its ticks too)
}
// the value at the pointer (the thumb's centre 9 in from each end), on the ticks' grid when it has ticks; and a value
// put within 0..1 - one place for the drawing's host and its keys
const sliderAt = (s, px, w) => { const t = Math.max(0, Math.min(1, (px - 9) / (w - 18))); return s.ticks > 1 ? Math.round(t * (s.ticks - 1)) / (s.ticks - 1) : t }
// (as the kit's set_slider: slider.slide { id, value } while pressed and dragged, slider.slid { id, value } let go - and for
// a change that is whole at once, a key's or the wheel's; the keys as WinUI's Slider takes them: the arrows a step - a
// tick's with ticks -, Page Up / Down ten, Home and End its ends)
const sliderBehaviour = at => ({
  _send (s, v, cmd) { const value = Math.max(0, Math.min(1, v)); return { value, $cmd: cmd, $args: { id: s.id, value } } },
  press (s, ui) { if (!s.disabled && ui.px != null) return this._send(s, at(s, ui.px, ui.w), 'slider.slide') },
  drag (s0, dx, dy, ui) { if (!s0.disabled && ui.px != null) return this._send(s0, at(s0, ui.px, ui.w), 'slider.slide') },
  release (s) { if (!s.disabled) return { $cmd: 'slider.slid', $args: { id: s.id, value: s.value } } },
  wheel (s, n) { if (!s.disabled) return this._send(s, s.value + n * 0.05, 'slider.slid') },
  key (s, k) {
    if (s.disabled) return
    const by = { ArrowRight: 1, ArrowUp: 1, ArrowLeft: -1, ArrowDown: -1, PageUp: 10, PageDown: -10 }[k.key], unit = s.ticks > 1 ? 1 / (s.ticks - 1) : s.step || 0.01
    const v = k.key === 'Home' ? 0 : k.key === 'End' ? 1 : by ? s.value + by * unit : null
    if (v != null) return this._send(s, s.ticks > 1 ? Math.round(v / unit) * unit : v, 'slider.slid')
  }
})
const sliderKit = {
  about: 'WinUI 3 Slider: the 4 high track, filled with the accent to the value (0..1); the thumb a 22 face holding an accent dot - 12 scaled 0.86, 1.167 with the pointer on the thumb, 0.71 pressed (167 / 250 ms). ticks (more than 1): marks under it, its values snapped to them. Driven by the host as the kit\'s set_slider: pressed and dragged it sends "slider.slide" { id, value }, let go "slider.slid" { id, value }; the arrows step it (step, 0.01, or a tick), Page Up / Down ten steps, Home and End its ends, the wheel 0.05 - each "slider.slid" { id, value }.',
  widget: {
    size: [200, 32], fit: true, role: 'slider', label: "s.name || 'Slider'", aria: { valuenow: 's.value', valuemin: 's.min', valuemax: 's.max' }, focusable: true,
    state: { ...base, value: 0.5, min: 0, max: 1, step: 0.01, ticks: 0, id: '', name: '' },
    motions: {
      ...brushes,   // (the thumb's own states: its dot grows only with the pointer on the thumb - 18 across at v x (w - 18))
      ds: { follow: "(() => { if (s.disabled) return 1.167; if (s.force) return 0.86; const tx = Math.round(Math.max(0, Math.min(1, s.value)) * (ui.w - 18)); const on = ui.px != null && ui.px >= tx - 2 && ui.px <= tx + 20; return ui.down ? 0.71 : ui.hover && on ? 1.167 : 0.86 })()", duration: NORMAL, easing: FAST_OUT_SLOW_IN }
    },
    layers: [{ svgExpr: expr(slider) }],
    interaction: behaviour(sliderBehaviour, [sliderAt])
  }
}

// --- TextBox: 32 high, 4 round, its bottom edge strong; focused: solid, a 2 high accent line under it -------------------
const textbox = (s, ui, T, A, st, g) => {
  const W = ui.w, y = g.mid(g.K.size.control), f = (s.focused || ui.focus) && st !== 'off'   // (focused: shown so, or being edited)
  let o = g.fieldFace(0, y, W, f)
  if (!s.text) o += g.txt(11, y + 21, s.placeholder, st === 'off' ? T.textOff : T.text2, 14)   // (the placeholder: until something is typed - focused too; the text itself the input layer's)
  if (f && s.text) {   // (its delete button, while focused with text: 32 at its right - a 28 x 24 face under the pointer, the dismiss glyph, 12)
    if (ui.region === 'clear') o += g.rr(W - 32, y + 4, 28, 24, 4, ui.down ? T.subtle3 : T.subtle2)
    o += g.glyph('dismiss', W - 24, y + 10, 12, ui.region === 'clear' && ui.down ? T.text3 : T.text2)
  }
  return o
}
// its text: an input layer - typed into, a caret, the selection the accent (SystemAccentColor, solid) with white text, as a
// TextBox's; its colour the theme's text, opaque over the field (native text takes no alpha): #000000e4 / #ffffff, disabled #0000005c / #ffffff5d
const textInk = "s.disabled ? (s.dark === true || s.dark === 'Dark' ? '#797979' : '#a0a0a0') : (s.dark === true || s.dark === 'Dark' ? '#ffffff' : '#1b1b1b')"
const fieldText = (value, commit, right) => ({
  runs: [{ text: value }], frame: { l: 11, t: 'Math.round((ui.h - 32) / 2)', r: right, h: 32 }, size: 14, font: INPUT_FAMILY.join(', '), axes: { opsz: TYPE['input.opsz'] }, align: 'left', alignBy: 'advance', colorExpr: textInk,
  input: { text: true, live: true, value, commit, selection: '#0078d4', selectionAlpha: 1, selectionText: '#ffffff', selectionBox: 'line' }
})
// (an input layer's commit is applied by the core outside the behaviour - owned() below does not see it: so each commit
// leaves out, under controlled, the value its host owns)
const textboxKit = {
  about: 'WinUI 3 TextBox: 32 high, 4 round, padding 10,5,6,6; its bottom edge ControlStrongStroke; focused, the input fill and a 2 high accent underline. The placeholder in the secondary text colour until something is typed. Edited in place: a caret, the selection the accent with white text, the keyboard, the clipboard, its menu (input.menu); sends "text" { text } as it is typed.',
  widget: {
    size: [240, 32], fit: true, role: 'textbox', label: 's.name || s.placeholder', focusable: true,
    state: { ...base, text: '', placeholder: 'Placeholder text', name: '' },
    regions: { clear: { r: 0, t: 0, w: 32, b: 0 } },
    layers: [{ svgExpr: expr(textbox, { glyphs: ['dismiss'] }) }, fieldText('s.text', '(s.controlled ? { $cmd: "text", $args: { text: v } } : { text: v, $cmd: "text", $args: { text: v } })', 's.text && ui.focus ? 34 : 6')],
    interaction: '({ click(s, ui) { if (ui.region === "clear" && ui.focus && s.text && !s.disabled) return { text: "", $cmd: "text", $args: { text: "" } } } })'
  }
}

// --- the host's text field: a TextBox drawn from the host's text, caret and selection (the kit's set_field contract) ----
// (its text 11 in; while focused scrolled to keep the caret in sight, else elided; at its right the query button - search
// - and, focused with text, the delete button, each 32: one layout for the drawing and the press)
const fieldRun = (s, W, tw) => {
  const chars = Array.from(String(s.text == null ? '' : s.text)).map(c => s.secure ? '\u2022' : c)   // (a secret as PasswordBox shows it: a dot a character)
  const at = n => tw(chars.slice(0, n).join(''), 14)
  const search = s.search ? 32 : 0, clear = s.focused && !s.disabled && chars.length ? 32 : 0
  const room = W - 11 - Math.max(6, search + clear + 2)
  const caret = Math.max(0, Math.min(chars.length, s.caret | 0)), anchor = Math.max(0, Math.min(chars.length, s.anchor | 0))
  let from = 0, to = chars.length
  if (s.focused) {
    while (from < caret && at(caret) - at(from) > room - 2) from++
    while (to > caret && at(to) - at(from) > room) to--
  }
  return { chars, at, caret, anchor, from, to, room, x0: 11 - at(from), clearX: clear ? W - search - 32 : -1, searchX: search ? W - 32 : -1 }
}
// (its text: the placeholder while empty, else elided unfocused; focused, the selection - the accent, its ink on it, as a
// TextBox's - or the caret, 1 wide, the text's colour)
const fieldInk = (s, T, A, st, g, L, y, f) => {
  const ink = st === 'off' ? T.textOff : T.text, base = y + 21
  if (!L.chars.length) return g.txt(11, base, g.elide(s.placeholder, 14, L.room), st === 'off' ? T.textOff : T.text2, 14)
  if (!f) return g.txt(11, base, g.elide(L.chars.join(''), 14, L.room), ink, 14)
  const X = n => L.x0 + L.at(n), lo = Math.max(L.from, Math.min(L.caret, L.anchor)), hi = Math.min(L.to, Math.max(L.caret, L.anchor))
  const part = (a, b, c) => b > a ? g.txt(X(a), base, L.chars.slice(a, b).join(''), c, 14) : ''
  const o = (hi > lo ? g.rr(X(lo), y + 6, X(hi) - X(lo), 20, 0, A) : '') + part(L.from, Math.min(lo, hi), ink) + part(lo, hi, g.onAccent) + part(Math.max(lo, hi), L.to, ink)
  return o + (L.caret === L.anchor ? g.rr(Math.round(X(L.caret)), y + 6, 1, 20, 0, T.text) : '')
}
// (its delete and query buttons: a 28 x 24 face under the pointer, the glyph centred by its ink)
const fieldButtons = (T, st, g, ui, L, y) => {
  let o = ''
  for (const [bx, name, size] of [[L.clearX, 'dismiss', 12], [L.searchX, 'search', 14]]) {
    if (bx < 0) continue
    const over = st !== 'off' && ui.hover && ui.px >= bx && ui.px < bx + 32
    if (over) o += g.rr(bx, y + 4, 28, 24, 4, ui.down ? T.subtle3 : T.subtle2)
    o += g.glyphAt(name, bx + 14, y + 16, size, st === 'off' ? T.textOff : over && ui.down ? T.text3 : T.text2)
  }
  return o
}
const field = (s, ui, T, A, st, g) => {
  const y = g.mid(g.K.size.control), f = !!s.focused && st !== 'off', L = g.fieldRun(s, ui.w, g.tw)
  return g.fieldFace(0, y, ui.w, f) + g.fieldInk(s, T, A, st, g, L, y, f) + g.fieldButtons(T, st, g, ui, L, y)
}
const fieldKit = {
  about: 'WinUI 3 TextBox drawn from the host\'s text, as the kit\'s set_field: text, caret and anchor (code points: the selection between them, the accent with its ink, else the caret), focused (the input fill and the accent underline; scrolled to keep the caret in sight - else elided), placeholder, secure (a dot a character, PasswordBox\'s), search (the query button at its right, AutoSuggestBox\'s); focused with text, the delete button. Its keys are the host\'s. Sends "field" { id, x } pressed and "field.drag" { id, x } dragged (x from the text\'s start, for the caret), "field.clear" { id } (the delete button), "field.search" { id } (the query button).',
  widget: {
    size: [240, 32], fit: true, role: 'textbox', label: "s.name || s.placeholder || 'Text field'",
    state: { ...base, id: '', text: '', caret: 0, anchor: 0, placeholder: 'Placeholder text', secure: false, search: false, name: '' },
    layers: [{ svgExpr: expr(field, { glyphs: ['dismiss', 'search'], fns: [fieldRun, fieldInk, fieldButtons] }) }],
    interaction: behaviour((run, tw) => ({
      press (s, ui) {
        if (s.disabled || ui.px == null) return
        const L = run(s, ui.w, tw), on = x => x >= 0 && ui.px >= x && ui.px < x + 32
        if (on(L.searchX)) return { $cmd: 'field.search', $args: { id: s.id } }
        if (on(L.clearX)) return { $cmd: 'field.clear', $args: { id: s.id } }
        return { $cmd: 'field', $args: { id: s.id, x: ui.px - L.x0 } }
      },
      drag (s0, dx, dy, ui, s) { const c = s || s0; if (!c.disabled && ui.px != null) return { $cmd: 'field.drag', $args: { id: c.id, x: ui.px - run(c, ui.w, tw).x0 } } }
    }), [fieldRun], { text: true })
  }
}

// --- NumberBox, its spin buttons inline: a text box's face, the value, two 32 x 24 buttons 4 apart at its right ---------
const number = (s, ui, T, A, st, g) => {
  const W = ui.w, y = g.mid(g.K.size.control), f = (s.focused || ui.focus) && st !== 'off'
  let o = g.fieldFace(0, y, W, f)
  for (const [k, name, x] of [['up', 'chevronUp', W - 72], ['down', 'chevronDown', W - 36]]) {   // (up then down, each a subtle face under the pointer)
    const over = st !== 'off' && ui.region === k
    if (over) o += g.rr(x, y + 4, 32, 24, 4, ui.down ? T.subtle3 : T.subtle2)
    o += g.glyph(name, x + 9, y + 9, 14, st === 'off' ? T.textOff : over && ui.down ? T.text3 : T.text2)   // (E70E / E70D at 14, centred in the button)
  }
  return o
}
// (a value put on the step's grid as WinUI's NumberBox validates it - rounded to 10 places, so 0.1 + 0.2 is 0.3 - then
// within min..max)
const numberClamp = (s, v) => Math.max(s.min, Math.min(s.max, +(Math.round(v / s.step) * s.step).toFixed(10)))
const numberKit = {
  about: 'WinUI 3 NumberBox, its spin buttons inline: a text box\'s face (32 high, its bottom edge strong, the accent line focused), the value edited in place, two 32 x 24 spin buttons with the chevron glyphs at its right. Up / Down and the buttons step it (step), Page Up / Down ten steps (largeStep), the wheel too, within min..max; each change sends "number" { value }.',
  widget: {
    size: [160, 32], fit: true, role: 'spinbutton', label: "s.name || 'Number box'", aria: { valuenow: 's.value', valuemin: 's.min', valuemax: 's.max' }, focusable: true,
    state: { ...base, value: 0, min: -1e9, max: 1e9, step: 1, largeStep: 10, name: '' },
    regions: { up: { r: 40, t: 4, w: 32, b: 4 }, down: { r: 4, t: 4, w: 32, b: 4 } },
    layers: [{ svgExpr: expr(number, { glyphs: ['chevronUp', 'chevronDown'] }) }, fieldText('String(s.value)', `(n => { if (isNaN(n)) return {}; const value = (${numberClamp})(s, n); return s.controlled ? { $cmd: "number", $args: { value } } : { value, $cmd: "number", $args: { value } } })(parseFloat(v))`, 80)],
    interaction: behaviour(clamp => ({
      _set (s, v) { const value = clamp(s, v); return { value, $cmd: 'number', $args: { value } } },
      click (s, ui) { if (!s.disabled && (ui.region === 'up' || ui.region === 'down')) return this._set(s, s.value + (ui.region === 'up' ? s.step : -s.step)) },
      wheel (s, n) { if (!s.disabled) return this._set(s, s.value + n * s.step) },
      key (s, k) { const by = { ArrowUp: s.step, ArrowDown: -s.step, PageUp: s.largeStep, PageDown: -s.largeStep }[k.key]; if (by && !s.disabled) return this._set(s, s.value + by) }
    }), [numberClamp])
  }
}

// --- ComboBox: a button's face, the selected item, the chevron (12, 14 from the right) -----------------------------------
const combo = (s, ui, T, A, st, g) => {
  const W = ui.w, y = g.mid(g.K.size.control)
  const f = s.focused && st !== 'off'   // (its own focus, not the focus rect: HighlightBackground, a 2 ring 7 round; the accent pill)
  let o = f ? g.rr(-4, y - 4, W + 8, 40, 7, T.fill) + g.band(-2, y - 2, W + 4, 36, 5, 2, T.focusOuter) : ''   // (4 out all round it: its box clips the sides)
  o += g.controlFace(0, y, W, g.K.size.control)
  if (f) o += g.rr(1, y + 8, 3, 16, 1.5, A)
  const empty = !s.text
  o += g.txt(12, y + 21, g.elide(empty ? s.placeholder : s.text, 14, W - 62), st === 'off' ? T.textOff : st === 'pressed' ? T.text2 : empty ? T.text2 : T.text, 14)   // (from 12, cut 12 short of the chevron's 38)
  return o + g.glyph('chevronDown', W - 26, y + 10 + (st === 'pressed' ? 2 : 0), 12, st === 'off' ? T.textOff : T.text2)
}
const comboKit = {
  about: 'WinUI 3 ComboBox (closed): a button\'s face, the selected item (or the placeholder) - elided, an ellipsis where it would run under it - and the drop-down chevron, which dips 2 while pressed. A click, Enter, Space, Alt+Down or F4 sends "combo.open"; the list is a winui_combo_list.',
  widget: {
    size: [200, 32], fit: true, role: 'combobox', label: 's.name || s.text || s.placeholder', focusable: true,
    state: { ...base, text: '', placeholder: 'Pick an item', name: '' },
    motions: brushes,
    layers: [{ svgExpr: expr(combo, { glyphs: ['chevronDown'] }) }],
    interaction: '({ click(s) { if (!s.disabled) return { $cmd: "combo.open" } }, key(s, k) { if (!s.disabled && (k.key === "F4" || (k.alt && k.key === "ArrowDown") || k.key === "Enter" || k.key === " ")) return { $cmd: "combo.open" } } })'
  }
}

// --- the ComboBox's open list: a flyout panel (as wide as the box less 32, 16 in), items 37 apart, each a 33 high face 5 in
const comboRows = (s, W) => {
  const items = s.items || [], x0 = 16, y0 = 8, w = W - 32
  return { x0, y0, w, h: 10 + items.length * 37, rows: items.map((it, i) => ({ it, i, y: y0 + 5 + i * 37 })) }
}
const comboList = (s, ui, T, A, st, g) => {
  const L = g.comboRows(s, ui.w)
  let o = g.flyoutShadow() + g.flyoutPanel(L.x0, L.y0, L.w, L.h)
  for (const { it, i, y } of L.rows) {
    const sel = i === s.selected, off = st === 'off' || it.disabled
    const over = !off && (s.current === i || (ui.hover && ui.py >= y && ui.py < y + 37 && ui.px >= L.x0 && ui.px < L.x0 + L.w))
    const down = over && ui.down && s.current !== i
    // (ComboBoxItem: selected, SubtleFillColorTertiary at rest, Secondary under the pointer; else Secondary / Tertiary pressed)
    const fill = sel ? (over ? T.subtle2 : T.subtle3) : down ? T.subtle3 : over ? T.subtle2 : null
    if (fill) o += g.rr(L.x0 + 6, y + 2, L.w - 12, 33, g.K.radius.listItem, fill)
    if (sel) o += g.rr(L.x0 + 7, y + 11, 3, 16, 1.5, off ? T.accentOff : A)
    o += g.txt(L.x0 + 18, y + 23, it.label, off ? T.textOff : T.text, 14)
  }
  return o
}
const comboListKit = {
  about: 'WinUI 3 ComboBox\'s open list (its PopupBorder): the flyout fill, 8 round, a 1 edge and the shadow; items 37 apart, their 33 high face 3 round 5 in; the selected item\'s face and accent pill. Up / Down / Home / End move current, Enter and Space pick it, Escape closes. Sends "combo.pick" { id, index } or "combo.close".',
  widget: {
    size: [232, 130], fit: true, role: 'listbox', label: "s.name || (s.items && s.items[s.selected] ? s.items[s.selected].label : 'Options')", focusable: true, ariaItems: 's.items', ariaActive: 's.current',
    state: { ...base, items: [{ id: 'light', label: 'Light' }, { id: 'dark', label: 'Dark' }, { id: 'custom', label: 'Custom' }], selected: 0, current: -1, name: '' },
    layers: [{ svgExpr: expr(comboList, { fns: [comboRows] }) }],
    interaction: behaviour((rows, step) => ({
      _pick (s, i) { const it = (s.items || [])[i]; if (it && !it.disabled) return { selected: i, current: -1, $cmd: 'combo.pick', $args: { id: it.id || it.label, index: i } } },
      click (s, ui) { if (s.disabled) return; const L = rows(s, ui.w); if (ui.px < L.x0 || ui.px >= L.x0 + L.w) return; const r = L.rows.find(r => ui.py >= r.y && ui.py < r.y + 37); if (r) return this._pick(s, r.i) },
      key (s, k) {
        if (s.disabled) return
        const items = s.items || [], at = s.current >= 0 ? s.current : s.selected
        if (k.key === 'ArrowDown') return { current: step(items, at, 1) }
        if (k.key === 'ArrowUp') return { current: step(items, at < 0 ? items.length : at, -1) }
        if (k.key === 'Home') return { current: step(items, -1, 1) }
        if (k.key === 'End') return { current: step(items, items.length, -1) }
        if (k.key === 'Enter' || k.key === ' ') return this._pick(s, at)
        if (k.key === 'Escape' || (k.alt && k.key === 'ArrowUp')) return { current: -1, $cmd: 'combo.close', $dismiss: true }
      }
    }), [comboRows, step])
  }
}

// --- MenuFlyout: the acrylic fallback, 8 round, a 1 edge and its shadow; items 32 high (4 inset, 4 round), separators;
// a submenu (an item's items) opened beside it --------------------------------------------------------------------------
// (as a mouse-opened MenuFlyout lays out, its measures K.menu - which a host reads to place and hit-test it, Kit.h's
// winuiMenuLayout: its items' narrow padding 11,4,11,5 - a 1 edge and 2 of padding at its top and bottom; an item 32 high,
// 33 with its accelerator; a separator 3, its line 1 down; a header 28. With a check anywhere a check column, with an
// icon or a swatch anywhere an icon column - 28 each, the labels after them (16; 44 with checks). The main panel at 16, 8,
// width wide (0: the box less 32); s.open: the item whose submenu shows, its panel 4 over the main one's edge, its first
// item level with its parent)
const menuRows = (s, W, M) => {
  const hOf = it => it.separator ? M.separator : it.header != null ? M.header : it.key ? M.rowKey : M.row
  const panel = (items, x, y, w, level) => {
    let yy = y + M.pad
    const rows = items.map((it, i) => { const r = { it, i, y: yy, h: hOf(it) }; yy += r.h; return r })
    const ix = M.lead + (items.some(it => it.checked != null) ? M.column : 0)
    return { x, y, w, h: yy - y + M.pad, rows, ix, lx: ix + (items.some(it => it.icon || it.swatch) ? M.column : 0), level }
  }
  const mw = s.width > 0 ? s.width : W - 2 * M.inset[0], main = panel(s.items || [], M.inset[0], M.inset[1], mw, 0)
  const parent = main.rows.find(r => r.i === s.open && Array.isArray(r.it.items))
  return parent ? [main, panel(parent.it.items, M.inset[0] + mw - M.subOverlap, parent.y - M.pad, s.subWidth > 0 ? s.subWidth : mw, 1)] : [main]
}
// an item's content: its check, its icon (a glyph's name or 24-unit path data, 16) or swatch (a colour's dot, 12), its
// label, its accelerator or its submenu's chevron
const menuItem = (p, it, y, T, g, state) => {
  const ink = state === 'off' ? T.textOff : T.text, ink2 = state === 'off' ? T.textOff : T.text2
  let o = it.checked ? g.glyph('check', p.x + 16, y + 10, 12, ink2) : ''
  if (it.icon) o += g.icon(it.icon, p.x + p.ix, y + 8, 16, ink)
  else if (it.swatch) o += '<circle cx="' + (p.x + p.ix + 8) + '" cy="' + (y + 16) + '" r="6" ' + g.fl(it.swatch) + '/><circle cx="' + (p.x + p.ix + 8) + '" cy="' + (y + 16) + '" r="5.5" fill="none" ' + g.sk(T.stroke) + '/>'
  o += g.txt(p.x + p.lx, y + 22, it.label, ink, 14)
  if (it.key) o += g.txt(p.x + p.w - 16, y + 23, it.key, ink2, 12, 'end')
  if (Array.isArray(it.items)) o += g.glyph('chevronRight', p.x + p.w - 28, y + 10, 12, ink2)   // (SubItemChevron E974, 12)
  return o
}
const menu = (s, ui, T, A, st, g) => {
  const panels = g.menuRows(s, ui.w, g.K.menu)
  let o = s.systemSurface ? '' : g.flyoutShadow()
  const inside = p => ui.hover && ui.py != null && ui.px >= p.x && ui.px < p.x + p.w && ui.py >= p.y && ui.py < p.y + p.h
  const top = panels.length > 1 && inside(panels[1]) ? 1 : 0   // (the pointer's panel: the submenu over the main one)
  for (const p of panels) {
    if (!s.systemSurface) o += g.flyoutPanel(p.x, p.y, p.w, p.h)
    else if (!s.backdrop) o += g.rr(p.x, p.y, p.w, p.h, 0, T.flyout)
    const hot = p.level ? s.subHot : s.hot
    for (const { it, i, y, h: ih } of p.rows) {
      if (it.separator) {
        const inset = s.systemSurface ? g.K.menu.lead : 1
        o += g.rr(p.x + inset, y + 1, p.w - 2 * inset, 1, 0, T.divider)
        continue
      }
      if (it.header != null) { o += g.txt(p.x + g.K.menu.lead, y + 18, it.header, T.text2, 12, null, 600); continue }   // (a group's caption, semibold, secondary: not an item)
      const pointed = top === p.level && inside(p) && ui.py >= y && ui.py < y + ih
      const over = hot === i || pointed || (!p.level && s.open === i)   // (a submenu's parent stays lit while it is open)
      // MenuFlyoutItem's VSM maps PointerOver/Pressed to subtle secondary/
      // tertiary; a host-supplied visual state follows the same route as input.
      const itemState = st === 'off' || it.disabled ? 'off' : over ? (s.force || (ui.down && pointed ? 'pressed' : 'hover')) : 'rest'
      if (itemState === 'hover' || itemState === 'pressed') o += g.rr(p.x + 5, y + 2, p.w - 10, ih - 4, 4, itemState === 'pressed' ? T.subtle3 : T.subtle2)
      o += g.menuItem(p, it, y, T, g, itemState)
      if (s.systemSurface && s.keyboard && hot === i && !it.disabled) o += g.ring(p.x + 5, y + 2, p.w - 10, ih - 4, 4, T.focusOuter)
    }
  }
  return o
}
const MENU_GLYPHS = ['check', 'chevronRight', 'add', 'back', 'close', 'info', 'menu', 'more', 'search', 'settings']   // (an item's icon by name: these)
const menuKit = {
  about: 'WinUI 3 MenuFlyout, as the mouse opens it: the acrylic fallback colour, 8 round, a 1 edge and its shadow (16 around it); items 32 high (33 with an accelerator - key, at its right in the caption size), their face 4 round 4 in; a check column (the check glyph) when any item has checked; an icon column when any has an icon (a glyph\'s name or 24-unit path data) or a swatch (a hex: its dot); separators 3 high; headers ({ header }: a caption, 28 high, not an item); an item with items is a submenu (its chevron), open beside it when open is its index. Its geometry is the bundle\'s tokens.measures.menu, which a host reads to place and hit-test it (Kit.h: winuiMenuLayout, winuiMenuItemAt). Keys: Up / Down / Home / End move hot (subHot in an open submenu), Right or Enter opens a submenu, Left or Escape closes it, Enter and Space pick, Escape closes the menu. Sends "menu.pick" { id, index } (a submenu\'s item: parent, its parent\'s index, too), "menu.close".',
  widget: {
    size: [280, 200], fit: true, role: 'menu', label: "s.name || 'Menu'", focusable: true, ariaItems: 's.items', ariaActive: 's.hot',
    state: { ...base, hot: -1, open: -1, subHot: -1, width: 0, subWidth: 0, name: '', items: [{ id: 'cut', label: 'Cut', key: 'Ctrl+X' }, { id: 'copy', label: 'Copy', key: 'Ctrl+C' }, { separator: true }, { id: 'wrap', label: 'Word wrap', checked: true }] },
    layers: [{ svgExpr: expr(menu, { glyphs: MENU_GLYPHS, fns: [menuRows, menuItem] }) }],
    interaction: behaviour((rows, step, K) => ({
      // (an item taken: its submenu opened, or it picked)
      _take (s, it, i, level) {
        if (!it || it.separator || it.header != null || it.disabled) return
        if (!level && Array.isArray(it.items)) return { hot: i, open: i, subHot: step(it.items, -1, 1) }
        return { hot: -1, open: -1, subHot: -1, $cmd: 'menu.pick', $args: level ? { id: it.id || it.label, index: i, parent: s.open } : { id: it.id || it.label, index: i } }
      },
      click (s, ui) {
        const panels = rows(s, ui.w, K.menu)
        for (const p of panels.slice().reverse()) {
          if (ui.px < p.x || ui.px >= p.x + p.w) continue
          const r = p.rows.find(r => ui.py >= r.y && ui.py < r.y + r.h)
          if (r) return this._take(s, r.it, r.i, p.level)
        }
      },
      key (s, k) {
        const items = s.items || [], sub = s.open >= 0 && items[s.open] && Array.isArray(items[s.open].items) ? items[s.open].items : null
        const list = sub || items, at = sub ? s.subHot : s.hot, hot = sub ? 'subHot' : 'hot'
        if (k.key === 'ArrowDown') return { [hot]: step(list, at, 1) }
        if (k.key === 'ArrowUp') return { [hot]: step(list, at < 0 ? list.length : at, -1) }
        if (k.key === 'Home') return { [hot]: step(list, -1, 1) }
        if (k.key === 'End') return { [hot]: step(list, list.length, -1) }
        if (k.key === 'ArrowRight' && !sub && items[at] && Array.isArray(items[at].items)) return this._take(s, items[at], at, 0)
        if (sub && (k.key === 'ArrowLeft' || k.key === 'Escape')) return { open: -1, subHot: -1 }
        if (k.key === 'Enter' || k.key === ' ') return this._take(s, list[at], at, sub ? 1 : 0)
        if (k.key === 'Escape') return { hot: -1, $cmd: 'menu.close', $dismiss: true }
      }
    }), [menuRows, step], { measures: true })
  }
}

// --- NavigationView item (a tab / page): 36 high, 4 round; selected: the subtle fill and the accent pill (3 x 16) -------
const nav = (s, ui, T, A, st, g) => {
  const W = ui.w, y = g.mid(g.K.size.item), sel = !!s.selected
  const fill = st === 'off' ? null : st === 'pressed' ? T.subtle3 : st === 'hover' || sel ? T.subtle2 : null   // (selected: Secondary under the pointer too - a navigation item's own)
  let o = fill ? g.rr(4, y, W - 8, g.K.size.item, g.K.radius.control, fill) : ''   // (4 in from its sides, as WinUI insets it)
  if (sel) o += g.rr(4, y + 10 + (st === 'pressed' ? 3 : 0), 3, st === 'pressed' ? 10 : 16, 1.5, st === 'off' ? T.accentOff : A)
  const ink = st === 'off' ? T.textOff : st === 'pressed' && !sel ? T.text2 : T.text
  let tx = 16
  if (s.icon) { o += g.icon(s.icon, 16, y + 10, 16, ink); tx = 48 }
  o += g.txt(tx, y + 24, s.label, ink, 14)
  return o + g.focus(4, y, W - 8, 36, 4)
}
const navKit = {
  about: 'WinUI 3 NavigationViewItem, the left pane\'s pages (and a tab strip\'s tabs): 36 high, 4 round, the subtle fill under the pointer; selected, that fill and the accent pill (3 x 16) at its left. An icon (a glyph\'s name, or 24-unit path data drawn 16) and the label. Enter and Space select it. Sends "nav" { id }.',
  widget: {
    size: [240, 40], fit: true, role: 'tab', label: 's.label', focusable: true, aria: { selected: "s.selected ? 'true' : 'false'" },
    state: { ...base, selected: false, label: 'Home', icon: '', id: '' },
    layers: [{ svgExpr: expr(nav, { glyphs: ['search', 'settings', 'back', 'menu', 'more', 'add'] }) }],
    interaction: '({ click(s) { if (!s.disabled) return { selected: true, $cmd: "nav", $args: { id: s.id || s.label } } } })'
  }
}

// --- SelectorBar: items side by side, each 12 + its label + 12 wide and 40 high; the selected one's 16 x 3 accent pill -----
const selectorItems = (s, tw, available) => {
  const items = s.items || []
  const widths = items.map(it => Math.round(tw(it.label, 14) + 24))
  const total = widths.reduce((a, b) => a + b, 0)
  const scale = total > available ? available / total : 1
  let edge = 0
  return items.map((it, i) => {
    const x = Math.round(edge * scale)
    edge += widths[i]
    return { it, i, x, w: Math.max(0, Math.min(available, Math.round(edge * scale)) - x) }
  })
}
const selector = (s, ui, T, A, st, g) => {
  const y = g.mid(g.K.size.selector)
  let o = ''
  const items = g.selectorItems(s, g.tw, ui.w)
  for (const { it, i, x, w } of items) {
    if (w <= 0) continue
    const sel = i === s.selected, over = st !== 'off' && (s.hot === i || (ui.hover && ui.px >= x && ui.px < x + w))
    const k = !over ? 'rest' : s.force ? s.force : ui.down ? 'pressed' : 'hover'
    if (k !== 'rest') o += g.rr(x, y + 4, w, 32, 4, k === 'pressed' ? T.subtle3 : T.subtle2)   // (SelectorBarItem's face: the subtle fill, 4 round)
    const textWidth = g.tw(it.label, g.K.type.body)
    const pad = Math.min(g.K.pad.selector, Math.max(4, (w - textWidth) / 2))
    const room = w - 2 * pad, label = textWidth <= room ? it.label : room >= g.tw('…', g.K.type.body) ? g.elide(it.label, g.K.type.body, room) : ''
    const ink = st === 'off' || it.disabled ? T.textOff : k === 'pressed' && !sel ? T.text2 : T.text
    if (label) o += g.txt(x + pad, y + 25, label, ink, g.K.type.body)
    const pill = Math.min(w, g.K.size.selectorPill[0])
    if (sel) o += g.rr(x + Math.round((w - pill) / 2), y + 36, pill, g.K.size.selectorPill[1], g.K.radius.pill, st === 'off' ? T.accentOff : A)
  }
  const cur = items[s.selected], margin = g.K.focus.margin
  if (!cur || cur.w <= 2 * margin) return o
  const left = Math.max(margin, cur.x), right = Math.min(ui.w - margin, cur.x + cur.w)
  return o + g.focus(left, y + 4, right - left, 32, g.K.radius.control)
}
const selectorKit = {
  about: 'WinUI 3 SelectorBar (a segmented choice, a view switcher): items side by side, 12 + label + 12 wide, 40 high; the subtle fill under the pointer; the selected one\'s accent pill (16 x 3) under its label. Left / Right (and Home / End) select as they move, as WinUI\'s does. Sends "selector" { id, index }.',
  widget: {
    size: [320, 40], fit: true, role: 'tablist', label: "s.name || (s.items && s.items[s.selected] ? s.items[s.selected].label : 'Selector')", focusable: true, ariaItems: 's.items', ariaActive: 's.selected',
    state: { ...base, items: [{ id: 'recent', label: 'Recent' }, { id: 'shared', label: 'Shared' }, { id: 'favourites', label: 'Favourites' }], selected: 0, hot: -1, name: '' },
    layers: [{ svgExpr: expr(selector, { fns: [selectorItems] }) }],
    interaction: behaviour((items, step, tw) => ({
      _pick (s, i) { const it = (s.items || [])[i]; if (it && !it.disabled && !s.disabled && i !== s.selected) return { selected: i, $cmd: 'selector', $args: { id: it.id || it.label, index: i } } },   // (the selected one again: nothing, as WinUI raises no SelectionChanged)
      click (s, ui) { const y = Math.round((ui.h - 40) / 2); if (ui.py < y || ui.py >= y + 40) return; const r = items(s, tw, ui.w).find(r => ui.px >= r.x && ui.px < r.x + r.w); if (r) return this._pick(s, r.i) },
      key (s, k) {
        const l = s.items || [], by = { ArrowRight: 1, ArrowLeft: -1 }[k.key]
        if (by) return this._pick(s, step(l, s.selected, by))
        if (k.key === 'Home') return this._pick(s, step(l, -1, 1))
        if (k.key === 'End') return this._pick(s, step(l, l.length, -1))
      }
    }), [selectorItems, step], { text: true })
  }
}

// --- ListViewItem: 40 high, inset 4,2, 4 round; selected: the subtle fill and the accent pill ---------------------------
// (a row of a details view - Files' list - when the host gives columns [{ key, x, w, align }], its header's too: each cell's
// text its value - cells[key], else the state's own key - 12 in from its column's edge (end-aligned: from its right),
// elided to it, the first column in the body type and the rest in the caption type, secondary; the first indented depth
// levels (16 each) after the disclosure chevron's 20 when expandable (right, down when open) and an icon's 24 (16 across))
const listDisclosure = (s, P) => { const c = (s.columns || [])[0]; return c && s.expandable ? c.x + P.pad - 4 + (s.depth || 0) * P.indent : -1 }
const listCells = (s, T, g, cy) => {
  const P = g.K.list, dx = g.listDisclosure(s, P)
  let o = ''
  s.columns.forEach((c, ci) => {
    const v = s.cells && s.cells[c.key] != null ? s.cells[c.key] : s[c.key] != null ? s[c.key] : ''
    let x = c.x + P.pad
    if (!ci) {
      x += (s.depth || 0) * P.indent
      if (dx >= 0) { o += g.glyphAt(s.open ? 'chevronDown' : 'chevronRight', dx + 10, cy, 12, T.text2); x += 20 }
      if (s.icon) { o += g.icon(s.icon, x, cy - 8, 16, T.text); x += 24 }
    }
    const end = c.align === 'end' || c.align === 'right', size = ci ? 12 : 14
    o += g.txt(end ? c.x + c.w - P.pad : x, cy + (ci ? 4 : 5), g.elide(v, size, c.x + c.w - P.pad - x), ci ? T.text2 : T.text, size, end ? 'end' : null)
  })
  return o
}
const list = (s, ui, T, A, st, g) => {
  const W = ui.w, fh = Math.min(g.K.size.item, ui.h - 4), y = Math.round((ui.h - fh) / 2), sel = !!s.selected   // (its face 36, less in a shorter row: 2 above and under it)
  const fill = g.subtleFill(sel)
  let o = fill ? g.rr(4, y, W - 8, fh, g.K.radius.control, fill) : ''
  if (sel) o += g.rr(4, y + Math.round((fh - 16) / 2), 3, 16, 1.5, st === 'off' ? T.accentOff : A)
  if (s.columns && s.columns.length) o += g.listCells(s, T, g, y + fh / 2)
  else {
    o += g.txt(16, y + 24, s.label, T.text, 14)   // (disabled: drawn as it is - a disabled ListView's items are)
    if (s.detail) o += g.txt(W - 12, y + 24, s.detail, T.text2, 12, 'end')   // (its right padding 12)
  }
  return o + g.focus(4, y + 2, W - 8, fh - 4, 4)   // (its cell's box, 1 in)
}
const LIST_GLYPHS = ['chevronRight', 'chevronDown', 'add', 'back', 'info', 'menu', 'more', 'search', 'settings']   // (an icon by name: these)
const listKit = {
  about: 'WinUI 3 ListViewItem: 40 high, its face (36, less in a shorter box) 4 in from the sides and 2 from top and bottom, 4 round; the subtle fill under the pointer; selected, the fill and the accent pill. A label, and a detail at the right (caption, secondary) - or, as a details view\'s row (Files\' list), columns [{ key, x, w, align }] (a winui_list_header\'s): each cell its value (cells[key], else the state\'s key) elided to its column, the first after depth levels of indent, the disclosure chevron (expandable, open) and the icon (a glyph\'s name or 24-unit path data). Enter and Space select it; Right / Left open and close an expandable one. Sends "list.pick" { id }, "list.expand" { id, open } (its chevron, the arrows).',
  widget: {
    size: [280, 40], fit: true, role: 'option', label: "s.label || s.name || 'Item'", focusable: true,
    aria: { selected: "s.selected ? 'true' : 'false'", expanded: "s.expandable ? (s.open ? 'true' : 'false') : ''" },
    state: { ...base, selected: false, label: 'List item', detail: '', id: '', name: '', columns: [], cells: {}, icon: '', depth: 0, expandable: false, open: false },
    layers: [{ svgExpr: expr(list, { glyphs: LIST_GLYPHS, fns: [listDisclosure, listCells] }) }],
    interaction: behaviour((disclosure, K) => ({
      _expand (s, open) { if (s.expandable && !s.disabled && open !== !!s.open) return { open, $cmd: 'list.expand', $args: { id: s.id || s.label, open } } },
      click (s, ui) {
        if (s.disabled) return
        const dx = disclosure(s, K.list)
        if (dx >= 0 && ui.px >= dx && ui.px < dx + 20) return this._expand(s, !s.open)
        return { selected: true, $cmd: 'list.pick', $args: { id: s.id || s.label } }
      },
      key (s, k) {
        if (k.key === 'Enter' || k.key === ' ') return s.disabled ? undefined : { selected: true, $cmd: 'list.pick', $args: { id: s.id || s.label } }
        if (k.key === 'ArrowRight' || k.key === 'ArrowLeft') return this._expand(s, k.key === 'ArrowRight')
      }
    }), [listDisclosure], { measures: true })
  }
}

// --- a details view's column header (File Explorer's, the Community Toolkit DataGrid's): each column's title (caption,
// secondary) 12 in from its edge - from its right when end-aligned -, elided; the sorted column's chevron (up ascending,
// down descending) at its right; a 1 x 16 divider at each column's right edge but the last's; the subtle fill under the
// pointer; a line along its foot. The current column (the keyboard's): hot, else the sorted one
const headerCurrent = s => { const c = s.columns || []; return s.hot >= 0 && s.hot < c.length ? s.hot : Math.max(0, c.findIndex(x => x.key === s.sort)) }
// (a column: its face - the pointer's, or the keyboard's current one while focused -, its title, its sort chevron, the
// divider at its right)
const headerColumn = (s, ui, T, st, g, c, i, cur) => {
  const H = ui.h, cy = Math.round(H / 2), P = g.K.list, ink = st === 'off' ? T.textOff : T.text2
  const k = g.partState(c.x, c.w, i === cur)
  const sorted = c.key === s.sort, end = c.align === 'end' || c.align === 'right', mark = sorted ? 16 : 0
  let o = k === 'rest' ? '' : g.rr(c.x + 2, 2, c.w - 4, H - 4, 4, k === 'pressed' ? T.subtle3 : T.subtle2)
  o += g.txt(end ? c.x + c.w - P.pad - mark : c.x + P.pad, cy + 4, g.elide(c.label, 12, c.w - 2 * P.pad - mark), ink, 12, end ? 'end' : null)
  return o + (sorted ? g.glyphAt(s.ascending ? 'chevronUp' : 'chevronDown', c.x + c.w - P.pad - 5, cy, 12, ink) : '')
}
const listHeader = (s, ui, T, A, st, g) => {
  const cols = s.columns || [], cur = g.focusOn ? g.headerCurrent(s) : -1
  let o = ''
  cols.forEach((c, i) => {
    o += g.headerColumn(s, ui, T, st, g, c, i, cur)
    if (i < cols.length - 1) o += g.rr(c.x + c.w - 1, Math.round(ui.h / 2) - 8, 1, 16, 0, T.divider)
  })
  const f = cols[cur]
  return o + g.rr(0, ui.h - 1, ui.w, 1, 0, T.divider) + (f ? g.focus(f.x + 2, 2, f.w - 4, ui.h - 4, 4) : '')
}
const listHeaderKit = {
  about: 'A details view\'s column header (File Explorer\'s, the Community Toolkit DataGrid\'s), list.header (32) high: columns [{ key, label, x, w, align }] - the rows\' too -, each title in the caption type, secondary, elided; sort (a key: its chevron, up when ascending), dividers between the columns, the subtle fill under the pointer. A click on a column, or Enter / Space on the current one (the keyboard\'s: hot, else the sorted one - its focus rect while focused; Left / Right, Home / End move it), sorts by it - ascending, or the other way when it is the sorted one already. Sends "list.sort" { key, ascending }.',
  widget: {
    size: [520, 32], fit: true, role: 'row', label: "s.name || 'Columns'", focusable: true, ariaItems: 's.columns', ariaActive: 's.hot',
    state: { ...base, columns: [{ key: 'name', label: 'Name', x: 0, w: 240 }, { key: 'date', label: 'Date modified', x: 240, w: 160 }, { key: 'size', label: 'Size', x: 400, w: 120, align: 'end' }], sort: 'name', ascending: true, hot: -1, name: '' },
    motions: brushes,
    layers: [{ svgExpr: expr(listHeader, { glyphs: ['chevronUp', 'chevronDown'], fns: [headerCurrent, headerColumn] }) }],
    interaction: behaviour(current => ({
      _sort (s, i) {   // (the pointer's or the keyboard's: hot, the keyboard's own, left as it is)
        const c = (s.columns || [])[i]
        if (!c || s.disabled) return
        const ascending = c.key === s.sort ? !s.ascending : true
        return { sort: c.key, ascending, $cmd: 'list.sort', $args: { key: c.key, ascending } }
      },
      click (s, ui) { const i = (s.columns || []).findIndex(c => ui.px >= c.x && ui.px < c.x + c.w); if (i >= 0) return this._sort(s, i) },
      key (s, k) {
        const n = (s.columns || []).length, at = current(s), by = { ArrowRight: 1, ArrowLeft: -1 }[k.key]
        if (!n || s.disabled) return
        if (by || k.key === 'Home' || k.key === 'End') return { hot: k.key === 'Home' ? 0 : k.key === 'End' ? n - 1 : Math.max(0, Math.min(n - 1, at + by)) }
        if (k.key === 'Enter' || k.key === ' ') return this._sort(s, at)
      }
    }), [headerCurrent])
  }
}

// --- ScrollBar (vertical): at rest a 2 wide panning indicator; under the pointer the 12 wide bar, its 6 wide thumb, the arrows
const scroll = (s, ui, T, A, st, g) => {
  // (as WinUI lays it out: 12 at each end for its arrows, the thumb on the track between - its length the share shown;
  // an 8 wide thumb with a 3 transparent edge: at rest a 2 wide line, expanded 6 wide)
  if (st === 'off') return ''   // (disabled: nothing shows, as WinUI hides it)
  const H = ui.h, W = ui.w, open = st === 'hover' || st === 'pressed' || s.expanded
  const view = Math.max(0.05, Math.min(1, s.view)), pos = Math.max(0, Math.min(1, s.pos))
  const track = H - 24, len = Math.round(track * view), top = Math.round(12 + (track - len) * pos)
  if (!open) return g.rr(W - 5, top + 3, 2, len - 6, 1, T.strongFill)
  let o = g.rr(W - 12, 0, 12, H, 6, T.flyout)   // (its track: acrylic - here its fallback colour, as with transparency off)
  o += g.rr(W - 8, top + 3, 6, len - 6, 3, T.strongFill)
  // (its arrows: the solid carets - the 12 glyph's triangle about 8 across - centred in the 12 at each end)
  return o + g.glyph('caretUp', W - 12, 2, 12, T.strongFill) + g.glyph('caretDown', W - 12, H - 14, 12, T.strongFill)
}
const scrollKit = {
  about: 'WinUI 3 ScrollBar, vertical: at rest the 2 wide panning indicator; under the pointer (or expanded) the 12 wide bar on the flyout fill, its 6 wide thumb and its arrows (the caret glyphs). view: the share shown (0..1), pos: where (0..1). Sends nothing: drag returns pos.',
  widget: {
    size: [16, 200], fit: true, role: 'scrollbar', label: "s.name || 'Scroll bar'", aria: { valuenow: 's.pos', valuemin: '0', valuemax: '1' },
    state: { ...base, view: 0.3, pos: 0, expanded: false, name: '' },
    layers: [{ svgExpr: expr(scroll, { glyphs: ['caretUp', 'caretDown'] }) }],
    interaction: '({ drag(s0, dx, dy, ui) { const t = (ui.h - 24) * (1 - Math.max(0.05, Math.min(1, s0.view))); if (t > 0) return { pos: Math.max(0, Math.min(1, s0.pos + dy / t)) } } })'
  }
}

// --- ToolTip: 4 round, padding 9,6,9,8, caption text (12), the flyout fill, its edge and shadow -------------------------
const tip = (s, ui, T, A, st, g) => {
  const W = ui.w - 16, H = 32
  let o = '<filter id="tts" x="-20%" y="-30%" width="140%" height="180%"><feDropShadow dx="0" dy="4" stdDeviation="4" flood-color="#000000" flood-opacity="' + (g.dark ? 0.26 : 0.14) + '"/></filter>'
  o += '<rect x="8" y="4" width="' + W + '" height="' + H + '" rx="4" filter="url(#tts)" ' + g.fl(T.flyout) + '/>' + g.ring(8, 4, W, H, 4, T.flyoutStroke)
  return o + g.txt(18, 24, s.text, T.text, 12)
}
const tipKit = {
  about: 'WinUI 3 ToolTip: the flyout\'s fill, 4 round, a 1 edge and its shadow (8 around it), padding 9,6,9,8, the caption ramp (12).',
  widget: {
    size: [160, 44], fit: true, role: 'tooltip', label: 's.text',
    state: { ...base, text: 'Tooltip text' },
    layers: [{ svgExpr: expr(tip) }]
  }
}

// --- ContentDialog: its panel centred (smoke behind it if asked), 8 round: the body (title, text) on LayerFillColorAlt,
// the command area under it on the solid base with its buttons, equal widths, 8 apart --------------------------------------
// (as WinUI lays it out: 24 of padding, the title 20 semibold 27 high and 12 above the text, the text's lines 19 apart, a 1
// line under the body; the command area 80 high - 24, a 32 high button, 24. Width: width, 320..548, never past the box.
// Laid out by the host instead: panel { x, y, w, h } its place in the box, lines its text already broken, footer the
// command area's height, buttons false - the command area left to the host's own winui_buttons, 24 in from the panel's
// sides and 24 below its top, 32 high, 8 apart)
const dialogLayout = (s, W, H) => {
  // (the panel: the host's place for it, else its width - 320..548 - and its body's height from the text, centred)
  const panelOf = (lines, foot) => {
    const p = s.panel && s.panel.w > 0 ? s.panel : null
    if (p) return { px: p.x, py: p.y, pw: p.w, body: p.h - 2 - foot }
    const pw = Math.min(W, Math.max(320, Math.min(548, s.width || 320))), body = 24 + (s.title ? 27 + (lines.length ? 12 : 0) : 0) + lines.length * 19 + 24 + 1
    return { px: Math.round((W - pw) / 2), py: Math.round((H - (body + foot + 2)) / 2), pw, body }
  }
  const keys = s.buttons === false ? [] : ['primary', 'secondary', 'close'].filter(k => s[k])
  const lines = Array.isArray(s.lines) ? s.lines : s.text ? String(s.text).split('\n') : [], foot = s.footer >= 0 ? s.footer : 80
  const { px, py, pw, body } = panelOf(lines, foot), ph = 1 + body + foot + 1
  const bw = keys.length ? (pw - 50 - 8 * (keys.length - 1)) / keys.length : 0
  const buttons = keys.map((key, i) => ({ key, label: s[key], x: Math.round(px + 25 + i * (bw + 8)), y: py + 1 + body + 24, w: Math.round(bw) }))
  const def = buttons.findIndex(b => b.key === s.default)
  return { px, py, pw, ph, body, lines, buttons, def, current: s.current >= 0 && s.current < buttons.length ? s.current : def }
}
const dialog = (s, ui, T, A, st, g) => {
  const L = g.dialogLayout(s, ui.w, ui.h)
  let o = s.smoke ? g.rr(0, 0, ui.w, ui.h, 0, T.smoke) : ''
  o += '<filter id="cds" x="-30%" y="-30%" width="160%" height="170%"><feDropShadow dx="0" dy="16" stdDeviation="16" flood-color="#000000" flood-opacity="' + (g.dark ? 0.37 : 0.19) + '"/></filter>'
  o += '<rect x="' + L.px + '" y="' + L.py + '" width="' + L.pw + '" height="' + L.ph + '" rx="8" filter="url(#cds)" ' + g.fl(T.base) + '/>'
  o += g.rhalf(L.px + 1, L.py + 1, L.pw - 2, L.body, 7, T.layerAlt) + g.rr(L.px + 1, L.py + L.body, L.pw - 2, 1, 0, T.cardStroke)
  o += g.ring(L.px, L.py, L.pw, L.ph, 8, T.surfaceStroke)
  let y = L.py + 25
  if (s.title) { o += g.txt(L.px + 25, y + 21, s.title, st === 'off' ? T.textOff : T.text, 20, null, 600); y += 27 + 12 }
  L.lines.forEach((line, i) => { o += g.txt(L.px + 25, y + 15 + i * 19, line, st === 'off' ? T.textOff : T.text, 14) })
  L.buttons.forEach((b, i) => {   // (each its own state: the pointer's, force on the default one)
    const over = ui.hover && ui.px >= b.x && ui.px < b.x + b.w && ui.py >= b.y && ui.py < b.y + 32
    const k = st === 'off' ? 'off' : over ? (ui.down ? 'pressed' : 'hover') : s.force && i === L.def ? s.force : 'rest'
    o += g.pushButton(b.x, b.y, b.w, b.label, i === L.def, k)
  })
  const f = L.buttons[L.current]
  return o + (f ? g.focus(f.x, f.y, f.w, 32, 4) : '')
}
const dialogKit = {
  about: 'WinUI 3 ContentDialog: its panel centred in the box (smoke: SmokeFillColorDefault over the rest), 8 round, SurfaceStrokeColorDefault round it; the body - title (20 semibold), text (lines split at \\n) - on LayerFillColorAlt, the command area on the solid base: primary, secondary and close buttons, equal widths, the default one the accent. Tab / Shift+Tab and Left / Right move current between the buttons, Enter presses current (or the default), Escape is close. Laid out by the host as the kit\'s inst_alert is: panel { x, y, w, h } (its place in the box), lines (its text, broken by the host), footer (the command area\'s height, 80; 0 none) and buttons false - the command area the host\'s, its own winui_buttons in it (24 in from the panel\'s sides, 24 below the area\'s top); Escape still sends close. Sends "dialog" { button: primary | secondary | close }.',
  widget: {
    size: [448, 240], fit: true, role: 'dialog', label: "s.title || s.name || 'Dialog'", focusable: true,
    state: { ...base, title: 'Title', text: '', lines: null, primary: 'OK', secondary: '', close: 'Cancel', default: 'primary', width: 0, current: -1, smoke: false, panel: null, footer: 80, buttons: true },
    layers: [{ svgExpr: expr(dialog, { fns: [dialogLayout] }) }],
    interaction: behaviour(layout => ({
      _press (s, key) { if (!s.disabled && key) return { current: -1, $cmd: 'dialog', $args: { button: key } } },
      click (s, ui) { const b = layout(s, ui.w, ui.h).buttons.find(b => ui.px >= b.x && ui.px < b.x + b.w && ui.py >= b.y && ui.py < b.y + 32); if (b) return this._press(s, b.key) },
      key (s, k, ui) {
        const L = layout(s, ui.w, ui.h), n = L.buttons.length
        if (k.key === 'Escape') return this._press(s, 'close')
        if (k.key === 'Enter' || k.key === ' ') return L.current >= 0 ? this._press(s, L.buttons[L.current].key) : undefined
        const by = k.key === 'Tab' ? (k.shift ? -1 : 1) : { ArrowRight: 1, ArrowLeft: -1 }[k.key]
        if (by && n) return { current: ((L.current < 0 ? (by > 0 ? -1 : 0) : L.current) + by + n) % n }
      }
    }), [dialogLayout])
  }
}

// --- the settings card (Windows 11 Settings' row: the Windows Community Toolkit's SettingsCard) and expander -----------
// (as their templates lay them out: a 1 edge (CardStrokeColorDefault), 4 round, CardBackgroundFillColorDefault, 68 high at
// least, padding 16; a 20 icon 2 in, the text 20 past it - the header in the body type, the description in the caption type,
// secondary, the two centred together; the control the app puts at the right, 16 in - 56 in an expander, past its chevron)
const cardText = (s, T, st, g, hh) => {
  const ink = st === 'off' ? T.textOff : T.text, ink2 = st === 'off' ? T.textOff : T.text2
  const tx = s.icon ? 59 : 17, top = Math.round((hh - (s.description ? 35 : 19)) / 2)
  let o = s.icon ? g.icon(s.icon, 19, Math.round((hh - 20) / 2), 20, ink) : ''
  o += g.txt(tx, top + 15, s.header, ink, 14)
  if (s.description) o += g.txt(tx, top + 32, s.description, ink2, 12)
  return o
}
// (a group - the kit's set_group, Settings' cards of rows: title over the card in BodyStrong, card.title high; footer
// under it in the caption type, secondary, card.footer high; the card the rest, dividers [y] across it - the lines between
// the host's rows, each from the card's top - its header and description none when empty)
// (the card itself, W x H: its fill - by state only when clickable -, its edge, the dividers, its header and description,
// a clickable card's chevron)
const cardFace = (s, T, st, g, W, H) => {
  const k = s.clickable ? st : st === 'off' ? 'off' : 'rest'
  let o = g.rr(0, 0, W, H, 4, k === 'off' ? T.fillOff : k === 'pressed' ? T.fillDown : k === 'hover' ? T.fillHover : T.card) + g.ring(0, 0, W, H, 4, T.cardStroke)
  for (const d of s.dividers || []) o += g.rr(1, d, W - 2, 1, 0, T.cardStroke)
  if (s.header || s.description || s.icon) o += g.cardText(s, T, st, g, H)
  return o + (s.clickable ? g.glyph('chevronRight', W - 30, Math.round((H - 12) / 2), 12, st === 'off' ? T.textOff : T.text2) : '')   // (its action icon E974, 13 - the 12 glyph's place)
}
const card = (s, ui, T, A, st, g) => {
  const top = s.title ? g.K.card.title : 0, H = ui.h - top - (s.footer ? g.K.card.footer : 0), off = st === 'off'
  let o = s.title ? g.txt(1, top - 10, s.title, off ? T.textOff : T.text, 14, null, 600) : ''
  o += '<g transform="translate(0 ' + top + ')">' + g.cardFace(s, T, st, g, ui.w, H) + '</g>'
  if (s.footer) o += g.txt(1, ui.h - 9, s.footer, off ? T.textOff : T.text2, 12)
  return o + (s.clickable ? g.focus(0, top, ui.w, H, 4) : '')
}
const cardLayer = { svgExpr: expr(card, { glyphs: ['chevronRight', 'search', 'settings', 'info', 'more'], fns: [cardText, cardFace] }) }
const cardState = { ...base, header: 'Header', description: '', icon: '', id: '', title: '', footer: '', dividers: [] }
const cardKit = {
  about: 'Settings card (Windows 11 Settings\' row, the Windows Community Toolkit\'s SettingsCard): 68 high at least, 4 round, the card fill and its edge; an icon (a glyph\'s name, or 24-unit path data) drawn 20, the header and the description centred together; the app puts its control at the right, 16 in. A group: the control in it takes the focus. As the kit\'s set_group, a box the host lays its rows in: title (over it, BodyStrong, measures.card.title high), footer (under it, the caption type, measures.card.footer high), dividers ([y] from the card\'s top: lines between the rows), header \'\' (nothing of its own in it). A card that is itself a command is winui_card_button.',
  widget: {
    size: [560, 69], fit: true, role: 'group', label: "s.header || s.title || s.name || 'Group'",
    state: { ...cardState, clickable: false },
    layers: [cardLayer]
  }
}
const cardButtonKit = {
  about: 'Settings card that is a command (SettingsCard with IsClickEnabled): winui_card with the chevron at its right and the fill under the pointer, a button the keyboard reaches by itself; a click, Enter or Space sends "card" { id }.',
  widget: {
    size: [560, 69], fit: true, role: 'button', label: 's.header', focusable: true,
    state: { ...cardState, clickable: true },
    motions: brushes,
    layers: [cardLayer],
    interaction: '({ click(s) { if (!s.disabled) return { $cmd: "card", $args: { id: s.id || s.header } } } })'
  }
}
// (WinUI's Expander with a settings card for its header - the toolkit's SettingsExpander: the header header high (68 at
// least), its chevron button 32 square 9 from the right - the subtle fill under the pointer, the chevron down, up when
// expanded; the content under it on CardBackgroundFillColorSecondary, its edge round the sides and bottom, padding 16)
const expander = (s, ui, T, A, st, g) => {
  const W = ui.w, hh = s.expanded ? Math.min(ui.h, s.headerHeight) : ui.h, open = s.expanded && ui.h > hh
  // (open: the header rounded at its top, the content at its bottom, one edge round both and a line between)
  let o = open ? g.rhalf(0, 0, W, hh, 4, T.card) + g.rhalf(0, hh, W, ui.h - hh, 4, T.cardSecondary, true) + g.rr(1, hh - 1, W - 2, 1, 0, T.cardStroke) : g.rr(0, 0, W, hh, 4, T.card)
  o += g.ring(0, 0, W, open ? ui.h : hh, 4, T.cardStroke) + g.cardText(s, T, st, g, hh)
  const bx = W - 41, by = Math.round((hh - 32) / 2)
  if (st === 'hover' || st === 'pressed') o += g.rr(bx, by, 32, 32, 4, st === 'pressed' ? T.subtle3 : T.subtle2)
  o += g.glyph(s.expanded ? 'chevronUp' : 'chevronDown', bx + 10, by + 10, 12, st === 'off' ? T.textOff : st === 'pressed' ? T.text3 : T.text)
  if (open && s.content) o += g.txt(17, hh + 16 + 15, s.content, st === 'off' ? T.textOff : T.text, 14)
  return o + g.focus(0, 0, W, hh, 4)
}
const expanderKit = {
  about: 'Settings expander (WinUI 3 Expander with a settings card for its header, as the toolkit\'s SettingsExpander): the header headerHeight high, its chevron button 32 square (the subtle fill under the pointer), down collapsed and up expanded; expanded, the content area under it (the box\'s height less the header\'s) on the secondary card fill, padding 16 - content a line of text, or the app\'s children. A click, Enter or Space toggles it. Sends "expander" { id, expanded }.',
  widget: {
    size: [560, 69], fit: true, role: 'button', label: 's.header', focusable: true, aria: { expanded: "s.expanded ? 'true' : 'false'" },
    state: { ...base, header: 'Header', description: '', icon: '', expanded: false, headerHeight: 69, content: '', id: '' },
    motions: brushes,
    layers: [{ svgExpr: expr(expander, { glyphs: ['chevronDown', 'chevronUp', 'search', 'settings', 'info', 'more'], fns: [cardText] }) }],
    interaction: '({ click(s, ui) { if (s.disabled || (s.expanded && ui.py > s.headerHeight)) return; const e = !s.expanded; return { expanded: e, $cmd: "expander", $args: { id: s.id || s.header, expanded: e } } } })'
  }
}

// --- InfoBar: 48 high (and its 1 edge), 4 round, the severity's background; its icon (16, the severity's colour with its
// mark cut out of it), the title (semibold) and the message after it, the close button (38 square, the dismiss glyph 16) -
// (the severity's icon: its glyph - a filled circle, its mark cut out - over a dot of the mark's ink; informational:
// SystemFillColorAttention, the accent, its mark in the ink on it)
const infoIcon = (sev, T, A, g, y) => {
  const tone = sev === 'attention' ? A : T[sev], mark = sev === 'attention' ? g.onAccent : T.onSeverity
  return '<circle cx="25" cy="' + (y + 25) + '" r="6.5" ' + g.fl(mark) + '/>' + g.glyph({ success: 'success', caution: 'warning', critical: 'error' }[sev] || 'info', 17, y + 17, 16, tone)
}
const info = (s, ui, T, A, st, g) => {
  const W = ui.w, y = g.mid(50), sev = { success: 'success', warning: 'caution', error: 'critical' }[s.severity] || 'attention'
  const ink = st === 'off' ? T.textOff : T.text
  let o = g.rr(0, y, W, 50, 4, T[sev + 'Bg']) + g.ring(0, y, W, 50, 4, T.cardStroke)
  o += g.infoIcon(sev, T, A, g, y)
  o += g.txt(47, y + 30, s.title, ink, 14, null, 600)
  if (s.message) o += g.txt(Math.round(47 + (s.title ? g.tw(s.title, 14, true) + 12 : 0)), y + 30, s.message, ink, 14)
  if (s.closable) {
    const over = st !== 'off' && ui.hover && ui.px >= W - 44 && ui.px < W - 6
    if (over) o += g.rr(W - 44, y + 6, 38, 38, 4, ui.down ? T.subtle3 : T.subtle2)
    o += g.glyph('close', W - 33, y + 17, 16, over && ui.down ? T.text2 : ink)
  }
  return o + (s.closable ? g.focus(W - 44, y + 6, 38, 38, 4) : '')   // (the focus is its close button's, as WinUI's)
}
const infoKit = {
  about: 'WinUI 3 InfoBar: 48 high in its 1 edge, 4 round, the severity\'s background (info, success, warning, error); the severity\'s icon (16: info in the accent, its mark in the ink on it), the title in semibold and the message after it, 12 apart; closable: the close button at the right (38 square). Escape, Enter or Space close it as its button does. Sends "infobar.close".',
  widget: {
    size: [480, 50], fit: true, role: 'status', label: 's.title + " " + s.message', focusable: true,
    state: { ...base, severity: 'info', title: 'Title', message: '', closable: true },
    layers: [{ svgExpr: expr(info, { glyphs: ['info', 'success', 'warning', 'error', 'close'], fns: [infoIcon] }) }],
    interaction: '({ click(s, ui) { if (s.closable && !s.disabled && ui.px >= ui.w - 44 && ui.px < ui.w - 6) return { $cmd: "infobar.close" } }, key(s, k) { if (s.closable && !s.disabled && (k.key === "Escape" || k.key === "Enter" || k.key === " ")) return { $cmd: "infobar.close" } } })'
  }
}

// --- ProgressBar: 3 high, its track a 1 high line (ControlStrongFill) through the middle, the value the accent, 1.5 round;
// paused the caution colour, error the critical one; indeterminate: a third of it at phase (0..1: the host's clock) -------
const progressBar = (s, ui, T, A, st, g) => {
  const W = ui.w, y = Math.round((ui.h - 3) / 2), ink = st === 'off' ? T.accentOff : s.error ? T.critical : s.paused ? T.caution : A
  let o = g.rr(0, y + 1, W, 1, 0.5, st === 'off' ? T.strongFillOff : T.strongFill)
  if (s.indeterminate) { const len = W * 0.4, x = -len + (W + len) * (s.phase % 1); o += g.rr(Math.max(0, x), y, Math.min(W, x + len) - Math.max(0, x), 3, 1.5, ink) }
  else o += g.rr(0, y, Math.round(W * Math.max(0, Math.min(1, s.value))), 3, 1.5, ink)
  return o
}
const progressBarKit = {
  about: 'WinUI 3 ProgressBar: 3 high, the track a 1 high line through it, the value (0..1) in the accent, 1.5 round; paused: the caution colour, error: the critical one. indeterminate: a 40% bar at phase (0..1), which the host advances.',
  widget: {
    size: [200, 16], fit: true, role: 'progressbar', label: "s.name || 'Progress'", aria: { valuenow: 's.value', valuemin: 's.min', valuemax: 's.max' },
    state: { ...base, value: 0.5, min: 0, max: 1, paused: false, error: false, indeterminate: false, phase: 0, name: '' },
    layers: [{ svgExpr: expr(progressBar) }]
  }
}
// --- ProgressRing: size across, a 3 wide stroke (at 32, scaled with it), the value an arc from the top, clockwise, round
// caps; indeterminate: a quarter's arc at phase; track: the strong fill's ring under it -------------------------------------
const progressRing = (s, ui, T, A, st, g) => {
  const S = s.size, sw = S * g.K.size.ringStroke / g.K.size.ring, r = (S - sw) / 2, cx = Math.round((ui.w - S) / 2) + S / 2, cy = Math.round((ui.h - S) / 2) + S / 2
  const ink = st === 'off' ? T.accentOff : s.error ? T.critical : s.paused ? T.caution : A
  const from = s.indeterminate ? s.phase % 1 : 0, len = s.indeterminate ? 0.25 : Math.max(0, Math.min(1, s.value))
  const pt = u => (cx + r * Math.sin(u * 2 * Math.PI)).toFixed(3) + ' ' + (cy - r * Math.cos(u * 2 * Math.PI)).toFixed(3)
  const stroke = c => 'fill="none" stroke-width="' + sw + '" stroke-linecap="round" ' + g.sk(c)
  let o = s.track ? '<circle cx="' + cx + '" cy="' + cy + '" r="' + r + '" ' + stroke(T.strongFill) + '/>' : ''
  if (len >= 1) o += '<circle cx="' + cx + '" cy="' + cy + '" r="' + r + '" ' + stroke(ink) + '/>'
  else if (len > 0) o += '<path d="M' + pt(from) + 'A' + r + ' ' + r + ' 0 ' + (len > 0.5 ? 1 : 0) + ' 1 ' + pt(from + len) + '" ' + stroke(ink) + '/>'
  return o
}
const progressRingKit = {
  about: 'WinUI 3 ProgressRing, determinate: size across (32), a 3 wide stroke at 32, the value (0..1) an arc from the top, clockwise, in the accent, round caps; track: the ring under it. indeterminate: a quarter arc at phase (0..1), which the host advances.',
  widget: {
    size: [32, 32], fit: true, role: 'progressbar', label: "s.name || 'Progress'", aria: { valuenow: 's.value', valuemin: 's.min', valuemax: 's.max' },
    state: { ...base, value: 0.5, min: 0, max: 1, size: 32, track: false, paused: false, error: false, indeterminate: false, phase: 0, name: '' },
    layers: [{ svgExpr: expr(progressRing) }]
  }
}

// --- the title bar (WinUI's TitleBar, the system's caption buttons): an icon (16, at 16) and the title (caption, 16 past
// it), the caption buttons at its right - minimise, maximise or restore, close - each 46 wide and the bar's height, their
// glyph centred by its ink; the subtle fill under the pointer, close the system's red with white ink. Inactive: the
// disabled ink. hot: the keyboard's button (the host gives the bar the focus - Alt+Space's place in a window of its own)
const captionButtons = (s, W, K) => { const names = s.buttons || ['minimise', 'maximise', 'close']; return names.map((n, i) => ({ n, i, x: W - (names.length - i) * K.caption[0], w: K.caption[0] })) }
// (the keyboard's button: hot, the first as the focus lands - -1 without the focus)
const captionCurrent = (s, n, focused) => focused && n ? Math.max(0, Math.min(n - 1, s.hot)) : -1
// (a caption button: its face by state - the pointer's, or force on the keyboard's -, close the system's red, its glyph)
const captionButton = (s, ui, T, st, g, b, cur, ink) => {
  const h = s.captionHeight || ui.h, y = (ui.h - h) / 2
  const k = s.captionHeight && (ui.py < y || ui.py >= y + h) ? 'rest' : g.partState(b.x, b.w, b.i === cur), close = b.n === 'close', down = k === 'pressed'
  const face = close ? (down ? T.closeDown : T.close) : down ? T.subtle3 : T.subtle2, mark = close ? (down ? T.onCloseDown : T.onClose) : down ? T.text2 : ink
  const name = b.n === 'maximise' && s.zoomed ? 'restore' : b.n
  const glyph = G[name]
  // The compact system caption uses a 10 DIP ink box. Fluent paths have different insets.
  const size = s.captionHeight && glyph ? 10 * glyph.size / Math.max(glyph.ink[2] - glyph.ink[0], glyph.ink[3] - glyph.ink[1]) : 16
  return (k === 'rest' ? '' : g.rr(b.x, y, b.w, h, 0, face)) + g.glyphAt(name, b.x + b.w / 2, ui.h / 2, size, k === 'rest' ? ink : mark)
}
const titlebar = (s, ui, T, A, st, g) => {
  const H = ui.h, ink = s.active === false || st === 'off' ? T.textOff : T.text, bs = g.captionButtons(s, ui.w, g.K), cur = g.captionCurrent(s, bs.length, g.focusOn)
  const tx = s.icon || s.iconSpace ? 48 : 16
  let o = (s.icon ? g.icon(s.icon, 16, Math.round((H - 16) / 2), 16, ink) : '') + g.txt(tx, Math.round(H / 2) + 4, g.elide(s.title, 12, Math.min(s.titleEnd || ui.w, bs.length ? bs[0].x : ui.w) - tx - 8), ink, 12)
  for (const b of bs) o += g.captionButton(s, ui, T, st, g, b, cur, ink)
  const f = bs[cur]
  return o + (f ? g.focus(f.x + 3, 3, f.w - 6, H - 6, 4) : '')
}
const titlebarKit = {
  about: 'WinUI 3 title bar (TitleBar with the system\'s caption buttons): icon (a glyph\'s name or 24-unit path data, 16 at 16) and title (the caption type, elided before the buttons); buttons (["minimise", "maximise", "close"], or fewer - a dialog\'s close alone) at its right, each measures.caption 46 wide and the bar\'s height (32; 48 tall), maximise showing restore while zoomed; the subtle fill under the pointer, close the system\'s red (#c42b1c) with white ink; active false: the disabled ink. The rest of the bar is the region drag - for the default three buttons; with others a host asks Kit.h\'s winuiTitlebarPart (a region is fixed, the buttons are not). The host can give it the focus (its entry\'s focusable): the first button is current as the focus lands (its focus rect), Left / Right move it (hot), Enter and Space press it. Sends "window.minimise", "window.maximise", "window.close", as chrome_header does (kit::apply).',
  widget: {
    size: [640, 32], fit: true, role: 'toolbar', label: "s.title || s.name || 'Title bar'",
    state: { ...base, title: 'Title', icon: '', active: true, zoomed: false, buttons: ['minimise', 'maximise', 'close'], hot: -1, name: '' },
    regions: { drag: { l: 0, t: 0, r: 138, b: 0 } },
    motions: brushes,
    layers: [{ svgExpr: expr(titlebar, { glyphs: ['minimise', 'maximise', 'restore', 'close', 'settings', 'search', 'menu', 'back'], fns: [captionButtons, captionCurrent, captionButton] }) }],
    interaction: behaviour((buttons, current, K) => ({
      _press (s, b) { if (b && !s.disabled) return { $cmd: 'window.' + b.n } },
      click (s, ui) {
        const y = (ui.h - s.captionHeight) / 2
        if (s.captionHeight && (ui.py < y || ui.py >= y + s.captionHeight)) return
        return this._press(s, buttons(s, ui.w, K).find(b => ui.px >= b.x && ui.px < b.x + b.w))
      },
      key (s, k, ui) {   // (keys come only with the focus: the current button from the first)
        const bs = buttons(s, ui.w, K), at = current(s, bs.length, true), by = { ArrowRight: 1, ArrowLeft: -1 }[k.key]
        if (by && bs.length) return { hot: Math.max(0, Math.min(bs.length - 1, at + by)) }
        if (k.key === 'Enter' || k.key === ' ') return this._press(s, bs[at])
      }
    }), [captionButtons, captionCurrent], { measures: true })
  }
}

// --- the window: Mica's base colour (the backdrop's opaque fallback), a card layer for the content -----------------------
const win = (s, ui, T, A, st, g) => {
  let o = g.rr(0, 0, ui.w, ui.h, 0, T.mica)
  if (s.cardTop >= 0) o += '<rect x="' + s.cardLeft + '" y="' + s.cardTop + '" width="' + (ui.w - s.cardLeft) + '" height="' + (ui.h - s.cardTop) + '" rx="8" ' + g.fl(s.dark ? '#3a3a3a4d' : '#ffffff80') + '/>' + '<rect x="' + (s.cardLeft + 0.5) + '" y="' + (s.cardTop + 0.5) + '" width="' + (ui.w - s.cardLeft) + '" height="' + (ui.h - s.cardTop) + '" rx="7.5" fill="none" ' + g.sk(s.dark ? '#0000001a' : '#0000000f') + '/>'
  return o
}
const winKit = {
  about: 'WinUI 3 window: Mica\'s base (#f3f3f3 / #202020, the backdrop\'s fallback) and, from (cardLeft, cardTop), the content layer (LayerFillColorDefault, 8 round at its top left, its edge) as NavigationView draws it. cardTop -1: none.',
  widget: {
    // (decorative: no role, so the accessibility tree passes over it - its children in its place - and no label)
    size: [640, 400], fit: true, decorative: true,
    state: { ...base, cardLeft: 48, cardTop: 48 },
    layers: [{ svgExpr: expr(win) }]
  }
}

const bundle = {
  name: 'ooidget-winui',
  about: 'WinUI 3\'s controls as Ooidget components: light and dark, every state, WinUI\'s own colours and geometry - the same on the web and natively. Type in Selawik (then Segoe UI Variable, Noto Sans, Inter); glyphs from Fluent UI System Icons.',
  sources: SOURCES,
  tokens: { color: P, measures: K, glyphs: GLYPHS, elevation: ELEVATION },   // (as kit/winui.tokens.json has them; glyphs: each { size, d }, for a host's own drawing - caption buttons, a search box)
  components: {
    winui_button: buttonKit, winui_toggle: toggleKit, winui_check: checkKit, winui_radio: radioKit, winui_slider: sliderKit, winui_textbox: textboxKit, winui_number: numberKit,
    winui_combo: comboKit, winui_combo_list: comboListKit, winui_menu: menuKit, winui_nav: navKit, winui_selector: selectorKit, winui_list: listKit, winui_scroll: scrollKit,
    winui_tooltip: tipKit, winui_dialog: dialogKit, winui_card: cardKit, winui_card_button: cardButtonKit, winui_expander: expanderKit, winui_infobar: infoKit, winui_progress_bar: progressBarKit,
    winui_progress_ring: progressRingKit, winui_window: winKit, winui_field: fieldKit, winui_list_header: listHeaderKit, winui_titlebar: titlebarKit
  }
}

// The values a host may own (state controlled): the core lets a child's own state - what its behaviour returned - outrank
// its entry's props, by its place, from then on. So a control that kept its own checked would mask the host's: a switch
// clicked once (or the one that had its place before - a tab switched) drawn on while its props say off, as OoidUI's
// Gallery showed. Controlled, each change is told ($cmd, $args) and not kept: the host's props stay the truth. Navigation
// state (hot, current, open, subHot) stays the component's own.
const OWNED = {
  winui_toggle: ['checked', 'label'], winui_check: ['checked'], winui_textbox: ['text'], winui_radio: ['checked'], winui_slider: ['value'], winui_number: ['value'],
  winui_combo_list: ['selected'], winui_nav: ['selected'], winui_selector: ['selected'], winui_list: ['selected', 'open'], winui_scroll: ['pos'],
  winui_expander: ['expanded'], winui_list_header: ['sort', 'ascending']
}
const owned = (interaction, keys) => `((b, keys) => { const w = {}; for (const k of Object.keys(b)) w[k] = typeof b[k] !== 'function' ? b[k] : function (...a) { const r = b[k].apply(this, a); if (!r || !a[0] || !a[0].controlled) return r; const o = {}; for (const x of Object.keys(r)) if (!keys.includes(x)) o[x] = r[x]; return o }; return w })(${interaction}, ${JSON.stringify(keys)})`
for (const [name, keys] of Object.entries(OWNED)) bundle.components[name].widget.interaction = owned(bundle.components[name].widget.interaction, keys)

// WinUI's composited text is grayscale. The core carries this visual parameter
// to the shared renderer; input semantics remain independent of the look.
for (const c of Object.values(bundle.components))
  for (const layer of c.widget.layers || [])
    if (layer.svgExpr || layer.text || layer.runs) layer.textAntialias = 'grayscale'

// every component's drawing and behaviour run once at its own state before anything is written: one that throws is a
// broken bundle (the tests would find it later, natively, as a blank)
for (const [name, c] of Object.entries(bundle.components)) {
  const s = c.widget.state, ui = { w: c.widget.size[0], h: c.widget.size[1], hover: false, down: false }
  for (const l of c.widget.layers) if (l.svgExpr && typeof new Function('s', 'ui', 'm', `return ${l.svgExpr}`)(s, ui, null) !== 'string') throw new Error(`${name}: its drawing gave no SVG`)
  if (c.widget.interaction) new Function(`return ${c.widget.interaction}`)()
}

const text = JSON.stringify(bundle, null, 1)
{   // (kit/winui.tokens.json: the W3C Design Tokens format - WinUI's colours per theme (#rrggbbaa), its measures, the type's
  // family (a fallback list); where the font and the glyphs come from in $extensions)
  const dt = (v, type) => ({ $value: v, $type: type })
  const colours = theme => Object.fromEntries(Object.entries(P[theme]).map(([k, v]) => [k, dt(v, 'color')]))
  const typeOf = (p, k, v) => p[0] === 'motion' ? (typeof v === 'number' ? 'duration' : 'cubicBezier') : p[0] === 'type' && k === 'family' ? 'fontFamily' : Array.isArray(v) ? 'dimension' : 'number'
  const walk = (o, p = []) => Object.fromEntries(Object.entries(o).map(([k, v]) => [k, v && typeof v === 'object' && !Array.isArray(v) ? walk(v, [...p, k]) : dt(v, typeOf(p, k, v))]))
  const tokens = { 'winui-light': { color: colours('light') }, 'winui-dark': { color: colours('dark') }, winui: walk(K),
    $themes: [{ name: 'Light', selectedTokenSets: { winui: 'enabled', 'winui-light': 'enabled' } }, { name: 'Dark', selectedTokenSets: { winui: 'enabled', 'winui-dark': 'enabled' } }],
    $extensions: { 'org.ooidget.sources': SOURCES, 'org.ooidget.nativeBrushes': ELEVATION } }
  fs.writeFileSync(path.join(here, 'winui.tokens.json'), JSON.stringify(tokens, null, 1) + '\n')
}
fs.writeFileSync(path.join(here, 'winui.kit.json'), text + '\n')
const parts = []; for (let i = 0; i < text.length; i += 12000) parts.push(text.slice(i, i + 12000))
fs.writeFileSync(path.join(here, 'WinuiBundle.inc'), '// made by kit/winui.mjs from its components - edit those, not this\n' + parts.map(p => `R"OOIDGETKIT(${p})OOIDGETKIT",`).join('\n') + '\n')
console.log(`winui: ${Object.keys(bundle.components).length} components, ${text.length} bytes`)
