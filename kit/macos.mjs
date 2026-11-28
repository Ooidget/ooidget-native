import { ACCESSIBLE_COLOURS } from './colour-contrast.mjs'
// The macOS kit: AppKit's controls - push button (and the default one), check box, radio button and switch - as Ooidget
// components, in light and dark (Aqua, Dark Aqua), each state (rest, pressed, disabled, focused; inactive: its window
// behind another). Measured against AppKit itself (kit/reference-mac: MacRef draws each case as the real control, MacRef
// --tokens wrote kit/macos.ref.json - macOS 26's colours, fonts, sizes and motions): the geometry its controls lay out at
// the regular control size (a 24 high button, 6 round; a 16 box, 4.5 round; a 54 x 24 switch, its 32 x 20 knob), the
// system font at 13.
//   node kit/macos.mjs   -> kit/macos.kit.json (the bundle, for the web) and kit/MacosBundle.inc (built into the library)
//
// Each component draws from its state: dark (the appearance), disabled, focused (the keyboard focus ring), inactive (its
// window not key: no accent), force ('pressed': a state shown without the pointer - a gallery, the tests) and its own
// (checked, label...); ui.down gives the rest - AppKit's controls show no hover. accent: the accent colour (the system's
// blue unless set).
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { COLOUR, PAINT, PATH } from './kitlib.mjs'

const here = path.dirname(fileURLToPath(import.meta.url))

// --- AppKit's colours as its controls draw them (#rrggbbaa; the fills translucent over the window: read off MacRef's
// pictures over #ececec / #1e1e1e - systemFill and its kin as a control's face blends them) ----------------------------
const P = {
  light: {
    text: '#000000d8', textOff: '#00000040', onAccent: '#ffffff', page: '#ececec',
    face: '#00000014', faceDown: '#0000002a', faceOff: '#0000000a',   // (a push button's face: rest, pressed, disabled)
    box: '#00000019', boxDown: '#00000026', boxOff: '#0000000d',      // (a check box's, a radio's, a switch's track off)
    knob: '#ffffff', knobOn: '#ffffff', knobEdge: '#00000026',
    accent: '#0077f9', accentDown: '#0062d1', accentOff: '#0077f966', focus: '#0077f980'
  },
  dark: {
    text: '#ffffffd8', textOff: '#ffffff40', onAccent: '#ffffff', page: '#1e1e1e',
    face: '#ffffff17', faceDown: '#ffffff30', faceOff: '#ffffff0a',
    box: '#ffffff1a', boxDown: '#ffffff2e', boxOff: '#ffffff0d',
    knob: '#ffffffd8', knobOn: '#daecff', knobEdge: '#00000040',
    accent: '#067dff', accentDown: '#3a96ff', accentOff: '#067dff66', focus: '#067dff80'
  }
}
// AppKit's measures at the regular control size (MacRef's layout: fittingSize, the cell's title rect, its baseline)
const K = {
  radius: { button: 6, box: 4.5, switch: 12, knob: 10 },
  size: { button: 24, box: 16, switchTrack: [54, 24], knob: [32, 20], knobInset: 2, radioDot: 6 },
  pad: { button: 12, label: 6 },                                   // (a button's title 12 in from each side; a box's label 6 past it: at 22)
  type: { family: 'system-ui', body: 13, baseline: { button: 17, box: 12.5 } },
  focus: { width: 3, gap: 0 },
  motion: { switch: 250, brushes: 100, easing: 'cubic-bezier(0.25, 0.1, 0.25, 1)' }   // (NSAnimationContext's default: ease in-out)
}
const lib = `
${ACCESSIBLE_COLOURS}
const K = s.metrics || KS
const T = s.dark === true || s.dark === 'Dark' || s.dark === 'dark' ? P.dark : P.light,
  A = s.inactive ? null : (s.accent ? (s.metrics ? accessibleAccent(s.accent, T) : s.accent) : T.accent)
const st = s.disabled ? 'off' : s.force || (ui.down ? 'pressed' : s.metrics && ui.hover ? 'hover' : 'rest')
const M = typeof m === 'object' && m ? m : {}
const at = (k, end) => typeof M[k] === 'number' ? M[k] : end
${COLOUR}${PAINT}${PATH}
const txt = (x, y, t, c, anchor) => '<text x="' + x + '" y="' + y + '" font-family="' + K.type.family + '" font-size="' + K.type.body + '"' + (anchor ? ' text-anchor="' + anchor + '"' : '') + ' ' + fl(c) + '>' + esc(t) + '</text>'
const mid = h => Math.round((ui.h - h) / 2)
// the keyboard focus ring: the accent at half, 3 wide, round the control's own shape
const focus = (x, y, w, h, r) => {
  if (!s.focused || s.disabled || s.inactive) return ''
  const gap = K.focus.gap
  return band(x - gap, y - gap, w + gap * 2, h + gap * 2, r + gap, K.focus.width, T.focus)
}
// a box's face (check box, radio, switch off): the translucent fill by state; on, the accent (pressed darker); inactive, as off
const boxFill = on => st === 'off' ? (on && A ? T.accentOff : T.boxOff) : on && A ? (st === 'pressed' ? T.accentDown : A) : st === 'pressed' ? T.boxDown : s.metrics ? T.face : T.box
`
// The role reserves four pixels around A's face for an unclipped focus ring.
const expr = fn => `((s, ui, P, KS) => {
  const room = s.metrics && ${fn.name !== 'toggle'} ? s.metrics.focus.gap + s.metrics.focus.width : 0
  if (room) ui = { ...ui, w: ui.w - 2 * room, h: ui.h - 2 * room }
  ${lib};
  return '<g transform="translate(' + room + ' ' + room + ')">' + (${fn.toString()})(s, ui, T, A, st, { K, hex, fl, sk, rr, ring, txt, band, at, mix, mid, focus, boxFill }) + '</g>'
})(s, ui, ${JSON.stringify(P)}, ${JSON.stringify(K)})`
const base = { dark: false, disabled: false, focused: false, inactive: false, force: '', accent: '' }

