const opens = () => ({ open: true });

export const interaction = {
  click: (s) => (s.disabled ? undefined : opens(s)),
  key(s, k) {
    if (!s.disabled && !s.open && (k.key === "Enter" || k.key === " " || k.key === "ArrowDown")) return opens(s);
  },
};
