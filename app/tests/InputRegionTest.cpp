// Where a layer's root takes the pointer (InputRegion.h): all over unless it says "pointerIn": "children", then in its
// shown children's boxes - a repeated entry's every item, not the parts inside a child, not an entry out of the pointer's
// reach -, placed as the core places the root: at its zoom, centred in the window.
#include "InputRegion.h"
#include <cstdio>

using nlohmann::json;
using ooidget::Rect;

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}
bool is(const Rect& r, float x, float y, float w, float h) { return r.x == x && r.y == y && r.w == w && r.h == h; }
}

int main()
{
    using namespace ooidget_app;
    check(!takesPointerInChildren(json::object()), "a root that says nothing takes it everywhere");
    check(!takesPointerInChildren({ { "pointerIn", "all" } }), "another value too");
    const json root = { { "pointerIn", "children" },
                        { "children", { { { "use", "tag" }, { "each", "tags" }, { "pointerEvents", "none" } }, { { "use", "panel" } }, { { "use", "row" }, { "each", "rows" } } } } };
    check(takesPointerInChildren(root), "a root that asks for its children");

    const json boxes = { { "", { 0, 0, 800, 600 } },   { "0.0", { 5, 5, 50, 50 } },   { "1", { 500, 10, 200, 300 } }, { "1/0", { 510, 20, 20, 20 } },
                         { "2.0", { 0, 0, 100, 30 } }, { "2.1", { 0, 30, 100, 30 } }, { "2.2", { 0, 60, 0, 30 } } };
    const auto same = childrenTakingPointer(root, boxes, { 0, 0, 800, 600 }, 1);
    check(same.size() == 3, "the panel and the two rows with a size: no tag, no part of the panel's own");
    check(same.size() == 3 && is(same[0], 500, 10, 200, 300) && is(same[1], 0, 0, 100, 30) && is(same[2], 0, 30, 100, 30), "each where it is");
    const auto shrunk = childrenTakingPointer(root, boxes, { 0, 0, 400, 400 }, .5f);   // (a window smaller than the root: 400 x 300 of it, centred)
    check(shrunk.size() == 3 && is(shrunk[0], 250, 55, 100, 150), "at the root's zoom, centred as it is");

    check(childrenTakingPointer(root, json::object(), { 0, 0, 800, 600 }, 1).empty(), "nothing laid out yet: nowhere");
    check(childrenTakingPointer({ { "pointerIn", "children" } }, boxes, { 0, 0, 800, 600 }, 1).empty(), "a root with no children: nowhere");
    if (!failures) std::printf("input region: all passed\n");
    return failures ? 1 : 0;
}
