// The core depends on no extension (the spec's Extensions page; plugin/ooidget_plugin.h): no source of it includes an
// extension's header, names an extension's build target or define, or names a vendor's extension. Run by CI and by
//   node tools/independent.mjs        (exit 1, with what and where, when something does)
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const core = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')
const skip = new Set(['.git', 'docs', 'node_modules', 'compat'])   // (compat: third parties' code, vendored)
const rules = [
  [/#\s*include\s*[<"](Bake|BakeJson|BakeLayers|BakePack|BakeScene|BakeSet|BakeTools)\.h[>"]/, 'includes a header of Bake'],
  [/\booidget_ui_bake\w*\b/, 'names a build target of Bake'],
  [/\bOOIDGET_UI_BAKE\b/, 'tests a define that says Bake is there'],
  [/\bACME_[A-Z]/, 'names a vendor\'s extension']
]
const exts = new Set(['.h', '.cpp', '.c', '.mm', '.mjs', '.js', '.txt', '.cmake'])

export function findings (root = core) {
  const out = []
  const walk = (dir) => {
    for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
      if (skip.has(e.name) || e.name.startsWith('build')) continue
      const p = path.join(dir, e.name)
      if (e.isDirectory()) { walk(p); continue }
      if (!exts.has(path.extname(e.name)) && e.name !== 'CMakeLists.txt') continue
      if (p === fileURLToPath(import.meta.url) || p.endsWith('independent.test.mjs')) continue   // (the rules themselves)
      fs.readFileSync(p, 'utf8').split(/\r?\n/).forEach((line, i) => {
        for (const [re, what] of rules) if (re.test(line)) out.push(`${path.relative(root, p)}:${i + 1}: ${what}`)
      })
    }
  }
  walk(root)
  return out
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const f = findings()
  if (f.length) { console.error(f.join('\n')); process.exit(1) }
  console.log('the core depends on no extension')
}