// --- NSButton, push: 24 high, 6 round, no edge (macOS 26); the default button (keyEquivalent \r) the accent, white text -
const button = (s, ui, T, A, st, g) => {
  const W = ui.w, H = g.K.size.button, y = g.mid(H), r = g.K.radius.button, def = !!s.default && A
  let o = g.rr(0, y, W, H, r, def ? (st === 'off' ? T.accentOff : st === 'pressed' ? T.accentDown : A) : st === 'off' ? T.faceOff : st === 'pressed' || st === 'hover' ? T.faceDown : T.face)
  o += g.txt(W / 2, y + g.K.type.baseline.button, s.label, def ? T.onAccent : st === 'off' ? T.textOff : T.text, 'middle')
  if (s.metrics && !def) o += g.ring(0.5, y + 0.5, W - 1, H - 1, r, T.knobEdge)
  return o + g.focus(0, y, W, H, r)
}
const buttonKit = {
  about: 'AppKit push button (NSButton, bezel push): 24 high, 6 round, its title in the system font 13. default: the default button (Return), the accent. Sends "button" { cmd }.',
  widget: {
    size: [80, 24], fit: true, role: 'button', focusable: true,
    state: { ...base, label: 'Button', default: false, cmd: '' },
    layers: [{ svgExpr: expr(button) }],
    interaction: '({ click(s) { if (!s.disabled) return { $cmd: "button", $args: { cmd: s.cmd || s.label } } } })'
  }
}

// --- NSButton, check box: a 16 box, 4.5 round, its label 22 in; checked, the accent and a white check ------------------
const check = (s, ui, T, A, st, g) => {
  const B = g.K.size.box, y = g.mid(B), on = !!s.checked || !!s.mixed
  let o = g.rr(0, y, B, B, g.K.radius.box, g.boxFill(on))
  if (s.metrics && !on) o += g.ring(0.5, y + 0.5, B - 1, B - 1, g.K.radius.box, T.box)
  const ink = A ? T.onAccent : T.text
  if (s.mixed) o += g.rr(B / 4, y + B / 2 - 1, B / 2, 2, 1, ink)
  else if (s.checked) o += '<path d="M' + B / 4 + ' ' + (y + B * 8.5 / 16) + 'l' + B * 2.8 / 16 + ' ' + B * 2.8 / 16 + 'L' + B * 12 / 16 + ' ' + (y + B * 4.8 / 16) + '" fill="none" stroke-width="' + (s.metrics ? 2 : 1.8) + '" stroke-linecap="round" stroke-linejoin="round" ' + g.sk(ink) + '/>'
  if (s.label) o += g.txt(B + g.K.pad.label, y + g.K.type.baseline.box, s.label, st === 'off' ? T.textOff : T.text)
  return o + g.focus(0, y, B, B, g.K.radius.box)
}
const checkKit = {
  about: 'AppKit check box (NSButton, checkbox): a 16 box, 4.5 round, the accent and a white check when checked (mixed: a dash), its label 22 in.',
  widget: {
    size: [100, 24], fit: true, role: 'checkbox', focusable: true,
    state: { ...base, checked: false, mixed: false, label: '' },
    layers: [{ svgExpr: expr(check) }],
    interaction: '({ click(s) { if (s.disabled) return; const c = !s.checked; return { checked: c, mixed: false, $cmd: "toggled", $args: { checked: c } } } })'
  }
}

