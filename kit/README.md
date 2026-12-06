# The chrome kit

A frameless window's header and caption buttons, toolbar buttons, separators and hatched drag spacers, flat buttons, the stepper, a menu and the status bar, as Ooidget components. One definition is drawn natively by `OoidgetHost` and on the web by the web runtime (ooidget-web), and both draw what `Chrome.cpp` and `Widgets.cpp` draw today.

| Component | What it is | What it tells the host |
|---|---|---|
| `chrome_window` | the body colour and the raised right edge | (nothing) |
| `chrome_header` | the 48 high header, with minimise, maximise/restore and close | `window.minimise`, `window.maximise`, `window.close`; region `drag` |
| `chrome_separator` | a toolbar's three dots | (nothing) |
| `chrome_hatch` | the hatched spacer | region `drag` |
| `kit_button` | a flat, dialog or primary button with an icon (Lucide path data) or a label | `button` { cmd } |
| `kit_stepper` | `< name >` | `stepper.prev`, `stepper.next`, `stepper.open` |
| `kit_menu` | one column of items | `menu.pick` { id }, `menu.open` |
| `chrome_status` | the status bar, the CPU chip (`load`), the foot edge and the resize grip | (nothing) |

The definitions are in `build.mjs`. Run `node kit/build.mjs` after editing it: that writes `chrome.kit.json` (the bundle, for the web) and `KitBundle.inc` (the same bundle, built into `ooidget_ui_kit`).

## A Windows app adopting it

1. Link `ooidget_ui_kit` (built with `ooidget_ui_widgets`) and include `Kit.h`.
2. Compose the window as one widget whose children are kit components, and put the app's own components beside them. `kit/sample/KitSample.cpp` shows the whole thing:
   ```json
   { "size": [720, 420], "fit": true, "children": [
     { "use": "chrome_window", "frame": { "l": 0, "t": 0, "r": 0, "b": 0 } },
     { "use": "chrome_header", "frame": { "l": 0, "t": 0, "r": 0, "h": 48 } },
     { "use": "kit_button", "x": 8, "y": 8, "props": { "icon": "M9 14 4 9l5-5…", "cmd": "undo" } },
     { "use": "chrome_separator", "x": 86, "y": 0 },
     { "use": "chrome_hatch", "frame": { "l": 392, "t": 0, "r": 146, "h": 48 } },
     { "use": "chrome_status", "frame": { "l": 0, "b": 0, "r": 0, "h": 30 }, "bind": { "message": "message" } } ] }
   ```
3. Draw it with `host.fillArea = true; host.draw(canvas, widget, client, kit::resolver(&appComponents))`.
4. Make the window frameless: return 0 from `WM_NCCALCSIZE`, and answer `WM_NCHITTEST` with `kit::hitTest(host, x, y, w, h, IsZoomed(hwnd))`. Edges and the grip resize the window, `drag` regions move it, and everything else belongs to the client.
5. Set `host.onCommand = [&](const json& c) { if (!kit::apply(hwnd, c)) { /* the app's own: c["method"] == "button" → c["params"]["cmd"] */ } }`.
6. Use state to set the look: `zoomed` and `edge` on the header (and `edge` on the window and status bar while not maximised), and `message`, `hint`, `bad` and `load` on the status bar.

The ink is in greys: `accent` defaults to white or near-white, never amber.

## The WinUI 3 controls

