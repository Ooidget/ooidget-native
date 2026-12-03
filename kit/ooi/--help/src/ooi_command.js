/** ooi_command's code: the filtered list under the search field, and its keys. The field keeps the typing; Up, Down, Enter and
 * Escape reach here (passKeys). */
import { num } from "./ooi_core.js";
import { icon } from "./ooi_icons.js";
import { label } from "./ooi_draw.js";
import { hit, key as listKey, pick, rowsSvg, settle } from "./ooi_list.js";

const FIELD = 44;
const PAD = 16;
const ICON = 16;
const EMPTY = 56;

const matches = (s, it) => !it.separator && !it.header && it.label.toLowerCase().includes(s.query.toLowerCase());
/** Everything while the field is empty; else the items that match, with no headers. */
const visible = (s) => (s.query ? s.items.filter((it) => matches(s, it)) : s.items);
const view = (s) => {
  const v = { ...s, items: visible(s), top: FIELD + 1, kind: "command" };
  return { ...v, current: settle(v, s.current) };
};

export const rows = (s, ui) => (visible(s).length ? rowsSvg(view(s), ui) : label(s.empty, ui.w / 2, FIELD + 1 + EMPTY / 2, num("type.body"), num("type.regular"), token("color.mutedForeground"), "middle"));
export const surface = (s, ui) => [0, 0, ui.w, ui.h];
export const search = (s, ui) => icon("search", token("color.mutedForeground"), PAD, (FIELD - ICON) / 2, ICON);
export const fieldBox = (s, ui) => [PAD + ICON + 8, 0, Math.max(0, ui.w - 2 * PAD - ICON - 8), FIELD];
export const rule = (s, ui) => [0, FIELD, ui.w, 1];

/** The list's patches without the filtered items: the owner's list stays whole. */
const clean = (patch) => {
  if (!patch) return patch;
  const { items, value, ...rest } = patch;
  return rest;
};

export const interaction = {
  shown: () => ({ $focus: true, $edit: true }),
  key: (s, k) => clean(listKey(view(s), k)),
  click(s, ui) {
    const v = view(s);
    const i = hit(v, ui);
    return i >= 0 ? clean(pick(v, i)) : undefined;
  },
};
