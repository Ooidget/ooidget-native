/** ooi_alert's code: its ink by variant, and the icon at the title's line. */
import { icon } from "./ooi_icons.js";

const ICON = 16;
const LEFT = 16;
const TOP = 14;

const destructive = (s) => s.variant === "destructive";
export const titleInk = (s) => token(destructive(s) ? "color.destructive" : "color.cardForeground");
export const bodyInk = (s) => token(destructive(s) ? "color.destructive" : "color.mutedForeground");
export const edge = (s) => token(destructive(s) ? "color.destructive" : "color.border");
export const glyph = (s) => (s.icon ? icon(s.icon, titleInk(s), LEFT, TOP, ICON) : "");
