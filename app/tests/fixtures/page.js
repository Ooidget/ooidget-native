/** page's code: where its blocks go - one under another, in a column that slides right as the side panel opens. */
const LEFT = 100;
const SLIDE = 220;
const TOP = 60;
const GAP = 16;
const WIDTH = 560;
const LINE = 28.5;

/** A block's height: a heading or a line of text one line, a longer one its lines. */
const heightOf = (b) => Math.ceil(LINE * (b.lines ?? 1)) + (b.kind === "code" ? 16 : 0);

export const blockL = (s, ui, m) => Math.round(LEFT + (m?.side ?? (s.sideOpen ? 1 : 0)) * SLIDE);
export const blockT = (s) => s.blocks.slice(0, s.index).reduce((y, b) => y + heightOf(b) + GAP, TOP);
export const blockW = () => WIDTH;
export const blockH = (s) => heightOf(s.blocks[s.index]);
