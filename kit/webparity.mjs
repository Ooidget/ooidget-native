// The kit on the web against the kit natively: each case the native tests drew (KIT_SHOTS: name.case.json, name.kit.bgra)
// drawn by the web runtime (ooidget-web) in headless Chrome (kit/web/kit.html, CPU raster) and every pixel compared. The web is
// the reference: native imitates it.
//   KIT_SHOTS=<dir> build/Release/ooidget_ui_kit_tests.exe
//   node kit/webparity.mjs <dir>            (writes name.web.bgra too: node kit/shots.mjs <dir> shows all three)
// Served from the folder holding ooidget-native (or this checkout) and ooidget-web, side by side. No packages:
// Chrome's DevTools protocol over the WebSocket Node has.
import { spawn } from 'node:child_process'
import fs from 'node:fs'
import http from 'node:http'
import os from 'node:os'
import path from 'node:path'
import zlib from 'node:zlib'
import { fileURLToPath } from 'node:url'
import { readBgra } from './shots.mjs'

const here = path.dirname(fileURLToPath(import.meta.url)), checkout = path.dirname(here), root = path.dirname(checkout)
const dir = process.argv[2]; if (!dir) { console.error('usage: node kit/webparity.mjs <shots dir>'); process.exit(2) }
const CHROME = process.env.CHROME || 'C:/Program Files/Google/Chrome/Application/chrome.exe'
const SHAPES = 0.002, TEXT = 0.002   // (as the native tests: shapes to within antialiasing; text tolerant of a glyph's edges)
const sleep = ms => new Promise(r => setTimeout(r, ms))

// the page and the kit, served: /ooidget-native/... (this checkout, whatever its folder's name) and /ooidget-web/...
const types = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.ttf': 'font/ttf' }
const server = http.createServer((req, res) => {
  let p = decodeURIComponent(new URL(req.url, 'http://x').pathname)
  p = p.startsWith('/ooidget-native/') ? path.join(checkout, p.slice('/ooidget-native/'.length)) : path.join(root, p)
  if (!p.startsWith(root) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { res.writeHead(404); return res.end() }
  res.writeHead(200, { 'content-type': types[path.extname(p)] || 'application/octet-stream' }); fs.createReadStream(p).pipe(res)
})
await new Promise(r => server.listen(0, '127.0.0.1', r))
const site = `http://127.0.0.1:${server.address().port}`

const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'ooidget-kit-chrome-')), PORT = 9333 + Math.floor(Math.random() * 500)
const chrome = spawn(CHROME, ['--headless=new', '--disable-gpu', '--hide-scrollbars', '--force-device-scale-factor=1', '--window-size=1200,800', '--font-render-hinting=none', '--disable-lcd-text',
  `--remote-debugging-port=${PORT}`, `--user-data-dir=${profile}`, '--no-first-run', '--no-default-browser-check', 'about:blank'], { stdio: 'ignore' })
