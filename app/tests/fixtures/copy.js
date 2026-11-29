export const interaction = {
  click(s) {
    return { $cmd: "copyCode", $args: { index: s.index } };
  },
};
