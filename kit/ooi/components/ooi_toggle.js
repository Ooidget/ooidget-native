/** ooi_toggle's code: a pressed toggle holds the accent surface; an unpressed one rises to it under the pointer. */
import { dim, phase, pick, pressKeys, textOn } from "./ooi_core.js";
import { glyphsIn } from "./ooi_content.js";

const OFF = ["transparent", "accent", "accentPressed"];
const OUTLINE_OFF = ["background", "accent", "accentPressed"];

export const face = (s, ui) => (s.pressed && !s.disabled ? token("color.accentPressed") : pick(s, ui, s.variant === "outline" ? OUTLINE_OFF : OFF));

export const ink = (s, ui) =>
  dim(s, token(s.pressed || phase(s, ui) === "hover" || phase(s, ui) === "pressed" ? "color.accentForeground" : "color.foreground"));

export const border = (s) =>
  s.invalid ? token("color.destructive") : s.variant === "outline" ? dim(s, token("color.input")) : token("color.transparent");

export const textInk = (s, ui) => textOn(s, ink(s, ui), face(s, ui));
export const glyphs = (s, ui) => glyphsIn(s, ui, ink(s, ui));

export const interaction = {
  click(s) {
    if (s.disabled) return;
    const pressed = !s.pressed;
    return { pressed, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, pressed } } : {}) };
  },
  key: pressKeys.key,
};
