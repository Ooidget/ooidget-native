/** ooi_radio_group's code: the marks of its options, and what a click or a key does. Choosing moves the current option with the value, as
 * radios do. */
import { fade, num } from "./ooi_core.js";
import { ROW, cellBox, cellPhase, hit, stepped } from "./ooi_groups.js";

const MARK_X = 0;

const edge = (item, ph, invalid) => token(invalid ? "color.destructive" : item.checked ? "color.primary" : ph === "rest" ? "color.input" : ph === "hover" ? "color.mutedForeground" : "color.foreground");

export function marks(s, ui) {
  const d = num("size.box");
  return s.items
    .map((item, i) => {
      const [, y] = cellBox(s, ui, i);
      const ph = cellPhase(s, ui, i);
      const off = item.disabled || s.disabled ? 0.5 : 1;
      const line = fade(edge(item, ph, s.invalid), off);
      const cx = MARK_X + d / 2;
      const cy = y + ROW / 2;
      const dot = item.checked ? `<circle cx="${cx}" cy="${cy}" r="4" fill="${fade(token("color.primary"), off)}"/>` : "";
      return `<circle cx="${cx}" cy="${cy}" r="${d / 2 - 0.5}" fill="${token("color.transparent")}" stroke="${line}" stroke-width="1"/>${dot}`;
    })
    .join("");
}

/** Choosing option `i`: it alone is checked, and it becomes the current one. */
function choose(s, i) {
  const items = s.items.map((it, j) => ({ ...it, checked: j === i }));
  return { items, current: i, value: s.items[i].value, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, value: s.items[i].value } } : {}) };
}

export const interaction = {
  click(s, ui) {
    const i = hit(s, ui);
    return i >= 0 && !s.items[i].checked ? choose(s, i) : undefined;
  },
  key(s, k) {
    if (s.disabled) return;
    if (k.key === " " && s.items[s.current] && !s.items[s.current].disabled && !s.items[s.current].checked) return choose(s, s.current);
    const i = stepped(s, k.key === "ArrowRight" ? "ArrowDown" : k.key === "ArrowLeft" ? "ArrowUp" : k.key);
    return i >= 0 ? choose(s, i) : undefined;
  },
};

/** The ring round the mark of the current option (not the whole row). */
export function ringBox(s, ui) {
  const d = num("size.box");
  const [, y] = cellBox(s, ui, s.current);
  const out = num("stroke.gap") + num("stroke.ring");
  return [MARK_X - out, y + (ROW - d) / 2 - out, d + 2 * out, d + 2 * out];
}
