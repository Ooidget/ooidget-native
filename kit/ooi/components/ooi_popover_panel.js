/** ooi_popover_panel's code: its title, its body wrapped to the panel, and Escape to close. */
import { num } from "./ooi_core.js";
import { label, wrap } from "./ooi_draw.js";

const PAD = 16;
const LINE = 20;
const TITLE_Y = 28;

export const text = (s, ui) => {
  const size = num("type.body");
  const lines = wrap(s.body, ui.w - 2 * PAD, size);
  const head = s.title ? label(s.title, PAD, TITLE_Y, size, num("type.semibold"), token("color.popoverForeground")) : "";
  return head + lines.map((l, i) => label(l, PAD, TITLE_Y + (s.title ? 24 : 0) + i * LINE, size, num("type.regular"), token("color.mutedForeground"))).join("");
};
export const surface = (s, ui) => [0, 0, ui.w, ui.h];

export const interaction = {
  shown: () => ({ $focus: true }),
  key: (s, k) => (k.key === "Escape" || k.key === "Tab" ? { open: false, $dismiss: true } : undefined),
};
