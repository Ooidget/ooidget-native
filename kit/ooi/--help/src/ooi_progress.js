/** ooi_progress's code: a track 8 high in the middle of its frame; the fill is the value's share of max, or a 40% segment at phase. */
const HEIGHT = 8;
const SEGMENT = 0.4;

export const trackBox = (s, ui) => [0, (ui.h - HEIGHT) / 2, ui.w, HEIGHT];

export function fillBox(s, ui) {
  const y = (ui.h - HEIGHT) / 2;
  if (s.indeterminate) {
    const len = ui.w * SEGMENT;
    const x = -len + (ui.w + len) * (s.phase % 1);
    const left = Math.max(0, x);
    return [left, y, Math.max(0, Math.min(ui.w, x + len) - left), HEIGHT];
  }
  return [0, y, (ui.w * Math.max(0, Math.min(s.max, s.value))) / s.max, HEIGHT];
}
