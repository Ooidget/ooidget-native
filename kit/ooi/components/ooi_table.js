/** ooi_table's code: a header and the rows in columns shared by weight, rules between rows, the row under the pointer on the
 * muted surface and the chosen one on the accent surface. Rows are chosen by a click or Up and Down when selectable. */
import { num, ringAround } from "./ooi_core.js";
import { label, rect } from "./ooi_draw.js";

const ROW = 40;
const SIDE = 12;

/** Every column's left edge and width. */
export function columns(s, ui) {
  const total = s.columns.reduce((a, c) => a + (c.w ?? 1), 0);
  let x = 0;
  return s.columns.map((c) => {
    const w = (ui.w * (c.w ?? 1)) / total;
    const box = [x, w];
    x += w;
    return box;
  });
}
const rowAt = (s, ui) => (ui.px == null ? -1 : Math.floor(ui.py / ROW) - 1);
const lit = (s, ui) => (ui.hover ? rowAt(s, ui) : s.force === "hover" ? 0 : -1);

function cell(c, x, w, y, text, size, weight, ink) {
  const right = c.align === "right";
  return label(text, right ? x + w - SIDE : x + SIDE, y + ROW / 2, size, weight, ink, right ? "end" : "start");
}

export function draw(s, ui) {
  const cols = columns(s, ui);
  const size = num("type.body");
  let out = s.columns.map((c, k) => cell(c, ...cols[k], 0, c.label, size, num("type.medium"), token("color.mutedForeground"))).join("") + rect(0, ROW - 1, ui.w, 1, token("color.border"));
  s.rows.forEach((row, i) => {
    const y = (i + 1) * ROW;
    const fill = i === s.selected ? token("color.accent") : s.selectable && lit(s, ui) === i ? token("color.muted") : "";
    out += (fill ? rect(0, y, ui.w, ROW, fill) : "") + s.columns.map((c, k) => cell(c, ...cols[k], y, String(row[c.key] ?? ""), size, num("type.regular"), token("color.foreground"))).join("");
    out += rect(0, y + ROW - 1, ui.w, 1, token("color.border"));
  });
  return out;
}
export const ringBox = (s, ui) => ringAround([0, (Math.max(0, s.selected) + 1) * ROW, ui.w, ROW]);

const choose = (s, i) => ({ selected: i, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, row: i } } : {}) });
const MOVES = { ArrowDown: 1, ArrowUp: -1 };

export const interaction = {
  click(s, ui) {
    const i = rowAt(s, ui);
    return s.selectable && i >= 0 && i < s.rows.length ? choose(s, i) : undefined;
  },
  key(s, k) {
    if (s.selectable && k.key in MOVES) return choose(s, Math.max(0, Math.min(s.rows.length - 1, s.selected + MOVES[k.key])));
  },
};
