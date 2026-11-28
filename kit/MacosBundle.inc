// made by kit/macos.mjs from its components - edit those, not this
R"OOIDGETKIT({
 "name": "ooidget-macos",
 "about": "AppKit's controls as Ooidget components: light and dark, every state, AppKit's own colours and geometry (macOS 26) - the same on the web and natively.",
 "tokens": {
  "color": {
   "light": {
    "text": "#000000d8",
    "textOff": "#00000040",
    "onAccent": "#ffffff",
    "page": "#ececec",
    "face": "#00000014",
    "faceDown": "#0000002a",
    "faceOff": "#0000000a",
    "box": "#00000019",
    "boxDown": "#00000026",
    "boxOff": "#0000000d",
    "knob": "#ffffff",
    "knobOn": "#ffffff",
    "knobEdge": "#00000026",
    "accent": "#0077f9",
    "accentDown": "#0062d1",
    "accentOff": "#0077f966",
    "focus": "#0077f980"
   },
   "dark": {
    "text": "#ffffffd8",
    "textOff": "#ffffff40",
    "onAccent": "#ffffff",
    "page": "#1e1e1e",
    "face": "#ffffff17",
    "faceDown": "#ffffff30",
    "faceOff": "#ffffff0a",
    "box": "#ffffff1a",
    "boxDown": "#ffffff2e",
    "boxOff": "#ffffff0d",
    "knob": "#ffffffd8",
    "knobOn": "#daecff",
    "knobEdge": "#00000040",
    "accent": "#067dff",
    "accentDown": "#3a96ff",
    "accentOff": "#067dff66",
    "focus": "#067dff80"
   }
  },
  "measures": {
   "radius": {
    "button": 6,
    "box": 4.5,
    "switch": 12,
    "knob": 10
   },
   "size": {
    "button": 24,
    "box": 16,
    "switchTrack": [
     54,
     24
    ],
    "knob": [
     32,
     20
    ],
    "knobInset": 2,
    "radioDot": 6
   },
   "pad": {
    "button": 12,
    "label": 6
   },
   "type": {
    "family": "system-ui",
    "body": 13,
    "baseline": {
     "button": 17,
     "box": 12.5
    }
   },
   "focus": {
    "width": 3,
    "gap": 0
   },
   "motion": {
    "switch": 250,
    "brushes": 100,
    "easing": "cubic-bezier(0.25, 0.1, 0.25, 1)"
   }
  }
 },
 "components": {
  "macos_button": {
   "about": "AppKit push button (NSButton, bezel push): 24 high, 6 round, its title in the system font 13. default: the default button (Return), the accent. Sends \"button\" { cmd }.",
   "widget": {
    "size": [
     80,
     24
    ],
    "fit": true,
    "role": "button",
    "focusable": true,
    "state": {
     "dark": false,
     "disabled": false,
     "focused": false,
     "inactive": false,
     "force": "",
     "accent": "",
     "label": "Button",
     "default": false,
     "cmd": ""
    },
    "layers": [
     {
      "svgExpr": "((s, ui, P, KS) => {\n  const room = s.metrics && true ? s.metrics.focus.gap + s.metrics.focus.width : 0\n  if (room) ui = { ...ui, w: ui.w - 2 * room, h: ui.h - 2 * room }\n  \nconst channels = hex => {\n  if (!/^#[0-9a-f]{6}$/i.test(hex)) throw new TypeError('Expected an opaque RGB colour')\n  return [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16))\n}; const luminance = hex => {\n  const c = channels(hex).map(value => { const s = value / 255; return s <= .04045 ? s / 12.92 : ((s + .055) / 1.055) ** 2.4 })\n  return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]\n}; const colourContrast = (a, b) => {\n  const x = luminance(a), y = luminance(b)\n  return (Math.max(x, y) + .05) / (Math.min(x, y) + .05)\n}; const toward = (from, to, share) => {\n  const a = channels(from), b = channels(to)\n  return '#' + a.map((v, i) => Math.round(v + (b[i] - v) * share).toString(16).padStart(2, '0')).join('')\n}; const accessibleAccent = (accent, palette) => {\n  const grounds = [palette.page, palette.face, palette.faceOff]\n  for (let step = 0; step <= 50; step++) {\n    const candidate = toward(accent, palette.text, step / 50)\n    if (colourContrast(candidate, palette.onAccent) >= 4.5\n      && grounds.every(ground => colourContrast(candidate, ground) >= 3)) return candidate\n  }\n  throw new RangeError('The palette has no accessible accent pairing')\n}; const accessibleSelection = (selection, palette) => {\n  for (let step = 0; step <= 50; step++) {\n    const candidate = toward(selection, palette.page, step / 50)\n    if (colourContrast(candidate, palette.text) >= 4.5) return candidate\n  }\n  throw new RangeError('The palette has no accessible selection pairing')\n}\nconst K = s.metrics || KS\nconst T = s.dark === true || s.dark === 'Dark' || s.dark === 'dark' ? P.dark : P.light,\n  A = s.inactive ? null : (s.accent ? (s.metrics ? accessibleAccent(s.accent, T) : s.accent) : T.accent)\nconst st = s.disabled ? 'off' : s.force || (ui.down ? 'pressed' : s.metrics && ui.hover ? 'hover' : 'rest')\nconst M = typeof m === 'object' && m ? m : {}\nconst at = (k, end) => typeof M[k] === 'number' ? M[k] : end\nconst rgba = c => { const v = c.slice(1); return [0, 2, 4, 6].map(i => i < v.length ? parseInt(v.slice(i, i + 2), 16) : 255) }\nconst mix = (a, b, u) => u <= 0 ? a : u >= 1 ? b : '#' + rgba(a).map((x, i) => Math.round(x + (rgba(b)[i] - x) * u).toString(16).padStart(2, '0')).join('')\nconst hex = c => { const v = c.slice(1); return { rgb: '#' + v.slice(0, 6), a: v.length > 6 ? parseInt(v.slice(6, 8), 16) / 255 : 1 } }\nconst fl = c => { const h = hex(c); return 'fill=\"' + h.rgb + '\"' + (h.a < 1 ? ' fill-opacity=\"' + h.a.toFixed(3) + '\"' : '') }\nconst sk = c => { const h = hex(c); return 'stroke=\"' + h.rgb + '\"' + (h.a < 1 ? ' stroke-opacity=\"' + h.a.toFixed(3) + '\"' : '') }\nconst accentA = (a) => A + Math.round(a * 255).toString(16).padStart(2, '0')\nconst rr = (x, y, w, h, r, c) => '<rect x=\"' + x + '\" y=\"' + y + '\" width=\"' + w + '\" height=\"' + h + '\" rx=\"' + r + '\" ' + fl(c) + '/>'\nconst ring = (x, y, w, h, r, c) => '<rect x=\"' + (x + 0.5) + '\" y=\"' + (y + 0.5) + '\" width=\"' + (w - 1) + '\" height=\"' + (h - 1) + '\" rx=\"' + (r - 0.5) + '\" fill=\"none\" ' + sk(c) + '/>'\nconst esc = t => String(t).replace(/&/g, '&amp;').replace(/</g, '&lt;')\nconst rp = (x, y, w, h, r) => 'M' + (x + r) + ' ' + y + 'H' + (x + w - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w) + ' ' + (y + r) + 'V' + (y + h - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w - r) + ' ' + (y + h) + 'H' + (x + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + x + ' ' + (y + h - r) + 'V' + (y + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + r) + ' ' + y + 'Z'\nconst band = (x, y, w, h, r, d, c) => '<path fill-rule=\"evenodd\" d=\"' + rp(x - d, y - d, w + 2 * d, h + 2 * d, r + d) + rp(x, y, w, h, r) + '\" ' + fl(c) + '/>'\n// (as filled bands, not strokes: a stroke's round corners antialiase differently natively and in the browser)\n\nconst txt = (x, y, t, c, anchor) => '<text x=\"' + x + '\" y=\"' + y + '\" font-family=\"' + K.type.family + '\" font-size=\"' + K.type.body + '\"' + (anchor ? ' text-anchor=\"' + anchor + '\"' : '') + ' ' + fl(c) + '>' + esc(t) + '</text>'\nconst mid = h => Math.round((ui.h - h) / 2)\n// the keyboard focus ring: the accent at half, 3 wide, round the control's own shape\nconst focus = (x, y, w, h, r) => {\n  if (!s.focused || s.disabled || s.inactive) return ''\n  const gap = K.focus.gap\n  return band(x - gap, y - gap, w + gap * 2, h + gap * 2, r + gap, K.focus.width, T.focus)\n}\n// a box's face (check box, radio, switch off): the translucent fill by state; on, the accent (pressed darker); inactive, as off\nconst boxFill = on => st === 'off' ? (on && A ? T.accentOff : T.boxOff) : on && A ? (st === 'pressed' ? T.accentDown : A) : st === 'pressed' ? T.boxDown : s.metrics ? T.face : T.box\n;\n  return '<g transform=\"translate(' + room + ' ' + room + ')\">' + ((s, ui, T, A, st, g) => {\n  const W = ui.w, H = g.K.size.button, y = g.mid(H), r = g.K.radius.button, def = !!s.default && A\n  let o = g.rr(0, y, W, H, r, def ? (st === 'off' ? T.accentOff : st === 'pressed' ? T.accentDown : A) : st === 'off' ? T.faceOff : st === 'pressed' || st === 'hover' ? T.faceDown : T.face)\n  o += g.txt(W / 2, y + g.K.type.baseline.button, s.label, def ? T.onAccent : st === 'off' ? T.textOff : T.text, 'middle')\n  if (s.metrics && !def) o += g.ring(0.5, y + 0.5, W - 1, H - 1, r, T.knobEdge)\n  return o + g.focus(0, y, W, H, r)\n})(s, ui, T, A, st, { K, hex, fl, sk, rr, ring, txt, band, at, mix, mid, focus, boxFill }) + '</g>'\n})(s, ui, {\"light\":{\"text\":\"#000000d8\",\"textOff\":\"#00000040\",\"onAccent\":\"#ffffff\",\"page\":\"#ececec\",\"face\":\"#00000014\",\"faceDown\":\"#0000002a\",\"faceOff\":\"#0000000a\",\"box\":\"#00000019\",\"boxDown\":\"#00000026\",\"boxOff\":\"#0000000d\",\"knob\":\"#ffffff\",\"knobOn\":\"#ffffff\",\"knobEdge\":\"#00000026\",\"accent\":\"#0077f9\",\"accentDown\":\"#0062d1\",\"accentOff\":\"#0077f966\",\"focus\":\"#0077f980\"},\"dark\":{\"text\":\"#ffffffd8\",\"textOff\":\"#ffffff40\",\"onAccent\":\"#ffffff\",\"page\":\"#1e1e1e\",\"face\":\"#ffffff17\",\"faceDown\":\"#ffffff30\",\"faceOff\":\"#ffffff0a\",\"box\":\"#ffffff1a\",\"boxDown\":\"#ffffff2e\",\"boxOff\":\"#ffffff0d\",\"knob\":\"#ffffffd8\",\"knobOn\":\"#daecff\",\"knobEdge\":\"#00000040\",\"accent\":\"#067dff\",\"accentDown\":\"#3a96ff\",\"accentOff\":\"#067dff66\",\"focus\":\"#067dff80\"}}, {\"radius\":{\"button\":6,\"box\":4.5,\"switch\":12,\"knob\":10},\"size\":{\"button\":24,\"box\":16,\"switchTrack\":[54,24],\"knob\":[32,20],\"knobInset\":2,\"radioDot\":6},\"pad\":{\"button\":12,\"label\":6},\"type\":{\"family\":\"system-ui\",\"body\":13,\"baseline\":{\"button\":17,\"box\":12.5}},\"focus\":{\"width\":3,\"gap\":0},\"motion\":{\"switch\":250,\"brushes\":100,\"easing\":\"cubic-bezier(0.25, 0.1, 0.25, 1)\"}})"
     }
    ],
    "interaction": "({ click(s) { if (!s.disabled) return { $cmd: \"button\", $args: { cmd: s.cmd || s.label } } } })"
   }
  },
  "macos_check": {
   "about": "AppKit check box (NSButton, checkbox): a 16 box, 4.5 round, the accent and a white check when checked (mixed: a dash), its label 22 in.",
   "widget": {
    "size": [
     100,
     24
    ],
    "fit": true,
    "role": "checkbox",
    "focusable": true,
    "state": {
     "dark": false,
     "disabled": false,
     "focused": false,
     "inactive": false,
     "force": "",
     "accent": "",
     "checked": false,
     "mixed": false,
     "label": ""
    },
    "layers": [
     {
      "svgExpr": "((s, ui, P, KS) => {\n  const room = s.metrics && true ? s.metrics.focus.gap + s.metrics.focus.width : 0\n  if (room) ui = { ...ui, w: ui.w - 2 * room, h: ui.h - 2 * room }\n  \nconst channels = hex => {\n  if (!/^#[0-9a-f]{6}$/i.test(hex)) throw new TypeError('Expected an opaque RGB colour')\n  return [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16))\n}; const luminance = hex => {\n  const c = channels(hex).map(value => { const s = value / 255; return s <= .04045 ? s / 12.92 : ((s + .055) / 1.055) ** 2.4 })\n  return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]\n}; const colourContrast = (a, b) => {\n  const x = luminance(a), y = luminance(b)\n  return (Math.max(x, y) + .05) / (Math.min(x, y) + .05)\n}; const toward = (from, to, share) => {\n  const a = channels(from), b = channels(to)\n  return '#' + a.map((v, i) => Math.round(v + (b[i] - v) * share).toString(16).padStart(2, '0')).join('')\n}; const accessibleAccent = (accent, palette) => {\n  const grounds = [palette.page, palette.face, palette.faceOff]\n  for (let step = 0; step <= 50; step++) {\n    const candidate = toward(accent, palette.text, step / 50)\n    if (colourContrast(candidate, palette.onAccent) >= 4.5\n      && grounds.every(ground => colourContrast(candidate, ground) >= 3)) return candidate\n  }\n  throw new RangeError('The palette has no accessible accent pairing')\n}; const accessibleSelection = (selection, palette) => {\n  for (let step = 0; step <= 50; step++) {\n    const candidate = toward(selection, palette.page, step / 50)\n    if (colourContrast(candidate, palette.text) >= 4.5) return candidate\n  }\n  throw new RangeError('The palette has no accessible selection pairing')\n}\nconst K = s.metrics || KS\nconst T = s.dark === true || s.dark === 'Dark' || s.dark === 'dark' ? P.dark : P.light,\n  A = s.inactive ? null : (s.accent ? (s.metrics ? accessibleAccent(s.accent, T) : s.accent) : T.accent)\nconst st = s.disabled ? 'off' : s.force || (ui.down ? 'pressed' : s.metrics && ui.hover ? 'hover' : 'rest')\nconst M = typeof m === 'object' && m ? m )OOIDGETKIT",
R"OOIDGETKIT(: {}\nconst at = (k, end) => typeof M[k] === 'number' ? M[k] : end\nconst rgba = c => { const v = c.slice(1); return [0, 2, 4, 6].map(i => i < v.length ? parseInt(v.slice(i, i + 2), 16) : 255) }\nconst mix = (a, b, u) => u <= 0 ? a : u >= 1 ? b : '#' + rgba(a).map((x, i) => Math.round(x + (rgba(b)[i] - x) * u).toString(16).padStart(2, '0')).join('')\nconst hex = c => { const v = c.slice(1); return { rgb: '#' + v.slice(0, 6), a: v.length > 6 ? parseInt(v.slice(6, 8), 16) / 255 : 1 } }\nconst fl = c => { const h = hex(c); return 'fill=\"' + h.rgb + '\"' + (h.a < 1 ? ' fill-opacity=\"' + h.a.toFixed(3) + '\"' : '') }\nconst sk = c => { const h = hex(c); return 'stroke=\"' + h.rgb + '\"' + (h.a < 1 ? ' stroke-opacity=\"' + h.a.toFixed(3) + '\"' : '') }\nconst accentA = (a) => A + Math.round(a * 255).toString(16).padStart(2, '0')\nconst rr = (x, y, w, h, r, c) => '<rect x=\"' + x + '\" y=\"' + y + '\" width=\"' + w + '\" height=\"' + h + '\" rx=\"' + r + '\" ' + fl(c) + '/>'\nconst ring = (x, y, w, h, r, c) => '<rect x=\"' + (x + 0.5) + '\" y=\"' + (y + 0.5) + '\" width=\"' + (w - 1) + '\" height=\"' + (h - 1) + '\" rx=\"' + (r - 0.5) + '\" fill=\"none\" ' + sk(c) + '/>'\nconst esc = t => String(t).replace(/&/g, '&amp;').replace(/</g, '&lt;')\nconst rp = (x, y, w, h, r) => 'M' + (x + r) + ' ' + y + 'H' + (x + w - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w) + ' ' + (y + r) + 'V' + (y + h - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w - r) + ' ' + (y + h) + 'H' + (x + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + x + ' ' + (y + h - r) + 'V' + (y + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + r) + ' ' + y + 'Z'\nconst band = (x, y, w, h, r, d, c) => '<path fill-rule=\"evenodd\" d=\"' + rp(x - d, y - d, w + 2 * d, h + 2 * d, r + d) + rp(x, y, w, h, r) + '\" ' + fl(c) + '/>'\n// (as filled bands, not strokes: a stroke's round corners antialiase differently natively and in the browser)\n\nconst txt = (x, y, t, c, anchor) => '<text x=\"' + x + '\" y=\"' + y + '\" font-family=\"' + K.type.family + '\" font-size=\"' + K.type.body + '\"' + (anchor ? ' text-anchor=\"' + anchor + '\"' : '') + ' ' + fl(c) + '>' + esc(t) + '</text>'\nconst mid = h => Math.round((ui.h - h) / 2)\n// the keyboard focus ring: the accent at half, 3 wide, round the control's own shape\nconst focus = (x, y, w, h, r) => {\n  if (!s.focused || s.disabled || s.inactive) return ''\n  const gap = K.focus.gap\n  return band(x - gap, y - gap, w + gap * 2, h + gap * 2, r + gap, K.focus.width, T.focus)\n}\n// a box's face (check box, radio, switch off): the translucent fill by state; on, the accent (pressed darker); inactive, as off\nconst boxFill = on => st === 'off' ? (on && A ? T.accentOff : T.boxOff) : on && A ? (st === 'pressed' ? T.accentDown : A) : st === 'pressed' ? T.boxDown : s.metrics ? T.face : T.box\n;\n  return '<g transform=\"translate(' + room + ' ' + room + ')\">' + ((s, ui, T, A, st, g) => {\n  const B = g.K.size.box, y = g.mid(B), on = !!s.checked || !!s.mixed\n  let o = g.rr(0, y, B, B, g.K.radius.box, g.boxFill(on))\n  if (s.metrics && !on) o += g.ring(0.5, y + 0.5, B - 1, B - 1, g.K.radius.box, T.box)\n  const ink = A ? T.onAccent : T.text\n  if (s.mixed) o += g.rr(B / 4, y + B / 2 - 1, B / 2, 2, 1, ink)\n  else if (s.checked) o += '<path d=\"M' + B / 4 + ' ' + (y + B * 8.5 / 16) + 'l' + B * 2.8 / 16 + ' ' + B * 2.8 / 16 + 'L' + B * 12 / 16 + ' ' + (y + B * 4.8 / 16) + '\" fill=\"none\" stroke-width=\"' + (s.metrics ? 2 : 1.8) + '\" stroke-linecap=\"round\" stroke-linejoin=\"round\" ' + g.sk(ink) + '/>'\n  if (s.label) o += g.txt(B + g.K.pad.label, y + g.K.type.baseline.box, s.label, st === 'off' ? T.textOff : T.text)\n  return o + g.focus(0, y, B, B, g.K.radius.box)\n})(s, ui, T, A, st, { K, hex, fl, sk, rr, ring, txt, band, at, mix, mid, focus, boxFill }) + '</g>'\n})(s, ui, {\"light\":{\"text\":\"#000000d8\",\"textOff\":\"#00000040\",\"onAccent\":\"#ffffff\",\"page\":\"#ececec\",\"face\":\"#00000014\",\"faceDown\":\"#0000002a\",\"faceOff\":\"#0000000a\",\"box\":\"#00000019\",\"boxDown\":\"#00000026\",\"boxOff\":\"#0000000d\",\"knob\":\"#ffffff\",\"knobOn\":\"#ffffff\",\"knobEdge\":\"#00000026\",\"accent\":\"#0077f9\",\"accentDown\":\"#0062d1\",\"accentOff\":\"#0077f966\",\"focus\":\"#0077f980\"},\"dark\":{\"text\":\"#ffffffd8\",\"textOff\":\"#ffffff40\",\"onAccent\":\"#ffffff\",\"page\":\"#1e1e1e\",\"face\":\"#ffffff17\",\"faceDown\":\"#ffffff30\",\"faceOff\":\"#ffffff0a\",\"box\":\"#ffffff1a\",\"boxDown\":\"#ffffff2e\",\"boxOff\":\"#ffffff0d\",\"knob\":\"#ffffffd8\",\"knobOn\":\"#daecff\",\"knobEdge\":\"#00000040\",\"accent\":\"#067dff\",\"accentDown\":\"#3a96ff\",\"accentOff\":\"#067dff66\",\"focus\":\"#067dff80\"}}, {\"radius\":{\"button\":6,\"box\":4.5,\"switch\":12,\"knob\":10},\"size\":{\"button\":24,\"box\":16,\"switchTrack\":[54,24],\"knob\":[32,20],\"knobInset\":2,\"radioDot\":6},\"pad\":{\"button\":12,\"label\":6},\"type\":{\"family\":\"system-ui\",\"body\":13,\"baseline\":{\"button\":17,\"box\":12.5}},\"focus\":{\"width\":3,\"gap\":0},\"motion\":{\"switch\":250,\"brushes\":100,\"easing\":\"cubic-bezier(0.25, 0.1, 0.25, 1)\"}})"
     }
    ],
    "interaction": "({ click(s) { if (s.disabled) return; const c = !s.checked; return { checked: c, mixed: false, $cmd: \"toggled\", $args: { checked: c } } } })"
   }
  },
  "macos_radio": {
   "about": "AppKit radio button (NSButton, radio): a 16 circle, the accent and a white dot of 6 when on, its label 22 in.",
   "widget": {
    "size": [
     100,
     24
    ],
    "fit": true,
    "role": "radio",
    "focusable": true,
    "state": {
     "dark": false,
     "disabled": false,
     "focused": false,
     "inactive": false,
     "force": "",
     "accent": "",
     "checked": false,
     "label": ""
    },
    "layers": [
     {
      "svgExpr": "((s, ui, P, KS) => {\n  const room = s.metrics && true ? s.metrics.focus.gap + s.metrics.focus.width : 0\n  if (room) ui = { ...ui, w: ui.w - 2 * room, h: ui.h - 2 * room }\n  \nconst channels = hex => {\n  if (!/^#[0-9a-f]{6}$/i.test(hex)) throw new TypeError('Expected an opaque RGB colour')\n  return [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16))\n}; const luminance = hex => {\n  const c = channels(hex).map(value => { const s = value / 255; return s <= .04045 ? s / 12.92 : ((s + .055) / 1.055) ** 2.4 })\n  return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]\n}; const colourContrast = (a, b) => {\n  const x = luminance(a), y = luminance(b)\n  return (Math.max(x, y) + .05) / (Math.min(x, y) + .05)\n}; const toward = (from, to, share) => {\n  const a = channels(from), b = channels(to)\n  return '#' + a.map((v, i) => Math.round(v + (b[i] - v) * share).toString(16).padStart(2, '0')).join('')\n}; const accessibleAccent = (accent, palette) => {\n  const grounds = [palette.page, palette.face, palette.faceOff]\n  for (let step = 0; step <= 50; step++) {\n    const candidate = toward(accent, palette.text, step / 50)\n    if (colourContrast(candidate, palette.onAccent) >= 4.5\n      && grounds.every(ground => colourContrast(candidate, ground) >= 3)) return candidate\n  }\n  throw new RangeError('The palette has no accessible accent pairing')\n}; const accessibleSelection = (selection, palette) => {\n  for (let step = 0; step <= 50; step++) {\n    const candidate = toward(selection, palette.page, step / 50)\n    if (colourContrast(candidate, palette.text) >= 4.5) return candidate\n  }\n  throw new RangeError('The palette has no accessible selection pairing')\n}\nconst K = s.metrics || KS\nconst T = s.dark === true || s.dark === 'Dark' || s.dark === 'dark' ? P.dark : P.light,\n  A = s.inactive ? null : (s.accent ? (s.metrics ? accessibleAccent(s.accent, T) : s.accent) : T.accent)\nconst st = s.disabled ? 'off' : s.force || (ui.down ? 'pressed' : s.metrics && ui.hover ? 'hover' : 'rest')\nconst M = typeof m === 'object' && m ? m : {}\nconst at = (k, end) => typeof M[k] === 'number' ? M[k] : end\nconst rgba = c => { const v = c.slice(1); return [0, 2, 4, 6].map(i => i < v.length ? parseInt(v.slice(i, i + 2), 16) : 255) }\nconst mix = (a, b, u) => u <= 0 ? a : u >= 1 ? b : '#' + rgba(a).map((x, i) => Math.round(x + (rgba(b)[i] - x) * u).toString(16).padStart(2, '0')).join('')\nconst hex = c => { const v = c.slice(1); return { rgb: '#' + v.slice(0, 6), a: v.length > 6 ? parseInt(v.slice(6, 8), 16) / 255 : 1 } }\nconst fl = c => { const h = hex(c); return 'fill=\"' + h.rgb + '\"' + (h.a < 1 ? ' fill-opacity=\"' + h.a.toFixed(3) + '\"' : '') }\nconst sk = c => { const h = hex(c); return 'stroke=\"' + h.rgb + '\"' + (h.a < 1 ? ' stroke-opacity=\"' + h.a.toFixed(3) + '\"' : '') }\nconst accentA = (a) => A + Math.round(a * 255).toString(16).padStart(2, '0')\nconst rr = (x, y, w, h, r, c) => '<rect x=\"' + x + '\" y=\"' + y + '\" width=\"' + w + '\" height=\"' + h + '\" rx=\"' + r + '\" ' + fl(c) + '/>'\nconst ring = (x, y, w, h, r, c) => '<rect x=\"' + (x + 0.5) + '\" y=\"' + (y + 0.5) + '\" width=\"' + (w - 1) + '\" height=\"' + (h - 1) + '\" rx=\"' + (r - 0.5) + '\" fill=\"none\" ' + sk(c) + '/>'\nconst esc = t => String(t).replace(/&/g, '&amp;').replace(/</g, '&lt;')\nconst rp = (x, y, w, h, r) => 'M' + (x + r) + ' ' + y + 'H' + (x + w - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w) + ' ' + (y + r) + 'V' + (y + h - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w - r) + ' ' + (y + h) + 'H' + (x + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + x + ' ' + (y + h - r) + 'V' + (y + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + r) + ' ' + y + 'Z'\nconst band = (x, y, w, h, r, d, c) => '<path fill-rule=\"evenodd\" d=\"' + rp(x - d, y - d, w + 2 * d, h + 2 * d, r + d) + rp(x, y, w, h, r) + '\" ' + fl(c) + '/>'\n// (as filled bands, not strokes: a stroke's round corners antialiase differently natively and in the browser)\n\nconst txt = (x, y, t, c, anchor) => '<text x=\"' + x + '\" y=\"' + y + '\" font-family=\"' + K.type.family + '\" font-size=\"' + K.type.body + '\"' + (anchor ? ' text-anchor=\"' + anchor + '\"' : '') + ' ' + fl(c) + '>' + esc(t) + '</text>'\nconst mid = h => Math.round((ui.h - h) / 2)\n// the keyboard focus ring: the accent at half, 3 wide, round the control's own shape\nconst focus = (x, y, w, h, r) => {\n  if (!s.focused || s.disabled || s.inactive) return ''\n  const gap = K.focus.gap\n  return band(x - gap, y - gap, w + gap * 2, h + gap * 2, r + gap, K.focus.width, T.focus)\n}\n// a box's face (check box, radio, switch off): the translucent fill by state; on, the accent (pressed darker); inactive, as off\nconst boxFill = on => st === 'off' ? (on && A ? T.accentOff : T.boxOff) : on && A ? (st === 'pressed' ? T.accentDown : A) : st === 'pressed' ? T.boxDown : s.metrics ? T.face : T.box\n;\n  return '<g transform=\"translate(' + room + ' ' + room + ')\">' + ((s, ui, T, A, st, g) => {\n  const B = g.K.size.box, y = g.mid(B), on = !!s.checked\n  let o = '<circle cx=\"' + B / 2 + '\" cy=\"' + (y + B / 2) + '\" r=\"' + B / 2 + '\" ' + g.fl(g.boxFill(on)) + '/>'\n  if (s.metrics && !on) o += g.ring(0.5, y + 0.5, B - 1, B - 1, B / 2, T.box)\n  if (on) o += '<circle cx=\"' + B / 2 + '\" cy=\"' + (y + B / 2) + '\" r=\"' + g.K.size.radioDot / 2 + '\" ' + g.fl(A ? T.onAccent : T.text) + '/>'\n  if (s.label) o += g.txt(B + g.K.pad.label, y + g.K.type.baseline.box, s.label, st === 'off' ? T.textOff : T.text)\n  return o + g.focus(0, y, B, B, B / 2)\n})(s, ui, T, A, st, { K, hex, fl, sk, rr, ring, txt, band, at, mix, mid, focus, boxFill }) + '</g>'\n})(s, ui, {\"light\":{\"text\":\"#000000d8\",\"textOff\":\"#00000040\",\"onAccent\":\"#ffffff\",\"page\":\"#ececec\",\"face\":\"#00000014\",\"faceDown\":\"#0000002a\",\"faceOff\":\"#0000000a\",\"box\":\"#00000019\",\"boxDown\":\"#00000026\",\"boxOff\":\"#0000000d\",\"knob\":\"#ffffff\",\"knobOn\":\"#ffffff\",\"knobEdge\":\"#00000026\",\"accent\":\"#0077f9\",\"accentDown\":\"#0062d1\",\"accentOff\":\"#0077f966\",\"focus\":\"#0077f980\"},\"dark\":{\"text\":\"#ffffffd8\",\"textOff\":\"#ffffff40\",\"onAccent\":\"#ffffff\",\"page\":\"#1e1e1e\",\"face\":\"#ffffff17\",\"faceDown\":\"#ffffff30\",\"faceOf)OOIDGETKIT",
R"OOIDGETKIT(f\":\"#ffffff0a\",\"box\":\"#ffffff1a\",\"boxDown\":\"#ffffff2e\",\"boxOff\":\"#ffffff0d\",\"knob\":\"#ffffffd8\",\"knobOn\":\"#daecff\",\"knobEdge\":\"#00000040\",\"accent\":\"#067dff\",\"accentDown\":\"#3a96ff\",\"accentOff\":\"#067dff66\",\"focus\":\"#067dff80\"}}, {\"radius\":{\"button\":6,\"box\":4.5,\"switch\":12,\"knob\":10},\"size\":{\"button\":24,\"box\":16,\"switchTrack\":[54,24],\"knob\":[32,20],\"knobInset\":2,\"radioDot\":6},\"pad\":{\"button\":12,\"label\":6},\"type\":{\"family\":\"system-ui\",\"body\":13,\"baseline\":{\"button\":17,\"box\":12.5}},\"focus\":{\"width\":3,\"gap\":0},\"motion\":{\"switch\":250,\"brushes\":100,\"easing\":\"cubic-bezier(0.25, 0.1, 0.25, 1)\"}})"
     }
    ],
    "interaction": "({ click(s) { if (s.disabled || s.checked) return; return { checked: true, $cmd: \"picked\", $args: {} } } })"
   }
  },
  "macos_switch": {
   "about": "AppKit switch (NSSwitch): a 54 x 24 track, 12 round, the accent when on; its knob a 32 x 20 pill 2 in, sliding over 250 ms.",
   "widget": {
    "size": [
     54,
     24
    ],
    "fit": true,
    "role": "switch",
    "focusable": true,
    "state": {
     "dark": false,
     "disabled": false,
     "focused": false,
     "inactive": false,
     "force": "",
     "accent": "",
     "checked": false
    },
    "motions": {
     "slide": {
      "follow": "s.checked ? 1 : 0",
      "duration": 250,
      "easing": "cubic-bezier(0.25, 0.1, 0.25, 1)"
     }
    },
    "layers": [
     {
      "svgExpr": "((s, ui, P, KS) => {\n  const room = s.metrics && false ? s.metrics.focus.gap + s.metrics.focus.width : 0\n  if (room) ui = { ...ui, w: ui.w - 2 * room, h: ui.h - 2 * room }\n  \nconst channels = hex => {\n  if (!/^#[0-9a-f]{6}$/i.test(hex)) throw new TypeError('Expected an opaque RGB colour')\n  return [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16))\n}; const luminance = hex => {\n  const c = channels(hex).map(value => { const s = value / 255; return s <= .04045 ? s / 12.92 : ((s + .055) / 1.055) ** 2.4 })\n  return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]\n}; const colourContrast = (a, b) => {\n  const x = luminance(a), y = luminance(b)\n  return (Math.max(x, y) + .05) / (Math.min(x, y) + .05)\n}; const toward = (from, to, share) => {\n  const a = channels(from), b = channels(to)\n  return '#' + a.map((v, i) => Math.round(v + (b[i] - v) * share).toString(16).padStart(2, '0')).join('')\n}; const accessibleAccent = (accent, palette) => {\n  const grounds = [palette.page, palette.face, palette.faceOff]\n  for (let step = 0; step <= 50; step++) {\n    const candidate = toward(accent, palette.text, step / 50)\n    if (colourContrast(candidate, palette.onAccent) >= 4.5\n      && grounds.every(ground => colourContrast(candidate, ground) >= 3)) return candidate\n  }\n  throw new RangeError('The palette has no accessible accent pairing')\n}; const accessibleSelection = (selection, palette) => {\n  for (let step = 0; step <= 50; step++) {\n    const candidate = toward(selection, palette.page, step / 50)\n    if (colourContrast(candidate, palette.text) >= 4.5) return candidate\n  }\n  throw new RangeError('The palette has no accessible selection pairing')\n}\nconst K = s.metrics || KS\nconst T = s.dark === true || s.dark === 'Dark' || s.dark === 'dark' ? P.dark : P.light,\n  A = s.inactive ? null : (s.accent ? (s.metrics ? accessibleAccent(s.accent, T) : s.accent) : T.accent)\nconst st = s.disabled ? 'off' : s.force || (ui.down ? 'pressed' : s.metrics && ui.hover ? 'hover' : 'rest')\nconst M = typeof m === 'object' && m ? m : {}\nconst at = (k, end) => typeof M[k] === 'number' ? M[k] : end\nconst rgba = c => { const v = c.slice(1); return [0, 2, 4, 6].map(i => i < v.length ? parseInt(v.slice(i, i + 2), 16) : 255) }\nconst mix = (a, b, u) => u <= 0 ? a : u >= 1 ? b : '#' + rgba(a).map((x, i) => Math.round(x + (rgba(b)[i] - x) * u).toString(16).padStart(2, '0')).join('')\nconst hex = c => { const v = c.slice(1); return { rgb: '#' + v.slice(0, 6), a: v.length > 6 ? parseInt(v.slice(6, 8), 16) / 255 : 1 } }\nconst fl = c => { const h = hex(c); return 'fill=\"' + h.rgb + '\"' + (h.a < 1 ? ' fill-opacity=\"' + h.a.toFixed(3) + '\"' : '') }\nconst sk = c => { const h = hex(c); return 'stroke=\"' + h.rgb + '\"' + (h.a < 1 ? ' stroke-opacity=\"' + h.a.toFixed(3) + '\"' : '') }\nconst accentA = (a) => A + Math.round(a * 255).toString(16).padStart(2, '0')\nconst rr = (x, y, w, h, r, c) => '<rect x=\"' + x + '\" y=\"' + y + '\" width=\"' + w + '\" height=\"' + h + '\" rx=\"' + r + '\" ' + fl(c) + '/>'\nconst ring = (x, y, w, h, r, c) => '<rect x=\"' + (x + 0.5) + '\" y=\"' + (y + 0.5) + '\" width=\"' + (w - 1) + '\" height=\"' + (h - 1) + '\" rx=\"' + (r - 0.5) + '\" fill=\"none\" ' + sk(c) + '/>'\nconst esc = t => String(t).replace(/&/g, '&amp;').replace(/</g, '&lt;')\nconst rp = (x, y, w, h, r) => 'M' + (x + r) + ' ' + y + 'H' + (x + w - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w) + ' ' + (y + r) + 'V' + (y + h - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w - r) + ' ' + (y + h) + 'H' + (x + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + x + ' ' + (y + h - r) + 'V' + (y + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + r) + ' ' + y + 'Z'\nconst band = (x, y, w, h, r, d, c) => '<path fill-rule=\"evenodd\" d=\"' + rp(x - d, y - d, w + 2 * d, h + 2 * d, r + d) + rp(x, y, w, h, r) + '\" ' + fl(c) + '/>'\n// (as filled bands, not strokes: a stroke's round corners antialiase differently natively and in the browser)\n\nconst txt = (x, y, t, c, anchor) => '<text x=\"' + x + '\" y=\"' + y + '\" font-family=\"' + K.type.family + '\" font-size=\"' + K.type.body + '\"' + (anchor ? ' text-anchor=\"' + anchor + '\"' : '') + ' ' + fl(c) + '>' + esc(t) + '</text>'\nconst mid = h => Math.round((ui.h - h) / 2)\n// the keyboard focus ring: the accent at half, 3 wide, round the control's own shape\nconst focus = (x, y, w, h, r) => {\n  if (!s.focused || s.disabled || s.inactive) return ''\n  const gap = K.focus.gap\n  return band(x - gap, y - gap, w + gap * 2, h + gap * 2, r + gap, K.focus.width, T.focus)\n}\n// a box's face (check box, radio, switch off): the translucent fill by state; on, the accent (pressed darker); inactive, as off\nconst boxFill = on => st === 'off' ? (on && A ? T.accentOff : T.boxOff) : on && A ? (st === 'pressed' ? T.accentDown : A) : st === 'pressed' ? T.boxDown : s.metrics ? T.face : T.box\n;\n  return '<g transform=\"translate(' + room + ' ' + room + ')\">' + ((s, ui, T, A, st, g) => {\n  const [TW, TH] = g.K.size.switchTrack, [KW, KH] = g.K.size.knob, i = g.K.size.knobInset, y = g.mid(TH)\n  const slide = g.at('slide', s.checked ? 1 : 0)\n  const off = g.boxFill(false), on = g.boxFill(true)\n  let o = g.rr(0, y, TW, TH, g.K.radius.switch, A ? g.mix(off, on, slide) : off)\n  const kx = i + (TW - KW - 2 * i) * slide\n  o += g.rr(kx, y + i, KW, KH, g.K.radius.knob, A ? g.mix(T.knob, T.knobOn, slide) : T.knob)\n  return o + g.focus(0, y, TW, TH, g.K.radius.switch)\n})(s, ui, T, A, st, { K, hex, fl, sk, rr, ring, txt, band, at, mix, mid, focus, boxFill }) + '</g>'\n})(s, ui, {\"light\":{\"text\":\"#000000d8\",\"textOff\":\"#00000040\",\"onAccent\":\"#ffffff\",\"page\":\"#ececec\",\"face\":\"#00000014\",\"faceDown\":\"#0000002a\",\"faceOff\":\"#0000000a\",\"box\":\"#00000019\",\"boxDown\":\"#00000026\",\"boxOff\":\"#0000000d\",\"knob\":\"#ffffff\",\"knobOn\":\"#ffffff\",\"knobEdge\":\"#00000026\",\"accent\":\"#0077f9\",\"accentDown\":\"#0062d1\",\"accentOff\":\"#0077f966\",\"focus\":\"#0077f980\"},\"dark\":{\"text\":\"#ffffffd8\",\"textOff\":\"#ffffff40\",\"onAccent\":\"#ffffff\",\"page\":\"#1e1e1e\",\"face\":\"#ffffff17\",\"faceDown\":\"#ffffff30\",\"faceOff\":\"#ffffff0a\",\"box\":\"#ffffff1a\",\"boxDown\":\"#ffffff2e\",\"boxOff\":\"#ffffff0d\",\"knob\":\"#ffffffd8\",\"knobOn\":\"#daecff\",\"knobEdge\":\"#00000040\",\"accent\":\"#067dff\",\"accentDown\":\"#3a96ff\",\"accentOff\":\"#067dff66\",\"focus\":\"#067dff80\"}}, {\"radius\":{\"button\":6,\"box\":4.5,\"switch\":12,\"knob\":10},\"size\":{\"button\":24,\"box\":16,\"switchTrack\":[54,24],\"knob\":[32,20],\"knobInset\":2,\"radioDot\":6},\"pad\":{\"button\":12,\"label\":6},\"type\":{\"family\":\"system-ui\",\"body\":13,\"baseline\":{\"button\":17,\"box\":12.5}},\"focus\":{\"width\":3,\"gap\":0},\"motion\":{\"switch\":250,\"brushes\":100,\"easing\":\"cubic-bezier(0.25, 0.1, 0.25, 1)\"}})"
     }
    ],
    "interaction": "({ click(s) { if (s.disabled) return; const c = !s.checked; return { checked: c, $cmd: \"toggled\", $args: { checked: c } } } })"
   }
  }
 }
})OOIDGETKIT",
