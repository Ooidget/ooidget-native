// paintc: painters (Paint.h - JS drawing with ooidget_ui::Canvas's calls) compiled to C++, so they draw at native speed
// with the pixels their source draws in QuickJS - on either target (PaintTarget.h: the Canvas, or Skia). Each is
// registered by its exact source (ooidget_ui::registerPainter); a source it cannot compile
// is said why and stays interpreted.
//
//   node paintc.mjs <painters.json: { name: source } | [source]> <out.cpp>
//   import { compilePainters } from './paintc.mjs'   ->  { cpp, compiled: [name], skipped: [{ name, why }] }
//
// The subset: one arrow function (g, box, s, layer) => ...; const / let (and array patterns), if / else, for (;;),
// for (const x of xs), while, break, continue, return; numbers, strings, template literals, true / false / null /
// undefined, arrays (and ...spread); + - * / % ** < <= > >= == != === !== && || ?? ! - + ?: = += -= *= /= %= ++ --;
// a.b, a[i]; g's calls; Math's functions and constants; String, Number, Boolean, isNaN; strings' and arrays' methods
// (PaintRt.h's call: slice, toUpperCase, padStart, join, push, includes, ...), arrays' forEach and map with an arrow;
// local arrow functions (const f = (a, b) => ...). Not: objects, classes, closures that escape, throw, try, var.

// ---- tokens
const PUNCT = ['...', '===', '!==', '**=', '=>', '==', '!=', '<=', '>=', '&&', '||', '??', '++', '--', '+=', '-=', '*=', '/=', '%=', '**',
  '+', '-', '*', '/', '%', '<', '>', '!', '?', ':', '.', ',', ';', '(', ')', '[', ']', '{', '}', '=']
