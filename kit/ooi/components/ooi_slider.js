/** ooi_slider's code: a track 6 high, the range in the primary, a 16 thumb with a primary border; the pointer sets the value, the
 * arrows, Page Up/Down, Home and End step it. */
import { dim, fade, num, phase, ringAround } from "./ooi_core.js";

const TRACK = 6;
const THUMB = 16;
const HALO = 24;
const BIG_STEPS = 10;

const span = (s) => s.max - s.min || 1;
const share = (s) => (Math.max(s.min, Math.min(s.max, s.value)) - s.min) / span(s);
const travel = (ui) => Math.max(0, ui.w - THUMB);
const thumbX = (s, ui) => THUMB / 2 + travel(ui) * share(s);

export const trackBox = (s, ui) => [THUMB / 2, (ui.h - TRACK) / 2, Math.max(0, ui.w - THUMB), TRACK];
export const rangeBox = (s, ui) => [THUMB / 2, (ui.h - TRACK) / 2, travel(ui) * share(s), TRACK];
/** The colour of the range and the thumb's border by `rangeColor` (a role, never a literal: the kit holds every ink to its contrast). */
const rangeRole = (s) => ({ foreground: token("color.foreground"), mutedForeground: token("color.mutedForeground") })[s.rangeColor] ?? token("color.primary");
export const rangeInk = (s) => dim(s, rangeRole(s));
export const trackInk = (s) => dim(s, token("color.muted"));

/** The thumb, with a halo under the pointer (and larger pressed) and the focus ring when the keyboard is on it. */
export function thumb(s, ui) {
  const cx = thumbX(s, ui);
  const cy = ui.h / 2;
  const ph = phase(s, ui);
  const halo = ph === "hover" || ph === "pressed" ? `<circle cx="${cx}" cy="${cy}" r="${HALO / 2 + (ph === "pressed" ? 2 : 0)}" fill="${fade(token("color.ring"), 0.25)}"/>` : "";
  const ring = !s.disabled && (ui.focusVisible || s.force === "focus") ? `<circle cx="${cx}" cy="${cy}" r="${THUMB / 2 + num("stroke.gap") + num("stroke.ring") / 2}" fill="none" stroke="${token("color.ring")}" stroke-width="${num("stroke.ring")}"/>` : "";
  return `${halo}<circle cx="${cx}" cy="${cy}" r="${THUMB / 2 - 1}" fill="${dim(s, token("color.background"))}" stroke="${dim(s, rangeRole(s))}" stroke-width="2"/>${ring}`;
}

const snap = (s, v) => Math.max(s.min, Math.min(s.max, Math.round((v - s.min) / s.step) * s.step + s.min));
const at = (s, ui) => snap(s, s.min + (span(s) * (ui.px - THUMB / 2)) / (travel(ui) || 1));
const send = (s, value) => ({ value, ...(s.cmd ? { $cmd: s.cmd, $args: { ...s.args, value } } : {}) });
const STEP_KEYS = { ArrowRight: 1, ArrowUp: 1, ArrowLeft: -1, ArrowDown: -1, PageUp: BIG_STEPS, PageDown: -BIG_STEPS };

export const interaction = {
  press(s, ui) {
    if (!s.disabled) return send(s, at(s, ui));
  },
  drag(s0, dx, dy, ui) {
    if (!s0.disabled) return send(s0, at(s0, ui));
  },
  key(s, k) {
    if (s.disabled) return;
    if (k.key === "Home") return send(s, s.min);
    if (k.key === "End") return send(s, s.max);
    if (k.key in STEP_KEYS) return send(s, snap(s, s.value + STEP_KEYS[k.key] * s.step));
  },
};
