/** Text and shapes for the components that draw a list of things in one svg layer (a menu's rows, a table's cells, tabs): the
 * widget model has no layer that repeats by count, and an svg text is drawn and measured as any text. Every colour is passed in. */
import { num } from "./ooi_core.js";

export const esc = (t) => String(t).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");

const BASELINE = 0.35; // (a text's middle sits on the line; its baseline is this much of its size below)

/** A text whose vertical middle is `cy`; `anchor` is start, middle or end. */
export const label = (str, x, cy, size, weight, fill, anchor = "start") =>
  `<text x="${x}" y="${cy + size * BASELINE}" font-family="${esc(token("font.sans"))}" font-size="${size}" font-weight="${weight}" fill="${fill}" text-anchor="${anchor}">${esc(str)}</text>`;

export const rect = (x, y, w, h, fill, r = 0, stroke = "") =>
  `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}" fill="${fill}"${stroke ? ` stroke="${stroke}" stroke-width="1"` : ""}/>`;

/** `text` broken greedily into lines no wider than `width`. */
export function wrap(text, width, size, weight = num("type.regular")) {
  const lines = [];
  let line = "";
  for (const word of String(text).split(/\s+/).filter(Boolean)) {
    const next = line ? `${line} ${word}` : word;
    if (line && measure(next, size, token("font.sans"), weight) > width) {
      lines.push(line);
      line = word;
    } else line = next;
  }
  return line ? [...lines, line] : lines;
}

/** The index of the box among `boxes` ([x, y, w, h] each) that holds (px, py), or -1. */
export const boxAt = (boxes, px, py) => boxes.findIndex(([x, y, w, h]) => px >= x && px < x + w && py >= y && py < y + h);
