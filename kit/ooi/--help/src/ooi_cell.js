/** The cell of a group: the icon and label of one item, drawn by the group's children (the group draws the faces and takes the input). */
import { dim, textOn } from "./ooi_core.js";
import { glyphsIn, labelBox as contentBox } from "./ooi_content.js";

const INSET = 24;

export const ink = (s) => dim(s, token("color.foreground"));
export const textInk = (s) => textOn(s, ink(s), token("color.transparent"));
export const glyphs = (s, ui) => (s.align === "left" ? "" : glyphsIn(s, ui, ink(s)));
export const labelBox = (s, ui) => (s.align === "left" ? [INSET, 0, Math.max(0, ui.w - INSET), ui.h] : contentBox(s, ui));
