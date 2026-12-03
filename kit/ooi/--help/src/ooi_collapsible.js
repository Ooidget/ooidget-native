/** ooi_collapsible's code: one disclosure, drawn and moved as an accordion of one item. */
import { draw as drawItems, boxes, interaction as base, ringBox as ringItems } from "./ooi_accordion.js";

const items = (s) => [{ value: "item", title: s.title, content: s.content, open: s.open, disabled: s.disabled }];
const asAccordion = (s) => ({ ...s, items: items(s), current: 0 });

export const draw = (s, ui) => drawItems(asAccordion(s), ui);
export const ringBox = (s, ui) => ringItems(asAccordion(s), ui);
export const height = (s, ui) => boxes(asAccordion(s), ui)[0][3];

const toOwn = (patch) => {
  if (!patch) return patch;
  const { items, current, ...rest } = patch;
  return items ? { ...rest, open: items[0].open } : rest;
};
export const interaction = {
  click: (s, ui) => toOwn(base.click(asAccordion(s), ui)),
  key: (s, k) => toOwn(base.key(asAccordion(s), k)),
};
