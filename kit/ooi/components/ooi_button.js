/** ooi_button's code: the colour of each variant in each state, and what a click does. */
import { dim, phase, pick, pressKeys, textOn } from "./ooi_core.js";
import { glyphsIn, labelBox } from "./ooi_content.js";

// [rest, hover, pressed] fill tokens and the ink on each, per variant. outline and ghost rise to the accent surface.
const FILLS = {
  default: [["primary", "primaryHover", "primaryPressed"], "primaryForeground"],
  secondary: [["secondary", "secondaryHover", "secondaryPressed"], "secondaryForeground"],
  destructive: [["destructive", "destructiveHover", "destructivePressed"], "destructiveForeground"],
};
const RISES = [["transparent", "accent", "accentPressed"], "accentForeground"];

export function face(s, ui) {
  if (s.variant === "link") return token("color.transparent");
  const steps = (FILLS[s.variant] ?? RISES)[0];
  const rest = s.variant === "outline" ? ["background", ...steps.slice(1)] : steps;
  return pick(s, ui, rest);
}

export function ink(s, ui) {
  if (s.variant === "link") return dim(s, token("color.primary"));
  const rising = (s.variant === "outline" || s.variant === "ghost") && phase(s, ui) === "rest";
  return dim(s, token(rising ? "color.foreground" : `color.${(FILLS[s.variant] ?? RISES)[1]}`));
}

export const border = (s) =>
  s.invalid ? token("color.destructive") : s.variant === "outline" ? dim(s, token("color.input")) : token("color.transparent");

export const textInk = (s, ui) => textOn(s, ink(s, ui), face(s, ui));
export const glyphs = (s, ui) => glyphsIn(s, ui, ink(s, ui));

/** The link variant's underline, shown under the pointer. */
export function underline(s, ui) {
  if (s.variant !== "link" || !s.label || phase(s, ui) === "rest" || phase(s, ui) === "disabled") return "";
  const [x, , w] = labelBox(s, ui);
  const y = ui.h / 2 + Number(token("type.body")) / 2 + 1;
  return `<rect x="${x}" y="${y}" width="${w - 2}" height="1" fill="${ink(s, ui)}"/>`;
}

export const interaction = {
  click(s) {
    if (s.cmd && !s.disabled && !s.loading) return { $cmd: s.cmd, $args: s.args ?? undefined };
  },
  key: pressKeys.key,
};
