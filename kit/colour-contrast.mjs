// SPDX-FileCopyrightText: 2026 The OoidOS Contributors
// SPDX-License-Identifier: Apache-2.0

const channels = hex => {
  if (!/^#[0-9a-f]{6}$/i.test(hex)) throw new TypeError('Expected an opaque RGB colour')
  return [1, 3, 5].map(i => parseInt(hex.slice(i, i + 2), 16))
}
const luminance = hex => {
  const c = channels(hex).map(value => { const s = value / 255; return s <= .04045 ? s / 12.92 : ((s + .055) / 1.055) ** 2.4 })
  return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]
}
export const colourContrast = (a, b) => {
  const x = luminance(a), y = luminance(b)
  return (Math.max(x, y) + .05) / (Math.min(x, y) + .05)
}
const toward = (from, to, share) => {
  const a = channels(from), b = channels(to)
  return '#' + a.map((v, i) => Math.round(v + (b[i] - v) * share).toString(16).padStart(2, '0')).join('')
}

// Retain the selected hue while moving toward the authored ink until the
// actual label and every control ground meet their separate AA thresholds.
export const accessibleAccent = (accent, palette) => {
  const grounds = [palette.page, palette.face, palette.faceOff]
  for (let step = 0; step <= 50; step++) {
    const candidate = toward(accent, palette.text, step / 50)
    if (colourContrast(candidate, palette.onAccent) >= 4.5
      && grounds.every(ground => colourContrast(candidate, ground) >= 3)) return candidate
  }
  throw new RangeError('The palette has no accessible accent pairing')
}
export const accessibleSelection = (selection, palette) => {
  for (let step = 0; step <= 50; step++) {
    const candidate = toward(selection, palette.page, step / 50)
    if (colourContrast(candidate, palette.text) >= 4.5) return candidate
  }
  throw new RangeError('The palette has no accessible selection pairing')
}
export const ACCESSIBLE_COLOURS = [
  'const channels = ' + channels, 'const luminance = ' + luminance,
  'const colourContrast = ' + colourContrast, 'const toward = ' + toward,
  'const accessibleAccent = ' + accessibleAccent, 'const accessibleSelection = ' + accessibleSelection
].join('; ')
