// SPDX-FileCopyrightText: 2026 Ooidget Contributors
// SPDX-License-Identifier: MIT

// One frame component for compositor and client chrome on every platform.
// The caller supplies semantic brushes and the selected token contract.
export const controlBox = (width, height, index, chrome) => ({
  x: width - 8 - chrome.target - (2 - index) * (chrome.target + chrome.gap),
  y: (height - chrome.target) / 2, w: chrome.target, h: chrome.target
})
export const controlAt = (width, height, x, y, closeOnly, chrome) => {
  for (let i = closeOnly ? 2 : 0; i < 3; i++) {
    const b = controlBox(width, height, i, chrome)
    if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return i
  }
  return -1
}
const labels = ['Minimize', 'Tile or restore', 'Close']
const paths = [
  'M-6-3v7h12v-7M-3 1h6',
  'M-6-5h12v10H-6zM0-5v10',
  'M-4-4l8 8M4-4l-8 8'
]
const drawControls = (s, ui, T, D, g) => {
  const H = ui.h, W = ui.w
  let o = ''
  const first = s.closeOnly ? 2 : 0, focused = s.focused || ui.focusVisible
  const hot = controlAt(W, H, ui.px, ui.py, s.closeOnly, CHROME)
  for (let i = first; i < 3; i++) {
    const b = controlBox(W, H, i, CHROME), active = ui.hover && hot === i
    const fill = active ? (ui.down ? D.chromePressed || D.filesFaceDown : D.filesTextSelect) : i === 2 ? D.filesTextSelect : D.bar
    o += g.rr(b.x, b.y, b.w, b.h, i === 2 ? b.h / 2 : 6, fill)
    o += '<path transform="translate(' + (b.x + b.w / 2) + ' ' + (b.y + b.h / 2) + ')" d="' + PATHS[i]
      + '" fill="none" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round" ' + g.sk(active && ui.down && D.chromePressed ? T.onAccent : T.text) + '/>'
    if (focused && i === Math.max(first, s.hot))
      o += g.focusRing(b.x, b.y, b.w, b.h, i === 2 ? b.h / 2 : 6)
  }
  return o
}
const drawCaption = (s, ui, T, g) => {
  const H = ui.h, W = ui.w, first = s.closeOnly ? 2 : 0
  const hot = controlAt(W, H, ui.px, ui.py, s.closeOnly, CHROME), focused = s.focused || ui.focusVisible
  let o = ''
  const reserve = s.closeOnly ? 56 : 128, size = 14
  const named = ui.hover && hot >= first ? hot : focused ? Math.max(first, s.hot) : -1
  const label = named >= 0 ? LABELS[named] : ''
  const labelWidth = label ? g.width(label, 12) + 16 : 0
  o += g.txt(20, H / 2 + g.cap(size) / 2, g.elide(s.title || s.caption, size, Math.max(0, W - reserve - 20 - labelWidth), true),
    size, T.text, 600)
  if (label) o += g.txt(W - reserve, H / 2 + g.cap(12) / 2, label, 12, T.text, 400, 'end')
  return o
}
const draw = (s, ui, T, D, g) => {
  const [rl, rt] = g.windowRadii(s, true)
  return g.topRound(0, 0, ui.w, ui.h, rl, rt, D.bar) + g.rr(0, ui.h - 1, ui.w, 1, 0, D.barEdge)
    + drawControls(s, ui, T, D, g) + drawCaption(s, ui, T, g)
}
const press = function(s, i, keyboard = false) {
  if (i < 0 || (s.closeOnly && i !== 2)) return
  if (i === 1 && keyboard) return { $cmd: 'window.tile', $args: { keyboard: true } }
  return { $cmd: ['window.minimise', 'window.tile', 'window.close'][i] }
}
const click = function(s, ui) {
  return this._press(s, controlAt(ui.w, ui.h, ui.px, ui.py, s.closeOnly, CHROME))
}
const key = function(s, k) {
  const first = s.closeOnly ? 2 : 0, at = Math.max(first, s.hot)
  if (k.key === 'ArrowRight') return { hot: Math.min(2, at + 1) }
  if (k.key === 'ArrowLeft') return { hot: Math.max(first, at - 1) }
  if (k.key === 'Home') return { hot: first }
  if (k.key === 'End') return { hot: 2 }
  if (k.key === 'Enter' || k.key === ' ') return this._press(s, at, true)
}

export const shellControls = chrome => 'const CHROME = ' + JSON.stringify(chrome) + '; const PATHS = ' + JSON.stringify(paths)
  + '; const drawControls = ' + drawControls + '; const controlBox = ' + controlBox + '; const controlAt = ' + controlAt

export function shellTitlebar({ expr, behaviour }, chrome) {
  const lib = shellControls(chrome) + '; const LABELS = ' + JSON.stringify(labels) + '; const drawCaption = ' + drawCaption
  return {
    about: 'Minimise, tile and close chrome of a desktop shell. Always trailing right, including RTL. Named controls and keyboard access.',
    widget: {
      size: [480, 48], fit: true, role: 'toolbar', focusable: true,
      label: "s.title || s.caption || 'Window controls'",
      ariaItems: "s.closeOnly ? ['Close'] : s.controlLabels", ariaActive: 's.closeOnly ? 0 : s.hot',
      tooltip: "ui.px >= ui.w - 40 ? 'Close' : (!s.closeOnly && ui.px >= ui.w - 76 ? 'Tile or restore' : (!s.closeOnly && ui.px >= ui.w - 112 ? 'Minimize' : ''))",
      state: { dark: false, title: '', caption: '', active: true, flat: false, closeOnly: false, corners: 15,
        hot: 0, focused: false, controlLabels: ['Minimize', 'Tile or restore', 'Close'] },
      regions: { drag: { l: 0, t: 0, r: 128, b: 0 } },
      layers: [{ svgExpr: expr(draw, lib, ['w', 'h', 'px', 'py', 'hover', 'down', 'region', 'focusVisible']) }],
      interaction: behaviour('_press: ' + press + ', click: ' + click + ', key: ' + key, lib)
    }
  }
}
