# ooi: a neutral kit after shadcn/ui

ooi is a component kit that belongs to no platform. Tonal is dark only, written by hand with boolean flags; the WinUI and macOS kits copy their systems pixel for pixel. ooi takes shadcn/ui's set and principles instead: a small consistent API, `variant` and `size` as props, token-driven theming with a light and a dark theme, every state drawn, and parts you compose (you own the files).

Status: stages 1 to 4 are built and checked (see "Status" at the end for what each proves and what is not proved).

## Conventions

**Names.** `ooi_<name>`, lower snake case: `ooi_button`, `ooi_toggle_group`. A part that only carries content for a group is `ooi_<name>_cell`. Shared code has no component beside it: `ooi_core.js` (states, scale, ring), `ooi_content.js` (icon and label of a button-like control), `ooi_marks.js` (checkbox, radio, switch row), `ooi_groups.js` (cells of a group), `ooi_icons.js` (Lucide, ISC). A component's own code is `ooi_<name>.js`; a layer names another module's function as `{ "fn": "ooi_core#faceBox" }`.

**Props** (`interface.props` is a JSON Schema per prop; the state holds each prop's default).

| Prop | Meaning |
|---|---|
| `variant` | the look: enum per component (button: default, secondary, outline, ghost, destructive, link) |
| `size` | the scale: `xs` 28, `sm` 32, `default` 36, `lg` 40, and `icon`, `icon-xs`, `icon-sm`, `icon-lg` for square buttons |
| `disabled`, `invalid`, `loading` | booleans; disabled is the same look at `state.disabled` (0.5) strength and takes no input; invalid draws the destructive border; loading looks at rest, shows the arc, takes no input |
| `checked` / `pressed` / `value` | the control's own value: checkbox, switch, radio use `checked` (checkbox: `null` is indeterminate); toggle uses `pressed`; fields and sliders use `value` |
| `label` | the visible text; `tip` the accessible name and tooltip (required for an icon-only control); `placeholder` for fields |
| `icon`, `iconEnd` | an icon's name (ooi_icons.js): inline slots before and after the label |
| `cmd`, `args` | the command a change sends, with `args` and the new value (`{ ...args, checked }`, `{ ...args, value }`) |
| `force` | `""`, `hover`, `pressed`, `focus`: pins a state for the gallery and for previews; never set in an app |
| `phase`, `pulse` | an animation's position 0..1, advanced by the app (the widget model has no clock) |

**Events.** `interface.events` has `"(cmd)"` where `cmd` names the command; one event name `gallery.page` for the gallery shell. A component keeps its own value (uncontrolled) and also tells it; an app that owns the value sets the prop from the command.

**Sizing.** The face's height comes from `size` and is centred in the entry's frame; the frame is the hit target and must be at least that high (28 and up). Width is the frame's.

**States.** rest, hover, pressed (`ui.down`), focus-visible (`ui.focusVisible`: Tab, never a pointer press), disabled, invalid, loading. Every fill of a state is a token (`primaryHover`, `primaryPressed`) so a theme sets it and the tests hold it to contrast.

**Accessibility.** Each component has a `role` (button, switch, checkbox, radio, radiogroup, slider, textbox, group, status, progressbar, alert, img, separator, note, presentation) and a `label` expression of its state; `aria` carries pressed, checked (`mixed`), invalid, value now/min/max. Enter and Space click a focusable control. The key's focus ring is 2 wide, 2 outside the face, in `color.ring` (3:1 on the grounds).

**Targets.** Every focusable component is at least 28 x 28 by default (the spec's floor is 24); touch is 44 (`size.touch`). The host has no touch density switch, so an app on touch sets frames from `size.touch` itself (gap below).

## Theming

`ooi.tokens.json` is DTCG in the Tokens Studio `$themes` layout the editor uses: set `ooi` (font, type, radius, size, space, stroke, motion, state), `ooi-light`, `ooi-dark` (colour), themes `Mode/light` and `Mode/dark`. Colours are roles named as shadcn names them: `background`, `foreground`, `card`, `popover`, `primary`, `secondary`, `muted`, `accent`, `destructive` (each with `Foreground`; primary, secondary, destructive with `Hover` and `Pressed`; accent with `Pressed`), `border`, `input`, `ring`, plus `scrim`, `shadow`, `transparent` (the only alphas). Radii `radius.sm/md/lg/xl/full`; scale `size.control.xs/sm/md/lg`, `size.icon.*`, `size.box`, `space.*`; `motion.press/hover/panel`; fonts `font.sans`, `font.mono`; `type.caption..heading`.

Two deliberate differences from shadcn's neutral palette, so the kit passes WCAG AA: `input` (a form control's boundary) is 3:1 on every ground where shadcn's is 1.2:1, and `mutedForeground` is 4.5:1 on muted and accent surfaces. `border` stays faint: it is decoration. A new theme is a new token set with the same names; the test `O1` holds both sets to the same names.

## Components and where they stand

| Stage | Components | State |
|---|---|---|
| 1 | tokens, `ooi_core` and friends, the gallery shell | done |
| 2 | Button, Toggle, Toggle Group, Switch, Checkbox, Radio Group (+ Radio), Input, Textarea, Slider, Label, Badge, Separator, Kbd, Spinner, Progress, Skeleton, Avatar, Card, Alert, Empty | done: drawn in every state, light and dark; click and Enter proved on the switch (below) |
| 3 | Tabs, Select (+ Select List), Accordion, Collapsible, Table, Breadcrumb, Pagination | done: drawn in every state, light and dark; Select, Tabs, Accordion proved with real click and key input |
| 4 | Tooltip (drawn pill), Popover (+ Panel), Dialog, Alert Dialog, Sheet, Dropdown Menu, Context Menu (both on Menu), Command | done as in-document overlays (below); Select, Dropdown pick, Command typing proved with real input |

## Composition

shadcn composes by children (Card, CardHeader, CardTitle). The widget model has no content parts yet (`interface.parts` is proposed in component-model-proposal.md), so ooi composes in two ways that exist today:

- **extends plus children.** `ooi_card` draws the surface and the header; a component that `extends` it adds its children (`gallery/ooi_card_demo.json` shows a form card). The same holds for any container: Alert, Empty (an action under it), Dialog and Sheet when they come.
- **Groups.** A group (`ooi_toggle_group`, `ooi_radio_group`) has `items` and children `each` over them (`ooi_toggle_cell`, `ooi_radio_cell`), draws the faces itself, and takes the input by where the pointer is (as Tonal's segmented set does), with one Tab stop and arrows to move.

## Overlays (built in the document)

What the host has today, and what ooi uses of it: a child entry with `overlay: true` is drawn last, outside its parent's box, and hit first; `dismiss: "open"` sets the parent's `open` to null on a press outside; `when: "s.open"` shows it; `bind` writes the child's `value`, `open` and `items` back to the parent (so a pick fills a select and closes it); `shown` returning `$focus` gives it the keys; Escape and Tab reach it, which answers `{ open: false, $dismiss: true }` (kit/behaviours/popup.json is the same idea). A real host proved this: a click on ooi_select opens the list under it, a click on Cherry sets the value and closes it, and Tab, Enter, Down, Down, Enter does the same from the keyboard (the disabled option skipped).

- **Select**, **Dropdown Menu**, **Popover**, **Context Menu**: a trigger (the select's own face; an ooi_button look for the dropdown and popover, sharing ooi_button's colour functions) and an overlay child placed from the trigger's frame (`t: ui.h + 4`); the context menu is placed at the pointer (`context` handler writes `mx`, `my`).
- **Menu** and **Select List** are the panels: one module (`ooi_list.js`) lays rows out, draws them in one svg layer (text included), finds the row at the pointer, and moves, picks and closes by keys. **Command** is the same list under a search field (an `input` layer with `passKeys`), filtered by the typed words.
- **Dialog**, **Alert Dialog**, **Sheet**: a full-frame dimmed window (`color.scrim`) with the card or panel placed from `width`/`height` (or `side`/`size`), a title and wrapped description, and buttons as `ooi_button` children bound to `confirmLabel`, `cmd`, `cancelCmd`. They are overlay children of the app (`when: s.dialogOpen`, `bind: { open }`); their content beyond the buttons is a component that `extends` them.
- **Tooltip**: a control's own `tooltip` expression is drawn by the host (its tokens); `ooi_tooltip` is the pill for a tip an app draws itself.

- **Wave 5 additions (the editor's overlays, 2026-12-03; all additive).** `ooi_slider`: `rangeColor` (primary, foreground or mutedForeground: the role of the range and the thumb's border, for a slider that is not the window's main action). `ooi_alert_dialog`: `altLabel` and `altCmd` (a third, ghost action at the card's left: Don't Save beside Cancel and Save) and `cancelVariant` (default makes Cancel the primary, the safe answer of a destructive question). `ooi_list` rows (menu, select list, command): an item may carry `group` (a quiet column before the labels, for a list the app ranks and does not group) and `detail` (a caption at the right, before a listbox's check). Gallery: every new prop and state has a row (slider "Range colour", alert dialog "Cancel as the primary" and "A third action", command "Ranked by the app", select list "A detail at the right"). Tests O13, O14. Not added: a `filter: none` for `ooi_command` (an app that ranks gives it no query, and it then shows its items whole).
- **Pass 5 additions (the editor's M6 exit review, 2026-12-03; all additive).** `ooi_list` `bar`: a colour role name; the chosen row (`current`) gets a 2-wide leading bar of it and the labels start 4 further in (a list that marks its chosen row as every other list of the app does). `ooi_toggle_group` `chosen` (segmented): a colour role for the chosen cell's edge, so an app whose trough edge (input, 3:1 at the group) and chosen edge would read as one line can give the chosen cell its own step; the input colour while empty. `ooi_switch` `offThumb`: a colour role for the unchecked thumb; the off track then keeps the input colour in every pointer phase (a hover that lightened it would drop the light thumb under 3:1); on a dark ground the page colour is dark, so the default thumb reads as a switch turned the wrong way (shadcn's dark theme uses the foreground). Gallery: every new prop has a row (toggle group "the chosen edge in its own role", switch "a light thumb when off", command "a leading bar"). Tests O15, O16, O17.
- **Pass 6 addition (the editor's M7 exit review, 2026-12-03; additive).** `ooi_list` `offInk`: a colour role name; a disabled row's label, group and shortcut are drawn in it in place of the `state.disabled` fade (a faded row is under 4.5:1; a command palette's unavailable rows still teach their commands, so the app also says so in words). Unasked, the fade. Test O18.
- **Gap found: `ooi_command` cannot be clicked in the host.** Its root holds the field's `input`, and a node that holds an input takes every click itself (begins the edit), so the root's `click` never runs: a row is chosen by keys only. The editor's palette draws its rows in a child node instead. Fix wanted: the rows in a child component of the command (and the input kept on the root), or the host sending a click that falls outside the input box to `click`.

## Gaps in the host and the spec

1. **No clock.** Nothing in `ui` or `m` runs by itself; a motion eases to a target and stops. Spinner, indeterminate Progress, Skeleton pulse and a loading Button turn only as far as an app advances `phase`/`pulse`. Needed: a motion that loops (`"loop": true`), or `ui.time`.
2. **A group's items cannot read the group's state.** `bindItem` maps item fields only. A toggle group cannot take `value` (it keeps `pressed` per item), and a disabled group cannot dim its cells (the group dims the faces; cell text stays). Needed: `bindItem` expressions, or content parts that see the parent's state.
3. **No content parts** (proposal): a Card cannot take `CardHeader` children; ooi uses `extends`. A theme part override (`OOIDGET_parts`) is also unimplemented.
4. **Overlay anchoring.** No anchor to a trigger, no collision flip, no portal, no focus trap, no scrim stack. `overlay` exists only on child entries of the parent that owns them.
5. **The snapshot driver has no Space key** (its table: Tab, Enter, Escape, Home, End, arrows, F2, Menu) and no held pointer: pressed states are shown with `force`, and Space is proved through Enter.
6. **A `bindItem` or `each` child is not focusable on its own**, so a group is one Tab stop and its current cell is the group's state, not the host's focus.
7. **No password field**: an `input` layer has no `secure` flag (WinUI's winui_field draws dots from the host's text).
8. **No touch density**: `env` has `pointerType` but nothing scales a kit; `size.touch` (44) is a token an app applies.
9. **Image clipping to a circle** (Avatar `src`) uses the image layer's `radius`: read in Core.cpp, not drawn in a test (no image in the bundle).
10. **Motion in a snapshot**: a switch's thumb is drawn mid-slide in a frame taken right after a click (the first frame of its motion). Not a bug in the component.

11. **A text layer ignores its colour's alpha** (proved with a static `#ff000040`, a `colorExpr` and a solid colour: all drew solid). A disabled text is therefore flattened onto its face by `ooi_core#textOn`; svg, shape and icon colours keep their alpha.
12. **Overlay placement is by frame expressions only**: relative to the trigger's box, no collision flip, no portal into the root, no focus trap, no scrim stack, no outside-press event that can tell "on the trigger" apart (a press on the trigger dismisses and its click reopens). A menu cannot size its frame from its rows: Dropdown and Context Menu use `items.reduce(...)` in the frame, Select `items.length * 32 + 8`; Dialog and Sheet take `height`/`size` from the author because a frame cannot ask the wrapped text.
13. **A row of a list is not a node**: items drawn in one svg layer are not focusable, hoverable or named by themselves. They are exposed to assistive technology by `ariaItems`/`ariaActive` on the list (the WinUI kit does the same), and hover is the list's own `ui.py`. A table cell, a tab, a menu row cannot take a tooltip.
14. **svg text is not wrapped, measured by CSS or selectable**: ooi wraps by `measure()` greedily (`ooi_draw#wrap`), so a line break differs from a text layer's where the font's metrics do.
15. **No slide for a sheet or a dialog**: a child entry has no enter motion (`presence` is for `when`, not exposed to authors).
16. **`input` has no read-only or secure flags**, and a Textarea has no resize handle.
17. **Scroll Area and Resizable** are not built: they need `scroll`/`wheelScroll` containers and a drag on a divider the model does support, but without content parts there is nothing to put in them.

## Decisions

- Icons: `ooi_icons.js` also holds the 20 domain icons the editor draws (alert, arrowDown, arrowUp, code, cube, eye, eyeOff, flame, grid, image, layers, lock, lockOpen, maximize, play, redo, retry, save, stop, undo; Lucide, ISC); an `@` in a path is the ink (stop's filled square). No gallery page: icons are a module, not a component with props; O11 holds every name to draw. Button `name`, `tone`, `shape: pill` and a ring-inset option are not added: the editor's adapter (`editor_button`, `extends ooi_button`) covers them.
- Added for the editor (wave 3, additive; each has a gallery section and O12 for the first): `ooi_toggle_group` `variant: segmented` (one trough in `muted` with the `input` edge, the chosen cell raised on `secondary` and outlined in `input`, cells inset 2, the focus ring drawn inside the chosen face: `ooi_groups#faceOf`, `segmented`); `ooi_empty` `variant: compact` (the description alone, `type.small`, at the top of the frame: no dashed box, tile or title) and its layers name `ooi_empty#...` functions so an extender can use them; `ooi_progress` `max` (a full bar is `max`, default 100; an app that counts a fraction says 1). Not added (the adapters cover them): input size `xs` and the clear-on-Escape and key-hint slot (`editor_field` extends `ooi_input`, draws its own text layer and an `ooi_kbd` child), alert actions and the soft tone (`editor_notice` keeps `problemSoft` and its action row), toggle `shape: pill` (`editor_chip` draws the pill face).

- Added for the editor (wave 4, additive; gallery sections 'Icon and tip per tab' and 'Bar', O10 holds the handlers): `ooi_tabs` items take `icon` and `tip`; `variant: bar` (equal tabs of `itemWidth`, 2 apart, centred; the chosen tab on the `accent` face under a 2-high rule in `foreground`, never `primary`; each tab a node, the new `ooi_tab_cell`, so the host gives it its own tooltip, its own hover face and a role of `tab`); `wrap: false` (Left on the first and Right on the last stay on it); a chord (Ctrl, Meta, Alt) is no tab key; the focus ring follows the chosen tab. In `default` and `line` a svg-drawn tab takes a tip through the group's `tooltip` expression (`tabTip`, the tab under `ui.px`): the text is right but the host anchors a tooltip to a node's box, so it shows at the group's left edge, not under the tab (kit gap 13 still holds: use `bar` where tips matter). A node under the pointer does not hover its group (seen in the headless driver: the group's `ui.hover` stays false), so a cell draws its own hover and pressed face.

- Tokens, not opacity maths: each hover and pressed fill is a token, so contrast is testable and a theme owns its states.
- The state is `force`, not a pointer script, because the snapshot driver cannot hold a button.
- One module per component importing shared code; `{ fn: "module#name" }` instead of re-exports (the packer only sees `export function/const`).
- The gallery is data (`gallery.spec.mjs`) expanded by `gallery.mjs` into one page root per component and a shell; the test holds the data to every enum value and state flag a component declares, so a new state cannot be forgotten.
- Variants are static props driving functions, not `interface.variants` (proposed, not specified).

## Status

See README.md for how to run the tests and snapshots. Proved by real input in a headless host: ooi_switch (click, Tab+Enter), ooi_select (click open, click pick, keyboard pick), ooi_dropdown_menu (click open, click pick), ooi_tabs (click), ooi_accordion (click), ooi_command (typing filters), ooi_popover (click open, Escape closes and the focus returns to the trigger), ooi_context_menu (a secondary click opens it at the pointer). Proved only by handler tests with no host (O10): arrows, skips, cancel, scrim. Not proved: Slider drag, Dialog, Alert Dialog and Sheet by real input (their buttons and scrim are drawn and the handlers tested in O10), a real window's focus, touch.
