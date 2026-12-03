/** The cell of a tab bar: the icon and label of one tab, centred. The group draws the chosen one's face; the cell's own face and ink follow the pointer over
 * it (a node of its own) and whether it is the chosen tab. */
import { dim, textOn } from "./ooi_core.js";
import { glyphsIn, labelBox as contentBox } from "./ooi_content.js";

const chosen = (s) => s.pressed || (s.value !== "" && s.value === s.chosen);
export const face = (s, ui) => (s.disabled ? token("color.transparent") : ui.down ? token("color.accentPressed") : ui.hover ? token("color.accent") : token("color.transparent"));
export const ink = (s, ui) => dim(s, chosen(s) || ui.hover ? token("color.foreground") : token("color.mutedForeground"));
export const textInk = (s, ui) => textOn(s, ink(s, ui), token("color.transparent"));
export const glyphs = (s, ui) => glyphsIn(s, ui, ink(s, ui));
export const labelBox = (s, ui) => contentBox(s, ui);
