import { step } from "./ooi_list.js";

const opens = (s) => ({ open: true, current: step(s, -1, 1) });

export const interaction = {
  click: (s) => (s.disabled ? undefined : opens(s)),
  key(s, k) {
    if (!s.disabled && !s.open && (k.key === "Enter" || k.key === " " || k.key === "ArrowDown")) return opens(s);
  },
};
