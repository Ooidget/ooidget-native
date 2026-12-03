/** ooi_avatar's code: a circle of its size, at the left of its frame and centred in its height. */
const SIZES = { sm: 24, default: 32, lg: 40 };
const d = (s) => SIZES[s.size] ?? SIZES.default;

export const box = (s, ui) => [0, (ui.h - d(s)) / 2, d(s), d(s)];
export const textSize = (s) => (s.size === "lg" ? Number(token("type.body")) : Number(token("type.caption")));
