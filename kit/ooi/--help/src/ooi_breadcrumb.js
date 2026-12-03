/** ooi_breadcrumb's code: links in the muted colour, a chevron between, the last item the current page in the foreground. A link
 * under the pointer is underlined and in the foreground; Left and Right move between links, Enter follows one. */
import { num, ringAround } from "./ooi_core.js";
import { icon } from "./ooi_icons.js";
import { boxAt, label, rect } from "./ooi_draw.js";

const GAP = 8;
const SEP = 16;
const WEIGHT = 400;

const width = (it) => Math.ceil(measure(it.label, num("type.body"), token("font.sans"), WEIGHT));

/** The box of every item, left to right. */
export function boxes(s, ui) {
  let x = 0;
  return s.items.map((it) => {
    const box = [x, 0, width(it), ui.h];
    x += width(it) + GAP + SEP + GAP;
    return box;
  });
}
const linked = (s, i) => i < s.items.length - 1 && !s.items[i].disabled;
const lit = (s, ui) => {
  if (!ui.hover) return s.force === "hover" ? 0 : -1;
  const i = boxAt(boxes(s, ui), ui.px, ui.py);
  return i >= 0 && linked(s, i) ? i : -1;
};

export function draw(s, ui) {
  const all = boxes(s, ui);
  const at = lit(s, ui);
  return s.items
    .map((it, i) => {
      const [x, , w] = all[i];
      const last = i === s.items.length - 1;
      const ink = last || at === i ? token("color.foreground") : token("color.mutedForeground");
      const text = label(it.label, x, ui.h / 2, num("type.body"), last ? num("type.medium") : WEIGHT, ink);
      const under = at === i ? rect(x, ui.h / 2 + 9, w, 1, ink) : "";
      const sep = last ? "" : icon("chevronRight", token("color.mutedForeground"), x + w + GAP, (ui.h - SEP) / 2, SEP);
      return text + under + sep;
    })
    .join("");
}
export const ringBox = (s, ui) => ringAround(boxes(s, ui)[Math.max(0, s.current)] ?? [0, 0, 0, 0]);

const follow = (s, i) => (s.items[i].cmd ? { current: i, $cmd: s.items[i].cmd, $args: s.items[i].args } : { current: i });
const DIRS = { ArrowRight: 1, ArrowLeft: -1 };

export const interaction = {
  click(s, ui) {
    const i = ui.px == null ? -1 : boxAt(boxes(s, ui), ui.px, ui.py);
    return i >= 0 && linked(s, i) ? follow(s, i) : undefined;
  },
  key(s, k) {
    if (k.key === "Enter" || k.key === " ") return linked(s, s.current) ? follow(s, s.current) : undefined;
    const to = s.current + (DIRS[k.key] ?? 0);
    if (k.key in DIRS && to >= 0 && linked(s, to)) return { current: to };
  },
};
