/** ooi_spinner's code: the loader arc, turned about its centre. */
import { icon } from "./ooi_icons.js";

const SIZES = { sm: 12, default: 16, lg: 24 };
const FULL_TURN = 360;

export function arc(s, ui) {
  const d = SIZES[s.size] ?? SIZES.default;
  const x = (ui.w - d) / 2;
  const y = (ui.h - d) / 2;
  return `<g transform="rotate(${(s.phase % 1) * FULL_TURN} ${ui.w / 2} ${ui.h / 2})">${icon("loader", token("color.mutedForeground"), x, y, d)}</g>`;
}
