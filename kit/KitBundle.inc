// made by kit/build.mjs from its components - edit those, not this
R"OOIDGETKIT({
 "name": "ooidget-chrome",
 "about": "Window chrome, toolbars and buttons as Ooidget components: the same on the web and natively.",
 "components": {
  "chrome_header": {
   "about": "A frameless window's header, 48 high: a gradient, a dark line along its foot and the caption buttons at its right (minimise, maximise or restore, close - red under the pointer). Anything of it not a button drags the window; the app's own controls go over it as children.",
   "widget": {
    "size": [
     640,
     48
    ],
    "fit": true,
    "state": {
     "zoomed": false,
     "canMaximise": true,
     "edge": true,
     "ink": "#ece8f4"
    },
    "regions": {
     "caption": {
      "r": 0,
      "t": 0,
      "w": 138,
      "b": 0
     },
     "drag": {
      "l": 0,
      "t": 0,
      "r": 138,
      "b": 0
     }
    },
    "layers": [
     {
      "shape": "rect",
      "frame": {
       "l": 0,
       "t": 0,
       "r": 0,
       "h": 48
      },
      "effects": [
       {
        "type": "fill",
        "linear": {
         "angle": 180,
         "stops": [
          [
           0,
           "#24212c"
          ],
          [
           1,
           "#1a1820"
          ]
         ]
        }
       }
      ]
     },
     {
      "shape": "rect",
      "frame": {
       "l": 0,
       "t": 47,
       "r": 0,
       "h": 1
      },
      "effects": [
       {
        "type": "fill",
        "color": "#000000",
        "opacity": 0.5
       }
      ]
     },
     {
      "svgExpr": "((s, ui) => {\r\n  const W = ui.w, n = s.canMaximise ? 3 : 2, ink = s.ink\r\n  const over = ui.hover && ui.px != null && ui.px >= W - 46 * n && ui.py >= 0 && ui.py < 48 ? Math.min(n - 1, Math.floor((ui.px - (W - 46 * n)) / 46)) : -1\r\n  let o = ''\r\n  if (s.edge) o += `<rect x=\"${W - 1}\" y=\"0\" width=\"1\" height=\"48\" fill=\"#000000\" fill-opacity=\"0.35\"/>`\r\n  for (let slot = 0; slot < n; slot++) {\r\n    const kind = slot === n - 1 ? 'close' : slot === 0 ? 'minimise' : 'maximise', bx = W - 46 * (n - slot)\r\n    if (over === slot) o += kind === 'close' ? `<rect x=\"${bx}\" y=\"0\" width=\"46\" height=\"48\" fill=\"#f2566c\" fill-opacity=\"0.8\"/>` : `<rect x=\"${bx}\" y=\"0\" width=\"46\" height=\"48\" fill=\"#ffffff\" fill-opacity=\"0.08\"/>`\r\n    if (kind === 'maximise') {   // (drawn: a tad taller than close's x; its square's edges on whole pixels, 2 thick - as Canvas::outline snaps them)\r\n      const qx = bx + 18, qy = 19\r\n      if (!s.zoomed) o += `<rect x=\"${qx + 1}\" y=\"${qy + 1}\" width=\"8\" height=\"8\" rx=\"1.5\" fill=\"none\" stroke=\"${ink}\" stroke-width=\"2\"/>`\r\n      else o += `<rect x=\"${qx + 1}\" y=\"${qy + 3}\" width=\"6\" height=\"6\" rx=\"0.75\" fill=\"none\" stroke=\"${ink}\" stroke-width=\"2\"/>` +\r\n        `<path d=\"M${qx + 2.75} ${qy + 2}L${qx + 2.75} ${qy + 0.75}L${qx + 9.25} ${qy + 0.75}L${qx + 9.25} ${qy + 7.25}L${qx + 8} ${qy + 7.25}\" fill=\"none\" stroke=\"${ink}\" stroke-width=\"1.5\"/>`\r\n    } else {   // (Lucide's minus and x, 18 across)\r\n      const d = kind === 'close' ? 'M18 6 6 18M6 6l12 12' : 'M5 12h14'\r\n      o += `<path transform=\"translate(${bx + 14} 15) scale(0.75)\" d=\"${d}\" fill=\"none\" stroke=\"${ink}\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>`\r\n    }\r\n  }\r\n  return o\r\n})(s, ui)"
     }
    ],
    "interaction": "({ click(s, ui) { const n = s.canMaximise ? 3 : 2; if (ui.px == null || ui.px < ui.w - 46 * n) return; const slot = Math.min(n - 1, Math.floor((ui.px - (ui.w - 46 * n)) / 46)); return { $cmd: slot === n - 1 ? 'window.close' : slot === 0 ? 'window.minimise' : 'window.maximise' } } })"
   }
  },
  "chrome_separator": {
   "about": "A group separator in a toolbar: three small dots, one above the other.",
   "widget": {
    "size": [
     8,
     48
    ],
    "fit": true,
    "layers": [
     {
      "svg": "<circle cx=\"4\" cy=\"19\" r=\"1.3\" fill=\"#8a8794\" fill-opacity=\"0.55\"/><circle cx=\"4\" cy=\"24\" r=\"1.3\" fill=\"#8a8794\" fill-opacity=\"0.55\"/><circle cx=\"4\" cy=\"29\" r=\"1.3\" fill=\"#8a8794\" fill-opacity=\"0.55\"/>"
     }
    ]
   }
  },
  "chrome_hatch": {
   "about": "A hatched spacer: the room between a toolbar's groups, faint diagonals fading in and out at its ends. The window is dragged by it.",
   "widget": {
    "size": [
     120,
     48
    ],
    "fit": true,
    "regions": {
     "drag": {
      "l": 0,
      "t": 0,
      "r": 0,
      "b": 0
     }
    },
    "layers": [
     {
      "svgExpr": "((s, ui) => {\r\n  const w = ui.w, h = ui.h; if (w < 12) return ''\r\n  let o = ''\r\n  for (let hx = -h; hx < w; hx += 7) {   // (faint diagonals, fading in and out at its ends)\r\n    const mid = hx + h / 2, edge = Math.min(mid, w - mid), a = 0.08 * Math.min(1, Math.max(0, edge / 40))\r\n    if (a <= 0.002) continue\r\n    const t0 = Math.max(0, -hx / h), t1 = Math.min(1, (w - hx) / h); if (t1 <= t0) continue\r\n    o += `<line x1=\"${hx + t0 * h}\" y1=\"${h - t0 * h}\" x2=\"${hx + t1 * h}\" y2=\"${h - t1 * h}\" stroke=\"#ffffff\" stroke-opacity=\"${a}\" stroke-width=\"1\"/>`\r\n  }\r\n  return o\r\n})(s, ui)"
     }
    ]
   }
  },
  "kit_button": {
   "about": "A button: flat in a window (no face until the pointer is over it, then the raised face; on shows in its ink), a gray face in a dialog (dialog), blue as a dialog's main action (primary). An icon (Lucide path data, 24 units) or a label. Clicking it sends its cmd to the host.",
   "widget": {
    "size": [
     36,
     32
    ],
    "fit": true,
    "state": {
     "icon": "",
     "label": "",
     "cmd": "",
     "active": false,
     "enabled": true,
     "primary": false,
     "dialog": false,
     "accent": "#ffffff"
    },
    "layers": [
     {
      "svgExpr": "((s, ui) => {\r\n  const w = ui.w, h = ui.h, on = !!s.enabled, hover = ui.hover && on\r\n  let o = ''\r\n  if (s.primary) o += `<rect x=\"0\" y=\"0\" width=\"${w}\" height=\"${h}\" rx=\"6\" fill=\"${!on ? '#2a3a5c' : hover ? '#4580f0' : '#2f6fe8'}\"/>`\r\n  else if (s.dialog) o += `<rect x=\"0\" y=\"0\" width=\"${w}\" height=\"${h}\" rx=\"6\" fill=\"#ffffff\" fill-opacity=\"${!on ? 0.04 : hover ? 0.14 : 0.08}\"/><rect x=\"0.5\" y=\"0.5\" width=\"${w - 1}\" height=\"${h - 1}\" rx=\"6\" fill=\"none\" stroke=\"#ffffff\" stroke-opacity=\"0.08\"/>`\r\n  else if (hover) {   // (the raised face, fitted to the original art: a dark ring, a lavender sheet, three rim bands)\r\n    const F = s.active ? { aTop: 0.055, aBottom: 0.14, f: 0.09, band: [[0.07, 0.08, 0.07, 1], [0.04, 0.03, 0.04, 1], [0.07, 0, 0.065, 1]] }\r\n      : { aTop: 0.1038, aBottom: 0.0412, f: 0.1687, band: [[0.1775, 0.0725, 0.0725, 0.3125], [0.0925, 0.035, 0.035, 0.15], [0.0125, 0.015, 0.015, 0.4625]] }\r\n    const k = h / 40, R = 12 * k, ring = 2 * k, br = R - ring, id = `kitface${s.active ? 1 : 0}_${Math.round(h * 10)}`\r\n    const rim = c => Math.round(0xe9 * c) + ',' + Math.round(0xe7 * c) + ',' + Math.round(0xef * c)\r\n    o += `<rect x=\"${ring / 2}\" y=\"${ring / 2}\" width=\"${w - ring}\" height=\"${h - ring}\" rx=\"${R - ring / 2}\" fill=\"none\" stroke=\"#000000\" stroke-opacity=\"0.2\" stroke-width=\"${ring}\"/>`\r\n    o += `<linearGradient id=\"${id}s\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"${ring}\" x2=\"0\" y2=\"${h - ring}\"><stop offset=\"0\" stop-color=\"#d4d0de\" stop-opacity=\"${F.aTop}\"/><stop offset=\"1\" stop-color=\"#d4d0de\" stop-opacity=\"${F.aBottom}\"/></linearGradient>`\r\n    o += `<rect x=\"${ring}\" y=\"${ring}\" width=\"${w - 2 * ring}\" height=\"${h - 2 * ring}\" rx=\"${br}\" fill=\"url(#${id}s)\"/>`\r\n    F.band.forEach((B, i) => {\r\n      const inn = k * (i + 0.5)\r\n      o += `<linearGradient id=\"${id}b${i}\" gradientUnits=\"userSpaceOnUse\" x1=\"0\" y1=\"${ring}\" x2=\"0\" y2=\"${h - ring}\"><stop offset=\"0\" stop-color=\"rgb(${rim(B[3])})\" stop-opacity=\"${B[0]}\"/><stop offset=\"${F.f}\" stop-color=\"rgb(${rim(1)})\" stop-opacity=\"${B[1]}\"/><stop offset=\"${1 - F.f}\" stop-color=\"rgb(${rim(1)})\" stop-opacity=\"${B[1]}\"/><stop offset=\"1\" stop-color=\"rgb(${rim(1)})\" stop-opacity=\"${B[2]}\"/></linearGradient>`\r\n      o += `<rect x=\"${ring + inn}\" y=\"${ring + inn}\" width=\"${w - 2 * ring - 2 * inn}\" height=\"${h - 2 * ring - 2 * inn}\" rx=\"${Math.max(0, br - inn)}\" fill=\"none\" stroke=\"url(#${id}b${i})\" stroke-width=\"${k}\"/>`\r\n    })\r\n  }\r\n  if (s.icon) {   // (Lucide's 24 units, at most 18 across, centred on whole pixels)\r\n    const size = Math.min(18, h - 8); let sd = Math.round(size); if ((Math.round(w) - sd) % 2) sd--\r\n    const x = (Math.round(w) - sd) / 2, y = Math.floor((Math.round(h) - sd) / 2)\r\n    const ink = !on ? '#5c5966' : s.primary ? '#ffffff' : s.active ? s.accent : '#ece8f4'\r\n    o += `<path transform=\"translate(${x} ${y}) scale(${sd / 24})\" d=\"${s.icon}\" fill=\"none\" stroke=\"${ink}\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>`\r\n  }\r\n  return o\r\n})(s, ui)"
     },
     {
      "text": "s.label",
      "when": "s.label !== '' && !s.enabled",
      "frame": {
       "l": 0,
       "t": 0,
       "r": 0,
       "b": 0
      },
      "size": 12,
      "color": "#5c5966",
      "align": "center"
     },
     {
      "text": "s.label",
      "when": "s.label !== '' && s.enabled && !s.primary && !s.active",
      "frame": {
       "l": 0,
       "t": 0,
       "r": 0,
       "b": 0
      },
      "size": 12,
      "color": "#ece8f4",
      "align": "center"
     },
     {
      "text": "s.label",
      "when": "s.label !== '' && s.enabled && s.primary",
      "frame": {
       "l": 0,
       "t": 0,
       "r": 0,
       "b": 0
      },
      "size": 12,
      "color": "#ffffff",
      "align": "center"
     },
     {
      "text": "s.label",
      "when": "s.label !== '' && s.enabled && !s.primary && s.active",
      "frame": {
       "l": 0,
       "t": 0,
       "r": 0,
       "b": 0
      },
      "size": 12,
      "color": "$accent",
      "align": "center"
     }
    ],
    "interaction": "({ click(s, ui) { if (s.enabled && s.cmd) return { $cmd: 'button', $args: { cmd: s.cmd } } } })"
   }
  },
  "kit_stepper": {
   "about": "A stepper: < name > (a preset bar). Flat: each part's face only under the pointer, the name's while its menu is open. Sends stepper.prev, stepper.next or stepper.open.",
   "widget": {
    "size": [
     160,
     24
    ],
    "fit": true,
    "state": {
     "name": "",
     "open": false
    },
    "regions": {
     "prev": {
      "l": 0,
      "t": 0,
      "w": 24,
      "b": 0
     },
     "next": {
      "r": 0,
      "t": 0,
      "w": 24,
      "b": 0
     },
     "name": {
      "l": 24,
      "t": 0,
      "r": 24,
      "b": 0
     }
    },
    "layers": [
     {
      "svgExpr": "((s, ui) => {\r\n  const w = ui.w, h = ui.h, a = h, part = ui.hover && ui.px != null ? (ui.px < a ? 'prev' : ui.px >= w - a ? 'next' : 'name') : ''\r\n  const face = (x, fw) => `<rect x=\"${x}\" y=\"0\" width=\"${fw}\" height=\"${h}\" rx=\"5\" fill=\"#ffffff\" fill-opacity=\"0.08\"/>`\r\n  let o = ''\r\n  if (part === 'prev') o += face(0, a)\r\n  if (part === 'next') o += face(w - a, a)\r\n  if (part === 'name' || s.open) o += face(a, w - 2 * a)\r\n  const cs = Math.round(Math.min(10, h * 0.36)), hh = cs / 2, q = cs / 4, cy = h / 2\r\n  const chev = (cx, dir, ink) => `<path d=\"M${cx + dir * q} ${cy - hh}L${cx - dir * q} ${cy}L${cx + dir * q} ${cy + hh}\" fill=\"none\" stroke=\"${ink}\" stroke-width=\"1.5\"/>`\r\n  o += chev(a / 2, 1, part === 'prev' ? '#ece8f4' : '#9a94aa') + chev(w - a / 2, -1, part === 'next' ? '#ece8f4' : '#9a94aa')\r\n  return o\r\n})(s, ui)"
     },
     {
      "text": "s.name",
      "frame": {
       "l": 30,
       "t": -1,
       "r": 30,
       "b": 1
      },
      "size": 12,
      "color": "#ece8f4",
      "align": "center"
     }
    ],
    "interaction": "({ click(s, ui) { const a = ui.h; if (ui.px == null) return; return { $cmd: ui.px < a ? 'stepper.prev' : ui.px >= )OOIDGETKIT",
R"OOIDGETKIT(ui.w - a ? 'stepper.next' : 'stepper.open' } } })"
   }
  },
  "kit_menu": {
   "about": "A drop-down menu: one column of items ({ label, id, checked, enabled, separator, items }), the one under the pointer a grey row, the current one (current: its id) checked, a category with a chevron. Its panel sits 16 in from its box (its shadow's room). Picking an item sends menu.pick with its id (a category: menu.open).",
   "widget": {
    "size": [
     212,
     120
    ],
    "fit": true,
    "state": {
     "items": [],
     "current": null,
     "hot": -1,
     "accent": "#ffffff"
    },
    "layers": [
     {
      "svgExpr": "((s, ui) => {\r\n  const M = 16, pad = 7, rowH = 22, sepH = 11, items = s.items || [], w = ui.w - 2 * M\r\n  let h = 2 * pad; for (const m of items) h += m.separator ? sepH : rowH\r\n  const rr = (x, y, rw, rh, r, fill, a) => `<rect x=\"${x}\" y=\"${y}\" width=\"${rw}\" height=\"${rh}\" rx=\"${r}\" fill=\"${fill}\" fill-opacity=\"${a}\"/>`\r\n  let o = ''\r\n  for (let i = 7; i >= 1; i--) { const t = i / 7, g = 12 * t; o += rr(M + 2 - g, M + 3 - g + 12 * 0.35, w - 4 + 2 * g, h - 2 + 2 * g, 8 + g, '#000000', 0.24 * (1 - t) * (1 - t) * 0.6) }   // (small and soft, cast down)\r\n  o += rr(M, M, w, h, 8, '#1b1a20', 1)\r\n  const py = ui.hover && ui.py != null ? ui.py : -1e9, px = ui.hover && ui.px != null ? ui.px : -1e9\r\n  let y = M + pad, ty = M + pad, hotRow = -1   // (the row under the pointer; else the one set, else the current one - as a menu opens on it)\r\n  items.forEach((m, i) => { const rh = m.separator ? sepH : rowH; if (!m.separator && m.enabled !== false && px >= M + pad + 1 && px < M + w - pad - 1 && py >= ty && py < ty + rh) hotRow = i; ty += rh })\r\n  if (hotRow < 0 && !(ui.hover && ui.py != null)) hotRow = s.hot >= 0 ? s.hot : items.findIndex(m => !m.separator && m.id != null && m.id === s.current)\r\n  const cap = typeof capHeight === 'function' ? capHeight(12, 'Inter') : 12 * 1490 / 2048   // (its labels centred optically: the face's caps in the row's middle, as Menu draws them; capHeight is the core's, not among the spec's globals - without it, Inter's own)\r\n  items.forEach((m, i) => {\r\n    const rx = M + pad + 1, rw = w - 2 * (pad + 1)\r\n    if (m.separator) { o += `<rect x=\"${rx + 6}\" y=\"${Math.round(y + sepH / 2 + 0.5) - 1}\" width=\"${rw - 12}\" height=\"1\" fill=\"#ffffff\" fill-opacity=\"0.08\"/>`; y += sepH; return }\r\n    const off = m.enabled === false, hot = !off && hotRow === i\r\n    if (hot) o += rr(rx, y, rw, rowH, 4, '#ffffff', 0.1)\r\n    const cur = m.checked || (m.id != null && m.id === s.current)\r\n    const ink = off ? '#5c5966' : hot ? '#ffffff' : cur ? s.accent : '#ece8f4'\r\n    if (cur) o += `<path transform=\"translate(${rx + 3} ${y + rowH / 2 - 6.5}) scale(${13 / 24})\" d=\"M20 6 9 17l-5-5\" fill=\"none\" stroke=\"${hot ? '#ffffff' : s.accent}\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>`\r\n    o += `<text x=\"${rx + 18}\" y=\"${y + rowH / 2 + cap / 2}\" font-size=\"12\" fill=\"${ink}\" font-family=\"Inter\">${String(m.label).replace(/&/g, '&amp;').replace(/</g, '&lt;')}</text>`\r\n    if (m.items) { const cx = rx + rw - 11, cy = y + rowH / 2; o += `<path d=\"M${cx - 2.25} ${cy - 4.5}L${cx + 2.25} ${cy}L${cx - 2.25} ${cy + 4.5}\" fill=\"none\" stroke=\"${hot ? '#ffffff' : '#9a94aa'}\" stroke-width=\"1.5\"/>` }\r\n    y += rowH\r\n  })\r\n  o += `<rect x=\"${M + 0.5}\" y=\"${M + 0.5}\" width=\"${w - 1}\" height=\"${h - 1}\" rx=\"8\" fill=\"none\" stroke=\"#ffffff\" stroke-opacity=\"0.1\"/>`\r\n  return o\r\n})(s, ui)"
     }
    ],
    "interaction": "({ click(s, ui) { if (ui.py == null) return; let y = 16 + 7; for (const m of s.items || []) { const h = m.separator ? 11 : 22; if (!m.separator && m.enabled !== false && ui.py >= y && ui.py < y + h && ui.px >= 24 && ui.px < ui.w - 24) return { $cmd: m.items ? 'menu.open' : 'menu.pick', $args: { id: m.id ?? null, label: m.label } }; y += h } } })"
   }
  },
  "chrome_status": {
   "about": "The status bar at a window's foot, 30 high: raised (lit along its top) or sunk (inset), a dot and the message (hint: grey; bad: red, no dot), the CPU chip at its right (load 0..1; below 0: none), and - edge - the window's raised edge with its resize grip.",
   "widget": {
    "size": [
     640,
     30
    ],
    "fit": true,
    "state": {
     "message": "",
     "hint": false,
     "bad": false,
     "inset": false,
     "load": -1,
     "chipRight": 12,
     "edge": true,
     "accent": "#ece8f4"
    },
    "regions": {
     "grip": {
      "r": 0,
      "b": 0,
      "w": 16,
      "h": 16
     }
    },
    "layers": [
     {
      "svgExpr": "((s, ui) => {\r\n  const W = ui.w; let o = ''\r\n  if (s.inset) {\r\n    o += `<rect x=\"0\" y=\"0\" width=\"${W}\" height=\"30\" fill=\"#111015\"/>`\r\n    for (let i = 0; i < 6; i++) o += `<rect x=\"0\" y=\"${1 + i}\" width=\"${W}\" height=\"1\" fill=\"#000000\" fill-opacity=\"${0.42 * (1 - i / 6) * (1 - i / 6)}\"/>`\r\n    o += `<rect x=\"0\" y=\"0\" width=\"${W}\" height=\"1\" fill=\"#050407\"/><rect x=\"0\" y=\"29\" width=\"${W}\" height=\"1\" fill=\"#ffffff\" fill-opacity=\"0.05\"/>`\r\n  } else {\r\n    o += `<linearGradient id=\"kitstatus\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\"><stop offset=\"0\" stop-color=\"#2a2931\"/><stop offset=\"1\" stop-color=\"#16151a\"/></linearGradient><rect x=\"0\" y=\"0\" width=\"${W}\" height=\"30\" fill=\"url(#kitstatus)\"/>`\r\n    o += `<rect x=\"0\" y=\"0\" width=\"${W}\" height=\"1\" fill=\"#45434e\"/><rect x=\"0\" y=\"1\" width=\"${W}\" height=\"1\" fill=\"#ffffff\" fill-opacity=\"0.05\"/>`\r\n  }\r\n  if (s.message && !s.bad) o += `<circle cx=\"16\" cy=\"15.5\" r=\"3\" fill=\"${s.hint ? '#8f8c98' : s.accent}\" fill-opacity=\"${s.hint ? 0.7 : 1}\"/>`\r\n  if (s.load >= 0) {   // (the CPU chip: a rim with three pins a side, its die filling with load in the meters' colours)\r\n    const B = 10, P = 2, total = 14, x0 = Math.floor(W - s.chipRight) - total, y0 = 15 - 7, bx = x0 + P, by = y0 + P, D = B - 4, rim = '#8f8c98'\r\n    const px = (x, y, w, h, c, a = 1) => `<rect x=\"${x}\" y=\"${y}\" width=\"${w}\" height=\"${h}\" fill=\"${c}\" fill-opacity=\"${a}\"/>`\r\n    for (let k = 0; k < 3; k++) { const p = bx + 2 + Math.round(k * (D - 1) / 2), q = by + 2 + Math.round(k * (D - 1) / 2); o += px(p, y0, 1, P, rim) + px(p, by + B, 1, P, rim) + px(x0, q, P, 1, rim) + px(bx + B, q, P, 1, rim) }\r\n    o += px(bx, by, B, 1, rim) + px(bx, by + B - 1, B, 1, rim) + px(bx, by + 1, 1, B - 2, rim) + px(bx + B - 1, by + 1, 1, B - 2, rim) + px(bx + 1, by + 1, B - 2, B - 2, '#000000', 0.45)\r\n    const l = Math.min(1, Math.max(0, s.load)), h = Math.round(D * l)\r\n    if (h > 0) {\r\n      const st = [[0, 0x2fd4c0], [0.45, 0x6f8cff], [0.72, 0xc77dff], [0.86, 0xff8fb8], [0.94, 0xffb547], [1, 0xff4d5e]]; let col = st[5][1]\r\n      for (let i = 1; i < 6; i++) if (l <= st[i][0]) { const t = (l - st[i - 1][0]) / (st[i][0] - st[i - 1][0]); col = 0; for (let sh = 0; sh < 24; sh += 8) { const a = (st[i - 1][1] >> sh) & 255, b = (st[i][1] >> sh) & 255; col |= Math.round(a + (b - a) * t) << sh } break }\r\n      o += px(bx + 2, by + 2 + D - h, D, h, '#' + col.toString(16).padStart(6, '0'))\r\n    }\r\n  }\r\n  if (s.edge) {   // (the window's raised edge along its foot and right, and the resize grip)\r\n    o += `<rect x=\"0\" y=\"29\" width=\"${W}\" height=\"1\" fill=\"#000000\" fill-opacity=\"0.45\"/><rect x=\"${W - 1}\" y=\"0\" width=\"1\" height=\"29\" fill=\"#000000\" fill-opacity=\"0.35\"/>`\r\n    for (let row = 0; row < 3; row++) for (let col = 0; col < 3 - row; col++) { const gx = W - 6 - col * 4, gy = 30 - 6 - row * 4; o += `<circle cx=\"${gx + 0.6}\" cy=\"${gy + 0.6}\" r=\"1.1\" fill=\"#000000\" fill-opacity=\"0.5\"/><circle cx=\"${gx}\" cy=\"${gy}\" r=\"1.1\" fill=\"#9a94aa\" fill-opacity=\"0.85\"/>` }\r\n  }\r\n  return o\r\n})(s, ui)"
     },
     {
      "text": "s.message",
      "when": "s.bad",
      "frame": {
       "l": 28,
       "t": 0,
       "r": 272,
       "h": 30
      },
      "size": 12,
      "color": "#ff8a96"
     },
     {
      "text": "s.message",
      "when": "!s.bad && s.hint",
      "frame": {
       "l": 28,
       "t": 0,
       "r": 272,
       "h": 30
      },
      "size": 12,
      "color": "#a8a5b2"
     },
     {
      "text": "s.message",
      "when": "!s.bad && !s.hint",
      "frame": {
       "l": 28,
       "t": 0,
       "r": 272,
       "h": 30
      },
      "size": 12,
      "color": "#e6e4ec"
     }
    ]
   }
  },
  "chrome_window": {
   "about": "A frameless window's frame: its body's colour and the raised edge down its right. An app's window is this with chrome_header at its top, its own content, chrome_status at its foot - as children.",
   "widget": {
    "size": [
     640,
     400
    ],
    "fit": true,
    "state": {
     "body": "#151418",
     "edge": true
    },
    "layers": [
     {
      "shape": "rect",
      "frame": {
       "l": 0,
       "t": 0,
       "r": 0,
       "b": 0
      },
      "effects": [
       {
        "type": "fill",
        "color": "$body"
       }
      ]
     },
     {
      "shape": "rect",
      "when": "s.edge",
      "frame": {
       "r": 0,
       "t": 0,
       "w": 1,
       "b": 0
      },
      "effects": [
       {
        "type": "fill",
        "color": "#000000",
        "opacity": 0.35
       }
      ]
     }
    ]
   }
  }
 }
})OOIDGETKIT",
