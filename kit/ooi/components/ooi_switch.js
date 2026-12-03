/** ooi_switch's code: a 32 by 18 track and a thumb that slides (m.slide, 0..1). Unchecked, the track is the input colour (3:1 on the
 * ground) and the thumb the ground; checked, the primary and its foreground. An app whose ground is dark sets `offThumb` to a colour
 * role that stays light (the unchecked thumb is then that role, on a track that keeps the input colour in every phase, so the thumb
 * keeps 3:1 on it): a dark thumb on a lighter track reads as a switch turned the wrong way. */
import { dim, num, pick, pressKeys } from "./ooi_core.js";
import { markBox } from "./ooi_marks.js";

const PAD = 2;

export function mark(s, ui, m) {
  const [x, y, w, h] = markBox(s, ui);
  const off = s.offThumb ? ["input", "input", "input"] : ["input", "mutedForeground", "mutedForeground"];
  const track = s.checked ? pick(s, ui, ["primary", "primaryHover", "primaryPressed"]) : pick(s, ui, off);
  const thumb = dim(s, token(s.checked ? "color.primaryForeground" : `color.${s.offThumb || "background"}`));
  const d = h - 2 * PAD;
  const t = m?.slide ?? (s.checked ? 1 : 0);
  const line = s.invalid ? `<rect x="${x - 1}" y="${y - 1}" width="${w + 2}" height="${h + 2}" rx="${(h + 2) / 2}" fill="none" stroke="${token("color.destructive")}" stroke-width="1.5"/>` : "";
  return (
    `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${h / 2}" fill="${track}"/>` + line +
    `<circle cx="${x + PAD + d / 2 + (w - h) * t}" cy="${y + h / 2}" r="${d / 2}" fill="${thumb}"/>`
  );
}

export const interaction = {
  click(s) {
    if (s.disabled) return;
    const checked = !s.checked;
    return { checked, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, checked } } : {}) };
  },
  key: pressKeys.key,
};
