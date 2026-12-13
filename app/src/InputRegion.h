// Where a layer surface's root takes the pointer (oo_app_use_layer): all over, or - a root with "pointerIn": "children" -
// only in its own shown children, so a full-screen overlay leaves the rest of the screen to the windows under it.
#pragma once
#include "Rect.h"
#include <charconv>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace ooidget_app {

using ooidget::Rect;

inline bool takesPointerInChildren(const nlohmann::json& widget)
{
    const auto found = widget.find("pointerIn");
    return found != widget.end() && *found == "children";
}

// The boxes of the root's children that take the pointer, in the window's units. boxes: Core::boxes() - the shown nodes' by
// path ("" the root, "2" its third child entry, "2.5" that entry's sixth item, "2/0" one of their own parts), in the root's
// units -, the root centred in area at zoom, as the core lays it out.
inline std::vector<Rect> childrenTakingPointer(const nlohmann::json& widget, const nlohmann::json& boxes, Rect area, float zoom)
{
    std::vector<Rect> out;
    const auto root = boxes.find("");
    const auto children = widget.find("children");
    if (root == boxes.end() || children == widget.end()) return out;
    const float z = zoom > 0 ? zoom : 1;
    const float x = area.x + (area.w - (*root)[2].get<float>() * z) / 2, y = area.y + (area.h - (*root)[3].get<float>() * z) / 2;
    for (const auto& [path, box] : boxes.items()) {
        size_t entry = 0;
        const char* const end = path.data() + path.size();
        const auto [after, error] = std::from_chars(path.data(), end, entry);
        if (error != std::errc() || path.find('/') != std::string::npos || entry >= children->size()) continue;
        if ((*children)[entry].value("pointerEvents", std::string("auto")) == "none") continue;
        const Rect r{ x + box[0].get<float>() * z, y + box[1].get<float>() * z, box[2].get<float>() * z, box[3].get<float>() * z };
        if (r.w > 0 && r.h > 0) out.push_back(r);
    }
    return out;
}

}
