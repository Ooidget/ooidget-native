const held = (event, ui) => ({ held: [event, ui.shift && "shift", ui.ctrl && "ctrl", ui.alt && "alt"].filter(Boolean).join(" ") });

export const interaction = {
  press(s, ui) {
    return held("press", ui);
  },
  drag(s0, dx, dy, ui) {
    return held("drag", ui);
  },
  release(s, ui) {
    return { ...held("release", ui), $cmd: "released" };
  },
  wheel(s, notches, ui) {
    return held("wheel", ui);
  },
  context(s, ui) {
    return held("context", ui);
  },
};
