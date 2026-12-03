/** ooi_input's code (and ooi_textarea's): the field's face, border and focus ring by state, the text's and placeholder's boxes. */
import { dim, faceBox, num, phase, ringAround, textOn } from "./ooi_core.js";
import { icon } from "./ooi_icons.js";

const PAD = 12;
const ICON = 16;

const editing = (s, ui) => !s.disabled && (ui.focus || ui.focusVisible || s.force === "focus");

export const face = (s) => dim(s, token("color.background"));

/** The border: destructive when invalid, the ring colour with the focus, darker under the pointer, else the input colour. */
export function edge(s, ui) {
  if (s.invalid) return dim(s, token("color.destructive"));
  if (editing(s, ui)) return token("color.ring");
  return dim(s, token(phase(s, ui) === "hover" ? "color.mutedForeground" : "color.input"));
}

const lead = (s) => (s.icon ? ICON + 8 : 0);
export const textBox = (s, ui) => [PAD + lead(s), s.multiline ? 8 : 0, Math.max(0, ui.w - 2 * PAD - lead(s)), s.multiline ? ui.h - 16 : ui.h];
export const glyph = (s, ui) => (s.icon ? icon(s.icon, dim(s, token("color.mutedForeground")), PAD, (ui.h - ICON) / 2, ICON) : "");
export const showsRing = (s, ui) => editing(s, ui);
export const ringBox = (s, ui) => ringAround([0, 0, ui.w, ui.h]);
export const fieldBox = (s, ui) => (s.multiline ? [0, 0, ui.w, ui.h] : faceBox(s, ui));
export const textInk = (s) => textOn(s, dim(s, token("color.foreground")), token("color.transparent"));
export const hintInk = (s) => textOn(s, dim(s, token("color.mutedForeground")), token("color.transparent"));
export const caretOf = () => token("color.foreground");
export const selectionOf = () => token("color.ring");
export const size = () => num("type.body");
