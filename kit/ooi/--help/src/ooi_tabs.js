/** ooi_tabs' code: the tabs side by side, each as wide as its icon, label and padding, in a muted trough (default) or on a line, or, for a
 * bar along a window's edge (bar), equal in width and centred, each tab a node of its own (ooi_tab_cell) so that it has its own tooltip.
 * The chosen tab is raised (default), underlined (line) or under a rule (bar); the arrows move the choice, as tabs with automatic
 * activation do. */
import { fade, num, ringAround } from "./ooi_core.js";
import { boxAt, label, rect } from "./ooi_draw.js";
import { icon } from "./ooi_icons.js";

const PAD = 3;
const SIDE = 16;
const ICON = 16;
const ICON_GAP = 8;
const BAR_GAP = 2;
const FACE_INSET = [2, 5, 4]; // (a bar tab's face: in from each side, from the top, and from the foot)
const RULE_INSET = 14;

const trough = (s) => s.variant !== "line" && s.variant !== "bar";
const bar = (s) => s.variant === "bar";
const labelWidth = (s, it) => Math.ceil(measure(it.label, num("type.body"), token("font.sans"), num("type.medium")));
const tabWidth = (s, it) => labelWidth(s, it) + 2 * SIDE + (it.icon ? ICON + ICON_GAP : 0);

/** A bar tab's width, also the basis of its cell. */
export const cellBasis = (s) => s.itemWidth;

/** The box of every tab. */
export function tabBoxes(s, ui) {
  if (bar(s)) {
    const total = s.items.length * s.itemWidth + Math.max(0, s.items.length - 1) * BAR_GAP;
    return s.items.map((it, i) => [(ui.w - total) / 2 + i * (s.itemWidth + BAR_GAP), 0, s.itemWidth, ui.h]);
  }
  const pad = trough(s) ? PAD : 0;
  let x = pad;
  return s.items.map((it) => {
    const w = tabWidth(s, it);
    const box = [x, pad, w, ui.h - 2 * pad];
    x += w + (trough(s) ? 0 : 8);
    return box;
  });
}

const chosen = (s) => s.items.findIndex((it) => it.value === s.value);
const hot = (s, ui) => (ui.hover ? boxAt(tabBoxes(s, ui), ui.px, ui.py) : s.force === "hover" || s.force === "pressed" ? Math.min(1, s.items.length - 1) : -1);

/** The tooltip of the tab under the pointer (default and line: the group's, which the host shows at the group's left edge; the tabs of
 * a bar are nodes with their own). */
export const tabTip = (s, ui) => {
  const i = bar(s) || ui.px == null ? -1 : boxAt(tabBoxes(s, ui), ui.px, ui.py);
  return i >= 0 ? (s.items[i].tip ?? "") : "";
};

/** The icon and label of a tab, centred together in its box, in `ink`. */
function content(it, x, y, w, h, ink) {
  const size = num("type.body");
  if (!it.icon) return label(it.label, x + w / 2, y + h / 2, size, num("type.medium"), ink, "middle");
  const left = x + (w - ICON - ICON_GAP - labelWidth(null, it)) / 2;
  return icon(it.icon, ink, left, y + (h - ICON) / 2, ICON) + label(it.label, left + ICON + ICON_GAP, y + h / 2, size, num("type.medium"), ink);
}

/** A bar tab's face (under the pointer or chosen: the accent, pressed: darker) and, for the chosen one, its rule over it. */
function barFace(s, ui, i, box) {
  const [x, y, w, h] = box;
  const on = i === chosen(s);
  const ph = hot(s, ui) === i ? (ui.down || s.force === "pressed" ? "accentPressed" : "accent") : on ? "accent" : "";
  const face = ph ? rect(x + FACE_INSET[0], y + FACE_INSET[1], w - 2 * FACE_INSET[0], h - FACE_INSET[1] - FACE_INSET[2], token(`color.${ph}`), num("radius.md")) : "";
  const rule = on ? rect(x + RULE_INSET, y, w - 2 * RULE_INSET, 2, token("color.foreground"), 1) : "";
  return face + rule;
}

function drawTab(s, ui, it, i, box) {
  const [x, y, w, h] = box;
  const on = i === chosen(s);
  const off = it.disabled || s.disabled ? num("state.disabled") : 1;
  const raised = on && trough(s) ? rect(x, y, w, h, token("color.background"), num("radius.md"), fade(token("color.border"), 1)) : "";
  const line = on && s.variant === "line" ? rect(x, y + h - 2, w, 2, fade(token("color.primary"), off)) : "";
  const ink = on || hot(s, ui) === i ? token("color.foreground") : token("color.mutedForeground");
  return raised + line + content(it, x, y, w, h, fade(ink, off));
}

export function tabs(s, ui) {
  const boxes = tabBoxes(s, ui);
  if (bar(s)) return s.items.map((it, i) => barFace(s, ui, i, boxes[i])).join("");
  const base = trough(s) ? rect(0, 0, ui.w, ui.h, token("color.muted"), num("radius.lg")) : rect(0, ui.h - 1, ui.w, 1, token("color.border"));
  return base + s.items.map((it, i) => drawTab(s, ui, it, i, boxes[i])).join("");
}

/** The focus ring: round the chosen tab (the focus follows the choice), else the current one; inside a bar tab's face. */
export function ringBox(s, ui) {
  const boxes = tabBoxes(s, ui);
  const i = chosen(s) >= 0 ? chosen(s) : Math.max(0, s.current);
  const [x, y, w, h] = boxes[i] ?? [0, 0, 0, 0];
  return bar(s) ? [x + FACE_INSET[0], y + FACE_INSET[1], w - 2 * FACE_INSET[0], h - FACE_INSET[1] - FACE_INSET[2]] : ringAround([x, y, w, h]);
}

const pickTab = (s, i) => ({ value: s.items[i].value, current: i, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, value: s.items[i].value } } : {}) });
const enabled = (s, i) => i >= 0 && i < s.items.length && !s.items[i].disabled;
/** The enabled tab `dir` steps from `from`: round the ends (wrap, the default) or, when wrap is false, none past the end (the same one). */
const step = (s, from, dir) => {
  const n = s.items.length;
  for (let k = 1; k <= n; k++) {
    const i = s.wrap === false ? from + dir * k : (((from + dir * k) % n) + n) % n;
    if (enabled(s, i)) return i;
  }
  return s.wrap === false ? from : -1;
};
/** The first (dir 1) or last (dir -1) enabled tab. */
const edge = (s, dir) => step({ ...s, wrap: true }, dir > 0 ? -1 : 0, dir);
const DIRS = { ArrowRight: 1, ArrowLeft: -1 };

export const interaction = {
  click(s, ui) {
    const i = ui.px == null || s.disabled ? -1 : boxAt(tabBoxes(s, ui), ui.px, ui.py);
    return i >= 0 && !s.items[i].disabled ? pickTab(s, i) : undefined;
  },
  key(s, k) {
    // (a chord is the window's: Ctrl+1 to 5 in the editor's tab bar)
    if (s.disabled || k.ctrl || k.meta || k.alt) return;
    const i = k.key === "Home" ? edge(s, 1) : k.key === "End" ? edge(s, -1) : k.key in DIRS ? step(s, Math.max(0, chosen(s)), DIRS[k.key]) : -1;
    return i >= 0 ? pickTab(s, i) : undefined;
  },
};
