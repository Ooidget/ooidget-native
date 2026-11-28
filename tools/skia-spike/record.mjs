// The spike's input: each painter case (a cases module, CASES) run with a g that records its calls - the
// same list both replayers draw (native.cpp on Skia, web.html on CanvasKit).   node record.mjs <out/calls.json> <painter cases module>
import { writeFileSync, mkdirSync } from 'node:fs'
import path from 'node:path'
import { pathToFileURL } from 'node:url'

const { CASES } = await import(pathToFileURL(path.resolve(process.argv[3])).href)

const NAMES = ['fill', 'outline', 'line', 'polyline', 'polygon', 'circle', 'ellipse', 'ellipseOutline', 'arc', 'linearFill', 'radial', 'text', 'image',
  'pushView', 'pushAffine', 'popTransform', 'pushOpacity', 'popOpacity', 'clip', 'clipRounded', 'unclip']
const out = []
for (const c of CASES) {
  const w = c.widget; const layer = w.layers.find(l => l.paint); if (!layer) continue
  const src = w.painters[layer.paint]; const b = layer.box || [0, 0, w.size[0], w.size[1]]
  const calls = []; const g = {}; for (const n of NAMES) g[n] = (...a) => { calls.push([n, ...a]) }
  try { new Function(`return (${src}\n)`)()(g, { w: b[2], h: b[3] }, w.state || {}, layer) } catch (e) { calls.length = 0 }
  out.push({ id: c.id, size: w.size, at: [b[0], b[1]], calls })
}
const file = process.argv[2] || 'out/calls.json'; mkdirSync(path.dirname(file), { recursive: true })
writeFileSync(file, JSON.stringify(out)); console.log(`${out.length} cases, ${out.reduce((n, c) => n + c.calls.length, 0)} calls -> ${file}`)
