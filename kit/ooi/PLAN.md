# ooi: a neutral kit after shadcn/ui

ooi is a component kit that belongs to no platform. Tonal is dark only, written by hand with boolean flags; the WinUI and macOS kits copy their systems pixel for pixel. ooi takes shadcn/ui's set and principles instead: a small consistent API, `variant` and `size` as props, token-driven theming with a light and a dark theme, every state drawn, and parts you compose (you own the files).

Status: stage 1 and stage 2 are done and checked; stages 3 and 4 are designed here and not built. See "Status" at the end.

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
| 3 | Tabs, Select, Accordion, Table | designed, not built |
| 4 | Tooltip, Popover, Dialog, Alert Dialog, Sheet, Dropdown Menu, Context Menu, Command | designed, not built |

## Composition

shadcn composes by children (Card, CardHeader, CardTitle). The widget model has no content parts yet (`interface.parts` is proposed in component-model-proposal.md), so ooi composes in two ways that exist today:

- **extends plus children.** `ooi_card` draws the surface and the header; a component that `extends` it adds its children (`gallery/ooi_card_demo.json` shows a form card). The same holds for any container: Alert, Empty (an action under it), Dialog and Sheet when they come.
- **Groups.** A group (`ooi_toggle_group`, `ooi_radio_group`) has `items` and children `each` over them (`ooi_toggle_cell`, `ooi_radio_cell`), draws the faces itself, and takes the input by where the pointer is (as Tonal's segmented set does), with one Tab stop and arrows to move.

## Overlays (stage 4 design)

What the host has today: a child entry with `overlay: true` is drawn last and hit first; `dismiss: "key"` (or an object) closes it on a press outside; `shown` runs when it appears and `$focus: true` takes the focus; Escape and Tab raise cancel (`kit/behaviours/popup.json`); `tooltip` is an expression on a widget and the host draws it (`kit/winui.mjs` winui_tooltip draws the same text as a component); a context menu is `$menu` on a `context` handler, drawn by the host in the theme's `menu.*` tokens (not ooi's tokens). The editor's `editor_modal_scrim` and `editor_confirm` show a dialog: a dimmed full-window component under a card, role `alertdialog`, `aria.modal`.

The pattern ooi will document: an overlay is a component with `open` (its parent's, the entry's `when`) and `trigger` info, its content a child list of the author. Dialog and Alert Dialog = scrim (`color.scrim`, click closes or not) + card, centred by `ui.rootSize`; Sheet = scrim + a panel edge-anchored by `side`; Popover, Dropdown Menu, Command = a card placed from the trigger's `ui.rootBox` (the trigger writes its box into the parent's state on open); Tooltip = the widget `tooltip` expression (no component needed) plus `ooi_kbd` for shortcuts; Context Menu = host `$menu` for now.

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

## Decisions

- Tokens, not opacity maths: each hover and pressed fill is a token, so contrast is testable and a theme owns its states.
- The state is `force`, not a pointer script, because the snapshot driver cannot hold a button.
- One module per component importing shared code; `{ fn: "module#name" }` instead of re-exports (the packer only sees `export function/const`).
- The gallery is data (`gallery.spec.mjs`) expanded by `gallery.mjs` into one page root per component and a shell; the test holds the data to every enum value and state flag a component declares, so a new state cannot be forgotten.
- Variants are static props driving functions, not `interface.variants` (proposed, not specified).

## Status

Stage 1 and 2: see README.md for how to run the tests and snapshots. Stage 3 and 4: not done. The next step is Tabs (a group, as the toggle group is, with role `tablist`/`tab`), then Accordion (a header row and a body behind `when`), Select (a trigger and a popover list: needs the overlay pattern), Table (rows by `each`, columns by a `columns` prop and one measure function).
