// What every kit's drawing shares (kit/winui.mjs, kit/macos.mjs): colours as #rrggbb[aa] - parsed, blended, made SVG fill and
// stroke attributes - rounded rects, rings and the filled bands a focus rect is drawn with. Strings, each spliced into a
// component's expression where the generator puts it (an expression stands alone: no imports at run time); they expect
// the expression's own A (the accent) in scope.
export const COLOUR = `const rgba = c => { const v = c.slice(1); return [0, 2, 4, 6].map(i => i < v.length ? parseInt(v.slice(i, i + 2), 16) : 255) }
const mix = (a, b, u) => u <= 0 ? a : u >= 1 ? b : '#' + rgba(a).map((x, i) => Math.round(x + (rgba(b)[i] - x) * u).toString(16).padStart(2, '0')).join('')
`
export const PAINT = `const hex = c => { const v = c.slice(1); return { rgb: '#' + v.slice(0, 6), a: v.length > 6 ? parseInt(v.slice(6, 8), 16) / 255 : 1 } }
const fl = c => { const h = hex(c); return 'fill="' + h.rgb + '"' + (h.a < 1 ? ' fill-opacity="' + h.a.toFixed(3) + '"' : '') }
const sk = c => { const h = hex(c); return 'stroke="' + h.rgb + '"' + (h.a < 1 ? ' stroke-opacity="' + h.a.toFixed(3) + '"' : '') }
const accentA = (a) => A + Math.round(a * 255).toString(16).padStart(2, '0')
const rr = (x, y, w, h, r, c) => '<rect x="' + x + '" y="' + y + '" width="' + w + '" height="' + h + '" rx="' + r + '" ' + fl(c) + '/>'
const ring = (x, y, w, h, r, c) => '<rect x="' + (x + 0.5) + '" y="' + (y + 0.5) + '" width="' + (w - 1) + '" height="' + (h - 1) + '" rx="' + (r - 0.5) + '" fill="none" ' + sk(c) + '/>'
const esc = t => String(t).replace(/&/g, '&amp;').replace(/</g, '&lt;')
`
export const PATH = `const rp = (x, y, w, h, r) => 'M' + (x + r) + ' ' + y + 'H' + (x + w - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w) + ' ' + (y + r) + 'V' + (y + h - r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + w - r) + ' ' + (y + h) + 'H' + (x + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + x + ' ' + (y + h - r) + 'V' + (y + r) + 'A' + r + ' ' + r + ' 0 0 1 ' + (x + r) + ' ' + y + 'Z'
const band = (x, y, w, h, r, d, c) => '<path fill-rule="evenodd" d="' + rp(x - d, y - d, w + 2 * d, h + 2 * d, r + d) + rp(x, y, w, h, r) + '" ' + fl(c) + '/>'
// (as filled bands, not strokes: a stroke's round corners antialiase differently natively and in the browser)
`
