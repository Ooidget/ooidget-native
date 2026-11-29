const MENU = [{ id: "open", label: "Open" }, { id: "rename", label: "Rename…" }, { separator: true }, { id: "trash", label: "Remove" }];
/** A disabled item's. */
const DISABLED_MENU = [{ id: "restore", label: "Restore" }, { separator: true }, { id: "delete", label: "Delete…" }];

export const interaction = {
  click(s) {
    if (s.selected !== s.id) return { selected: s.id };
  },
  context(s) {
    return { selected: s.id, $menu: s.disabled ? DISABLED_MENU : MENU };
  },
  menu(s, id) {
    if (id === "rename") return { $edit: true };
    return { $cmd: id, $args: { id: s.id } };
  },
};
