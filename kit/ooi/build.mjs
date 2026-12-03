// ooi's pack step: components/ and gallery/ and ooi.tokens.json, laid out as an Ooidget UI folder and packed into one bundle.
//   node kit/ooi/build.mjs <out folder>     -> <out>/src (the copy), <out>/ooi.bundle.json
// The packer is ooidget-swift's (../../ooidget-swift/tools/pack.mjs, or OOIDGET_PACK): it checks that every name a component
// uses resolves and every { fn } is exported. Nothing is written into this folder: <out> belongs in the scratchpad or /tmp.
import { cpSync, existsSync, mkdirSync, readdirSync, rmSync, writeFileSync } from 'node:fs'
import { spawnSync } from 'node:child_process'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { galleryOf } from './gallery.mjs'
import { pages } from './gallery.spec.mjs'

const here = path.dirname(fileURLToPath(import.meta.url))
const pack = process.env.OOIDGET_PACK || path.join(here, '..', '..', '..', 'ooidget-swift', 'tools', 'pack.mjs')
const out = process.argv[2]
if (!out) { console.error('usage: node kit/ooi/build.mjs <out folder>'); process.exit(2) }
if (!existsSync(pack)) { console.error(`no packer at ${pack}: set OOIDGET_PACK`); process.exit(2) }

const src = path.join(out, 'src')
rmSync(src, { recursive: true, force: true })
mkdirSync(src, { recursive: true })
for (const dir of ['components', 'gallery'])
  for (const f of readdirSync(path.join(here, dir))) cpSync(path.join(here, dir, f), path.join(src, f))
for (const [name, component] of Object.entries(galleryOf(pages))) writeFileSync(path.join(src, name + '.json'), JSON.stringify(component, null, 1) + '\n')
cpSync(path.join(here, 'ooi.tokens.json'), path.join(src, 'tokens.json'))
const run = spawnSync('node', [pack, out, 'ooi', ...process.argv.slice(3)], { stdio: ['ignore', 'inherit', 'inherit'], timeout: 60000 })
process.exit(run.status ?? 1)