// --- NSButton, radio: a 16 circle; on, the accent and a white dot of 6 -----------------------------------------------------
const radio = (s, ui, T, A, st, g) => {
  const B = g.K.size.box, y = g.mid(B), on = !!s.checked
  let o = '<circle cx="' + B / 2 + '" cy="' + (y + B / 2) + '" r="' + B / 2 + '" ' + g.fl(g.boxFill(on)) + '/>'
  if (s.metrics && !on) o += g.ring(0.5, y + 0.5, B - 1, B - 1, B / 2, T.box)
  if (on) o += '<circle cx="' + B / 2 + '" cy="' + (y + B / 2) + '" r="' + g.K.size.radioDot / 2 + '" ' + g.fl(A ? T.onAccent : T.text) + '/>'
  if (s.label) o += g.txt(B + g.K.pad.label, y + g.K.type.baseline.box, s.label, st === 'off' ? T.textOff : T.text)
  return o + g.focus(0, y, B, B, B / 2)
}
const radioKit = {
  about: 'AppKit radio button (NSButton, radio): a 16 circle, the accent and a white dot of 6 when on, its label 22 in.',
  widget: {
    size: [100, 24], fit: true, role: 'radio', focusable: true,
    state: { ...base, checked: false, label: '' },
    layers: [{ svgExpr: expr(radio) }],
    interaction: '({ click(s) { if (s.disabled || s.checked) return; return { checked: true, $cmd: "picked", $args: {} } } })'
  }
}

// --- NSSwitch: a 54 x 24 track, 12 round; its knob a 32 x 20 pill 2 in, sliding across (NSAnimationContext's 250 ms) ---
const toggle = (s, ui, T, A, st, g) => {
  const [TW, TH] = g.K.size.switchTrack, [KW, KH] = g.K.size.knob, i = g.K.size.knobInset, y = g.mid(TH)
  const slide = g.at('slide', s.checked ? 1 : 0)
  const off = g.boxFill(false), on = g.boxFill(true)
  let o = g.rr(0, y, TW, TH, g.K.radius.switch, A ? g.mix(off, on, slide) : off)
  const kx = i + (TW - KW - 2 * i) * slide
  o += g.rr(kx, y + i, KW, KH, g.K.radius.knob, A ? g.mix(T.knob, T.knobOn, slide) : T.knob)
  return o + g.focus(0, y, TW, TH, g.K.radius.switch)
}
const toggleKit = {
  about: 'AppKit switch (NSSwitch): a 54 x 24 track, 12 round, the accent when on; its knob a 32 x 20 pill 2 in, sliding over 250 ms.',
  widget: {
    size: [54, 24], fit: true, role: 'switch', focusable: true,
    state: { ...base, checked: false },
    motions: { slide: { follow: 's.checked ? 1 : 0', duration: K.motion.switch, easing: K.motion.easing } },
    layers: [{ svgExpr: expr(toggle) }],
    interaction: '({ click(s) { if (s.disabled) return; const c = !s.checked; return { checked: c, $cmd: "toggled", $args: { checked: c } } } })'
  }
}

const bundle = {
  name: 'ooidget-macos',
  about: 'AppKit\'s controls as Ooidget components: light and dark, every state, AppKit\'s own colours and geometry (macOS 26) - the same on the web and natively.',
  tokens: { color: P, measures: K },
  components: { macos_button: buttonKit, macos_check: checkKit, macos_radio: radioKit, macos_switch: toggleKit }
}
const text = JSON.stringify(bundle, null, 1)
{   // (kit/macos.tokens.json: the W3C Design Tokens format, as winui.tokens.json)
  const dt = (v, type) => ({ $value: v, $type: type })
  const colours = theme => Object.fromEntries(Object.entries(P[theme]).map(([k, v]) => [k, dt(v, 'color')]))
  const walk = (o, p = []) => Object.fromEntries(Object.entries(o).map(([k, v]) => [k, v && typeof v === 'object' && !Array.isArray(v) ? walk(v, [...p, k]) :
    dt(v, p[0] === 'motion' ? (typeof v === 'number' ? 'duration' : 'cubicBezier') : p[0] === 'type' && k === 'family' ? 'fontFamily' : Array.isArray(v) ? 'dimension' : 'number')]))
  const tokens = { 'macos-light': { color: colours('light') }, 'macos-dark': { color: colours('dark') }, macos: walk(K),
    $themes: [{ name: 'Light', selectedTokenSets: { macos: 'enabled', 'macos-light': 'enabled' } }, { name: 'Dark', selectedTokenSets: { macos: 'enabled', 'macos-dark': 'enabled' } }] }
  fs.writeFileSync(path.join(here, 'macos.tokens.json'), JSON.stringify(tokens, null, 1) + '\n')
}
fs.writeFileSync(path.join(here, 'macos.kit.json'), text + '\n')
const parts = []; for (let i = 0; i < text.length; i += 12000) parts.push(text.slice(i, i + 12000))
fs.writeFileSync(path.join(here, 'MacosBundle.inc'), '// made by kit/macos.mjs from its components - edit those, not this\n' + parts.map(p => `R"OOIDGETKIT(${p})OOIDGETKIT",`).join('\n') + '\n')
console.log(`macos: ${Object.keys(bundle.components).length} components, ${text.length} bytes`)
