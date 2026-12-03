/** ooi_label's code: the text, and its asterisk placed after it by the text's measured width. */
import { dim, textOn } from "./ooi_core.js";

const WEIGHT = 500;
const width = (s) => Math.ceil(measure(s.text, Number(token("type.body")), token("font.sans"), WEIGHT));

export const textBox = (s, ui) => [0, 0, ui.w, ui.h];
export const starBox = (s, ui) => [width(s) + 3, 0, 12, ui.h];
export const ink = (s) => textOn(s, dim(s, token("color.foreground")), token("color.transparent"));
