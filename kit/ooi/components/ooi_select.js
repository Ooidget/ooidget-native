/** ooi_select's code: the trigger's face and text, and opening the list. The list is the overlay child, which writes value and open back. */
import { step } from "./ooi_list.js";
import { dim, phase, textOn } from "./ooi_core.js";

const PAD = 12;
const CHEVRON = 16;

export const face = (s) => dim(s, token("color.background"));
export function edge(s, ui) {
  if (s.invalid) return dim(s, token("color.destructive"));
  if (s.open || ui.focusVisible || s.force === "focus") return token("color.ring");
  return dim(s, token(phase(s, ui) === "hover" ? "color.mutedForeground" : "color.input"));
}
export const textBox = (s, ui) => [PAD, 0, Math.max(0, ui.w - PAD * 2 - CHEVRON - 4), ui.h];
export const textInk = (s) => textOn(s, dim(s, token(s.items.some((it) => it.value === s.value) ? "color.foreground" : "color.mutedForeground")), token("color.transparent"));
export const chevron = (s, ui) => `<g transform="translate(${ui.w - PAD - CHEVRON} ${(ui.h - CHEVRON) / 2}) scale(${CHEVRON / 24})" fill="none" stroke="${dim(s, token("color.mutedForeground"))}" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m6 9 6 6 6-6"/></g>`;

const opens = (s) => {
  const at = s.items.findIndex((it) => it.value === s.value);
  return { open: true, current: at >= 0 ? at : step(s, -1, 1) };
};

export const interaction = {
  click: (s) => (s.disabled ? undefined : opens(s)),
  key(s, k) {
    if (!s.disabled && !s.open && (k.key === "Enter" || k.key === " " || k.key === "ArrowDown")) return opens(s);
  },
};
