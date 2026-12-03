/** ooi's shared code: the pointer states every control reads, the colour of a state, the size scale, the focus ring. A control's
 * module imports what it needs; nothing here draws by itself. Every colour comes from a token (the theme), none is written here. */

export const num = (name) => Number(token(name));

// --- the colour of a state -----------------------------------------------------------------------------------------------
const alphaOf = (c) => (c.length > 7 ? parseInt(c.slice(7, 9), 16) / 255 : 1);

/** `c` with its opacity scaled by `k` (a #rrggbb or #rrggbbaa): the disabled look is the same colour at half strength, and a
 * transparent colour stays transparent. */
export const fade = (c, k) => c.slice(0, 7) + Math.round(alphaOf(c) * k * 255).toString(16).padStart(2, "0");

/** `c` (with its alpha) laid over the opaque colour `under`. */
export function flat(c, under) {
  const a = alphaOf(c);
  const channel = (i) => Math.round(parseInt(c.slice(1 + 2 * i, 3 + 2 * i), 16) * a + parseInt(under.slice(1 + 2 * i, 3 + 2 * i), 16) * (1 - a));
  return "#" + [0, 1, 2].map((i) => channel(i).toString(16).padStart(2, "0")).join("");
}

/** The colour as the state shows it: disabled controls are drawn at `state.disabled` strength. */
export const dim = (s, c) => (s.disabled ? fade(c, num("state.disabled")) : c);

/** The colour of a text layer. The host draws a text in its colour without the alpha (an svg and a shape keep it), so a disabled
 * text is laid flat on what it sits on: its face (itself faded) over the page. `ink` and `face` are already dimmed by `dim`. */
export const textOn = (s, ink, face) => (s.disabled ? flat(ink, flat(face, token("color.background"))) : ink);

// --- what the pointer and the keyboard are doing ---------------------------------------------------------------------------
/** "disabled", "pressed", "hover" or "rest". `force` pins a state for a gallery or a preview (hover, pressed, focus). A loading
 * control looks at rest and takes no input. */
export function phase(s, ui) {
  if (s.disabled) return "disabled";
  if (s.loading) return "rest";
  if (ui.down || s.force === "pressed") return "pressed";
  if (ui.hover || s.force === "hover") return "hover";
  return "rest";
}

/** The keyboard's focus ring shows for Tab (focus-visible), never for a pointer press, and is pinned by force: "focus". */
export const ringShown = (s, ui) => !s.disabled && (ui.focusVisible || s.force === "focus");

// --- the scale -----------------------------------------------------------------------------------------------------------------
const STEPS = { xs: "xs", sm: "sm", default: "md", lg: "lg" };
const stepOf = (size) => STEPS[String(size).replace(/^icon-?/, "") || "default"] ?? "md";

/** Whether a size is an icon-only one (icon, icon-xs, icon-sm, icon-lg). */
export const iconOnly = (s) => String(s.size).startsWith("icon");

/** A control's measures from its `size`: its height (the density scale), text size, icon size, side padding and the gap between
 * an icon and its label. */
export function metrics(s) {
  const step = stepOf(s.size);
  const text = { xs: "type.caption", sm: "type.small", md: "type.body", lg: "type.body" }[step];
  return {
    h: num(`size.control.${step}`),
    text: num(text),
    icon: step === "xs" ? num("size.icon.xs") : num("size.icon.md"),
    padX: { xs: 8, sm: 12, md: 16, lg: 24 }[step],
    gap: { xs: 4, sm: 6, md: 8, lg: 8 }[step],
  };
}

/** The face's box in the control's frame: its scale's height, centred on the frame's, full width. */
export function faceBox(s, ui) {
  const m = metrics(s);
  const h = Math.min(m.h, ui.h);
  return [0, (ui.h - h) / 2, ui.w, h];
}

// --- the focus ring ----------------------------------------------------------------------------------------------------------
/** A ring box round `box` ([x, y, w, h]): the ring's own width plus the gap, outside it. */
export const ringAround = ([x, y, w, h]) => {
  const out = num("stroke.gap") + num("stroke.ring");
  return [x - out, y - out, w + 2 * out, h + 2 * out];
};
export const ringBox = (s, ui) => ringAround(faceBox(s, ui));

/** The colour token named by `steps` ([rest, hover, pressed]) for the state, dimmed when disabled. */
export const pick = (s, ui, steps) => dim(s, token(`color.${steps[{ rest: 0, hover: 1, pressed: 2, disabled: 0 }[phase(s, ui)]]}`));

/** Enter and Space on a focused control are its click: the host raises `click` for them. */
export const pressKeys = {
  key(s, k, ui) {
    if (!k.ctrl && !k.meta && !k.alt && (k.key === "Enter" || (k.key === " " && ui.focusVisible))) return this.click?.(s, ui);
  },
};
