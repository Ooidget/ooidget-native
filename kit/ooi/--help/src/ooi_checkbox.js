/** ooi_checkbox's code: a 16 box, filled with the primary when checked, a dash when indeterminate (checked: null). */
import { dim, num, pressKeys } from "./ooi_core.js";
import { edge, filled, markBox } from "./ooi_marks.js";
import { icon } from "./ooi_icons.js";

const RADIUS = 4;
const on = (s) => s.checked !== false;

export function mark(s, ui) {
  const [x, y, w, h] = markBox(s, ui);
  const fill = on(s) ? filled(s, ui) : token("color.transparent");
  const line = on(s) ? (s.invalid ? token("color.destructive") : filled(s, ui)) : edge(s, ui);
  const body = `<rect x="${x + 0.5}" y="${y + 0.5}" width="${w - 1}" height="${h - 1}" rx="${RADIUS}" fill="${fill}" stroke="${line}" stroke-width="1"/>`;
  if (!on(s)) return body;
  const glyph = s.checked === null ? "minus" : "check";
  return body + icon(glyph, dim(s, token("color.primaryForeground")), x + 2, y + 2, num("size.box") - 4, 2.2);
}

export const interaction = {
  click(s) {
    if (s.disabled) return;
    const checked = s.checked !== true;
    return { checked, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, checked } } : {}) };
  },
  key: pressKeys.key,
};
