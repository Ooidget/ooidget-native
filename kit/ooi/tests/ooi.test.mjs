// ooi's checks, with no host and no window: tokens in both themes, contrast of every ink on its ground (computed by running the
// components' own colour functions), target sizes, no literal colours, roles and names, interface schemas, the gallery against
// the states each component declares, and the pack step.
//   node --test kit/ooi/tests/ooi.test.mjs
import { test } from 'node:test'
import assert from 'node:assert/strict'
import { spawnSync } from 'node:child_process'
import { mkdtempSync, readFileSync, readdirSync, rmSync } from 'node:fs'
import { tmpdir } from 'node:os'
import path from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { galleryOf } from '../gallery.mjs'
import { pages } from '../gallery.spec.mjs'

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..')
const read = file => JSON.parse(readFileSync(path.join(root, file), 'utf8'))
const dirOf = d => Object.fromEntries(readdirSync(path.join(root, d)).filter(f => f.endsWith('.json')).map(f => [f.slice(0, -5), read(`${d}/${f}`)]))
const components = dirOf('components')
const composed = dirOf('gallery')   // (hand-written compositions)
const known = { ...components, ...composed }
const tokenFile = read('ooi.tokens.json')
const THEMES = ['light', 'dark']

// --- tokens ----------------------------------------------------------------------------------------------------------------
const flatten = (node, prefix = '', out = {}) => {
  for (const [k, v] of Object.entries(node)) {
    if (k.startsWith('$')) continue
    if (v && typeof v === 'object' && '$value' in v) out[prefix + k] = v.$value
    else flatten(v, `${prefix}${k}.`, out)
  }
  return out
}
const themeSets = name => tokenFile.$themes.find(t => t.name === name).selectedTokenSets
const resolved = Object.fromEntries(THEMES.map(t => [t, Object.assign({}, ...Object.entries(themeSets(t)).filter(([, on]) => on === 'enabled').map(([set]) => flatten(tokenFile[set])))]))

const rgb = c => [1, 3, 5].map(i => parseInt(c.slice(i, i + 2), 16))
const alpha = c => (c.length >= 9 ? parseInt(c.slice(7, 9), 16) / 255 : 1)
const over = (top, under) => '#' + rgb(top).map((v, i) => Math.round(v * alpha(top) + rgb(under)[i] * (1 - alpha(top))).toString(16).padStart(2, '0')).join('')
const lum = c => { const [r, g, b] = rgb(c).map(v => { v /= 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4 }); return 0.2126 * r + 0.7152 * g + 0.0722 * b }
const contrast = (a, b) => { const x = lum(a), y = lum(b); return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05) }

test('O1 tokens: both themes define the same names, and every colour is #rrggbb (or #rrggbbaa for the documented alphas)', () => {
  assert.deepEqual(Object.keys(resolved.light).sort(), Object.keys(resolved.dark).sort())
  const alphas = new Set(['color.scrim', 'color.shadow', 'color.transparent'])
  for (const t of THEMES) for (const [name, v] of Object.entries(resolved[t]).filter(([n]) => n.startsWith('color.'))) {
    assert.match(v, alphas.has(name) ? /^#[0-9a-f]{8}$/ : /^#[0-9a-f]{6}$/, `${t} ${name}`)
  }
  for (const role of ['background', 'foreground', 'card', 'popover', 'primary', 'secondary', 'muted', 'accent', 'destructive', 'border', 'input', 'ring'])
    assert.ok(`color.${role}` in resolved.light, `role ${role}`)
  for (const r of ['sm', 'md', 'lg']) assert.ok(`radius.${r}` in resolved.light)
})

const refs = value => [...JSON.stringify(value).matchAll(/"\{([^{}"]+)\}"/g)].map(m => m[1])
const sources = Object.fromEntries(readdirSync(path.join(root, 'components')).filter(f => f.endsWith('.js')).map(f => [f, readFileSync(path.join(root, 'components', f), 'utf8')]))
const generated = galleryOf(pages)