class Fail extends Error {}
function tokens (src) {
  const out = []; let i = 0; let line = 1
  const fail = m => { throw new Fail(`line ${line}: ${m}`) }
  while (i < src.length) {
    const ch = src[i]
    if (ch === '\n') { line++; i++; continue }
    if (/\s/.test(ch)) { i++; continue }
    if (src.startsWith('//', i)) { while (i < src.length && src[i] !== '\n') i++; continue }
    if (src.startsWith('/*', i)) { const e = src.indexOf('*/', i + 2); if (e < 0) fail('an unclosed comment'); line += src.slice(i, e).split('\n').length - 1; i = e + 2; continue }
    if (/[0-9]/.test(ch) || (ch === '.' && /[0-9]/.test(src[i + 1]))) {
      const m = /^(0[xX][0-9a-fA-F]+|0[bB][01]+|(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?)/.exec(src.slice(i)); out.push({ t: 'num', v: Number(m[0]), line }); i += m[0].length; continue
    }
    if (/[A-Za-z_$]/.test(ch)) { const m = /^[A-Za-z_$][\w$]*/.exec(src.slice(i)); out.push({ t: 'id', v: m[0], line }); i += m[0].length; continue }
    if (ch === '"' || ch === "'") {
      let s = ''; i++
      while (i < src.length && src[i] !== ch) { if (src[i] === '\\') { s += esc(src[i + 1]); i += 2 } else { if (src[i] === '\n') fail('a string across lines'); s += src[i++] } }
      if (i >= src.length) fail('an unclosed string'); i++; out.push({ t: 'str', v: s, line }); continue
    }
    if (ch === '`') {   // (its parts: strings and the source of each ${...}, tokenized again)
      i++; const parts = []; let s = ''
      while (i < src.length && src[i] !== '`') {
        if (src[i] === '\\') { s += esc(src[i + 1]); i += 2 } else if (src.startsWith('${', i)) {
          parts.push(s); s = ''; let depth = 1, j = i + 2
          while (j < src.length && depth) { if (src[j] === '{') depth++; else if (src[j] === '}') depth--; if (depth) j++ }
          parts.push({ src: src.slice(i + 2, j) }); i = j + 1
        } else { if (src[i] === '\n') line++; s += src[i++] }
      }
      if (i >= src.length) fail('an unclosed template'); i++; parts.push(s); out.push({ t: 'tmpl', v: parts, line }); continue
    }
    const p = PUNCT.find(p => src.startsWith(p, i)); if (!p) fail(`"${ch}"`)
    out.push({ t: 'p', v: p, line }); i += p.length
  }
  out.push({ t: 'eof', v: '', line }); return out
}
function esc (c) { return { n: '\n', t: '\t', r: '\r', '0': '\0', b: '\b', f: '\f', v: '\v' }[c] ?? c }

// ---- parse: an AST of the subset
function parse (src) {
  const T = tokens(src); let k = 0
  const peek = (o = 0) => T[k + o]; const next = () => T[k++]
  const fail = (m, t = peek()) => { throw new Fail(`line ${t.line}: ${m}`) }
  const is = (v, o = 0) => { const t = peek(o); return (t.t === 'p' || t.t === 'id') && t.v === v }
  const eat = v => { if (!is(v)) fail(`"${v}" expected, "${peek().v}" found`); return next() }
  const KW = new Set(['const', 'let', 'var', 'if', 'else', 'for', 'of', 'while', 'do', 'return', 'break', 'continue', 'function', 'class', 'new', 'throw', 'try', 'catch', 'switch', 'this', 'typeof', 'in', 'instanceof', 'delete', 'void', 'yield', 'await', 'async'])
  const BIN = { '??': 1, '||': 2, '&&': 3, '==': 6, '!=': 6, '===': 6, '!==': 6, '<': 7, '>': 7, '<=': 7, '>=': 7, '+': 9, '-': 9, '*': 10, '/': 10, '%': 10, '**': 11 }

  function arrowAhead () {   // (( ... ) => or x =>)
    if (peek().t === 'id' && !KW.has(peek().v) && is('=>', 1)) return true
    if (!is('(')) return false
    let d = 0, j = k; for (; j < T.length; j++) { const t = T[j]; if (t.t === 'p' && (t.v === '(' || t.v === '[')) d++; else if (t.t === 'p' && (t.v === ')' || t.v === ']')) { d--; if (!d) break } }
    return T[j + 1] && T[j + 1].t === 'p' && T[j + 1].v === '=>'
  }
  function pattern () {   // (a name, or [a, b, ...] of names)
    if (is('[')) { next(); const els = []; while (!is(']')) { els.push(peek().t === 'id' && !KW.has(peek().v) ? next().v : fail('a name in the pattern')); if (!is(']')) eat(',') } next(); return { pat: els } }
    const t = next(); if (t.t !== 'id' || KW.has(t.v)) fail('a name expected', t); return t.v
  }
  function arrow () {
    const params = []
    if (peek().t === 'id') params.push({ p: next().v, def: null }); else {
      eat('('); while (!is(')')) { const p = pattern(); let def = null; if (is('=')) { next(); def = assign() } params.push({ p, def }); if (!is(')')) eat(',') } eat(')')
    }
    eat('=>')
    const body = is('{') ? block() : assign()
    return { k: 'arrow', params, body }
  }
  function primary () {
    const t = peek()
    if (t.t === 'num') { next(); return { k: 'num', v: t.v } }
    if (t.t === 'str') { next(); return { k: 'str', v: t.v } }
    if (t.t === 'tmpl') { next(); return { k: 'tmpl', parts: t.v.map(p => typeof p === 'string' ? p : parse(`(${p.src})`).expr) } }
    if (arrowAhead()) return arrow()
    if (is('(')) { next(); const e = expr(); eat(')'); return e }
    if (is('[')) {
      next(); const items = []
      while (!is(']')) { if (is('...')) { next(); items.push({ spread: assign() }) } else items.push(assign()); if (!is(']')) eat(',') }
      next(); return { k: 'arr', items }
    }
    if (t.t === 'id') {
      if (t.v === 'true' || t.v === 'false') { next(); return { k: 'bool', v: t.v === 'true' } }
      if (t.v === 'null') { next(); return { k: 'null' } }
      if (t.v === 'undefined') { next(); return { k: 'undef' } }
      if (KW.has(t.v)) fail(`"${t.v}" is not in the subset`)
      next(); return { k: 'id', name: t.v }
    }
    if (is('{')) fail('objects are not in the subset')
    fail(`"${t.v}" unexpected`)
  }
  function postfix () {
    let e = primary()
    for (;;) {
      if (is('.')) { next(); const t = next(); if (t.t !== 'id') fail('a property name', t); e = { k: 'member', obj: e, prop: t.v } } else if (is('[')) { next(); e = { k: 'index', obj: e, idx: expr() }; eat(']') } else if (is('(')) {
        next(); const args = []; while (!is(')')) { if (is('...')) fail('spread arguments are not in the subset'); args.push(assign()); if (!is(')')) eat(',') } next(); e = { k: 'call', callee: e, args }
      } else if (is('++') || is('--')) { e = { k: 'update', op: next().v, prefix: false, arg: e } } else return e
    }
  }
  function unary () {
    if (is('!') || is('-') || is('+')) { const op = next().v; return { k: 'unary', op, arg: unary() } }
    if (is('++') || is('--')) { const op = next().v; return { k: 'update', op, prefix: true, arg: unary() } }
    if (is('typeof') || is('new') || is('delete') || is('void')) fail(`"${peek().v}" is not in the subset`)
    return postfix()
  }
  function binary (min) {
    let l = unary()
    for (;;) {
      const t = peek(); if (t.t !== 'p' || !(t.v in BIN) || BIN[t.v] < min) return l
      const op = next().v; const prec = BIN[op]
      const r = op === '**' ? binary(prec) : binary(prec + 1)
      l = { k: op === '&&' || op === '||' || op === '??' ? 'logical' : 'bin', op, l, r }
    }
  }
  function cond () {
    const c = binary(1); if (!is('?')) return c
    next(); const a = assign(); eat(':'); const b = assign(); return { k: 'cond', c, a, b }
  }
  function assign () {
    if (arrowAhead()) return arrow()
    const l = cond()
    if (peek().t === 'p' && ['=', '+=', '-=', '*=', '/=', '%=', '**='].includes(peek().v)) {
      if (!['id', 'member', 'index'].includes(l.k)) fail('assigning to that is not in the subset')
      const op = next().v; return { k: 'assign', op, target: l, value: assign() }
    }
    return l
  }
  function expr () { const e = assign(); if (is(',')) fail('the comma operator is not in the subset'); return e }
  function semi () { if (is(';')) next() }
  function decl () {
    const kind = next().v; if (kind === 'var') fail('"var" is not in the subset: const or let')
    const decls = []
    for (;;) { const p = pattern(); let init = null; if (is('=')) { next(); init = assign() } decls.push({ p, init }); if (!is(',')) break; next() }
    return { k: 'decl', kind, decls }
  }
  function stmt () {
    if (is('{')) return block()
    if (is('const') || is('let') || is('var')) { const d = decl(); semi(); return d }
    if (is('if')) { next(); eat('('); const c = expr(); eat(')'); const a = stmt(); let b = null; if (is('else')) { next(); b = stmt() } return { k: 'if', c, a, b } }
    if (is('while')) { next(); eat('('); const c = expr(); eat(')'); return { k: 'while', c, body: stmt() } }
    if (is('for')) {
      next(); eat('(')
      if ((is('const') || is('let')) && is('of', 2) || (is('const') || is('let')) && is('[', 1)) {
        const save = k; next(); const p = pattern()
        if (is('of')) { next(); const it = expr(); eat(')'); return { k: 'forof', p, it, body: stmt() } }
        k = save
      }
      const init = is(';') ? null : (is('const') || is('let') || is('var')) ? decl() : { k: 'expr', e: expr() }; eat(';')
      const test = is(';') ? null : expr(); eat(';')
      const update = is(')') ? null : expr(); eat(')')
      return { k: 'for', init, test, update, body: stmt() }
    }
    if (is('return')) { next(); const e = is(';') || is('}') ? null : expr(); semi(); return { k: 'return', e } }
    if (is('break')) { next(); semi(); return { k: 'break' } }
    if (is('continue')) { next(); semi(); return { k: 'continue' } }
    if (is(';')) { next(); return { k: 'empty' } }
    if (peek().t === 'id' && KW.has(peek().v)) fail(`"${peek().v}" is not in the subset`)
    const e = expr(); semi(); return { k: 'expr', e }
  }
  function block () { eat('{'); const body = []; while (!is('}')) body.push(stmt()); next(); return { k: 'block', body } }
  const e = expr(); if (peek().t !== 'eof') fail(`"${peek().v}" after the painter`)
  return { expr: e }
}

// ---- emit C++ (every value a paintrt::V)
const MATH1 = { sin: 'std::sin', cos: 'std::cos', tan: 'std::tan', asin: 'std::asin', acos: 'std::acos', atan: 'std::atan', sqrt: 'std::sqrt', cbrt: 'std::cbrt', abs: 'std::fabs', floor: 'std::floor', ceil: 'std::ceil', round: 'jsRound', trunc: 'std::trunc', log: 'std::log', log2: 'std::log2', log10: 'std::log10', exp: 'std::exp', sign: 'sign', sinh: 'std::sinh', cosh: 'std::cosh', tanh: 'std::tanh' }
const MATH2 = { atan2: 'std::atan2', pow: 'std::pow' }
const MATHC = { PI: 'M_PI_', E: '2.718281828459045', SQRT2: '1.4142135623730951', LN2: '0.6931471805599453', LN10: '2.302585092994046', SQRT1_2: '0.7071067811865476' }
const G_CALLS = new Set(['fill', 'outline', 'line', 'polyline', 'polygon', 'circle', 'ellipse', 'ellipseOutline', 'arc', 'linearFill', 'radial', 'text', 'image', 'pushView', 'pushAffine', 'popTransform', 'pushOpacity', 'popOpacity', 'clip', 'clipRounded', 'unclip'])
const cstr = s => '"' + [...new TextEncoder().encode(s)].map(b => b === 34 ? '\\"' : b === 92 ? '\\\\' : b >= 32 && b < 127 ? String.fromCharCode(b) : '\\x' + b.toString(16).padStart(2, '0') + '""').join('') + '"'
const cnum = v => Number.isNaN(v) ? 'std::numeric_limits<double>::quiet_NaN()' : !Number.isFinite(v) ? (v > 0 ? '' : '-') + 'std::numeric_limits<double>::infinity()' : Number.isInteger(v) ? `${v}.0` : `${v}`

function emitPainter (ast) {
  const f = ast.expr; if (f.k !== 'arrow') throw new Fail('a painter is one arrow function: (g, box, s, layer) => ...')
  const [gp, ...rest] = f.params.map(p => p.p); if (typeof gp !== 'string') throw new Fail('its first parameter: g, a name')
  let tmp = 0; const t = () => `t${++tmp}_`
  const scopes = [new Map()]   // (each name: 'v' a value, 'f' a local function)
  const declare = (n, kind) => scopes[scopes.length - 1].set(n, kind)
  const lookup = n => { for (let i = scopes.length - 1; i >= 0; i--) if (scopes[i].has(n)) return scopes[i].get(n); return null }
  const vn = n => `v_${n}`
  const fail = m => { throw new Fail(m) }

  function lval (e) {
    if (e.k === 'id') { const kind = lookup(e.name); if (kind !== 'v') fail(`"${e.name}": not a variable of the painter`); return { get: vn(e.name), set: v => `(${vn(e.name)} = ${v})` } }
    if (e.k === 'index' || e.k === 'member') {
      const o = t(), i = t(); const oe = ex(e.obj), ie = e.k === 'index' ? ex(e.idx) : `V(${cstr(e.prop)})`
      return { pre: [o, oe, i, ie], get: `at(${o}, ${i})`, set: v => `([&]() -> V { V ${o} = ${oe}; V ${i} = ${ie}; V x_ = ${v}; setAt(${o}, ${i}, x_); return x_; }())` }
    }
    fail('assigning to that is not in the subset')
  }
  function arith (op, a, b) {
    if (op === '+') return `add(${a}, ${b})`
    if (op === '**') return `V(std::pow(num(${a}), num(${b})))`
    if (op === '%') return `V(mod(num(${a}), num(${b})))`
    return `V(num(${a}) ${op} num(${b}))`
  }
  function ex (e) {
    switch (e.k) {
      case 'num': return `V(${cnum(e.v)})`
      case 'str': return `V(std::string(${cstr(e.v)}, ${new TextEncoder().encode(e.v).length}))`
      case 'bool': return `V(${e.v})`
      case 'null': return 'V::null()'
      case 'undef': return 'V()'
      case 'tmpl': return `V(${e.parts.map(p => typeof p === 'string' ? `std::string(${cstr(p)})` : `str(${ex(p)})`).join(' + ') || 'std::string()'})`
      case 'id': {
        if (e.name === gp) fail(`"${gp}" is used only to call its methods`)
        const kind = lookup(e.name); if (!kind) fail(`"${e.name}" is not defined in the painter`)
        if (kind === 'f') fail(`"${e.name}", a function, used as a value`)
        return vn(e.name)
      }
      case 'arr': {
        if (!e.items.some(i => i.spread)) return `V::arr({ ${e.items.map(i => ex(i)).join(', ')} })`
        return `([&]() -> V { std::vector<V> xs_; ${e.items.map(i => i.spread ? `{ V sp_ = spread(${ex(i.spread)}); xs_.insert(xs_.end(), sp_.a->begin(), sp_.a->end()); }` : `xs_.push_back(${ex(i)});`).join(' ')} return V::arr(std::move(xs_)); }())`
      }
      case 'member':
        if (e.obj.k === 'id' && e.obj.name === 'Math' && !lookup('Math')) { if (!(e.prop in MATHC)) fail(`Math.${e.prop}`); return `V(${MATHC[e.prop] === 'M_PI_' ? '3.141592653589793' : MATHC[e.prop]})` }
        return `get(${ex(e.obj)}, ${cstr(e.prop)})`
      case 'index': return `at(${ex(e.obj)}, ${ex(e.idx)})`
      case 'unary':
        if (e.op === '!') return `V(!truthy(${ex(e.arg)}))`
        return e.op === '-' ? `V(-num(${ex(e.arg)}))` : `V(num(${ex(e.arg)}))`
      case 'update': {
        const lv = lval(e.arg); const d = e.op === '++' ? '+' : '-'
        if (e.arg.k === 'id') return e.prefix ? lv.set(`V(num(${lv.get}) ${d} 1)`) : `([&]() -> V { V o_ = V(num(${lv.get})); ${lv.get} = V(o_.n ${d} 1); return o_; }())`
        fail('++ and -- of an element are not in the subset')
      }
      case 'bin': {
        const a = ex(e.l), b = ex(e.r)
        switch (e.op) {
          case '===': return `V(strictEq(${a}, ${b}))`
          case '!==': return `V(!strictEq(${a}, ${b}))`
          case '==': return `V(looseEq(${a}, ${b}))`
          case '!=': return `V(!looseEq(${a}, ${b}))`
          case '<': return `V(less(${a}, ${b}))`
          case '>': return `V(less(${b}, ${a}))`
          case '<=': return `V(lessEq(${a}, ${b}))`
          case '>=': return `V(lessEq(${b}, ${a}))`
          default: return arith(e.op, a, b)
        }
      }
      case 'logical': {
        const a = ex(e.l), b = ex(e.r)
        if (e.op === '&&') return `([&]() -> V { V l_ = ${a}; return truthy(l_) ? ${b} : l_; }())`
        if (e.op === '||') return `([&]() -> V { V l_ = ${a}; return truthy(l_) ? l_ : ${b}; }())`
        return `([&]() -> V { V l_ = ${a}; return l_.t == V::U || l_.t == V::Z ? ${b} : l_; }())`
      }
      case 'cond': return `(truthy(${ex(e.c)}) ? V(${ex(e.a)}) : V(${ex(e.b)}))`
      case 'assign': {
        const lv = lval(e.target); const v = ex(e.value)
        if (e.op === '=') return lv.set(v)
        const op = e.op.slice(0, -1)
        if (e.target.k === 'id') return lv.set(arith(op, lv.get, v))
        const [o, oe, i, ie] = lv.pre
        return `([&]() -> V { V ${o} = ${oe}; V ${i} = ${ie}; V x_ = ${arith(op, `at(${o}, ${i})`, v)}; setAt(${o}, ${i}, x_); return x_; }())`
      }
      case 'call': return call(e)
      case 'arrow': fail('an arrow function as a value: only as const f = ..., or given to forEach / map')
    }
    fail(`${e.k} is not in the subset`)
  }
  const args = list => list.map(a => ex(a)).join(', ')
  function lambda (fn, n) {   // (an arrow given to forEach / map: called with (item, index))
    if (fn.k === 'arrow') return arrowCpp(fn)
    if (fn.k === 'id' && lookup(fn.name) === 'f') return vn(fn.name)
    fail(`${n} takes an arrow function, or a local one`)
  }
  function call (e) {
    const c = e.callee
    if (c.k === 'member' && c.obj.k === 'id' && c.obj.name === gp) {
      if (!G_CALLS.has(c.prop)) fail(`g.${c.prop} is not one of the Canvas's calls`)
      return `(g_.${c.prop}(${args(e.args)}), V())`
    }
    if (c.k === 'member' && c.obj.k === 'id' && c.obj.name === 'Math' && !lookup('Math')) {
      const a = e.args.map(x => `num(${ex(x)})`)
      if (c.prop in MATH1) return `V(${MATH1[c.prop]}(${a[0] ?? 'std::numeric_limits<double>::quiet_NaN()'}))`
      if (c.prop in MATH2) return `V(${MATH2[c.prop]}(${a[0]}, ${a[1]}))`
      if (c.prop === 'min' || c.prop === 'max') return `V(js${c.prop === 'min' ? 'Min' : 'Max'}({ ${a.join(', ')} }))`
      if (c.prop === 'hypot') return `V(std::sqrt(${a.map(x => `(${x}) * (${x})`).join(' + ') || '0.0'}))`
      fail(`Math.${c.prop}`)
    }
    if (c.k === 'id' && !lookup(c.name)) {
      const a = e.args[0] ? ex(e.args[0]) : 'V()'
      if (c.name === 'String') return `V(str(${a}))`
      if (c.name === 'Number') return `V(num(${a}))`
      if (c.name === 'Boolean') return `V(truthy(${a}))`
      if (c.name === 'isNaN') return `V(std::isnan(num(${a})))`
      fail(`"${c.name}" is not defined in the painter`)
    }
    if (c.k === 'id' && lookup(c.name) === 'f') return `${vn(c.name)}(${args(e.args)})`
    if (c.k === 'member' && (c.prop === 'forEach' || c.prop === 'map')) {
      const fn = lambda(e.args[0], c.prop); const o = t()
      if (c.prop === 'forEach') return `([&]() -> V { V ${o} = ${ex(c.obj)}; auto f_ = ${fn}; const size_t n_ = len(${o}); for (size_t i_ = 0; i_ < n_; ++i_) f_(at(${o}, V((double)i_)), V((double)i_)); return V(); }())`
      return `([&]() -> V { V ${o} = ${ex(c.obj)}; auto f_ = ${fn}; const size_t n_ = len(${o}); std::vector<V> r_; r_.reserve(n_); for (size_t i_ = 0; i_ < n_; ++i_) r_.push_back(f_(at(${o}, V((double)i_)), V((double)i_))); return V::arr(std::move(r_)); }())`
    }
    if (c.k === 'member') return `call(${ex(c.obj)}, ${cstr(c.prop)}, { ${args(e.args)} })`
    fail('that call is not in the subset')
  }
  function bindPattern (p, value, out) {   // (a name, or [a, b]: each from the value)
    if (typeof p === 'string') { out.push(`V ${vn(p)} = ${value};`); declare(p, 'v'); return }
    const o = t(); out.push(`V ${o} = ${value};`)
    p.pat.forEach((n, i) => { out.push(`V ${vn(n)} = at(${o}, V(${i}.0));`); declare(n, 'v') })
  }
  function arrowCpp (fn) {   // (a lambda of V; its parameters defaulting as JS's: undefined, or their default)
    scopes.push(new Map()); const out = []
    const ps = fn.params.map((p, i) => `V a${i}_ = V()`)
    fn.params.forEach((p, i) => bindPattern(p.p, p.def ? `(a${i}_.t == V::U ? V(${ex(p.def)}) : a${i}_)` : `a${i}_`, out))
    let body
    if (fn.body.k === 'block') body = out.join(' ') + ' ' + fn.body.body.map(s => st(s, true)).join('\n') + ' return V();'
    else body = out.join(' ') + ` return ${ex(fn.body)};`
    scopes.pop()
    return `[&](${ps.join(', ')}) -> V { ${body} }`
  }
  function st (s, inFn) {
    switch (s.k) {
      case 'block': { scopes.push(new Map()); const b = s.body.map(x => st(x, inFn)).join('\n'); scopes.pop(); return `{ ${b} }` }
      case 'empty': return ';'
      case 'expr': return `(void)(${ex(s.e)});`
      case 'decl': {
        const out = []
        for (const d of s.decls) {
          if (s.kind === 'const' && typeof d.p === 'string' && d.init && d.init.k === 'arrow') {   // (a local function: may call itself? no - declared after)
            const l = arrowCpp(d.init); declare(d.p, 'f'); out.push(`auto ${vn(d.p)} = ${l};`); continue
          }
          bindPattern(d.p, d.init ? ex(d.init) : 'V()', out)
        }
        return out.join(' ')
      }
      case 'if': return `if (truthy(${ex(s.c)})) ${wrap(s.a, inFn)}${s.b ? ` else ${wrap(s.b, inFn)}` : ''}`
      case 'while': return `while (truthy(${ex(s.c)})) ${wrap(s.body, inFn)}`
      case 'for': {
        scopes.push(new Map())
        const init = s.init ? (s.init.k === 'decl' ? st(s.init, inFn) : `(void)(${ex(s.init.e)});`) : ''
        const r = `{ ${init} for (; ${s.test ? `truthy(${ex(s.test)})` : 'true'}; ${s.update ? `(void)(${ex(s.update)})` : ''}) ${wrap(s.body, inFn)} }`
        scopes.pop(); return r
      }
      case 'forof': {
        const o = t(); const it = ex(s.it); scopes.push(new Map()); const out = []
        bindPattern(s.p, `at(${o}, V((double)i_))`, out)
        const r = `{ V ${o} = ${it}; const size_t n${o} = len(${o}); for (size_t i_ = 0; i_ < n${o}; ++i_) { ${out.join(' ')} ${wrap(s.body, inFn)} } }`
        scopes.pop(); return r
      }
      case 'return': return inFn ? `return ${s.e ? ex(s.e) : 'V()'};` : `{ ${s.e ? `(void)(${ex(s.e)}); ` : ''}return; }`
      case 'break': return 'break;'
      case 'continue': return 'continue;'
    }
    fail(`${s.k} is not in the subset`)
  }
  const wrap = (s, inFn) => { scopes.push(new Map()); const r = st(s, inFn); scopes.pop(); return s.k === 'block' ? r : `{ ${r} }` }

  // the painter: its parameters (box, s, layer - their names its own), then its body, drawn straight; g closed after
  const pre = []
  const given = ['box_', 's_', 'layer_']
  rest.forEach((p, i) => { if (i < 3) bindPattern(p, `V::of(${given[i]})`, pre) })
  f.params.forEach((p, i) => { if (p.def) fail('a painter\'s parameters have no defaults') })
  const body = f.body.k === 'block' ? f.body.body.map(s => st(s, false)).join('\n') : `(void)(${ex(f.body)});`
  return `${pre.join(' ')}\n  [&]() {\n${body}\n  }();`
}

function hasThrow (src) { return /(^|[^\w$])throw([^\w$]|$)/.test(src) }

export function compilePainters (painters) {
  const list = Array.isArray(painters) ? painters.map((s, i) => [String(i), s]) : Object.entries(painters)
  const compiled = [], skipped = [], fns = []
  const seen = new Map()
  for (const [name, src] of list) {
    if (seen.has(src)) { compiled.push(name); continue }
    try {
      if (hasThrow(src)) throw new Fail('it throws: what it drew before would stay drawn - left to QuickJS, which draws nothing then')
      const body = emitPainter(parse(src))
      const i = fns.length; seen.set(src, i)
      fns.push({ name, src, body, i }); compiled.push(name)
    } catch (e) {
      if (!(e instanceof Fail)) throw e
      skipped.push({ name, why: e.message })
    }
  }
  const lit = s => {   // (its source exactly, as raw literals MSVC takes: pieces under its 16 KB limit)
    const bytes = new TextEncoder().encode(s); if (!bytes.length) return '""'
    let delim = 'P'; while (s.includes(`)${delim}"`)) delim += 'P'
    const pieces = []; for (let a = 0; a < s.length; a += 4000) pieces.push(`R"${delim}(${s.slice(a, a + 4000)})${delim}"`)
    return pieces.join('\n    ')
  }
  const out = [`// Generated by ooidget-native/tools/paintc.mjs - do not edit: compile the painters again.`,
    `#include "PaintRt.h"`, `#include "Paint.h"`, '',
    'namespace {', 'using namespace ooidget_ui::paintrt;', 'using json = nlohmann::json;',
    '#pragma warning(push)', '#pragma warning(disable: 4100 4189 4456 4457 4458 4702)']
  for (const f of fns) {
    out.push('', `// ${f.name}`, `const char* const src${f.i}_ =\n    ${lit(f.src)};`,
      `void paint${f.i}_(ooidget_ui::PaintTarget& t_, const json& box_, const json& s_, const json& layer_)`,
      `{\n  G g_{ t_ };\n  ${f.body}\n  g_.close();\n}`)
  }
  out.push('#pragma warning(pop)', '}', '',
    '// every painter here, by its source: given to reg (ooidget_ui::registerPainter)',
    'void ooidgetUiRegisterPainters(void (*reg)(const std::string& source, ooidget_ui::NativePainter fn))', '{',
    ...fns.map(f => `    reg(src${f.i}_, paint${f.i}_);`), '}')
  return { cpp: out.filter(l => l !== null).join('\n') + '\n', compiled, skipped }
}

// the command line
import { readFileSync, writeFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
if (process.argv[1] && fileURLToPath(import.meta.url).toLowerCase() === process.argv[1].toLowerCase()) {
  const [inp, outp] = process.argv.slice(2).filter(a => !a.startsWith('--'))
  if (!inp || !outp) { console.error('node paintc.mjs <painters.json> <out.cpp>'); process.exit(2) }
  const r = compilePainters(JSON.parse(readFileSync(inp, 'utf8')))
  writeFileSync(outp, r.cpp)
  console.log(`paintc: ${r.compiled.length} compiled${r.skipped.length ? `, ${r.skipped.length} left to QuickJS:` : ''}`)
  for (const s of r.skipped) console.log(`  ${s.name}: ${s.why}`)
}
