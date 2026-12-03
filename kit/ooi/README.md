# ooi

A neutral component kit after shadcn/ui: light and dark, `variant` and `size` props, every state drawn. PLAN.md has the conventions, the component list and the gaps in the host.

```
ooi.tokens.json    the look: DTCG, Tokens Studio $themes (Mode/light, Mode/dark)
components/        ooi_<name>.json (+ .js); shared code: ooi_core, ooi_content, ooi_marks, ooi_groups, ooi_list, ooi_draw, ooi_icons
gallery.spec.mjs   every component's states as data; gallery.mjs expands it into a page per component and a shell (ooi_gallery)
gallery/           hand-written compositions (ooi_card_demo: a component that extends ooi_card)
build.mjs          the pack step
tests/             ooi.test.mjs (checks), snapshot.py (headless pictures)
```

## Pack

```
node kit/ooi/build.mjs <out folder>
```

copies the components, the generated gallery and the tokens (as `tokens.json`) into `<out>/src` and packs `<out>/ooi.bundle.json` with ooidget-swift's `tools/pack.mjs` (`OOIDGET_PACK` to name another). The packer fails when a name or a `{ fn }` does not resolve. Put `<out>` in the scratchpad or `/tmp` and delete it when done: nothing is written into the kit.

## Check

```
node --test kit/ooi/tests/ooi.test.mjs          # no host, no window
lizard -C 15 -L 150 kit/ooi/components/*.js kit/ooi/*.mjs kit/ooi/tests/*.mjs
```

The tests: O12 segmented toggle group (trough, raised chosen cell, ring inside, one chosen by a click), O11 icons (every name draws, the editor set is there), O1 tokens (same names in both themes, hex only, the roles), O2 no literal colours and every token resolves in both themes, O3 contrast (every ink on its ground in both themes, from the components' own colour functions), O4 targets of 28 and up, O5 roles and names, O6 interface schemas, O7 the gallery shows every enum value and state flag, O8 the pack, O9 every overlay child is bound to its owner (dismiss, when, bind open), O10 handlers on plain state (tabs with icon, tip, bar variant, wrap and chords; accordion, pagination, lists, command, dialogs).

## Pictures

```
env -u DISPLAY -u WAYLAND_DISPLAY nice -n10 python3 -I kit/ooi/tests/snapshot.py <out>/ooi.bundle.json <out>/png all [--theme dark] [--scale 2]
python3 -I kit/ooi/tests/snapshot.py <bundle> <png folder> ooi_gallery --state '{"page":"switch"}' --input '["Tab","Enter"]'
```

Draws through the host library's `oo_snapshot_png_input` (`libooidget_app.so` from the editor build, or `OOIDGET_HOST_LIB`); headless, no window. `all` draws every `ooi_gallery_<id>` page in light and dark.

## Use

Put `ooi_<name>` children in a widget with a `frame`, `props` and `bind`, and the tokens in your bundle's `tokens.json`:

```json
{ "use": "ooi_button", "frame": { "r": 24, "b": 24, "w": 112, "h": 36 }, "props": { "label": "Create", "cmd": "project.create" } }
```

Theme by changing the token sets; compose by `extends` (see `gallery/ooi_card_demo.json`).

Wave 5 (the editor overlays): `ooi_slider` takes `rangeColor`; `ooi_alert_dialog` takes `altLabel`/`altCmd` (a third action) and `cancelVariant`; list rows (`ooi_menu`, `ooi_select_list`, `ooi_command`) take `group` and `detail`. Tests O13 and O14 hold them; see PLAN.md "Wave 5 additions" (and the open gap: `ooi_command` rows cannot be clicked in the host).

UI pass 5 (the editor's M6 exit review, all additive): list rows (`ooi_menu`, `ooi_select_list`, `ooi_command`) take `bar` (a colour role: a leading bar on the chosen row); `ooi_toggle_group` segmented takes `chosen` (a colour role for the chosen cell's edge); `ooi_switch` takes `offThumb` (a colour role for the unchecked thumb, the track staying the input colour in every phase). Tests O15 to O17; see PLAN.md "Pass 5 additions".

UI pass 6 (additive): `ooi_list` takes `offInk` (a colour role: a disabled row is drawn in it, whole, instead of faded, for a list that must stay readable, as a command palette must). Test O18.
