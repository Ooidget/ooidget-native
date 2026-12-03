/** ooi_pagination's code: previous, the page numbers (first, last and the ones round the current, with gaps), next: 36 square cells
 * 4 apart. The current page is outlined; a cell under the pointer rises to the accent surface, pressed to its pressed colour. */
import { fade, num, ringAround } from "./ooi_core.js";
import { icon } from "./ooi_icons.js";
import { boxAt, label, rect } from "./ooi_draw.js";

const CELL = 36;
const GAP = 4;
const NEAR = 1;

/** The cells: { kind: "prev" | "page" | "gap" | "next", page }. */
export function cells(s) {
  const wanted = [...new Set([1, s.pages, ...Array.from({ length: 2 * NEAR + 1 }, (_, k) => s.page - NEAR + k)])].filter((p) => p >= 1 && p <= s.pages).sort((a, b) => a - b);
  const mids = wanted.flatMap((p, k) => (k && p - wanted[k - 1] > 1 ? [{ kind: "gap" }, { kind: "page", page: p }] : [{ kind: "page", page: p }]));
  return [{ kind: "prev", page: s.page - 1 }, ...mids, { kind: "next", page: s.page + 1 }];
}
const live = (s, c) => (c.kind === "prev" ? s.page > 1 : c.kind === "next" ? s.page < s.pages : c.kind === "page");
const boxes = (s) => cells(s).map((_, i) => [i * (CELL + GAP), 0, CELL, CELL]);
const hot = (s, ui) => {
  const all = cells(s);
  const i = ui.hover && ui.px != null ? boxAt(boxes(s), ui.px, ui.py) : s.force === "hover" || s.force === "pressed" ? all.findIndex((c) => c.kind === "page" && c.page === s.page + 1) : -1;
  return i >= 0 && live(s, all[i]) ? i : -1;
};

export function draw(s, ui) {
  const at = hot(s, ui);
  const down = ui.down || s.force === "pressed";
  return cells(s)
    .map((c, i) => {
      const [x, y] = boxes(s)[i];
      const current = c.kind === "page" && c.page === s.page;
      const off = s.disabled || !live(s, c) ? num("state.disabled") : 1;
      const fill = at === i ? token(down ? "color.accentPressed" : "color.accent") : current ? token("color.background") : token("color.transparent");
      const face = rect(x + 0.5, y + 0.5, CELL - 1, CELL - 1, fill, num("radius.md"), current ? token("color.input") : "");
      const ink = fade(token(at === i ? "color.accentForeground" : "color.foreground"), off);
      if (c.kind === "gap") return label("...", x + CELL / 2, y + CELL / 2 - 3, num("type.body"), num("type.regular"), token("color.mutedForeground"), "middle");
      if (c.kind === "page") return face + label(String(c.page), x + CELL / 2, y + CELL / 2, num("type.body"), num("type.medium"), ink, "middle");
      return face + icon(c.kind === "prev" ? "chevronLeft" : "chevronRight", ink, x + (CELL - 16) / 2, y + (CELL - 16) / 2, 16);
    })
    .join("");
}
export const ringBox = (s) => ringAround(boxes(s)[Math.max(0, cells(s).findIndex((c) => c.kind === "page" && c.page === s.page))] ?? [0, 0, CELL, CELL]);

const go = (s, page) => ({ page, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, page } } : {}) });
const MOVES = { ArrowLeft: -1, ArrowRight: 1 };

export const interaction = {
  click(s, ui) {
    const all = cells(s);
    const i = ui.px == null || s.disabled ? -1 : boxAt(boxes(s), ui.px, ui.py);
    return i >= 0 && live(s, all[i]) && all[i].page !== s.page ? go(s, all[i].page) : undefined;
  },
  key(s, k) {
    const to = s.page + (MOVES[k.key] ?? 0);
    if (!s.disabled && k.key in MOVES && to >= 1 && to <= s.pages) return go(s, to);
  },
};
