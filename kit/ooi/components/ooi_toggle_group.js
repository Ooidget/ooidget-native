/** ooi_toggle_group's code: the faces of its cells, and what a click or a key does. */
import { fade, phase } from "./ooi_core.js";
import { cellBox, cellPhase, hit, stepped } from "./ooi_groups.js";

const RISE = { rest: ["transparent", "transparent"], hover: ["accent", "accent"], pressed: ["accentPressed", "accentPressed"] };

/** One face per cell: pressed cells hold the accent surface; the others rise to it under the pointer. outline adds the input border. */
export function faces(s, ui) {
  const edge = token("color.input");
  return s.items
    .map((item, i) => {
      const [x, y, w, h] = cellBox(s, ui, i);
      const ph = cellPhase(s, ui, i);
      const base = item.pressed ? "accentPressed" : s.variant === "outline" && ph === "rest" ? "background" : RISE[ph][0];
      const fill = token(`color.${base}`);
      const stroke = s.variant === "outline" ? `stroke="${item.disabled || s.disabled ? fade(edge, 0.5) : edge}" stroke-width="1"` : "";
      return `<rect x="${x + 0.5}" y="${y + 0.5}" width="${w - 1}" height="${h - 1}" rx="${token("radius.md")}" fill="${s.disabled ? fade(fill, 0.5) : fill}" ${stroke}/>`;
    })
    .join("");
}

/** The result of a change: the new items, the command, and the pressed values. */
function change(s, i) {
  const item = s.items[i];
  const items = s.items.map((it, j) => (j === i ? { ...it, pressed: !it.pressed } : s.type === "single" ? { ...it, pressed: false } : it));
  const values = items.filter((it) => it.pressed).map((it) => it.value);
  return { items, current: i, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, value: item.value, pressed: items[i].pressed, values } } : {}) };
}

export const interaction = {
  click(s, ui) {
    const i = hit(s, ui);
    return i >= 0 ? change(s, i) : undefined;
  },
  key(s, k) {
    if (s.disabled) return;
    if (k.key === "Enter" || k.key === " ") return s.items[s.current] && !s.items[s.current].disabled ? change(s, s.current) : undefined;
    const i = stepped(s, k.key);
    return i >= 0 ? { current: i } : undefined;
  },
};
