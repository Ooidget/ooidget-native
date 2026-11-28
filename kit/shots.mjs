// The kit tests' shots (KIT_SHOTS=<dir>: name.kit.bgra / name.core.bgra / name.web.bgra) as one PNG a case: kit, core,
// web where there is one, side by side, each scaled up (default 4x).
//   node kit/shots.mjs <dir> [scale]
import fs from 'node:fs'
import path from 'node:path'
import zlib from 'node:zlib'

import { fileURLToPath } from 'node:url'

const main = path.resolve(process.argv[1] || '') === fileURLToPath(import.meta.url)   // (run, not imported)
const dir = main ? process.argv[2] : null, S = +(process.argv[3] || 4)
const crcT = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0 })
const crc = b => { let c = 0xffffffff; for (const x of b) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0 }
const chunk = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]) }
export function png (w, h, rgba) {
  const raw = Buffer.alloc((w * 4 + 1) * h)
  for (let y = 0; y < h; y++) rgba.copy(raw, y * (w * 4 + 1) + 1, y * w * 4, (y + 1) * w * 4)
  const ih = Buffer.alloc(13); ih.writeUInt32BE(w, 0); ih.writeUInt32BE(h, 4); ih[8] = 8; ih[9] = 6
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ih), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))])
}
export function readBgra (file) {
  const b = fs.readFileSync(file), w = b.readUInt32LE(0), h = b.readUInt32LE(4), px = Buffer.alloc(w * h * 4)
  for (let i = 0; i < w * h; i++) { px[i * 4] = b[8 + i * 4 + 2]; px[i * 4 + 1] = b[8 + i * 4 + 1]; px[i * 4 + 2] = b[8 + i * 4]; px[i * 4 + 3] = 255 }
  return { w, h, px }
}
if (dir) {
  for (const f of fs.readdirSync(dir).filter(f => f.endsWith('.kit.bgra'))) {
    const name = f.slice(0, -9), tags = ['kit', 'core', 'web'].filter(t => fs.existsSync(path.join(dir, `${name}.${t}.bgra`)))
    const imgs = tags.map(t => readBgra(path.join(dir, `${name}.${t}.bgra`))), w = imgs[0].w, h = imgs[0].h, W = (w * S + 8) * imgs.length, H = h * S
    const out = Buffer.alloc(W * H * 4)
    imgs.forEach((im, k) => { for (let y = 0; y < H; y++) for (let x = 0; x < w * S; x++) { const s = ((y / S | 0) * im.w + (x / S | 0)) * 4, d = (y * W + k * (w * S + 8) + x) * 4; im.px.copy(out, d, s, s + 4) } })
    fs.writeFileSync(path.join(dir, `${name}.png`), png(W, H, out))
  }
}
