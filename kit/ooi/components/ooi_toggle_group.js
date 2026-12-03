/** ooi_toggle_group's code: the faces of its cells, and what a click or a key does. */
import { fade, phase } from "./ooi_core.js";
import { cellBox, cellPhase, faceOf, hit, segmented, stepped } from "./ooi_groups.js";

const RISE = { rest: ["transparent", "transparent"], hover: ["accent", "accent"], pressed: ["accentPressed", "accentPressed"] };

/** A segmented control: one trough (muted, the input border) and, inside it, the chosen cell raised on the secondary surface and
 * outlined in the input colour (3:1, so it is told by more than a tint); the others rise to the accent under the pointer. An app whose
 * trough edge and chosen edge would read as one sets `chosen` to a colour role: the chosen cell's edge is that role instead. */
function troughFaces(s, ui) {
  const dimmed = (c) => (s.disabled ? fade(c, 0.5) : c);
  const radius = token("radius.md");
  const trough = `<rect x="0.5" y="0.5" width="${ui.w - 1}" height="${ui.h - 1}" rx="${radius}" fill="${dimmed(token("color.muted"))}" stroke="${dimmed(token("color.input"))}" stroke-width="1"/>`;
  const cells = s.items.map((item, i) => {
    const [x, y, w, h] = faceOf(s, ui, i);
    const ph = cellPhase(s, ui, i);
    const base = item.pressed ? { rest: "secondary", hover: "secondaryHover", pressed: "secondaryPressed" }[ph] : RISE[ph][0];
    const edge = item.pressed ? `stroke="${dimmed(token(`color.${s.chosen || "input"}`))}" stroke-width="1"` : "";
    return `<rect x="${x + 0.5}" y="${y + 0.5}" width="${w - 1}" height="${h - 1}" rx="${radius - 2}" fill="${dimmed(token(`color.${base}`))}" ${edge}/>`;
  });
  return trough + cells.join("");
}

/** One face per cell: pressed cells hold the accent surface; the others rise to it under the pointer. outline adds the input border. */
export function faces(s, ui) {
  if (segmented(s)) return troughFaces(s, ui);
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
