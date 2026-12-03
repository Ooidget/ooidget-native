/** The content of a button-like control: an icon before the label (or the loading arc in its place), the label, an icon after
 * it, centred together in the frame. Button, toggle and the segments of a toggle group share it. */
import { iconOnly, metrics } from "./ooi_core.js";
import { icon } from "./ooi_icons.js";

const WEIGHT = 500;

const labelWidth = (s) => Math.ceil(measure(s.label, metrics(s).text, token("font.sans"), WEIGHT));
const lead = (s) => (s.loading ? "loader" : s.icon);
const showsLabel = (s) => !!s.label && !iconOnly(s);

function contentWidth(s) {
  const m = metrics(s);
  const parts = [lead(s) && m.icon, showsLabel(s) && labelWidth(s), s.iconEnd && m.icon].filter(Boolean);
  return parts.reduce((a, b) => a + b, 0) + m.gap * Math.max(0, parts.length - 1);
}
const left = (s, ui) => Math.max(0, (ui.w - contentWidth(s)) / 2);

/** The icons, drawn in `ink`. */
export function glyphsIn(s, ui, ink) {
  const m = metrics(s);
  const y = (ui.h - m.icon) / 2;
  let x = left(s, ui);
  const first = lead(s) ? icon(lead(s), ink, x, y, m.icon) : "";
  if (lead(s)) x += m.icon + (showsLabel(s) ? m.gap : 0);
  if (showsLabel(s)) x += labelWidth(s) + m.gap;
  return first + (s.iconEnd ? icon(s.iconEnd, ink, x, y, m.icon) : "");
}

/** The label's box: after the leading icon. */
export function labelBox(s, ui) {
  const m = metrics(s);
  return [left(s, ui) + (lead(s) ? m.icon + m.gap : 0), 0, labelWidth(s) + 2, ui.h];
}

export const textSize = (s) => metrics(s).text;
