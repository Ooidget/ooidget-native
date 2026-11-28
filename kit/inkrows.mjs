// Where a shot's ink is, row by row and column by column, against the body's colour: a case's kit, core and web drawings
// side by side - text a pixel off shows as its rows shifted.
//   node kit/inkrows.mjs <shots dir> <case> [x0 x1]
import path from 'node:path'
import fs from 'node:fs'
import { readBgra } from './shots.mjs'

const [dir, name, x0 = 0, x1 = 1e9] = process.argv.slice(2)
for (const tag of ['kit', 'core', 'web']) {
  const f = path.join(dir, `${name}.${tag}.bgra`); if (!fs.existsSync(f)) continue
  const im = readBgra(f), rows = [], cols = []
  for (let y = 0; y < im.h; y++) { let s = 0; for (let x = +x0; x < Math.min(im.w, +x1); x++) { const i = (y * im.w + x) * 4; s += Math.max(0, im.px[i] - 0x40) } rows.push(s) }
  for (let x = +x0; x < Math.min(im.w, +x1); x++) { let s = 0; for (let y = 0; y < im.h; y++) { const i = (y * im.w + x) * 4; s += Math.max(0, im.px[i] - 0x40) } cols.push(s) }
  const firstLast = a => { const i = a.findIndex(v => v > 0); let j = a.length - 1; while (j >= 0 && !(a[j] > 0)) j--; return [i, j] }
  console.log(tag.padEnd(5), 'rows', firstLast(rows).join('-'), 'cols', firstLast(cols).map(v => v + +x0).join('-'), 'row sums', rows.map(v => Math.round(v / 100)).join(' '))
}
