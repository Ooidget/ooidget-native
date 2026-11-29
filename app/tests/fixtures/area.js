/** area's code: its column and the wheel. */
const SIDE = 56;
const COLUMN = 720;
const RING_ROOM = 12;

export const columnX = (s, ui) => Math.max(SIDE, (ui.w - COLUMN) / 2);
export const ringX = (s, ui) => columnX(s, ui) - RING_ROOM;

export const interaction = {
  wheel(s, notches, ui) {
    const room = Math.max(0, (s.textHeight || 0) - (ui.h - 8));
    const to = Math.min(room, Math.max(0, (s.scroll || 0) - notches * 80));
    if (to !== s.scroll) return { scroll: to };
  },
};
