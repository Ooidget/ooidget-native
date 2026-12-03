/** ooi_radio's code: a 16 circle, a dot in the primary when checked. A standalone radio sends its command when chosen. */
import { dim, num, pressKeys } from "./ooi_core.js";
import { edge, filled, markBox } from "./ooi_marks.js";

const DOT = 8;

export function mark(s, ui) {
  const [x, y, w, h] = markBox(s, ui);
  const line = s.checked ? (s.invalid ? token("color.destructive") : filled(s, ui)) : edge(s, ui);
  const ring = `<circle cx="${x + w / 2}" cy="${y + h / 2}" r="${w / 2 - 0.5}" fill="${token("color.transparent")}" stroke="${line}" stroke-width="1"/>`;
  return s.checked ? ring + `<circle cx="${x + w / 2}" cy="${y + h / 2}" r="${DOT / 2}" fill="${dim(s, filled(s, ui))}"/>` : ring;
}

export const interaction = {
  click(s) {
    if (s.disabled || s.checked) return;
    return { checked: true, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, value: s.value } } : {}) };
  },
  key: pressKeys.key,
};
