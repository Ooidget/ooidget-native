export const interaction = {
  key(s, k) {
    if (k.key === "Backspace" && s.selected) return { $cmd: "trash", $args: { id: s.selected } };
  },
};
