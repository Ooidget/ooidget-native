#include "Focus.h"
#include <algorithm>
#include <stdexcept>

namespace ooidget_app {
using json = nlohmann::json;

namespace {
// (a target's members are the ones named, each of its type)
void checkMembers(const json& t)
{
    for (const auto& [key, value] : t.items())
        if (key != "path" && key != "id" && key != "slot" && key != "visible") throw std::invalid_argument("a focus target's members are path, id, slot and visible, not \"" + key + "\"");
    for (const char* key : { "path", "id", "slot" })
        if (t.contains(key) && !t[key].is_string()) throw std::invalid_argument(std::string("a focus target's ") + key + " is a string");
    if (t.contains("visible") && !t["visible"].is_boolean()) throw std::invalid_argument("a focus target's visible is true or false");
}

FocusTarget objectTarget(const json& t)
{
    checkMembers(t);
    if (t.contains("path") && t.contains("id")) throw std::invalid_argument("a focus target names a path or an id, not both");
    FocusTarget out;
    out.visible = t.value("visible", false);
    out.slot = t.value("slot", std::string());
    for (const auto& [member, kind] : { std::pair{ "path", FocusTarget::Kind::path }, std::pair{ "id", FocusTarget::Kind::id } })
        if (t.contains(member)) {
            out.kind = kind;
            out.value = t[member].get<std::string>();
        }
    if (out.kind == FocusTarget::Kind::none && out.slot.empty()) throw std::invalid_argument("a focus target needs a path, an id or a slot");
    return out;
}
}

FocusTarget focusTargetOf(const json& target)
{
    FocusTarget out;
    if (target.is_null()) {
        out.kind = FocusTarget::Kind::clear;
        return out;
    }
    if (target.is_string()) {
        out.kind = FocusTarget::Kind::path;
        out.value = target.get<std::string>();
        return out;
    }
    if (!target.is_object()) throw std::invalid_argument("a focus target is null, a path or an object: " + target.dump());
    return objectTarget(target);
}

bool focusNode(ooidget_ui::OoidgetHost& host, const FocusTarget& target)
{
    switch (target.kind) {
    case FocusTarget::Kind::clear: host.focusOut(); return true;
    case FocusTarget::Kind::none: return true;   // (the slot alone: its keys, the document's focus as it is)
    case FocusTarget::Kind::path: return host.focusPath(target.value, target.visible);
    case FocusTarget::Kind::id: {
        const auto path = host.pathOfIdentity(target.value);
        return path && host.focusPath(*path, target.visible);
    }
    }
    return false;
}

namespace {
// a UTF-8 lead byte's code units in UTF-16: a four-byte character is a surrogate pair
int unitsOfLead(unsigned char lead) { return lead >= 0xF0 ? 2 : 1; }
bool continuation(unsigned char b) { return (b & 0xC0) == 0x80; }
}

int utf16Units(const std::string& text, int bytes)
{
    int units = 0;
    const int end = std::clamp(bytes, 0, (int)text.size());
    for (int i = 0; i < end; ++i)
        if (!continuation((unsigned char)text[(size_t)i])) units += unitsOfLead((unsigned char)text[(size_t)i]);
    return units;
}

int utf8Bytes(const std::string& text, int units)
{
    int i = 0;
    for (int seen = 0; i < (int)text.size() && seen < units;) {
        const int step = unitsOfLead((unsigned char)text[(size_t)i]);
        if (seen + step > units) break;   // (inside a surrogate pair: its start)
        seen += step;
        for (++i; i < (int)text.size() && continuation((unsigned char)text[(size_t)i]); ++i) {}
    }
    return i;
}

json editKeyEvent(const ooidget::EditKeyOffer& offer, const std::string& id)
{
    json out = { { "path", offer.path },
                 { "key", offer.key },
                 { "shift", offer.shift },
                 { "ctrl", offer.ctrl },
                 { "alt", offer.alt },
                 { "text", offer.text },
                 { "caret", utf16Units(offer.text, offer.caret) },
                 { "anchor", utf16Units(offer.text, offer.anchor) } };
    if (!id.empty()) out["id"] = id;
    return out;
}

namespace {
std::optional<int> unitsMember(const json& answer, const char* key, const std::string& text)
{
    const auto it = answer.find(key);
    if (it == answer.end() || it->is_null()) return std::nullopt;
    if (!it->is_number_integer() || it->get<long long>() < 0) throw std::invalid_argument(std::string("an edit key reply's ") + key + " is a whole number of UTF-16 units, 0 or more");
    return utf8Bytes(text, (int)std::min<long long>(it->get<long long>(), (long long)text.size() * 2));
}
}

std::optional<ooidget::EditKeyReply> editKeyReply(const json& answer, const std::string& text)
{
    if (answer.is_null() || answer.is_string()) return std::nullopt;   // (null or "default")
    if (!answer.is_object()) throw std::invalid_argument("an edit key's reply is null, \"default\" or an object: " + answer.dump());
    ooidget::EditKeyReply reply;
    if (const auto it = answer.find("text"); it != answer.end() && !it->is_null()) {
        if (!it->is_string()) throw std::invalid_argument("an edit key reply's text is a string");
        reply.text = it->get<std::string>();
    }
    const std::string& now = reply.text ? *reply.text : text;   // (the offsets count in the text they come with)
    reply.caret = unitsMember(answer, "caret", now);
    reply.anchor = unitsMember(answer, "anchor", now);
    return reply;
}

json editStateJson(const std::optional<ooidget::EditState>& state, const std::string& id)
{
    if (!state) return nullptr;
    const int caret = utf16Units(state->text, state->caret), anchor = utf16Units(state->text, state->anchor);
    json out = { { "path", state->path }, { "text", state->text }, { "caret", caret }, { "anchor", anchor }, { "start", std::min(caret, anchor) }, { "end", std::max(caret, anchor) } };
    if (!id.empty()) out["id"] = id;
    return out;
}

}
