/** ooi_context_menu's code: a secondary click (or the menu key) opens the menu at the pointer. */
import { step } from "./ooi_list.js";
import { dim } from "./ooi_core.js";

const DASH = "5 4";

export const border = (s, ui) =>
  `<rect x="0.5" y="0.5" width="${ui.w - 1}" height="${ui.h - 1}" rx="${token("radius.md")}" fill="none" stroke="${dim(s, token("color.input"))}" stroke-width="1" stroke-dasharray="${DASH}"/>`;
export const inkOf = (s) => dim(s, token("color.mutedForeground"));

export const interaction = {
  context(s, ui) {
    if (!s.disabled) return { open: true, mx: ui.px ?? ui.w / 2, my: ui.py ?? ui.h / 2, current: step(s, -1, 1) };
  },
};