test('O2 no literal colours in a component or its code; every {token} exists in both themes; every token("name") in code too', () => {
  for (const [name, c] of Object.entries({ ...components, ...composed, ...generated })) {
    assert.doesNotMatch(JSON.stringify(c), /(?<!\w)#[0-9a-fA-F]{3,8}\b|rgba?\(/, `${name} holds a colour`)
    for (const r of refs(c)) for (const t of THEMES) assert.ok(r in resolved[t], `${name}: {${r}} in ${t}`)
  }
  for (const [file, code] of Object.entries(sources)) {
    assert.doesNotMatch(code, /(?<!\w)#[0-9a-fA-F]{3,8}\b|rgba?\(/, `${file} holds a colour`)
    for (const m of code.matchAll(/token\(\s*["'`]([\w.]+)["'`]/g)) assert.ok(m[1] in resolved.light, `${file}: token("${m[1]}")`)
    for (const m of code.matchAll(/["'`](color\.\w+)["'`]/g)) assert.ok(m[1] in resolved.light, `${file}: "${m[1]}"`)
  }
})

// --- running the components' colour functions --------------------------------------------------------------------------------
const load = async file => import(pathToFileURL(path.join(root, 'components', file)).href)
const stateOf = (name, props = {}) => ({ ...components[name].widget.state, ...props })
const ui = (over = {}) => ({ hover: false, down: false, focus: false, focusVisible: false, w: 112, h: 36, ...over })
const POINTERS = { rest: {}, hover: { hover: true }, pressed: { hover: true, down: true } }
const GROUNDS = ['background', 'card', 'popover']
const pairs = []

/** Records `ink` against `ground` (a colour, composited on each page surface when it has alpha) for a check at `min`. */
const record = (label, ink, ground, min) => pairs.push({ label, ink, ground, min })
const eachTheme = async fn => {
  for (const t of THEMES) {
    globalThis.token = n => resolved[t][n]
    globalThis.measure = text => String(text).length * 7
    await fn(t, resolved[t])
  }
}

/** Button and toggle in every variant and pointer state, on each surface the control may sit on (the real colour functions). */
function controlPairs(theme, tk, mods) {
  const solid = c => over(c, tk['color.background'])
  const cases = [[mods.button, 'ooi_button', ['default', 'secondary', 'outline', 'ghost', 'destructive', 'link']], [mods.toggle, 'ooi_toggle', ['default', 'outline']]]
  for (const [mod, name, variants] of cases) for (const variant of variants) for (const [phase, pointer] of Object.entries(POINTERS)) for (const pressed of name === 'ooi_toggle' ? [false, true] : [false]) {
    const s = stateOf(name, { variant, label: 'Label', pressed }), u = ui(pointer)
    for (const ground of GROUNDS) record(`${theme} ${name} ${variant}${pressed ? ' on' : ''} ${phase} on ${ground}`, mod.ink(s, u), over(mod.face(s, u), solid(tk[`color.${ground}`])), 4.5)
    if (variant === 'outline') record(`${theme} ${name} outline edge`, mod.border(s, u), tk['color.background'], 3)
  }
}

/** The text roles on every page surface, the non-text colours, and the colour pairs the other components draw. */
function rolePairs(theme, tk) {
  const own = { cardForeground: 'card', popoverForeground: 'popover' }
  for (const ground of GROUNDS) {
    for (const ink of ['foreground', 'mutedForeground', 'destructive', 'cardForeground', 'popoverForeground']) if (!own[ink] || own[ink] === ground) record(`${theme} ${ink} on ${ground}`, tk[`color.${ink}`], tk[`color.${ground}`], 4.5)
    for (const edge of ['input', 'ring', 'primary']) record(`${theme} ${edge} on ${ground} (non-text)`, tk[`color.${edge}`], tk[`color.${ground}`], 3)
  }
  for (const [fill, ink] of [['muted', 'mutedForeground'], ['accent', 'accentForeground'], ['accentPressed', 'accentForeground'], ['secondary', 'secondaryForeground'], ['primary', 'primaryForeground'], ['destructive', 'destructiveForeground']]) record(`${theme} ${ink} on ${fill}`, tk[`color.${ink}`], tk[`color.${fill}`], 4.5)
  // menus, tables and lists: the row under the pointer or chosen is the accent or muted surface
  for (const ink of ['accentForeground', 'foreground', 'popoverForeground', 'mutedForeground', 'destructive']) for (const fill of ['accent', 'muted']) record(`${theme} ${ink} on ${fill}`, tk[`color.${ink}`], tk[`color.${fill}`], 4.5)
  record(`${theme} tooltip text`, tk['color.background'], tk['color.foreground'], 4.5)
  record(`${theme} tab on a muted trough`, tk['color.foreground'], tk['color.background'], 4.5)
  record(`${theme} switch thumb on unchecked track`, tk['color.background'], tk['color.input'], 3)
  record(`${theme} switch thumb on checked track`, tk['color.primaryForeground'], tk['color.primary'], 3)
}

test('O3 contrast: every ink on its ground in both themes, rest, hover and pressed (text 4.5:1; component edges and marks 3:1)', async () => {
  const mods = { button: await load('ooi_button.js'), toggle: await load('ooi_toggle.js') }, badge = await load('ooi_badge.js'), alert = await load('ooi_alert.js')
  await eachTheme(async (theme, tk) => {
    rolePairs(theme, tk)
    controlPairs(theme, tk, mods)
    for (const variant of ['default', 'secondary', 'destructive', 'outline']) record(`${theme} badge ${variant}`, badge.ink({ variant }), over(badge.face({ variant }), tk['color.background']), 4.5)
    for (const variant of ['default', 'destructive']) for (const ink of ['titleInk', 'bodyInk']) record(`${theme} alert ${variant} ${ink}`, alert[ink]({ variant }), tk['color.card'], 4.5)
  })
  const ratio = p => contrast(solidify(p.ink), p.ground)
  console.log(`# contrast: ${pairs.length} pairs, lowest ${Math.min(...pairs.map(ratio)).toFixed(2)}`)
  assert.deepEqual(pairs.filter(p => ratio(p) < p.min).map(p => `${p.label}: ${ratio(p).toFixed(2)} < ${p.min}`), [])
})
const solidify = c => c.slice(0, 7)

// --- targets ---------------------------------------------------------------------------------------------------------------
test('O4 target sizes: the density scale is 28 and up, every focusable component is at least 28 each way, and so is every gallery cell of one', () => {
  for (const t of THEMES) for (const step of ['xs', 'sm', 'md', 'lg']) assert.ok(resolved[t][`size.control.${step}`] >= 28, step)
  assert.ok(resolved.light['size.touch'] >= 44)
  for (const [name, c] of Object.entries(components)) {
    if (!c.widget?.focusable) continue
    const [w, h] = c.widget.size
    assert.ok(w >= 28 && h >= 28, `${name}: ${w} x ${h}`)
  }
  for (const page of pages) {
    if (!known[page.component].widget.focusable) continue
    for (const sec of page.sections) {
      const [w, h] = sec.cell ?? page.cell
      assert.ok(w >= 28 && h >= 28, `${page.id} cell ${w} x ${h}`)
    }
  }
})

// --- roles, names, interface -------------------------------------------------------------------------------------------------
const ROLES = new Set(['button', 'switch', 'checkbox', 'radio', 'radiogroup', 'slider', 'textbox', 'group', 'note', 'separator', 'status', 'progressbar', 'presentation', 'img', 'alert', 'tab', 'tablist', 'dialog', 'alertdialog', 'menu', 'menuitem', 'tooltip', 'application', 'combobox', 'listbox', 'table', 'navigation'])
const NAMED = new Set(['button', 'switch', 'checkbox', 'radio', 'radiogroup', 'slider', 'textbox', 'group', 'status', 'progressbar', 'img', 'alert', 'note', 'tab', 'dialog', 'alertdialog', 'application', 'tablist', 'menu', 'menuitem', 'tooltip', 'combobox', 'listbox', 'table', 'navigation'])

test('O5 every component has about, a known role, and a name expression unless it is decorative; focusable ones have a name', () => {
  for (const [name, c] of Object.entries({ ...components, ...generated })) {
    if (!c.widget) continue   // (shared code modules have no widget)
    assert.ok(c.about, `${name}: about`)
    if (name.startsWith('ooi_gallery')) continue
    const w = c.widget
    assert.ok(ROLES.has(w.role), `${name}: role ${w.role}`)
    if (NAMED.has(w.role)) assert.ok(typeof w.label === 'string' && w.label.length, `${name}: label`)
    if (w.focusable) assert.match(w.label, /s\./, `${name}: a focusable control is named by its state`)
  }
})

const TYPES = new Set(['string', 'number', 'integer', 'boolean', 'array', 'object', 'null'])

/** One prop's schema held to what a JSON Schema and this kit's conventions require. */
function checkProp(name, p, schema, state) {
  assert.ok(p in state, `${name}.${p} is not in state`)
  for (const t of [schema.type].flat().filter(Boolean)) assert.ok(TYPES.has(t), `${name}.${p}: type ${t}`)
  assert.ok(schema.type || schema.description, `${name}.${p}: a type or a description`)
  if (schema.enum) {
    assert.ok(Array.isArray(schema.enum) && new Set(schema.enum).size === schema.enum.length, `${name}.${p}: enum`)
    assert.ok(schema.enum.includes(state[p]), `${name}.${p}: state default ${state[p]} not in enum`)
    if ('default' in schema) assert.ok(schema.enum.includes(schema.default), `${name}.${p}: default`)
  }
  if ('minimum' in schema && 'maximum' in schema) assert.ok(schema.minimum <= schema.maximum, `${name}.${p}: range`)
}

test('O6 interface.props is valid JSON Schema, each prop is in state, enums hold their default, events are "(cmd)" or named', () => {
  for (const [name, c] of Object.entries(components)) {
    if (!c.widget) continue
    const props = c.interface?.props
    assert.ok(props, `${name}: interface.props`)
    for (const [p, schema] of Object.entries(props)) checkProp(name, p, schema, c.widget.state)
    for (const e of Object.keys(c.interface.events ?? {})) assert.match(e, /^(\(cmd\)|[\w.]+)$/, `${name}: event ${e}`)
    if (props.cmd) assert.ok(c.interface.events?.['(cmd)'], `${name}: cmd needs the (cmd) event`)
  }
  const shell = generated.ooi_gallery.interface
  assert.ok(shell.props.page.enum.length === pages.length)
})

// --- the gallery against what the components declare ---------------------------------------------------------------------------
const FLAGS = ['disabled', 'invalid', 'loading', 'pressed', 'checked', 'required']

/** The values each prop takes across one gallery page, holding every prop to the component's interface. */
function shown(page) {
  const c = known[page.component], seen = {}
  assert.ok(c, `${page.id}: ${page.component}`)
  for (const sec of page.sections) for (const row of sec.rows) for (const col of sec.cols)
    for (const [k, v] of Object.entries({ ...page.base, ...row.props, ...col.props })) {
      if (c.interface) assert.ok(k in c.interface.props, `${page.id}: ${k} is not a prop of ${page.component}`)
      ;(seen[k] ??= new Set()).add(v)
    }
  return seen
}

test('O7 the gallery shows every enum value and every state flag of every component it lists, with props the component declares', () => {
  for (const page of pages) {
    const seen = shown(page), props = known[page.component].interface?.props ?? {}
    for (const [prop, schema] of Object.entries(props)) {
      for (const v of (schema.enum ?? []).filter(v => v !== '')) assert.ok(seen[prop]?.has(v), `${page.id}: ${prop}=${v} is not shown`)
      if (FLAGS.includes(prop)) assert.ok(seen[prop]?.has(true), `${page.id}: ${prop} is never true`)
    }
    if ([props.checked?.type].flat().includes('null')) assert.ok(seen.checked.has(null), `${page.id}: indeterminate`)
  }
  for (const name of Object.keys(components).filter(n => components[n].widget && !n.endsWith('_cell')))
    assert.ok(pages.some(p => p.component === name), `${name} has no gallery page`)
})

// --- the pack step ---------------------------------------------------------------------------------------------------------------
test('O8 the pack step resolves every name and every { fn }', () => {
  const out = mkdtempSync(path.join(tmpdir(), 'ooi-pack-'))
  try {
    const run = spawnSync('node', [path.join(root, 'build.mjs'), out], { encoding: 'utf8', timeout: 60000, stdio: ['ignore', 'pipe', 'pipe'] })
    assert.equal(run.status, 0, run.stderr)
    const bundle = JSON.parse(readFileSync(path.join(out, 'ooi.bundle.json'), 'utf8'))
    assert.ok(bundle.components.ooi_gallery && bundle.components.ooi_button && bundle.tokens.$themes.length === 2)
  } finally { rmSync(out, { recursive: true, force: true }) }
})

// --- overlays: the in-document pattern ----------------------------------------------------------------------------------------------
const overlays = Object.entries(components).flatMap(([name, c]) => (c.widget?.children ?? []).filter(k => k.overlay).map(k => [name, c, k]))

test('O9 every overlay child is bound to its owner: dismissed by open, shown by when, writing open back, and the owner declares open', () => {
  const owners = new Set(overlays.map(([name]) => name))
  for (const name of ['ooi_select', 'ooi_dropdown_menu', 'ooi_context_menu', 'ooi_popover'])
    assert.ok(owners.has(name), `${name} has no overlay child`)
  for (const [name, c, kid] of overlays) {
    assert.equal(kid.dismiss, 'open', `${name}: dismiss`)
    assert.match(kid.when, /s\.open/, `${name}: when`)
    assert.equal(kid.bind.open, 'open', `${name}: bind.open`)
    assert.ok('open' in c.interface.props && 'open' in c.widget.state, `${name}: open`)
    assert.ok(components[kid.use]?.widget?.interface !== undefined || components[kid.use].interface, `${name}: ${kid.use}`)
  }
  for (const name of ['ooi_menu', 'ooi_select_list', 'ooi_popover_panel', 'ooi_dialog', 'ooi_alert_dialog', 'ooi_sheet', 'ooi_command'])
    assert.ok(components[name].widget.focusable && 'open' in components[name].widget.state, `${name}: takes the focus, has open`)
})

// --- behaviour of the code, with no host: the handlers run on plain state --------------------------------------------------------------
const nothing = { px: 0, py: 0, w: 300, h: 40, hover: true, down: false }
const run = async (file, event, state, ...args) => { globalThis.token = n => resolved.light[n]; globalThis.measure = t => String(t).length * 7; return (await load(file)).interaction[event](state, ...args) }

test('O10 handlers: tabs choose by click and arrows, accordion toggles, pagination steps, a list picks, a command filters, a dialog cancels', async () => {
  const tabs = { ...stateOf('ooi_tabs'), items: [{ value: 'a', label: 'A' }, { value: 'b', label: 'B', disabled: true }, { value: 'c', label: 'C' }], value: 'a', cmd: 'tab' }
  assert.equal((await run('ooi_tabs.js', 'key', tabs, { key: 'ArrowRight' }, nothing)).value, 'c', 'arrows skip a disabled tab')
  assert.deepEqual((await run('ooi_tabs.js', 'click', tabs, { ...nothing, px: 4, py: 10 }))?.$cmd, 'tab', 'a click on the first tab')
  assert.equal(await run('ooi_tabs.js', 'key', tabs, { key: 'ArrowRight', ctrl: true }, nothing), undefined, 'a chord is the window\'s, not the tabs\'')
  // a bar: equal tabs centred in the frame, each with its own tip; a click and the arrows choose, the tip is a node's (the group gives none)
  const bar = { ...tabs, variant: 'bar', itemWidth: 100, items: [{ value: 'a', label: 'A', icon: 'cube', tip: 'A, Ctrl+1' }, { value: 'b', label: 'B', icon: 'flame', tip: 'B, Ctrl+2' }, { value: 'c', label: 'C', tip: 'C' }] }
  const tabsCode = await load('ooi_tabs.js')
  globalThis.token = n => resolved.light[n]; globalThis.measure = t => String(t).length * 7
  const at = (x) => ({ ...nothing, px: x, py: 10 })
  assert.deepEqual(tabsCode.tabBoxes(bar, nothing).map(b => b[0]), [0 + (300 - 304) / 2, 100 + 2 + (300 - 304) / 2, 204 + (300 - 304) / 2], 'the bar centres its equal tabs, 2 apart')
  assert.equal((await run('ooi_tabs.js', 'click', bar, at(150))).value, 'b', 'a click on the second tab of the bar')
  assert.equal(tabsCode.tabTip({ ...bar, variant: 'default' }, at(5)), 'A, Ctrl+1', 'the group gives the tip of the tab under the pointer in default and line')
  assert.equal(tabsCode.tabTip(bar, at(150)), '', 'in a bar the tips are the tabs\' own')
  assert.deepEqual(tabsCode.ringBox(bar, nothing), [0, 5, 96, 31], 'the ring is inside the chosen tab\'s face')
  assert.match(tabsCode.tabs(bar, nothing), /<rect[^>]*height="2"/, 'the chosen tab has its rule')
  const stays = { ...bar, wrap: false, items: bar.items.map(i => ({ ...i })) }
  assert.equal((await run('ooi_tabs.js', 'key', stays, { key: 'ArrowLeft' }, nothing)).value, 'a', 'wrap false: Left on the first stays on it (and still says so)')
  assert.equal((await run('ooi_tabs.js', 'key', bar, { key: 'ArrowLeft' }, nothing)).value, 'c', 'wrap (the default): Left on the first goes round to the last')
  assert.equal((await run('ooi_tabs.js', 'key', { ...stays, value: 'c' }, { key: 'Home' }, nothing)).value, 'a', 'Home goes to the first with wrap false too')
  const acc = { ...stateOf('ooi_accordion'), items: [{ value: 'a', title: 'A', open: true }, { value: 'b', title: 'B' }], current: 1 }
  const opened = await run('ooi_accordion.js', 'key', acc, { key: 'Enter' }, nothing)
  assert.deepEqual(opened.items.map(i => !!i.open), [false, true], 'single: opening closes the others')
  const pages = { ...stateOf('ooi_pagination'), page: 3, pages: 5, cmd: 'page' }
  assert.equal((await run('ooi_pagination.js', 'key', pages, { key: 'ArrowRight' })).page, 4)
  assert.equal(await run('ooi_pagination.js', 'key', { ...pages, page: 5 }, { key: 'ArrowRight' }), undefined, 'no page past the last')
  const list = { ...stateOf('ooi_select_list'), items: [{ label: 'A', value: 'a' }, { separator: true }, { label: 'B', value: 'b', disabled: true }, { label: 'C', value: 'c' }], current: 0, cmd: 'pick' }
  assert.equal((await run('ooi_select_list.js', 'key', list, { key: 'ArrowDown' })).current, 3, 'the arrows skip separators and disabled items')
  const picked = await run('ooi_select_list.js', 'key', { ...list, current: 3 }, { key: 'Enter' })
  assert.deepEqual([picked.value, picked.open, picked.$args.value], ['c', false, 'c'])
  assert.equal((await run('ooi_menu.js', 'key', list, { key: 'Escape' })).$dismiss, true)
  const command = { ...stateOf('ooi_command'), items: [{ header: 'G' }, { label: 'Calendar', value: 'cal' }, { label: 'Settings', value: 'set' }], query: 'set', cmd: 'run' }
  const ran = await run('ooi_command.js', 'key', { ...command, current: 0 }, { key: 'Enter' })
  assert.equal(ran.$args.value, 'set', 'the filtered row is the one run')
  assert.equal('items' in ran, false, 'the owner list is not replaced by the filtered one')
  const dialog = { ...stateOf('ooi_dialog'), cancelCmd: 'no' }
  assert.equal((await run('ooi_dialog.js', 'key', dialog, { key: 'Escape' })).$cmd, 'no')
  const scrim = await run('ooi_dialog.js', 'click', dialog, { px: 2, py: 2, w: 640, h: 360 })
  assert.equal(scrim?.open, false, 'a press on the scrim cancels a dialog')
  assert.equal(await run('ooi_alert_dialog.js', 'click', { ...stateOf('ooi_alert_dialog'), cancelCmd: 'no' }, { px: 2, py: 2, w: 640, h: 360 }), undefined, 'but not an alert dialog')
})

// --- icons ---------------------------------------------------------------------------------------------------------------------
test('O11 icons: every name draws a group in the ink, an "@" in a path is the ink, an unknown name draws nothing, and the editor set is there', async () => {
  const { ICONS, icon } = await load('ooi_icons.js')
  for (const name of ICONS) {
    const drawn = icon(name, '#123456', 1, 2, 16)
    assert.match(drawn, /^<g transform="translate\(1 2\) scale\(0\.666/, name)
    assert.ok(drawn.includes('stroke="#123456"') && !drawn.includes('@'), `${name}: ink drawn, no "@" left`)
  }
  assert.ok(icon('stop', '#123456', 0, 0).includes('fill="#123456"'), 'stop is a filled square in the ink')
  assert.equal(icon('no-such-icon', '#000000', 0, 0), '')
  const editor = 'alert arrowDown arrowUp code cube eye eyeOff flame grid image layers lock lockOpen maximize play redo retry save stop undo'.split(' ')
  assert.deepEqual(editor.filter(n => !ICONS.includes(n)), [], 'the domain icons the editor draws')
})

// --- the segmented toggle group ------------------------------------------------------------------------------------------------------
test('O12 segmented toggle group: one trough, the chosen cell raised inside it, the ring inside the face, a click chooses one', async () => {
  const items = [{ value: 'a', label: 'A', pressed: true }, { value: 'b', label: 'B' }, { value: 'c', label: 'C' }]
  const group = { ...stateOf('ooi_toggle_group'), items, type: 'single', variant: 'segmented', cmd: 'view', current: 1 }
  const ui = { ...nothing, w: 304, h: 32, hover: false }
  globalThis.token = n => resolved.light[n]
  const { faces } = await load('ooi_toggle_group.js')
  const drawn = faces(group, ui)
  assert.equal((drawn.match(/<rect/g) ?? []).length, 1 + items.length, 'a trough and one face per cell')
  assert.ok(drawn.includes(`fill="${resolved.light['color.secondary']}"`), 'the chosen cell is on the secondary surface')
  const { ringBox } = await load('ooi_groups.js')
  const [x, y, w, h] = ringBox(group, ui)
  assert.ok(x >= 0 && y >= 0 && x + w <= ui.w && y + h <= ui.h, 'the ring stays inside the group (a trough has no room outside)')
  const chosen = await run('ooi_toggle_group.js', 'click', group, { ...ui, hover: true, px: 150, py: 16 })
  assert.deepEqual([chosen.$args.value, chosen.items.map(i => !!i.pressed)], ['b', [false, true, false]], 'one is chosen, the others released')
})

// --- the slider's range colour -----------------------------------------------------------------------------------------------------
test('O13 slider: rangeColor picks the role of the range and the thumb border (primary by default), each 3:1 on the card in both themes', async () => {
  const { rangeInk, thumb } = await load('ooi_slider.js')
  const ink = (theme, rangeColor) => { globalThis.token = n => resolved[theme][n]; return rangeInk({ ...stateOf('ooi_slider'), value: 40, rangeColor }) }
  for (const theme of THEMES) {
    const role = { primary: 'color.primary', foreground: 'color.foreground', mutedForeground: 'color.mutedForeground' }
    for (const [rangeColor, token] of Object.entries(role)) {
      assert.equal(ink(theme, rangeColor), resolved[theme][token], `${rangeColor} in ${theme}`)
      assert.ok(contrast(resolved[theme][token], resolved[theme]['color.card']) >= 3, `${rangeColor} is 3:1 on the card in ${theme}`)
    }
    assert.equal(ink(theme, ''), resolved[theme]['color.primary'], 'an unknown role falls back to the primary')
  }
  globalThis.token = n => resolved.light[n]
  const drawn = thumb({ ...stateOf('ooi_slider'), value: 40, rangeColor: 'foreground' }, { ...nothing, w: 176, h: 28 })
  assert.ok(drawn.includes(`stroke="${resolved.light['color.foreground']}"`), 'the thumb border follows the range colour')
})

// --- a list's group column and detail ----------------------------------------------------------------------------------------------------
test('O14 list rows: a group is a quiet column before the labels, a detail sits at the right (before a listbox\'s check), neither without being asked', async () => {
  globalThis.token = n => resolved.light[n]
  const { rowsSvg } = await load('ooi_list.js')
  const ui = { ...nothing, hover: false, w: 300 }
  const plain = rowsSvg({ items: [{ label: 'Undo' }], current: 0, kind: 'command' }, ui)
  const grouped = rowsSvg({ items: [{ label: 'Undo', group: 'Edit', detail: 'was 1' }], current: 0, kind: 'command' }, ui)
  assert.ok(!plain.includes('Edit') && !plain.includes('was 1'), 'nothing extra drawn unasked')
  assert.ok(grouped.includes('Edit') && grouped.includes('was 1'), 'the group and the detail are drawn')
  const xOf = (svg, word) => Number(new RegExp(`<text[^>]*x="([\\d.]+)"[^>]*>${word}<`).exec(svg)?.[1])
  assert.ok(xOf(grouped, 'Undo') > xOf(plain, 'Undo'), 'the label moves right of the group column')
  const listbox = rowsSvg({ items: [{ label: 'Box', value: 'b', detail: 'saved 1' }], value: 'b', current: 0, kind: 'listbox' }, ui)
  const detailX = Number(/<text[^>]*x="([\d.]+)"[^>]*>saved 1</.exec(listbox)?.[1])
  assert.ok(detailX <= ui.w - 8 - 16 - 8, 'the detail ends before the check (at the right edge less the side, the check and a gap)')
})

// --- a list's leading bar ----------------------------------------------------------------------------------------------------------------
test('O15 list rows: `bar` names a colour role and marks the chosen row with a leading bar; the labels shift, nothing is drawn unasked', async () => {
  globalThis.token = n => resolved.light[n]
  const { rowsSvg } = await load('ooi_list.js')
  const ui = { ...nothing, hover: false, w: 300 }
  const items = [{ label: 'One' }, { label: 'Two' }]
  const without = rowsSvg({ items, current: 1, kind: 'command' }, ui)
  const marked = rowsSvg({ items, current: 1, bar: 'foreground', kind: 'command' }, ui)
  const bars = svg => (svg.match(/<rect[^>]*width="2"[^>]*\/>/g) ?? [])
  assert.equal(bars(without).length, 0, 'no bar unasked')
  assert.equal(bars(marked).length, 1, 'one bar, on the chosen row only')
  assert.ok(bars(marked)[0].includes(`fill="${resolved.light['color.foreground']}"`), 'in the named role')
  const xOf = (svg, word) => Number(new RegExp(`<text[^>]*x="([\\d.]+)"[^>]*>${word}<`).exec(svg)?.[1])
  assert.ok(xOf(marked, 'One') > xOf(without, 'One'), 'the labels start further in, clear of the bar')
})

test('O16 segmented toggle group: `chosen` names the role of the chosen cell\'s edge (the input colour unasked); the trough keeps its input edge', async () => {
  const items = [{ value: 'a', label: 'A', pressed: true }, { value: 'b', label: 'B' }]
  const group = { ...stateOf('ooi_toggle_group'), items, type: 'single', variant: 'segmented', current: 0 }
  const ui = { ...nothing, w: 200, h: 32, hover: false }
  globalThis.token = n => resolved.light[n]
  const { faces } = await load('ooi_toggle_group.js')
  const strokes = svg => [...svg.matchAll(/stroke="([^"]+)"/g)].map(m => m[1])
  const input = resolved.light['color.input'], foreground = resolved.light['color.foreground']
  assert.deepEqual(strokes(faces(group, ui)), [input, input], 'unasked: trough and chosen cell share the input edge')
  assert.deepEqual(strokes(faces({ ...group, chosen: 'foreground' }, ui)), [input, foreground], 'asked: only the chosen cell\'s edge changes')
})

test('O17 switch: `offThumb` names the unchecked thumb\'s role and holds the track at the input colour (3:1 for the thumb) in every phase; unasked, the thumb is the ground', async () => {
  const base = { ...stateOf('ooi_switch'), checked: false }
  const ui = { ...nothing, w: 40, h: 24, hover: false }
  for (const theme of THEMES) {
    globalThis.token = n => resolved[theme][n]
    const { mark } = await load('ooi_switch.js')
    const fills = svg => [...svg.matchAll(/fill="([^"]+)"/g)].map(m => m[1])
    assert.deepEqual(fills(mark(base, ui)), [resolved[theme]['color.input'], resolved[theme]['color.background']], `${theme}: unasked, the ground`)
    const hovered = fills(mark({ ...base, offThumb: 'foreground' }, { ...ui, hover: true }))
    assert.deepEqual(hovered, [resolved[theme]['color.input'], resolved[theme]['color.foreground']], `${theme}: the track keeps the input colour under the pointer, the thumb is the role`)
    assert.ok(contrast(resolved[theme]['color.foreground'], resolved[theme]['color.input']) >= 3, `${theme}: thumb 3:1 on the track`)
  }
})

test('O18 list: `offInk` draws a disabled row in that role, whole, in place of the fade; unasked it fades', async () => {
  globalThis.token = n => resolved.light[n]
  const { rowsSvg } = await load('ooi_list.js')
  const ui = { ...nothing, hover: false, w: 300 }
  const items = [{ label: 'Off', group: 'File', shortcut: 'Ctrl+O', disabled: true }]
  const list = { items, current: -1, kind: 'command' }
  const quiet = resolved.light['color.mutedForeground']
  const fills = svg => [...svg.matchAll(/<text[^>]*fill="([^"]+)"/g)].map(m => m[1])
  assert.ok(fills(rowsSvg(list, ui)).every(f => f !== quiet), 'unasked: every ink of the row is faded')
  assert.deepEqual(fills(rowsSvg({ ...list, offInk: 'mutedForeground' }, ui)), [quiet, quiet, quiet], 'asked: group, label and shortcut in the role')
})
