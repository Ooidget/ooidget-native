/** The dialog, alert dialog and sheet's code: the dimmed window, the card or panel where the props put it, its title and wrapped
 * description, and Escape and the scrim. Each is an overlay child of its app; it closes by writing open false (which the app binds)
 * and sends cancelCmd. The card's size is the author's (width, height; a sheet's size), because a frame cannot ask the text. */
import { num } from "./ooi_core.js";
import { label, wrap } from "./ooi_draw.js";

const PAD = 24;
const LINE = 20;

/** The box of the card (dialog) or panel (sheet) in the window. */
export function panel(s, ui) {
  if (s.side === undefined) return [(ui.w - s.width) / 2, (ui.h - s.height) / 2, s.width, s.height];
  const wide = s.side === "left" || s.side === "right";
  const w = wide ? s.size : ui.w;
  const h = wide ? ui.h : s.size;
  return [s.side === "right" ? ui.w - w : 0, s.side === "bottom" ? ui.h - h : 0, w, h];
}

export function text(s, ui) {
  const [x, y, w] = panel(s, ui);
  const size = num("type.body");
  const lines = wrap(s.description, w - 2 * PAD - 32, size);
  const head = label(s.title, x + PAD, y + PAD + 10, num("type.title"), num("type.semibold"), token("color.popoverForeground"));
  return head + lines.map((l, i) => label(l, x + PAD, y + PAD + 36 + i * LINE, size, num("type.regular"), token("color.mutedForeground"))).join("");
}

const inside = ([x, y, w, h], ui) => ui.px >= x && ui.px < x + w && ui.py >= y && ui.py < y + h;
const cancel = (s) => ({ open: false, $dismiss: true, ...(s.cancelCmd ? { $cmd: s.cancelCmd, $args: s.args ?? undefined } : {}) });

export const interaction = {
  shown: () => ({ $focus: true }),
  key: (s, k) => (k.key === "Escape" ? cancel(s) : undefined),
  click(s, ui) {
    if (s.scrimCloses && ui.px != null && !inside(panel(s, ui), ui)) return cancel(s);
  },
};
