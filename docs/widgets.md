# Ooidget widget components — specification

Status: draft, growing with the implementation. Native runtime: `ooidget-native/OoidgetHost.{h,cpp}` (library
`ooidget_ui_widgets`). The web runtime and its framework examples are in
[Ooidget/ooidget-web](https://github.com/Ooidget/ooidget-web). Proof of concept: FL Studio's transport bar.

## Principle

A widget is **an ordinary Ooidget component** — the same file format as our 2D (`flat`) and 2.5D (`part`)
components. What makes it interactive is one block, `"widget"`, that adds **state**, **behaviour** and
**placement**. Everything it shows is drawn by the renderers that already exist: its layers are other components
(a lit look, an unlit look, an icon), or — for small things — an SVG fragment or a text of its own.

The same definition runs:

- **natively** (C++, Direct2D / CoreGraphics through `ooidget_ui::Canvas`), its behaviour in QuickJS (`ooidget_ui::Script`);
- **on the web** (SVG DOM), its behaviour as plain JavaScript; wrapped for React.

Behaviour and expressions are JavaScript in both, so they are written once.

## A component with a widget

```json
{
  "about": "FL transport: Play - starts and pauses",
  "widget": {
    "size": [50, 42],
    "state": { "playing": false },
    "layers": [
      { "use": "fl_play_body" },
      { "use": "fl_play_icon",    "when": "!s.playing" },
      { "use": "fl_play_icon_on", "when": "s.playing" },
      { "svg": "<path d='M21 1 H50 V41 H21 A20 20 0 0 1 21 1 Z' fill='#fff' opacity='.08'/>", "when": "ui.hover && !ui.down" }
    ],
    "behaviour": "({ click(s) { return { playing: !s.playing } } })"
  }
}
```

### `widget` fields

| field | type | meaning |
|---|---|---|
| `size` | `[w, h]` | design units (1 unit = 1 px at 100%). Layers, regions and children are placed in them. |
| `state` | object | the state it starts with. Any JSON values. |
| `defs` | string | SVG `<defs>` content shared by its `svg` layers (gradients). |
| `layers` | array | drawn in order, each only while its `when` holds (see Layers). |
| `regions` | object | named rectangles `[x, y, w, h]`: `ui.region` names the one under the pointer. |
| `behaviour` | string | a JS expression evaluating to an object of event functions (see Behaviour). |
| `children` | array | other widget components placed inside it (see Children). |

### Layers

Every layer may have `"when"`: a JS expression over `s` (the state) and `ui` (see below). No `when`: always drawn.

| kind | fields | drawn as |
|---|---|---|
| component | `use` (a component's name), `box` `[x,y,w,h]` (default: the whole widget) | that component, exactly as it is drawn anywhere — a `flat` SVG, a `part` relief, … |
| svg | `svg` (a fragment), `opacity` | the fragment in an SVG document of the widget's size, its `defs` with it |
| text | `text` (a JS expression), `box`, `size`, `color` `#rrggbb`, `align` `left`/`center`/`right`, `bold`, `weight` (100–900), `stretch` (CSS keyword or 1–9), `font` | the expression's value, one line, in the box, vertically centred |
| shape | `shape`, `box`, `ops`, `edge`, `effects`, `opacity` | an outline, then its effects (see Shapes) |

| runs | `runs` [{`text`, `size`, `color`, …}], `box`, `padding`, `align`, `valign`, `kern`, `letterSpacing`, `fontFile`, `font`, `input` | spans on one baseline (CSS inline spans) — see Text |

Any layer may have `clip: [x, y, w, h]` (CSS `clip-path: inset()`): only that part of it is drawn.
A shape layer may have `pathExpr` (JS → SVG path data: its outline computed from the state and motion, such as a value arc) and
`opacityExpr` (JS → 0..1: such as a mark lit by where it turns to).

### Motion

`motion: { k: { to: "ui.hover ? 1 : 0", duration: 280, ease: "easeOut" } }`: each named value eases from where it is toward
its target (`linear`, `easeIn`, `easeOut`, `easeInOut`, `spring`). A new target starts from the current value, so a
reversal is smooth. Every expression (`when`, `text`, `edge`, `pathExpr`, `opacityExpr`) sees it as `m.k`. A morph is an
`edge` scaled by `m.k`. While a motion is easing, the host asks for frames (`animating()`; the web uses rAF or a timer).

### Gradients by function

`linear`, `radial` and `conic` (CSS `conic-gradient`, `from` in degrees, 0 at the top, clockwise) may give `fn`, a JS
expression of `u` (0..1: along, outward, around) returning 0..1 that mixes two `colors` (`[hex, alpha?]`). The
runtime samples it into stops, so it draws and exports as an ordinary gradient. `repeat: N` makes `fn` one period,
repeated (SVG `spreadMethod="repeat"`). Spun metal: conic `0.5 + 0.5 * Math.cos(4 * Math.PI * (u - 0.83))` and radial
`repeat: 39` of `0.5 + 0.5 * Math.sin(2 * Math.PI * u)`. On the web a conic is one `foreignObject` with CSS
`conic-gradient`; natively, clipped wedges.

### Params

`params` declares a widget's adjustable values: `{ "knurls": { "label": "Knurls", "min": 2, "max": 12, "step": 1, "unit"? } }`.
Their values live in its `state`, so every expression reads them as `s.<name>` (a gradient's `fn` too: `fn(u, s)`), and
an app or a tool can build controls from the declaration (the web bench makes one slider each). Keep the design's
invariants out of them (such as a knurl's phase, fixed so a crest sits on the mark).

Path data may hold several contours (`M … Z M … Z`); each is drawn as a shape of its own with the layer's effects.

### Layout

Whole apps are widget trees laid out each render, so they grow without deforming:
- **`layout` on a widget** (`{ dir: "row" | "column", gap, pad: [t, r, b, l], align }`) places its children as flexbox
  does. A child entry takes `basis` (a number or an expression of its state), `flex`, `min`, `max`, `align` and `when`
  (shown or not).
- **Without `layout`,** a child sits at its `frame`: CSS absolute (`l t r b w h`, numbers or expressions), anchored to
  edges. Layers and hit `regions` take `frame` too, so a component's parts stay put as it widens. Expressions read the
  node's size as `ui.w` / `ui.h`, and the pointer inside it as `ui.px` / `ui.py`.
- **Repeated children:** `each: "key"` repeats a child for every item of that array in its parent's state.
  `bindItem: { childKey: field }` reads the item's fields and writes them back (the parent's array is replaced).
  `frameItem` places it from its own item (a region from its start and length).
- **Containers:** `scroll: { x, y }` offsets the children and `clip: true` clips them to the node.
- **Root sizing:** `mountWidget(…, { fit: true })` sizes the root to its element and follows it with a ResizeObserver.
- **The page's svg:** `user-select: none` (a press does not select it), `max-width: 100%` and `height: auto` (it fits its
  container's width; a fractional width is laid out as the browser lays out the web runtime's), in the web runtime and in
  the wasm mount alike.
- **New layer types:** `svgExpr` is a JS expression returning an SVG fragment in the node's coordinates (rulers, grids,
  scales, keys: one element, memoised). A text layer with `clip: true` is cut at its box.
- **Input:** a `release` behaviour fires when a drag ends; `key(s, key, ui)` goes to the focused widget.
- **Props:** a child entry's `props` (`{ "icon": "icon_catch", "label": "Edit" }`) are fixed values for that use - one
  component reused with a different icon or label. They sit over its own `state` and under its changes and binds.
- **Assets:** a layer `"use": "$icon"` draws the component its state names; the layer's `props` give it values, and
  `"$key"` reads the user's state (`"props": { "ink": "$ink" }`). An SVG layer's `currentColor` is its state's `ink`.

### Interfaces: commands, slots, scrolling, focus, overlays

What an application's own interface needs, in both runtimes:
- **Commands:** a behaviour that returns `{ "$cmd": "save", "$args": { ... } }` hands the command to the host -
  native `onCommand`, web `mountWidget(…, { onCommand })` - as `{ method, params, from }` (`from`: the node's path).
  The rest of what it returned is state, as always.
- **Menus:** `context(s, ui)` (a secondary click) returning `{ "$menu": [{ id, label, shortcut?, enabled? }, { separator: true }] }`
  asks for a context menu; its pick calls the part's `menu(s, id)`. Native, the core draws it itself (`Core::drawsMenus`,
  set by `OoidgetHost`): the text-selection menu's panel, in the theme's `menu.*` tokens, at the pointer (at the part's
  centre for the menu key), Up/Down/Enter to pick, Escape or a press outside to close. The web gets a `$menu` command
  for its own menu and answers with `menuChosen(from, id)`.
- **Edits on request:** `{ "$edit": true }` begins the node's own input, as a click on it would (a rename from a menu).
- **A list's selected option:** with a part focused, a key nothing took - the menu key or Shift+F10, F2 - goes to its first
  shown descendant whose `aria.selected` holds: the menu key to one with a `context` handler (opened at its centre), F2 to
  one with an input (its edit begun), as a listbox's active descendant takes them.
- **Slots:** a layer `{ "slot": "stage" }` is the host's to draw (native `drawSlot(canvas, name, box)`, true when it drew - false leaves the placeholder; web
  `drawSlot(name, box)` → SVG markup); `slotAt(x, y)` (native) and `slots()` (web) give the boxes, so the host takes the
  pointer there.
