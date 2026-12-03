/** What checkbox, radio and switch share: a mark 16 high at the left of a row, its label after it, the focus ring round the mark. */
import { dim, num, pick, ringAround, textOn } from "./ooi_core.js";

const GAP = 8;

/** The mark's box in the row: its width is state.markW, vertically centred. */
export const markBox = (s, ui) => [0, (ui.h - num("size.box")) / 2, s.markW, num("size.box")];
export const ringBoxOfMark = (s, ui) => ringAround(markBox(s, ui));

export const labelBox = (s, ui) => [s.markW + GAP, 0, Math.max(0, ui.w - s.markW - GAP), ui.h];
export const labelInk = (s) => textOn(s, dim(s, token("color.foreground")), token("color.transparent"));
export const textSize = () => num("type.body");

/** The border of an unchecked mark by state: input, then darker under the pointer and the press; invalid is destructive. */
export const edge = (s, ui) => (s.invalid ? token("color.destructive") : pick(s, ui, ["input", "mutedForeground", "foreground"]));

/** The fill of a checked mark by state. */
export const filled = (s, ui) => pick(s, ui, ["primary", "primaryHover", "primaryPressed"]);
