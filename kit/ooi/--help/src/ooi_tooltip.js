/** ooi_tooltip's code: the pill, in the inverse colours, and its text (and shortcut) centred. */
import { num } from "./ooi_core.js";
import { label } from "./ooi_draw.js";

const HEIGHT = 28;
const GAP = 8;

export const box = (s, ui) => [0, (ui.h - HEIGHT) / 2, ui.w, HEIGHT];
export function text(s, ui) {
  const size = num("type.small");
  const inkText = token("color.background");
  const w = measure(s.text, size, token("font.sans"), num("type.medium"));
  const key = s.shortcut ? measure(s.shortcut, num("type.caption"), token("font.sans"), num("type.regular")) : 0;
  const x = (ui.w - w - (key ? key + GAP : 0)) / 2;
  return label(s.text, x, ui.h / 2, size, num("type.medium"), inkText) + (key ? label(s.shortcut, x + w + GAP, ui.h / 2, num("type.caption"), num("type.regular"), inkText) : "");
}
