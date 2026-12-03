// The keyboard focus an app moves and reads (oo_window_focus, oo_window_focused), and the keys of a multi-line input it
// takes over (oo_window_on_edit_key): their JSON, and the offsets in UTF-16 code units the app counts in.
#pragma once
#include "OoidgetHost.h"
#include <nlohmann/json.hpp>
#include <string>

namespace ooidget_app {

// Where oo_window_focus puts the focus: null clears it; a string is a path under the root (as a handler's "$focus" names
// one); an object is { "path" | "id", "slot", "visible" } - "id": the first shown instance whose entry's "key", else "id",
// is that; "slot": a document filling that slot of the root, which has the keys from then on (with neither path nor id: the
// slot alone); "visible": the focus ring shown, as after a key.
struct FocusTarget {
    enum class Kind { clear, none, path, id };
    Kind kind = Kind::none;
    std::string value, slot;
    bool visible = false;
};
// throws std::invalid_argument, saying why, for a target that is none of those
FocusTarget focusTargetOf(const nlohmann::json& target);
// the target's node in `host` focused (its edit under way elsewhere committed); false: no shown node there
bool focusNode(ooidget_ui::OoidgetHost& host, const FocusTarget& target);

// the code units a UTF-8 text's first `bytes` bytes make in UTF-16, and the byte offset of `units` of them (a unit inside
// a surrogate pair rounds down to the character's start)
int utf16Units(const std::string& text, int bytes);
int utf8Bytes(const std::string& text, int units);

// the edit a key is offered in, as JSON for the app: { path, id?, key, shift, ctrl, alt, text, caret, anchor }, offsets in UTF-16
nlohmann::json editKeyEvent(const ooidget::EditKeyOffer& offer, const std::string& id);
// the app's answer to it: none - "default" (null, or a string) -, else { text?, caret?, anchor? } (UTF-16)
std::optional<ooidget::EditKeyReply> editKeyReply(const nlohmann::json& answer, const std::string& text);
// the edit under way as JSON for the app, null when none: { path, id?, text, caret, anchor, start, end } in UTF-16
nlohmann::json editStateJson(const std::optional<ooidget::EditState>& state, const std::string& id);

}