`kit/winui.mjs` makes `winui.kit.json` (built in as `WinuiBundle.inc`) and `winui.tokens.json`. Each component takes `dark` (or a theme's name), `disabled`, `focused`, `force` ('hover' | 'pressed'), `accent` and `controlled`.

- `accent`: the look's accent (a hex), WinUI's own (#005fb8 light, #60cdff dark) when empty. The ink on it - a button's label, a toggle's knob, a check, a radio's dot, a selection's text - is white or black, whichever has the more contrast with it (WCAG): WinUI's own on its accents, white on Redmond's dark #1c76cc (4.6:1).
- `focused`: the focus visual (WinUI's two rings) - also shown when the core's own keyboard focus is on the component (`ui.focusVisible`, a Tab's), so a control the keyboard reaches shows it without the host's help.
- `controlled`: the host owns the component's value (a toggle's, check box's and radio's `checked`, a slider's and number box's `value` - typed too: an input layer's commit keeps it no more than a behaviour does -, a text box's `text`, a selection's `selected`, a scroll bar's `pos`, an expander's `expanded`, a list row's `open`, a header's `sort`): a change is only told, never kept as the component's own state. The core lets a child's own state outrank its entry's props, by its place, so a kept value would mask the host's from then on - a switch clicked once, or the one that had its place before (a tab switched), drawn on while its props say off. A host that gives the value each frame sets `controlled` (desktop::kit's role adapters). Navigation state (`hot`, `current`, `open`, `subHot`) stays the component's own.

| Component | WinUI's | Size (default box) | Its own state | Keys | Tells the host |
|---|---|---|---|---|---|
| `winui_button` | Button, AccentButtonStyle, AppBarButton | 32 high | `label`, `accent_kind`, `subtle`, `on`, `cmd` | Enter, Space | `button` { cmd } |
| `winui_toggle` | ToggleSwitch | 40 x 20 track in 40 | `checked`, `label`, `onLabel`, `offLabel` | Enter, Space | `toggled` { checked } |
| `winui_check` | CheckBox | 20 box | `checked` (null: indeterminate), `label` | Enter, Space | `checked` { checked } |
| `winui_radio` | RadioButton | 20 circle | `checked`, `label`, `group`, `value` | Enter, Space; arrows | `radio` { group, value }, `radio.step` { group, by } |
| `winui_slider` | Slider | 4 high track, 22 thumb | `value` (0..1), `step`, `ticks` (its marks, the value snapped to them), `id` | arrows, Page Up / Down, Home, End | `slider.slide` { id, value } pressed and dragged, `slider.slid` { id, value } let go - and for a key's or the wheel's change (the kit's set_slider's) |
| `winui_textbox` | TextBox | 32 high | `text`, `placeholder` | editing | `text` { text } |
| `winui_field` | TextBox drawn from the host's text (the kit's set_field contract) | 32 high | `id`, `text`, `caret`, `anchor` (code points), `focused`, `placeholder`, `secure` (dots), `search` (the query button) | the host's | `field` { id, x } pressed, `field.drag` { id, x } (x from the text's start), `field.clear` { id }, `field.search` { id } |
| `winui_number` | NumberBox (inline spin buttons) | 32 high, 32 x 24 buttons | `value`, `min`, `max`, `step`, `largeStep` | Up / Down, Page Up / Down, editing | `number` { value } |
| `winui_combo` | ComboBox, closed | 32 high | `text` (elided), `placeholder` | Enter, Space, Alt+Down, F4 | `combo.open` |
| `winui_combo_list` | ComboBox's open list | items 37 apart, faces 33 high | `items`, `selected`, `current` | Up / Down, Home, End, Enter, Space, Escape | `combo.pick` { id, index }, `combo.close` |
| `winui_menu` | MenuFlyout, MenuFlyoutSubItem | items 32 high (33 with a key), headers 28 | `items` (each `label`, `key`, `checked`, `icon` (a glyph's name or 24-unit path), `swatch` (a hex), `disabled`; `{ header }`, `{ separator }`; an item's `items`: a submenu), `hot`, `open`, `subHot`, `width` | Up / Down, Home, End, Right / Left, Enter, Space, Escape | `menu.pick` { id, index (, parent) }, `menu.close` |
| `winui_nav` | NavigationViewItem | 36 high | `label`, `icon`, `selected`, `id` | Enter, Space | `nav` { id } |
| `winui_selector` | SelectorBar | items 40 high, 12 + label + 12 wide | `items`, `selected` | Left / Right, Home, End | `selector` { id, index } |
| `winui_list` | ListViewItem; a details view's row | 40 high (its face 36, less in a shorter box) | `label`, `detail`, `selected`, `id`; or `columns` [{ key, x, w, align }], `cells` { key: text }, `icon`, `depth`, `expandable`, `open` | Enter, Space; Right / Left | `list.pick` { id }, `list.expand` { id, open } |
| `winui_list_header` | a details view's column header (File Explorer's, DataGrid's) | 32 high | `columns` [{ key, label, x, w, align }], `sort`, `ascending`, `hot` (the keyboard's current column: drawn only with the focus, never set by a click) | Left / Right, Home, End, Enter, Space | `list.sort` { key, ascending } |
| `winui_scroll` | ScrollBar, vertical | 2 wide at rest, 12 expanded | `view`, `pos`, `expanded`, `name` | | (drag: `pos`) |
| `winui_tooltip` | ToolTip | 32 high | `text` | | |
| `winui_dialog` | ContentDialog | 320..548 wide, its height from its text | `title`, `text` or `lines`, `primary`, `secondary`, `close`, `default`, `width`, `smoke`; laid out by the host: `panel` { x, y, w, h }, `footer` (the command area, 80), `buttons` false (the host's winui_buttons in it) | Tab, Left / Right, Enter, Space, Escape | `dialog` { button } |
| `winui_card` | Settings card (the toolkit's SettingsCard), a group | 68 high at least | `header`, `description`, `icon`; as a box of the host's rows (the kit's set_group): `title` (over it), `footer` (under it), `dividers` [y] | (its control's) | |
| `winui_card_button` | Settings card that is a command (IsClickEnabled) | 68 high at least, its chevron | `header`, `description`, `icon`, `id` | Tab reaches it; Enter, Space | `card` { id } |
| `winui_expander` | Expander with a settings card header (SettingsExpander) | `headerHeight` (69), content below | `header`, `description`, `icon`, `expanded`, `content`, `id` | Enter, Space | `expander` { id, expanded } |
| `winui_infobar` | InfoBar | 48 high in its edge | `severity` (info - in the accent, its mark in the ink on it -, success, warning, error), `title`, `message`, `closable` | Escape, Enter, Space | `infobar.close` |
| `winui_progress_bar` | ProgressBar | 3 high | `value`, `paused`, `error`, `indeterminate`, `phase` | | |
| `winui_progress_ring` | ProgressRing | `size` (32), its stroke 3 at 32 | `value`, `track`, `indeterminate`, `phase` | | |
| `winui_titlebar` | TitleBar, the caption buttons | 32 (48 tall) high, buttons 46 wide | `title`, `icon`, `active`, `zoomed`, `buttons` (which), `hot` (the keyboard's button: the first as the focus lands, drawn only with the focus); region `drag` for the default three - other buttons: Kit.h's `winuiTitlebarPart` | (the host's focus) Left / Right, Enter, Space | `window.minimise`, `window.maximise`, `window.close` |
| `winui_window` | the window's Mica and content layer, decorative | | `cardLeft`, `cardTop` | | |

Accessibility: each has its `role` (ARIA's: button, switch, checkbox, radio, slider, textbox, spinbutton, combobox, listbox, menu, tab, tablist, option, scrollbar, tooltip, dialog, group, status, progressbar) and a `label` expression for its name: its own `name` (or label, title, header, text) first, else what it shows (a list's or selector bar's selected item), else its kind's name (Slider, Number box, Menu, Options, Selector, Progress, Scroll bar), so no name is ever empty. `winui_window` is decorative: no role, so the tree passes over it (its children in its place). Values are ARIA's too - `aria` valuenow / valuemin / valuemax on the slider, number box, progress bar and ring, and the scroll bar; `aria` and `ariaItems` / `ariaActive` where WinUI exposes more (selected, expanded, a list's items and its current one). The core reads them into `accessibility()`: checked for switches, check boxes and radios, value / min / max for sliders, number boxes and progress. As in the macOS kit, Enter and Space are the core's click for a focusable control with no keys of its own; Tab moves the focus, and a dialog keeps it among its buttons.

What they share is defined once:

- **Tokens.** WinUI's colours per theme (`P`: the control fills and strokes, cards, dialogs, the severity colours) and its measures (`K`): corner radii, sizes, paddings, the dialog's, the type ramp and its optical size, the focus rect, the motion durations and curves. Both are handed to every drawing and written out as W3C design tokens in `kit/winui.tokens.json`, with where the font and glyphs come from in its `$extensions`.
- **Type.** `K.type.family` is a font-family list (in `winui.tokens.json` a `fontFamily` array, no longer a string): Selawik first ([microsoft/Selawik](https://github.com/microsoft/Selawik) release 1.01, tag `1.01`, commit `b65ff9c`, OFL 1.1), then Segoe UI Variable's Text instance where Windows has it, Segoe UI, Noto Sans, Inter and the platform's sans-serif. Nothing here ships Selawik (kit/fonts holds only the tests' Inter); an app or system that wants it packages it.
- **Geometry a host reads.** The bundle's `tokens.measures`: the menu's (`menu`: its inset, padding, rows, columns - Kit.h's `winuiMenuLayout`, `winuiMenuItemAt` and `winuiMenuBox` lay it out from them, as the menu takes its clicks), the caption buttons' (`caption`), a group card's (`card`), a details view's (`list`); each glyph's `ink` box with its path.
- **Glyphs.** `kit/icons/fluent.glyphs.json`: the glyphs WinUI draws from Segoe Fluent Icons - check, dismiss, the chevrons and carets, minimise, maximise, restore, close, search, more, add, menu, back, settings and the info bar's severities - as path data from [Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons) release 1.1.347 (commit `6c2c907`, MIT: `kit/icons/FluentSystemIcons-LICENSE.txt`). `node kit/icons/extract.mjs` fetched them; run it again only to pin another release. The bundle's `tokens.glyphs` hands them to a host for its own drawing (caption buttons, a search box).
- **Shared drawing.** `mid` centres a fixed height. `accentFill` is the accent by state. `controlFace` is a button's or combo box's face with its elevation edge, `pushButton` a whole button (a dialog's too, each in its own state), `fieldFace` a text box's or number box's face. `subtleFill` is an item's fill. `flyoutPanel` is a menu's or list's panel and its shadow. `blank` is an unchecked box. `glyph` draws a glyph, `glyphAt` one centred by its ink (its ink box worked out from its path when the bundle is made), `icon` a glyph or an app's 24-unit outline. `elide` cuts a text to its room, an ellipsis at its end; `onAccent` is the ink on the accent. `focus` is the keyboard focus rect (WinUI's two rings), and `tri` / `mix` blend colours along the motions. A layout a drawing shares with its behaviour (a menu's rows, a dialog's buttons) is one function spliced into both.
- **Motion.** `brushes` (83 ms, linear) is shared by every control that changes colour, along with the toggle's and radio's sizes on WinUI's FastOutSlowIn curve.

`node kit/winui.mjs` runs every component's drawing and behaviour once before it writes anything. `kit/reference` draws every case as the real WinUI control, and `kit/refdiff.mjs` compares them (see `kit/reference/README.md`).

## Tests

- `ooidget_ui_kit_tests` (Catch2, offscreen) draws each component through `OoidgetHost` against `Chrome.cpp`/`Widgets.cpp` drawing the same thing, and compares every pixel. Shapes must match to within antialiasing (no more than 0.2% of pixels more than 24 apart). Text uses the tolerant measure, so a pixel counts as off only if it is more than 40 apart from every pixel within one of it. The tests also check the window commands, the drag and edge hit codes, a button's cmd and a menu's pick.
- `KIT_SHOTS=<dir> ooidget_ui_kit_tests` also writes every case (`name.case.json` and its pixels). Then `node kit/webparity.mjs <dir>` draws the same cases with the web runtime in headless Chrome and compares them against the native drawing. `node kit/shots.mjs <dir>` writes one PNG per case: kit, core and web side by side.