let target = null
for (let i = 0; i < 100 && !target; i++) { try { target = (await (await fetch(`http://127.0.0.1:${PORT}/json`)).json()).find(t => t.type === 'page') } catch {} if (!target) await sleep(100) }
const ws = new WebSocket(target.webSocketDebuggerUrl); await new Promise(r => { ws.onopen = r })
let nextId = 1; const waiting = new Map()
ws.onmessage = e => { const m = JSON.parse(e.data); if (m.id && waiting.has(m.id)) { waiting.get(m.id)(m); waiting.delete(m.id) } }
const cdp = (method, params = {}) => new Promise(r => { const id = nextId++; waiting.set(id, r); ws.send(JSON.stringify({ id, method, params })) })
const evaluate = async expr => { const r = await cdp('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true }); if (r.result?.exceptionDetails) throw new Error(JSON.stringify(r.result.exceptionDetails)); return r.result?.result?.value }

function readPng (buf) {   // (Chrome's screenshot: 8-bit RGB / RGBA, any filter)
  let i = 8, w = 0, h = 0, ct = 0; const idat = []
  while (i < buf.length) { const len = buf.readUInt32BE(i), type = buf.toString('ascii', i + 4, i + 8), data = buf.subarray(i + 8, i + 8 + len); if (type === 'IHDR') { w = data.readUInt32BE(0); h = data.readUInt32BE(4); ct = data[9] } else if (type === 'IDAT') idat.push(data); i += 12 + len }
  const bpp = ct === 6 ? 4 : 3, raw = zlib.inflateSync(Buffer.concat(idat)), out = Buffer.alloc(w * h * 4), line = w * bpp
  let prev = Buffer.alloc(line)
  for (let y = 0; y < h; y++) {
    const f = raw[y * (line + 1)], cur = Buffer.from(raw.subarray(y * (line + 1) + 1, (y + 1) * (line + 1)))
    for (let x = 0; x < line; x++) { const a = x >= bpp ? cur[x - bpp] : 0, b = prev[x], c = x >= bpp ? prev[x - bpp] : 0, p = a + b - c, pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c)
      cur[x] = (cur[x] + (f === 1 ? a : f === 2 ? b : f === 3 ? (a + b) >> 1 : f === 4 ? (pa <= pb && pa <= pc ? a : pb <= pc ? b : c) : 0)) & 255 }
    for (let x = 0; x < w; x++) { out[(y * w + x) * 4] = cur[x * bpp]; out[(y * w + x) * 4 + 1] = cur[x * bpp + 1]; out[(y * w + x) * 4 + 2] = cur[x * bpp + 2]; out[(y * w + x) * 4 + 3] = 255 }
    prev = cur
  }
  return { w, h, px: out }
}

let failed = 0
try {
  await cdp('Page.enable'); await cdp('Runtime.enable')
  await cdp('Page.navigate', { url: `${site}/ooidget-native/kit/web/kit.html` })
  for (let i = 0; i < 100 && !(await evaluate('window.ready === true')); i++) await sleep(100)
  for (const f of fs.readdirSync(dir).filter(f => f.endsWith('.case.json')).sort()) {
    const name = f.slice(0, -10), c = JSON.parse(fs.readFileSync(path.join(dir, f), 'utf8'))
    await evaluate(`window.show(${JSON.stringify(c)})`)
    const shot = await cdp('Page.captureScreenshot', { format: 'png', clip: { x: 0, y: 0, width: c.w, height: c.h, scale: 1 } })
    const web = readPng(Buffer.from(shot.result.data, 'base64')), kit = readBgra(path.join(dir, `${name}.kit.bgra`))
    const bgra = Buffer.alloc(8 + web.w * web.h * 4); bgra.writeUInt32LE(web.w, 0); bgra.writeUInt32LE(web.h, 4)
    for (let i = 0; i < web.w * web.h; i++) { bgra[8 + i * 4] = web.px[i * 4 + 2]; bgra[9 + i * 4] = web.px[i * 4 + 1]; bgra[10 + i * 4] = web.px[i * 4]; bgra[11 + i * 4] = 255 }
    fs.writeFileSync(path.join(dir, `${name}.web.bgra`), bgra)
    // (shapes: pixels more than 24 apart; text - DirectWrite's glyphs against Chrome's - tolerant, as tests/webparity.mjs
    //  is: off by over 40 from every pixel within one, both ways)
    const W = kit.w, H = kit.h, d = (P, Q, i, j) => Math.max(Math.abs(P[i] - Q[j]), Math.abs(P[i + 1] - Q[j + 1]), Math.abs(P[i + 2] - Q[j + 2]))
    const near = (P, Q, x, y) => { let best = 1e9; for (let dy = -1; dy <= 1; dy++) for (let dx = -1; dx <= 1; dx++) { const xx = x + dx, yy = y + dy; if (xx >= 0 && yy >= 0 && xx < W && yy < H) best = Math.min(best, d(P, Q, (y * W + x) * 4, (yy * W + xx) * 4)) } return best }
    const text = /menu|status|stepper|dialog|primary|winui_(?!scroll|window|slider)/.test(name)
    let off = 0, worst = 0
    for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) { const i = (y * W + x) * 4, m = d(kit.px, web.px, i, i); worst = Math.max(worst, m)
      if (text ? m > 40 && near(kit.px, web.px, x, y) > 40 && near(web.px, kit.px, x, y) > 40 : m > 24) off++ }
    const apart = off / (W * H), ok = apart <= (text ? TEXT : SHAPES)
    if (!ok) failed++
    console.log(`${ok ? 'ok  ' : 'FAIL'} ${name.padEnd(22)} apart ${(apart * 100).toFixed(4)}%  worst ${worst}`)
  }
} finally { ws.close(); chrome.kill(); server.close() }
process.exit(failed ? 1 : 0)
