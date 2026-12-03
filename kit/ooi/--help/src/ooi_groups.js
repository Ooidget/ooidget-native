/** What the groups share: which cell is at the pointer, the roving current cell and its focus ring. Cells are laid out by the group in a
 * row (toggle group, GAP apart, equal widths) or a column (radio group, ROW high, ROW_GAP apart). */
import { ringAround } from "./ooi_core.js";

export const GAP = 4;
export const ROW = 28;
export const ROW_GAP = 4;

const count = (s) => Math.max(1, s.items.length);

/** The box of cell `i` in the group's frame. */
export function cellBox(s, ui, i) {
  if (s.axis === "column") return [0, i * (ROW + ROW_GAP), ui.w, ROW];
  const w = (ui.w - GAP * (count(s) - 1)) / count(s);
  return [i * (w + GAP), 0, w, ui.h];
}

/** The index of the enabled cell under the pointer, or -1. */
export function hit(s, ui) {
  if (ui.px == null) return -1;
  const i = s.axis === "column" ? Math.floor(ui.py / (ROW + ROW_GAP)) : Math.floor(ui.px / ((ui.w + GAP) / count(s)));
  return i >= 0 && i < s.items.length && !s.items[i].disabled && !s.disabled ? i : -1;
}

/** The cell under the pointer, while it is over the group. */
export const hot = (s, ui) => (ui.hover ? hit(s, ui) : s.force === "hover" ? s.current : -1);

const TROUGH_PAD = 2;

/** Whether the group is a segmented control: its cells sit in one trough and a chosen cell is raised inside it. */
export const segmented = (s) => s.variant === "segmented";

/** The face of cell `i`: the cell's box, or in a segmented control inset by the trough's padding (the cells keep their centres). */
export function faceOf(s, ui, i) {
  const [x, y, w, h] = cellBox(s, ui, i);
  return segmented(s) ? [x + TROUGH_PAD, y + TROUGH_PAD, w - 2 * TROUGH_PAD, h - 2 * TROUGH_PAD] : [x, y, w, h];
}

/** The focus ring round the current cell: outside it, or inside the face of a segmented control (its trough has no room outside). */
export const ringBox = (s, ui) => (segmented(s) ? faceOf(s, ui, s.current) : ringAround(cellBox(s, ui, s.current)));
export const ringShown = (s, ui) => !s.disabled && (ui.focusVisible || s.force === "focus");

/** The cell's state: "pressed" while the pointer is down on it, "hover" over it, else "rest". */
export const cellPhase = (s, ui, i) => (hot(s, ui) !== i ? "rest" : ui.down || s.force === "pressed" ? "pressed" : "hover");

/** Left and Right (Up and Down in a column) move the current cell over the enabled ones. */
export function stepped(s, key) {
  const forward = s.axis === "column" ? "ArrowDown" : "ArrowRight";
  const back = s.axis === "column" ? "ArrowUp" : "ArrowLeft";
  const dir = key === forward ? 1 : key === back ? -1 : 0;
  for (let n = 1; dir && n <= s.items.length; n++) {
    const i = (s.current + dir * n + s.items.length * n) % s.items.length;
    if (!s.items[i].disabled) return i;
  }
  return -1;
}
