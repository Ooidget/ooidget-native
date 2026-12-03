/** ooi_badge's code: a pill 22 high, centred in its frame, coloured by variant. */
const HEIGHT = 22;
const TOKENS = {
  default: ["primary", "primaryForeground"],
  secondary: ["secondary", "secondaryForeground"],
  destructive: ["destructive", "destructiveForeground"],
  outline: ["transparent", "foreground"],
};
const of = (s) => TOKENS[s.variant] ?? TOKENS.default;

export const box = (s, ui) => [0, (ui.h - HEIGHT) / 2, ui.w, HEIGHT];
export const face = (s) => token(`color.${of(s)[0]}`);
export const ink = (s) => token(`color.${of(s)[1]}`);
export const edge = (s) => token(s.variant === "outline" ? "color.input" : "color.transparent");
