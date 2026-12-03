/** ooi_separator's code: the line, a unit wide, in the middle of its frame. */
export const line = (s, ui) => (s.orientation === "vertical" ? [(ui.w - 1) / 2, 0, 1, ui.h] : [0, (ui.h - 1) / 2, ui.w, 1]);
