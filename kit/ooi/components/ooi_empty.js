/** ooi_empty's code: the block (tile, title, description) centred in the frame, less the room kept for an action. */
import { icon } from "./ooi_icons.js";

const TILE = 40;
const ICON = 20;
const TITLE = 24;
const BODY = 40;
const GAP = 12;
const RESERVE = 56;
const SIDE = 24;
const DASH = "4 4";

const blockHeight = TILE + GAP + TITLE + 4 + BODY;
const top = (s, ui) => Math.max(0, (ui.h - (s.reserve ? RESERVE : 0) - blockHeight) / 2);

export const tileBox = (s, ui) => [(ui.w - TILE) / 2, top(s, ui), TILE, TILE];
export const titleBox = (s, ui) => [SIDE, top(s, ui) + TILE + GAP, ui.w - 2 * SIDE, TITLE];
export const descriptionBox = (s, ui) => [SIDE, top(s, ui) + TILE + GAP + TITLE + 4, ui.w - 2 * SIDE, BODY];
export const glyph = (s, ui) => icon(s.icon, token("color.foreground"), (ui.w - ICON) / 2, top(s, ui) + (TILE - ICON) / 2, ICON);
export const border = (s, ui) =>
  `<rect x="0.5" y="0.5" width="${ui.w - 1}" height="${ui.h - 1}" rx="${token("radius.lg")}" fill="none" stroke="${token("color.border")}" stroke-width="1" stroke-dasharray="${DASH}"/>`;
