/** The list of a select, a dropdown or context menu and the command palette: rows of items, separators and group headers on the
 * popover surface. It lays the rows out, draws them, finds the row at the pointer and moves, picks and closes by keys. The state
 * it reads: items ({ label, value, icon, shortcut, group, detail, checked, disabled, destructive } | { separator } | { header }), current (the
 * keyboard's row), value (a listbox's chosen one), top (room kept above the rows), kind ("listbox" shows the choice with a check
 * at the right; a menu shows its checked items with one at the left). */
import { fade, num } from "./ooi_core.js";
import { icon } from "./ooi_icons.js";
import { label, rect } from "./ooi_draw.js";

const ITEM = 32;
const SEP = 9;
const HEAD = 28;
const PAD = 4;
const SIDE = 8;
const INSET = 28;
const ICON = 16;
const GROUP = 80;
const GAP = 8;
const NONE = -1;
const BAR = 2;
/** A list whose `offInk` names a colour role draws a disabled row (its label, group and shortcut) in it instead of fading the row: a
 * list that must stay readable where a row cannot be chosen (a command palette teaches its commands). */
const offInk = (s, r) => (r.disabled && s.offInk ? token(`color.${s.offInk}`) : "");
/** A list whose `bar` names a colour role draws a leading bar of that colour on the chosen row (`current`), as other lists mark theirs;
 * the labels then start a bar's width and a gap further in. */
const lead = (s) => (s.bar ? BAR + 2 : 0);

const heightOf = (it) => (it.separator ? SEP : it.header ? HEAD : ITEM);
const choosable = (it) => !it.separator && !it.header && !it.disabled;

/** Every row with its top: the items in order. */
export function layout(s) {
  let y = (s.top ?? 0) + PAD;
  return s.items.map((it, i) => {
    const row = { ...it, i, y, h: heightOf(it) };
    y += row.h;
    return row;
  });
}

/** The list's own height: its rows and the padding round them. */
export const height = (s) => layout(s).reduce((sum, r) => sum + r.h, (s.top ?? 0) + 2 * PAD);

const inset = (s) => (s.kind !== "listbox" && s.items.some((it) => it.icon || "checked" in it) ? INSET : SIDE);
/** A command list whose items name a `group` keeps a quiet column of it before the labels (a list ranked best first, not grouped). */
const grouped = (s) => s.items.some((it) => it.group);

/** The index of the item under the pointer, or -1. */
export function hit(s, ui) {
  if (ui.px == null) return NONE;
  const row = layout(s).find((r) => ui.py >= r.y && ui.py < r.y + r.h);
  return row && choosable(row) ? row.i : NONE;
}

/** The highlighted row: under the pointer, else the keyboard's while the focus is here (or force is set). */
export function hot(s, ui) {
  if (ui.hover) return hit(s, ui);
  return ui.focusVisible || ui.focused || ui.focus || s.force === "focus" || s.force === "hover" ? s.current : NONE;
}

export const surfaceBox = (s, ui) => [0, 0, ui.w, Math.min(ui.h, height(s))];

function rowInk(s, r, lit) {
  const c = r.destructive ? token("color.destructive") : token(lit ? "color.accentForeground" : "color.popoverForeground");
  return offInk(s, r) || (r.disabled ? fade(c, num("state.disabled")) : c);
}

/** What stands before the labels: the chosen row's bar (when the list names one) and a command's group. */
function leading(s, r, mid, quiet) {
  const bar = s.bar && r.i === s.current ? rect(PAD, r.y + 7, BAR, r.h - 14, token(`color.${s.bar}`)) : "";
  return bar + (r.group ? label(r.group, inset(s) + lead(s), mid, num("type.caption"), num("type.regular"), quiet) : "");
}

function drawRow(s, ui, r, lit) {
  const mid = r.y + r.h / 2;
  const right = ui.w - SIDE;
  if (r.separator) return rect(SIDE, mid, ui.w - 2 * SIDE, 1, token("color.border"));
  if (r.header) return label(r.header, SIDE + 2, mid, num("type.caption"), num("type.medium"), token("color.mutedForeground"));
  const ink = rowInk(s, r, lit);
  const x = inset(s) + lead(s) + (grouped(s) ? GROUP : 0);
  const quiet = offInk(s, r) || fade(token("color.mutedForeground"), r.disabled ? num("state.disabled") : 1);
  const body = [lit ? rect(PAD, r.y, ui.w - 2 * PAD, r.h, token("color.accent"), num("radius.sm")) : "", label(r.label, x, mid, num("type.body"), num("type.regular"), ink), leading(s, r, mid, quiet)];
  if (r.icon) body.push(icon(r.icon, ink, SIDE, mid - ICON / 2, ICON));
  if (r.checked && s.kind !== "listbox") body.push(icon("check", ink, SIDE, mid - ICON / 2, ICON));
  if (s.kind === "listbox" && r.value === s.value) body.push(icon("check", ink, right - ICON, mid - ICON / 2, ICON));
  // (a detail sits at the right, before the listbox's check)
  const edge = s.kind === "listbox" ? right - ICON - GAP : right;
  if (r.detail) body.push(label(r.detail, edge, mid, num("type.caption"), num("type.regular"), quiet, "end"));
  if (r.shortcut) body.push(label(r.shortcut, right, mid, num("type.caption"), num("type.regular"), quiet, "end"));
  return body.join("");
}

/** The rows, drawn. */
export const rowsSvg = (s, ui) => {
  const at = hot(s, ui);
  return layout(s).map((r) => drawRow(s, ui, r, r.i === at)).join("");
};

/** The next choosable index from `from` in `dir` (1 or -1), wrapping; -1 if none. */
export function step(s, from, dir) {
  const n = s.items.length;
  for (let k = 1; k <= n; k++) {
    const i = (((from + dir * k) % n) + n) % n;
    if (choosable(s.items[i])) return i;
  }
  return NONE;
}

/** Picking item `i`: the chosen value, the command, and (for a menu with checks) the flipped check. The parent binds `open` and
 * `value`, so these patches close and fill it. */
export function pick(s, i) {
  const it = s.items[i];
  const value = it.value ?? it.label;
  const items = "checked" in it ? s.items.map((x, j) => (j === i ? { ...x, checked: !x.checked } : x)) : s.items;
  const patch = { items, current: i, open: false, ...(s.kind === "listbox" ? { value } : {}) };
  return s.cmd ? { ...patch, $cmd: s.cmd, $args: { ...s.args, value, checked: items[i].checked } } : patch;
}

/** `i` when that row can be chosen, else the first row that can (a command list starts on a header). */
export const settle = (s, i) => (s.items[i] && choosable(s.items[i]) ? i : step(s, -1, 1));

const MOVES = { ArrowDown: 1, ArrowUp: -1 };

/** What a key does: the arrows move the row, Home and End go to the ends, Enter and Space pick, Escape and Tab close. */
export function key(s, k) {
  if (k.key === "Escape" || k.key === "Tab") return { open: false, $dismiss: true };
  if (k.key === "Home") return { current: step(s, -1, 1) };
  if (k.key === "End") return { current: step(s, 0, -1) };
  if (k.key in MOVES) return { current: step(s, s.current, MOVES[k.key]) };
  if ((k.key === "Enter" || k.key === " ") && s.items[s.current] && choosable(s.items[s.current])) return pick(s, s.current);
}

/** The interaction of every list: it takes the focus as it shows, so the keys reach it. */
export const interaction = {
  shown: () => ({ $focus: true }),
  key,
  click(s, ui) {
    const i = hit(s, ui);
    return i >= 0 ? pick(s, i) : undefined;
  },
};
