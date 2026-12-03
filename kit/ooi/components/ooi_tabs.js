/** ooi_tabs' code: the tabs side by side, each as wide as its label and padding, in a muted trough (default) or on a line. The
 * chosen tab is raised (default) or underlined (line); the arrows move the choice, as tabs with automatic activation do. */
import { fade, num, ringAround } from "./ooi_core.js";
import { boxAt, label, rect } from "./ooi_draw.js";

const PAD = 3;
const SIDE = 16;

const trough = (s) => s.variant !== "line";
const labelWidth = (s, it) => Math.ceil(measure(it.label, num("type.body"), token("font.sans"), num("type.medium")));

/** The box of every tab. */
export function tabBoxes(s, ui) {
  const pad = trough(s) ? PAD : 0;
  let x = pad;
  return s.items.map((it) => {
    const w = labelWidth(s, it) + 2 * SIDE;
    const box = [x, pad, w, ui.h - 2 * pad];
    x += w + (trough(s) ? 0 : 8);
    return box;
  });
}

const chosen = (s) => s.items.findIndex((it) => it.value === s.value);
const hot = (s, ui) => (ui.hover ? boxAt(tabBoxes(s, ui), ui.px, ui.py) : s.force === "hover" || s.force === "pressed" ? Math.min(1, s.items.length - 1) : -1);

function drawTab(s, ui, it, i, box) {
  const [x, y, w, h] = box;
  const on = i === chosen(s);
  const off = it.disabled || s.disabled ? num("state.disabled") : 1;
  const raised = on && trough(s) ? rect(x, y, w, h, token("color.background"), num("radius.md"), fade(token("color.border"), 1)) : "";
  const line = on && !trough(s) ? rect(x, y + h - 2, w, 2, fade(token("color.primary"), off)) : "";
  const ink = on || hot(s, ui) === i ? token("color.foreground") : token("color.mutedForeground");
  return raised + line + label(it.label, x + w / 2, y + h / 2, num("type.body"), num("type.medium"), fade(ink, off), "middle");
}

export function tabs(s, ui) {
  const base = trough(s) ? rect(0, 0, ui.w, ui.h, token("color.muted"), num("radius.lg")) : rect(0, ui.h - 1, ui.w, 1, token("color.border"));
  const boxes = tabBoxes(s, ui);
  return base + s.items.map((it, i) => drawTab(s, ui, it, i, boxes[i])).join("");
}
export const ringBox = (s, ui) => ringAround(tabBoxes(s, ui)[Math.max(0, s.current)] ?? [0, 0, 0, 0]);

const pickTab = (s, i) => ({ value: s.items[i].value, current: i, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, value: s.items[i].value } } : {}) });
const next = (s, from, dir) => {
  for (let k = 1; k <= s.items.length; k++) {
    const i = (((from + dir * k) % s.items.length) + s.items.length) % s.items.length;
    if (!s.items[i].disabled) return i;
  }
  return -1;
};
const DIRS = { ArrowRight: 1, ArrowLeft: -1 };

export const interaction = {
  click(s, ui) {
    const i = ui.px == null || s.disabled ? -1 : boxAt(tabBoxes(s, ui), ui.px, ui.py);
    return i >= 0 && !s.items[i].disabled ? pickTab(s, i) : undefined;
  },
  key(s, k) {
    if (s.disabled) return;
    const i = k.key === "Home" ? next(s, -1, 1) : k.key === "End" ? next(s, 0, -1) : k.key in DIRS ? next(s, Math.max(0, chosen(s)), DIRS[k.key]) : -1;
    return i >= 0 ? pickTab(s, i) : undefined;
  },
};