- **Scrolling:** `"wheelScroll": { "y": "scrollY", "step": 48 }` on a widget scrolls it by the wheel when the widget
  under the pointer has no `wheel` of its own: the key is clamped to its children's extent past its size.
  `"virtual": true` builds only the children in sight (a long list).
- **Focus and keys:** a widget or child entry with `"focusable": true` is in the Tab order (Shift+Tab back);
  `ui.focused` is true for the focused one, which gets the keys (`key(s, name, ui)`; Enter on a focused field edits it).
  The root's `"keys": { "ctrl+s": { "$cmd": "save" }, "escape": { "menu": null } }` are shortcuts, before the focused
  widget: a command or state. Names: `ctrl+` `alt+` `shift+` then a letter, digit, `f1`…`f12` or a key name in lower case.
  The host moves the focus too (`Core::focusPath(path, visible)`, `pathOfIdentity(id)` - the first shown entry whose `key`, else
  `id`, it is -, read by `focusedNode()`; the app host's `oo_window_focus` / `oo_window_focused` / `oo_window_on_focus`): any
  shown node may take it, an edit under way elsewhere is committed, a scroller above it scrolls, and `focusVisible` stays as it
  was unless asked for. The host sends no focus event to the part: the app is told, by `on_focus`.
- **A file shown in the file manager (the app host's `oo_app_reveal`):** a part that offers "Reveal in File Manager" only sends
  a command (`{ "$cmd": "revealJob" }`, with the item's path in state); the app asks the host, `{ "path", "select"? }`, and is
  told later, once, `shown`, `missing` or `unavailable` - which it shows as words (the path, to copy) in a part of its own. The
  host answers without any file manager while it has no shown window, or while the app has a test responder
  (`oo_app_set_reveal_responder`). On Linux it asks `org.freedesktop.FileManager1`, else the desktop portal, else `xdg-open`.
- **Keys of a multi-line input, the host's:** `Core::editKeyHook` is offered every key (a modifier alone excepted) of a free-text
  `multiline` input being edited - Tab and Enter too, before Tab ends the edit - with the edit's text, caret and anchor (UTF-8
  byte offsets; the app host converts to UTF-16 units). Its reply `{ text?, caret?, anchor? }` is one change and one undo step
  (a caret moved alone is none) and the live commit follows; none: the edit's own key. `editState()` reads the edit's text, caret
  and anchor. An editor's Tab = two spaces, Shift+Tab outdent and Enter's auto-indent are the app's, written over this.
- **Overlays:** a child entry with `"overlay": true` is drawn over everything and hit first (menus, tooltips,
  dialogs). With `"dismiss": "key"`, a press outside it sets that key of its parent's state to null (a menu closes).
- **Free text:** `"input": { "text": true, "value": …, "commit": … }` on a `runs` layer edits any text: typing at the
  caret, Backspace and Delete, selection, the clipboard.

### Compiled expressions

Natively, expressions are compiled once into a tree of closures (`OoidgetExpr`) and run without the script: layout
values, `when`, `text` and each run's, `boxExpr`, `opacityExpr`, `pathExpr` and `svgExpr`. They follow JS's rules:
numbers, strings, booleans, null and undefined; `+` joins strings; `===`, `==`, truthiness; `&&`, `||`, `??` return an
operand; `?:`; members and indexes on the state; template strings; array literals; `Math`, `String`, `Number`;
`toFixed`, `padStart`, `includes`, `indexOf`, `slice`, `toUpperCase`. A node whose expressions all compile gets its view
without a script call. One that does not compile - an arrow function, a loop - is run by the script, so anything JS
does still works. An app's `ooidget_state` reports `views` (native / script) and `uncompiled`.

### Styles

A bundle's `styles` names shared looks: `{ "flat": { "radius": 5, "effects": [...] }, "inset": …, "on": … }`. A layer
with `"style": "flat"` takes that look's radius and effects first, then its own. Every component that is flat, inset or
raised is then tuned in one place.

### Performance model

Both runtimes memoise layers the way signals libraries do (Solid, Preact Signals, the TC39 proposal). The first time a
layer is computed, its reads of `s`, `m`, `ui` and the light go through recording proxies. After that it is recomputed
only when one of those values changed; otherwise its last result is reused.
- **Web:** a whole layer's markup is memoised, and each layer is its own `<g>`, replaced only when its markup changed. A
  shape's outline (primitive, ops, edge, path) is memoised separately from its paint, so a change of light or colour
  reuses the geometry and its offset outlines. A gradient `fn`'s stops are cached by the params it reads. A conic is one
  CSS `conic-gradient` element.
- **Native:** an edge formula's result is cached with the values it read (`__edges` reports them). Conic sheens and
  many-stop radials are cached pictures (`Canvas::cachedAt`).

Write expressions so they read only what they use. Short-circuit when an effect is off (`!m.k ? 0 : …`), so a resting
widget depends on nothing that moves. Profile with the web handle's `profile()` / `stats()`, or an app's `ooidget_state`
with `frames` (native draw time, JS time and traffic).

### Light

`light` on a widget is a JS expression for the angle the light comes from, in screen degrees, 270 from the top
(default; inner widgets take their parent's). It can be bound to state (`"light": "s.light"`). Expressions see it as
`m.light`. An effect's `distance` replaces `x`/`y`: a shadow falls away from the light. A `linear` or `conic` with
`relative: true` turns with it (as drawn for 270), and a `radial` with `relative` and `offset` moves its centre toward
it. Something that turns, such as a mark on a ring, takes its brightness from `opacityExpr`:
`0.5 + 0.5 * cos(angle - m.light)`.

### Forced states

`force` (host; web: `forceState`) pins `hover`, `down` and `focus` (`ui.focus`: an input being edited) for every node
(`"*"`) or one path, as a browser's dev tools do. A component with `"unforced": true` is left out of `"*"` (a frame round the forced thing - a card). An authoring app shows `:hover`, `:active` and `:focus` toggles over a widget.

### Text

- **Font:** `font` names a family; `fontFile` (relative to the project's `resources`) loads a font file first (web: `FontFace`, its URL under the runtime's `fontBase`). For a variable font's other axis values, ship a static instance cut from it (fontTools `instancer`): both renderers load the same file.
- **Layout (`runs`):** each run takes the layer's style with its own on top. Glyphs are placed one by one by their advance plus `letterSpacing`, or, with `kern: "optical"`, so that the gap between neighbouring glyphs' ink equals the font's own gap between two zeros at that size. The line's ink, not its advances, is aligned in the box less its `padding` (CSS order: a number, `[v, h]` or `[t, r, b, l]`). `valign: "center"` puts the capitals' middle on the box's middle. The web runtime measures ink with canvas `measureText` (`actualBoundingBoxLeft/Right`) and runs the same function, so native and web match.
- **Input (`input`):** `{ mask: "___.___", value: JS (s) → text, commit: JS (s, v) → state }`. `_` is a digit's place; any other character is a literal. A click on the text edits it with everything selected. Typing fills places (a literal typed jumps past it); Backspace/Delete clear places; arrows, Home and End move (Shift selects); a drag selects, a double click selects all; Ctrl+A, C, X and V work; Enter commits, Escape cancels, a click elsewhere commits. Empty places show the mask's `_` in `placeholder`; `selection` and `caret` colours are optional. `activate`: `"click"` (the default), `"doubleClick"` (a double click, or Enter, Space or F2 on the focused part), or `"key"` - never a press, nor Tab: only `$edit` and F2 on its list (above); a book's title renamed in place.

A `use` naming a component whose `widget` has only shape/text layers (a *look*) draws that look inline, scaled into the box.

### Shapes

A shape is a **primitive** → **vector operations** → an optional **edge formula** → **effects**, in that order.
Everything maps to SVG/CSS: the web runtime emits paths, gradients and `feGaussianBlur`; natively Direct2D draws the same outline.

**Primitives** (`shape`): `rect` (`radius`), `ellipse`/`circle`, `triangle` (`point` `right`/`left`/`up`/`down`), in `box`;
`polygon` (`points` `[[x,y],…]`) and `path` (`d`: SVG path data, absolute `M L H V C Q Z`) in the widget's units.
Traced reference icons become `path`s (Bezier-fitted) or, where they are one, a fitted primitive.

**Operations** (`ops`, applied in order):

| op | fields | does |
|---|---|---|
| `round` | `r` | rounds every corner (quadratic fillet) |
| `chamfer` | `d` | cuts every corner |
| `offset` | `d` | grows (+) or shrinks (−) along the normals |
| `bulge` | `x`, `y`, `samples` | barrel warp: each side's middle pushed out by `x` (left/right) and `y` (top/bottom), the corners kept — e.g. a slightly convex LCD |

**Edge** (`edge`): a JS expression `(t, a, x, y, s)` → displacement along the outline's normal (t 0..1 around it, a the
same in radians, x/y the point, s the state); the outline is resampled to `edgeSamples` (256) points first. A knurl: `0.4*Math.sin(a*40)`.

**Effects** (`effects`, drawn in order; CSS semantics, `blur` is CSS blur so σ = blur/2):

| type | fields |
|---|---|
| `dropShadow` | `x`, `y`, `blur`, `spread`, `color`, `opacity` |
| `outerGlow` | `blur`, `spread`, `color`, `opacity` |
| `fill` | `color`, or `linear {angle (CSS: 180 = top→bottom), stops}`, or `radial {cx, cy, rx, ry (fractions of the box), stops}` |
| `innerShadow` / `innerGlow` | as the outer ones, clipped inside the shape |
| `stroke` | `width`, `position` `inside`/`center`/`outside`, and a paint as `fill` (colour or `linear`/`radial`) |

`stops` are `[offset, "#rrggbb", alpha?]`. A gradient stroke is the one operation for a faded 1px highlight
(`stroke` inside, white, `linear` alpha 0 → .5 → 0) or a border bright at its centre.

### `ui`

`{ hover, down, region }` — for the widget (or child) itself: the pointer is over it; the button is pressed on it;
the name of its region under the pointer (or being pressed), `""` for none.

### Behaviour

A JS expression evaluating to an object; each function optional. Each returns **the state to change** (an object
merged into the state) or nothing.

| function | arguments | when |
|---|---|---|
| `press(s, ui)` | | the button goes down on it |
| `click(s, ui)` | | released on it without dragging |
| `drag(s0, dx, dy, ui)` | `s0` the state when pressed; `dx, dy` design units since the press | moved while pressed |
| `wheel(s, notches, ui)` | `notches` > 0 away from the user | the wheel over it |
| `key(s, k, ui)` | `k`: `{ key, code, shift, ctrl, alt, meta }`, a `KeyboardEvent's` values | a key while it is focused |
| `release(s, ui)` | | a drag let go |

Any of them may return `{ "$cmd": … }`: a command for the host (see Interfaces).

Helpers may be added as further properties and called with `this` (`clamp(t) { … }`). Scripts run sandboxed:
no modules, no I/O, a budget per call. The budget is a count, 3500 of QuickJS's interrupts (one each 10000 polls, at loops and calls), so a script
stops at the same place on every platform and however busy the machine. What it costs is the length of the freeze when a script
runs away: on wasm, measured, about 50 ms for an empty loop and 0.8 to 0.9 s for a loop calling built-ins, each call that overruns;
real components use 1 interrupt. A call stopped keeps the last good view.

### Children

```json
"children": [ { "use": "fl_play", "x": 72, "y": 26, "bind": { "playing": "playing" } } ]
```

`use` names a component that has a `widget`; `x, y` place it in the parent's units. `bind` maps the child's state
keys to the parent's: a bound key is **read from** and **written to** the parent's state (so Play and Stop share
`playing`). Unbound keys are the child's own. The root's state is the widget's state as the app sees it.

`"bind": "*"` binds every key: the child's state is its parent's, whole - read from it and written to it, its own
`state`, `props` and items aside. For a page that only passes its window's state on to its parts: nothing is copied
or looked up a key at a time, however many keys the parent holds.

## Runtime API (native)

```cpp
ooidget_ui::OoidgetHost host;
host.drawUse = [&](Canvas& c, const std::string& use, Rect r, const json& layer) { /* draw that component in r */ };
host.draw(canvas, component["widget"], area, resolve /* name -> that component's "widget" */);
host.mouseMove(x, y); host.mouseDown(x, y); host.mouseUp(x, y); host.wheel(x, y, notches);   // true: repaint
host.key(vk, shift, ctrl, alt); host.character(ch);
host.onCommand = [&](const json& cmd) { /* { method, params, from } */ };
host.drawSlot = [&](Canvas& c, const std::string& slot, Rect r) { /* the host's part of the picture */ return true; };
host.pick(x, y);   // the component and layer under the pointer (an inspector)
host.state;   // the root's state - read it, or set it (an app driving the widget)
```

An authoring app shows a widget component live in its Composite view (its state under the stage) and hands its pointer to it.

## Planned

- **Web runtime + React wrapper**: `<DeckWidget component="fl_transport" state={…} onChange={…}/>`, the
  components exported as one bundle; 2.5D layers exported as images.
- **Motion** (motion.dev's model): per layer `initial`, `animate`, `whileHover`, `whileTap`, `exit`, `transition`
  (`spring` / `tween`) on opacity, x, y, scale, rotate — the same spring maths in both runtimes.
- **Effects**: enter / exit effects on the GPU (`materialize`, `sand`: breaking into grains that fall) — native on
  the canvas's GPU path, web on WebGPU.
- **Dogfooding**: Ooidget's own controls (the toolbar's shaded button, segmented switches, fields) as widget
  components, drawn by this runtime in C++ apps and on the web.
