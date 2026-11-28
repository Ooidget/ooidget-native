// The WinUI kit against WinUI itself: each case the kit's tests drew (name.kit.bgra) against the same case drawn by the real
// control (name.ref.bgra, kit/reference: WinuiRef.exe <dir>) - every pixel compared: one is off when it is over 40 from
// every pixel within one of it in the other picture, either way round (a glyph a subpixel over is not; a missing one is)
//   node kit/refdiff.mjs <shots dir> [--png]   (--png: name.ref.png - reference | kit | difference, 4x)
import fs from 'node:fs'
import path from 'node:path'
import { readBgra, png } from './shots.mjs'

const dir = process.argv[2]; if (!dir) { console.error('usage: node kit/refdiff.mjs <shots dir> [--png]'); process.exit(2) }
const PNG = process.argv.includes('--png'), LIMIT = 0.002
let failed = 0, total = 0
for (const f of fs.readdirSync(dir).filter(f => f.endsWith('.ref.bgra')).sort()) {
  const name = f.slice(0, -9), ref = readBgra(path.join(dir, f)), kit = readBgra(path.join(dir, `${name}.kit.bgra`))
  const W = kit.w, H = kit.h; if (ref.w !== W || ref.h !== H) { console.log(`SIZE ${name} ref ${ref.w}x${ref.h} kit ${W}x${H}`); failed++; continue }
  {   // (WinUI's pixels are premultiplied, transparent where nothing drew - the case's page colour under them)
    const raw = fs.readFileSync(path.join(dir, f)), page = JSON.parse(fs.readFileSync(path.join(dir, `${name}.case.json`), 'utf8')).page || '#f3f3f3'
    const bg = [5, 3, 1].map(k => parseInt(page.slice(k, k + 2), 16))   // (B, G, R)
    for (let i = 0; i < W * H; i++) { const a = raw[8 + i * 4 + 3] / 255; for (let k = 0; k < 3; k++) { const at = [2, 1, 0][k]; ref.px[i * 4 + at] = Math.round(raw[8 + i * 4 + k] + bg[k] * (1 - a)) } }
  }
  const d = (P, Q, i, j) => Math.max(Math.abs(P[i] - Q[j]), Math.abs(P[i + 1] - Q[j + 1]), Math.abs(P[i + 2] - Q[j + 2]))
  const near = (P, Q, x, y) => { let best = 1e9; for (let dy = -1; dy <= 1; dy++) for (let dx = -1; dx <= 1; dx++) { const xx = x + dx, yy = y + dy; if (xx >= 0 && yy >= 0 && xx < W && yy < H) best = Math.min(best, d(P, Q, (y * W + x) * 4, (yy * W + xx) * 4)) } return best }
  let off = 0, worst = 0
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) { const i = (y * W + x) * 4, m = d(kit.px, ref.px, i, i); worst = Math.max(worst, m)
    if (m > 40 && (near(kit.px, ref.px, x, y) > 40 || near(ref.px, kit.px, x, y) > 40)) off++ }   // (off: either has a pixel the other has nowhere within one)
  const apart = off / (W * H), ok = apart <= LIMIT; total++; if (!ok) failed++
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${name.padEnd(34)} apart ${(apart * 100).toFixed(3)}%  worst ${worst}`)
  if (PNG) {   // (reference | kit | difference, each 4x)
    const Z = 4, out = Buffer.alloc(W * Z * 3 * H * Z * 4)
    for (let y = 0; y < H * Z; y++) for (let x = 0; x < W * Z; x++) {
      const i = ((y / Z | 0) * W + (x / Z | 0)) * 4
      for (const [k, P] of [[0, ref.px], [1, kit.px], [2, null]]) {
        const o = (y * W * Z * 3 + k * W * Z + x) * 4
        if (P) { out[o] = P[i]; out[o + 1] = P[i + 1]; out[o + 2] = P[i + 2]; } else { const m = Math.min(255, d(kit.px, ref.px, i, i) * 3); out[o] = m; out[o + 1] = 0; out[o + 2] = 0 }
        out[o + 3] = 255
      }
    }
    fs.writeFileSync(path.join(dir, `${name}.ref.png`), png(W * Z * 3, H * Z, out))
  }
}
console.log(`${total - failed} of ${total} match the reference`)
process.exit(failed ? 1 : 0)
