/** ooi_accordion's code: a header row (title, chevron) per item and, under an open one, its text wrapped to the width. A click or
 * Enter or Space on the current header opens it (single: the others close), Up and Down move between headers. */
import { num } from "./ooi_core.js";
import { icon } from "./ooi_icons.js";
import { boxAt, label, rect, wrap } from "./ooi_draw.js";

const HEAD = 44;
const LINE = 20;
const BODY_PAD = 16;
const ICON = 16;
const SIDE = 8; // (room for the focus ring, drawn inside the header)

const lines = (s, it, ui) => wrap(it.content ?? "", ui.w - ICON - 3 * SIDE, num("type.body"));
const bodyHeight = (s, it, ui) => (it.open ? lines(s, it, ui).length * LINE + BODY_PAD : 0);

/** Every item's box: header and body together. */
export function boxes(s, ui) {
  let y = 0;
  return s.items.map((it) => {
    const h = HEAD + bodyHeight(s, it, ui);
    const box = [0, y, ui.w, h];
    y += h;
    return box;
  });
}
const headerAt = (s, ui) => (ui.px == null ? -1 : boxAt(boxes(s, ui).map(([x, y, w]) => [x, y, w, HEAD]), ui.px, ui.py));
const lit = (s, ui) => (ui.hover ? headerAt(s, ui) : s.force === "hover" ? s.current : -1);

export function draw(s, ui) {
  const all = boxes(s, ui);
  return s.items
    .map((it, i) => {
      const [, y, w, h] = all[i];
      const faded = it.disabled || s.disabled ? num("state.disabled") : 1;
      const ink = token("color.foreground");
      const head = label(it.title, SIDE, y + HEAD / 2, num("type.body"), num("type.medium"), ink);
      const underline = lit(s, ui) === i && !it.disabled ? rect(SIDE, y + HEAD / 2 + 9, Math.ceil(measure(it.title, num("type.body"), token("font.sans"), num("type.medium"))), 1, ink) : "";
      const chevron = `<g transform="translate(${w - SIDE - ICON} ${y + (HEAD - ICON) / 2})${it.open ? ` rotate(180 ${ICON / 2} ${ICON / 2})` : ""}">${icon("chevronDown", token("color.mutedForeground"), 0, 0, ICON)}</g>`;
      const body = it.open ? lines(s, it, ui).map((l, n) => label(l, SIDE, y + HEAD + 2 + n * LINE, num("type.body"), num("type.regular"), token("color.foreground"))).join("") : "";
      return `<g opacity="${faded}">${head}${underline}${chevron}${body}</g>${rect(0, y + h - 1, w, 1, token("color.border"))}`;
    })
    .join("");
}
export const ringBox = (s, ui) => {
  const [x, y, w] = boxes(s, ui)[Math.max(0, s.current)] ?? [0, 0, ui.w];
  return [x, y + 1, w, HEAD - 2];
};

function toggle(s, i) {
  const open = !s.items[i].open;
  const items = s.items.map((it, j) => (j === i ? { ...it, open } : s.type === "single" && open ? { ...it, open: false } : it));
  return { items, current: i, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, value: s.items[i].value, open } } : {}) };
}
const next = (s, dir) => {
  for (let k = 1; k <= s.items.length; k++) {
    const i = (((s.current + dir * k) % s.items.length) + s.items.length) % s.items.length;
    if (!s.items[i].disabled) return i;
  }
  return s.current;
};
const DIRS = { ArrowDown: 1, ArrowUp: -1 };

export const interaction = {
  click(s, ui) {
    const i = s.disabled ? -1 : headerAt(s, ui);
    return i >= 0 && !s.items[i].disabled ? toggle(s, i) : undefined;
  },
  key(s, k) {
    if (s.disabled) return;
    if (k.key === "Enter" || k.key === " ") return s.items[s.current] && !s.items[s.current].disabled ? toggle(s, s.current) : undefined;
    if (k.key in DIRS) return { current: next(s, DIRS[k.key]) };
  },
};
