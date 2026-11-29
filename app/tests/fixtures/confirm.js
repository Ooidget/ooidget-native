export const interaction = {
  shown() {
    return { $focus: true };
  },
  // (modal: every other key stops here, but Tab)
  key(s, k) {
    if (k.key === "Escape") return { $cmd: "cancel" };
    if (k.key === "Enter") return { $cmd: "confirm" };
    if (k.key !== "Tab") return {};
  },
};
