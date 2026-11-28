# Tonal

Flat with restrained depth. Plain JSON components, no generator; every colour, radius, shadow, gradient, fade and density a token.

- `tonal.tokens.json`: the look, W3C design tokens. `winui-dark.tokens.json`: the same names with other values.
- `components/`: `tonal_control` holds the states (`look`, `on`, `disabled`) and the parts that show them (`face`, `on`, `light`, `sunk`, `sunk_shade`, `ring`); a child replaces a part by name. `tonal_action` adds `focusable` and `pressable` from `../behaviours`.
- `gallery/`: every component in every state, from the real components. A `look` of `hover`, `down` or `focus` shows that state without a pointer.

A token is used where a whole value is `"{name}"`: a colour, a number, a gradient's `stops`, a whole shadow effect. In an expression, read it through state: `"state": { "trackInk": "{color.surface.track}" }`, then `s.trackInk`.

`tonal_number_field` takes drag, arrows and typing. A value or `=formula` sets it on its own (arithmetic only); with `cmd`, what is typed goes to the app as `{ ...args, text }`, and `dragCmd` and `endCmd` hand over a drag. `tonal_action` sends `args` with its `cmd`; a list's rows and a set's tabs take `cmd`, `args`, `dim`, `disabled` and `tip` from their items.

`tonal_stepper` is a whole number (or any `step`) between arrows: the arrows, a drag (`dragPx` a step), the wheel and the keys step it within `min`..`max` (`wrap` goes round); a click on it opens `tonal_grid_picker`, every value in `columns`, as an overlay.

`tonal_segmented` is one of a few in a track (`items`: `{ label | icon, tip, disabled }`, `value` the index): a click or the arrows take one at once. `tonal_toggle_set` extends it with `multi`: square segments (`{radius.segment}`) apart by `{space.hair}`, the ones on lit solid, the rest veiled (`{color.on.veil}`); a click turns one, the arrows move, Enter and Space turn. Their segments (`tonal_segment`, `tonal_toggle_segment`) take no input: the set does, by where the pointer is.

`tonal_toggle` is on or off with its label beside it: a pill or, with `shape: 'square'`, a square track (`{radius.segment}`), the thumb across it when on; a click, Enter or Space turns it.

`tonal_value_bar` is a value as a bar across a field (`{color.control.fill}`), its label left and its value right: dragged sideways by the field's width for its range (Shift finer), stepped by the wheel and the keys, set back by a double click (`reset`, else zero when `bipolar`, else `min`). `bipolar` fills it from zero either way.

`tonal_menu_field` is an item of families (`groups`: `[{ label, items: [{ label, id }] }]`, `value` its id) between arrows that step through every item in turn; a click opens `tonal_family_menu`: families left, the taken one's items right (`tonal_menu_row`), typing searches every family, the arrows move in a column and across. Both make the menu's lists by the `family_lists` behaviour. A field's arrows are `tonal_step_arrow`, one at each end.

`tonal_tile_group` is a grid of icon tiles (`tonal_tile`), one taken and lit solid: `tonal_segmented` in rows of `columns`, a click or the arrows taking one, Up and Down by a row. An item's `icon` names an icon component, drawn in the tile's ink.

`tonal_knob` is drawn in proportion to its box, 52 the medium: `tonal_knob_small` (36) and `tonal_knob_large` (72) are its other sizes, the same rim, arc and pointer; its value shows in its middle while it is dragged.

The controls' text reads `{font.family.label}` (and a title `{font.family.title}`): Inter in Tonal; a theme sets its own.

Resolve a file with `resolveTokens` (`TokenResolve.h`, or the web runtime's export), and `resolveComponents` (`ComponentResolve.h`) for `extends` and `behaviours`. Set the result as `host.tokens`, or as the web bundle's `tokens`. The editor's `tests/tonal.test.mjs` holds the kit to contrast, target size, no literal colours and native against web.
