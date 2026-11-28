// node --test tools/independent.test.mjs: the core names no extension, and the check finds one that does.
import { test } from 'node:test'
import assert from 'node:assert/strict'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { findings } from './independent.mjs'

test('the core depends on no extension', () => {
  assert.deepEqual(findings(), [])
})

test('an include of Bake, its target, its define and a vendor name are each found', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ooidget-independent-'))
  try {
    fs.writeFileSync(path.join(dir, 'A.cpp'), '#include "Bake.h"\n#ifdef OOIDGET_UI_BAKE\n#endif\nconst char* n = "ACME_BAKE";\n')
    fs.writeFileSync(path.join(dir, 'CMakeLists.txt'), 'target_link_libraries(x ooidget_ui_bake)\n')
    const f = findings(dir)
    for (const what of ['header of Bake', 'define', 'vendor', 'build target']) assert.ok(f.some((l) => l.includes(what)), what)
  } finally { fs.rmSync(dir, { recursive: true, force: true }) }
})
