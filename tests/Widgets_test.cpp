// ooidget-ui's widgets without a window: the flat button's look, the < name > stepper's parts, and the cascading menu - its
// columns side by side in one panel (a category's items open beside it as the pointer reaches it), the info column for
// what is under the pointer, the current item's path open from the start, picking, the keys, scrolling and the screen's
// edges. Text is measured at 7 px a character here (no Direct2D).
#include <catch2/catch_test_macros.hpp>
#include "Widgets.h"
#include "Grid.h"
#include <algorithm>

using namespace ooidget_ui;

namespace {
MenuItem leaf(const wchar_t* name, int id, const wchar_t* info = L"")
{
    MenuItem m;
    m.label = name;
    m.id = id;
    m.info = info;
    return m;
}
MenuItem group(const wchar_t* name, std::vector<MenuItem> kids)
{
    MenuItem m;
    m.label = name;
    m.children = std::move(kids);
    return m;
}
// FabFilter's preset menu, in small: categories, one with a sub-category, and the items
MenuItem presets()
{
    MenuItem root;
    root.children = {
        group(L"Bass", { leaf(L"Bass Balancer", 1), leaf(L"DI Transformation", 2, L"Adds bite and mud removal."), leaf(L"Nail the Bass Down", 3) }),
        group(L"Drums", { group(L"Kick", { leaf(L"Kick Click", 10), leaf(L"Kick Weight", 11) }), leaf(L"Snare Crack", 12) }),
        leaf(L"Default Setting", 0),
    };
    root.children.insert(root.children.begin() + 2, MenuItem{});
    root.children[2].separator = true;
    return root;
}
Menu opened(int current = -1, Rect bounds = { 0, 0, 1200, 800 })
{
    Menu m;
    m.measure = [](std::wstring_view s, float) { return 7.f * (float)s.size(); };
    m.open(presets(), { 100, 40, 200, 28 }, bounds, current);
    return m;
}
// a row's middle: the rows above it at their heights (a separator its own short one)
float rowY(const Menu& m, int col, int row)
{
    const auto& c = m.columns()[(size_t)col];
    float y = c.r.y + m.style.pad - c.scroll;
    for (int i = 0; i < row; ++i) y += c.parent->children[(size_t)i].separator ? m.style.sepH : m.style.rowH;
    return y + (c.parent->children[(size_t)row].separator ? m.style.sepH : m.style.rowH) / 2;
}
float colX(const Menu& m, int col)
{
    const auto& c = m.columns()[(size_t)col];
    return c.r.x + c.r.w / 2;
}
}

TEST_CASE("ooidget-ui button: flat - a face only under the pointer, on shown by its ink", "[ooidget-ui]")
{
    CHECK_FALSE(buttonHasFace({}));
    CHECK_FALSE(buttonHasFace({ .active = true }));   // on: the accent ink, no face
    CHECK(buttonHasFace({ .hover = true }));
    CHECK_FALSE(buttonHasFace({ .hover = true, .enabled = false }));
    CHECK(buttonHasFace({ .primary = true }));   // a dialog's main action keeps its blue
    CHECK(buttonHasFace({ .dialog = true }));   // a dialog's others: a gray face always (lighter under the pointer)
    CHECK(buttonHasFace({ .enabled = false, .dialog = true }));
    CHECK(buttonInk({ .active = true }) == theme::accent);
    CHECK(buttonInk({}) == theme::text);
    CHECK(buttonInk({ .enabled = false }) != theme::text);
}

TEST_CASE("ooidget-ui stepper: the arrows square at either end, the name between", "[ooidget-ui]")
{
    const auto s = stepperLayout({ 10, 20, 200, 28 });
    CHECK(s.prev.w == 28);
    CHECK(s.next.w == 28);
    CHECK(s.prev.x == 10);
    CHECK(s.next.x + s.next.w == 210);
    CHECK(s.name.x == s.prev.x + s.prev.w);
    CHECK(s.name.x + s.name.w == s.next.x);
    CHECK(stepperPart(s, 15, 30) == StepperPart::Prev);
    CHECK(stepperPart(s, 100, 30) == StepperPart::Name);
    CHECK(stepperPart(s, 205, 30) == StepperPart::Next);
    CHECK(stepperPart(s, 100, 60) == StepperPart::None);
}

TEST_CASE("ooidget-ui menu: opens under its button, one column of the top level", "[ooidget-ui]")
{
    auto m = opened();
    REQUIRE(m.isOpen());
    REQUIRE(m.columns().size() == 1);
    CHECK(m.columns()[0].r.x == 100);
    CHECK(m.columns()[0].r.y >= 68);   // under the button
    CHECK(m.columns()[0].r.w >= m.style.minColW);
    CHECK(m.infoItem() == nullptr);
}

TEST_CASE("ooidget-ui menu: a category opens beside it under the pointer, a sub-category beside that", "[ooidget-ui]")
{
    auto m = opened();
    CHECK(m.move(colX(m, 0), rowY(m, 0, 1)));   // Drums
    REQUIRE(m.columns().size() == 2);
    CHECK(m.columns()[1].r.x == m.columns()[0].r.x + m.columns()[0].r.w);   // side by side, one panel
    CHECK(m.columns()[1].r.y == m.columns()[0].r.y);
    m.move(colX(m, 1), rowY(m, 1, 0));   // Kick
    REQUIRE(m.columns().size() == 3);
    CHECK(m.columns()[2].parent->label == L"Kick");
    m.move(colX(m, 0), rowY(m, 0, 0));   // back to Bass: the deeper columns go, Bass's opens
    REQUIRE(m.columns().size() == 2);
    CHECK(m.columns()[1].parent->label == L"Bass");
}

TEST_CASE("ooidget-ui menu: opening a right-edge category keeps the pending click on its category", "[ooidget-ui]")
{
    Menu m;
    m.searchable = false;
    m.measure = [](std::wstring_view s, float) { return 7.f * float(s.size()); };
    m.open(presets(), { 973, 108, 1, 1 }, { 0, 0, 1190, 740 });
    const float rootX = m.columns()[0].r.x;
    const float x = colX(m, 0), y = rowY(m, 0, 0);
    REQUIRE(m.move(x, y));
    REQUIRE(m.columns().size() == 2);
    CHECK(m.columns()[0].r.x == rootX);
    CHECK(m.bounds().x >= 0);
    CHECK(m.bounds().x + m.bounds().w <= 1190);
    CHECK(m.down(x, y) == Menu::Click::Inside);
    CHECK(m.picked() == -1);
}

TEST_CASE("ooidget-ui menu: an item with something to say shows it in an info column at the right", "[ooidget-ui]")
{
    auto m = opened();
    m.move(colX(m, 0), rowY(m, 0, 0));   // Bass
    m.move(colX(m, 1), rowY(m, 1, 1));   // DI Transformation
    REQUIRE(m.infoItem() != nullptr);
    CHECK(m.infoItem()->label == L"DI Transformation");
    CHECK(m.infoRect().x == m.columns()[1].r.x + m.columns()[1].r.w);
    m.move(colX(m, 1), rowY(m, 1, 0));   // Bass Balancer: nothing to say
    CHECK(m.infoItem() == nullptr);
}

TEST_CASE("ooidget-ui menu: clicking an item picks it and closes; a category or the gap only opens", "[ooidget-ui]")
{
    auto m = opened();
    m.move(colX(m, 0), rowY(m, 0, 1));
    CHECK(m.down(colX(m, 0), rowY(m, 0, 1)) == Menu::Click::Inside);   // Drums: stays open
    CHECK(m.isOpen());
    CHECK(m.down(colX(m, 1), rowY(m, 1, 1)) == Menu::Click::Picked);   // Snare Crack
    CHECK(m.picked() == 12);
    CHECK_FALSE(m.isOpen());
    auto n = opened();
    CHECK(n.down(colX(n, 0), rowY(n, 0, 2)) == Menu::Click::Inside);   // the separator
    CHECK(n.isOpen());
    CHECK(n.down(1000, 700) == Menu::Click::Outside);
    CHECK_FALSE(n.isOpen());
    CHECK(n.picked() == -1);
}

TEST_CASE("ooidget-ui menu: the current item's path is open from the start", "[ooidget-ui]")
{
    auto m = opened(11);   // Kick Weight
    REQUIRE(m.columns().size() == 3);
    CHECK(m.columns()[0].hot == 1);
    CHECK(m.columns()[1].hot == 0);
    CHECK(m.columns()[2].hot == 1);
    CHECK(m.isCurrent(m.columns()[2].parent->children[1]));
}

TEST_CASE("ooidget-ui menu: the keys walk it - up and down a column, right into a category, left out, Enter picks", "[ooidget-ui]")
{
    auto m = opened();
    m.key(VK_DOWN);   // Bass
    CHECK(m.columns()[0].hot == 0);
    m.key(VK_DOWN);   // Drums
    CHECK(m.columns()[0].hot == 1);
    m.key(VK_DOWN);
    CHECK(m.columns()[0].hot == 3);   // over the separator to Default Setting
    m.key(VK_UP);
    m.key(VK_RIGHT);   // into Drums
    REQUIRE(m.columns().size() >= 2);
    CHECK(m.columns()[1].hot == 0);
    m.key(VK_DOWN);
    m.key(VK_LEFT);   // back out, Drums still hot
    CHECK(m.columns()[0].hot == 1);
    m.key(VK_RIGHT);
    m.key(VK_DOWN);   // Snare Crack
    CHECK(m.key(VK_RETURN));
    CHECK(m.picked() == 12);
    CHECK_FALSE(m.isOpen());
    auto n = opened();
    n.key(VK_ESCAPE);
    CHECK_FALSE(n.isOpen());
}

TEST_CASE("ooidget-ui menu: a long column scrolls in the room there is, and the wheel moves it", "[ooidget-ui]")
{
    MenuItem root;
    for (int i = 0; i < 80; ++i) root.children.push_back(leaf(L"Preset", i));
    Menu m;
    m.measure = [](std::wstring_view s, float) { return 7.f * (float)s.size(); };
    m.open(root, { 100, 40, 200, 28 }, { 0, 0, 1200, 600 }, -1);
    const auto& c = m.columns()[0];
    CHECK(c.r.y + c.r.h <= 600);
    CHECK(m.wheel(colX(m, 0), c.r.y + 50, -3));
    CHECK(m.columns()[0].scroll > 0);
    for (int k = 0; k < 100; ++k) m.wheel(colX(m, 0), c.r.y + 50, -3);
    CHECK(m.columns()[0].scroll <= 80 * m.style.rowH);   // never past its end
    Menu n;
    n.measure = m.measure;
    n.open(root, { 100, 40, 200, 28 }, { 0, 0, 1200, 600 }, 70);   // the current item scrolled into view
    const auto& d = n.columns()[0];
    const float y = d.r.y + n.style.pad + 70 * n.style.rowH - d.scroll;
    CHECK(y >= d.r.y);
    CHECK(y + n.style.rowH <= d.r.y + d.r.h);
}

TEST_CASE("ooidget-ui menu: kept on screen - moved left at the right edge, above its button at the bottom", "[ooidget-ui]")
{
    Menu m;
    m.measure = [](std::wstring_view s, float) { return 7.f * (float)s.size(); };
    m.open(presets(), { 1100, 40, 90, 28 }, { 0, 0, 1200, 800 }, 11);
    const Rect b = m.bounds();
    CHECK(b.x >= 0);
    CHECK(b.x + b.w <= 1200);
    Menu n;
    n.measure = m.measure;
    n.open(presets(), { 100, 760, 200, 28 }, { 0, 0, 1200, 800 }, -1);
    CHECK(n.bounds().y + n.bounds().h <= 760);   // above the button
}

TEST_CASE("ooidget-ui menu: typing searches every category into one list; backspace, the cross and escape clear it", "[ooidget-ui]")
{
    Menu m = opened();
    CHECK(m.text(L'k'));
    CHECK(m.text(L'i'));   // "ki": Kick Click, Kick Weight (in Drums > Kick)
    REQUIRE(m.columns().size() == 1);
    const auto& kids = m.columns()[0].parent->children;
    REQUIRE(kids.size() == 2);
    CHECK(kids[0].label == L"Kick Click");
    CHECK(kids[1].label == L"Kick Weight");
    CHECK(kids[0].infoSubtitle.find(L"Drums") != std::wstring::npos);   // (where it lives)
    CHECK(m.columns()[0].hot == 0);
    CHECK(m.key(VK_RETURN));
    CHECK(m.picked() == 10);
    CHECK_FALSE(m.isOpen());
    Menu n = opened();
    for (wchar_t c : std::wstring(L"bass nail")) n.text(c);   // every word, anywhere in the path or the name
    REQUIRE(n.columns()[0].parent->children.size() == 1);
    CHECK(n.columns()[0].parent->children[0].id == 3);
    n.text(8);
    CHECK(n.search() == L"bass nai");   // backspace
    const Rect x = n.clearRect();
    CHECK(n.down(x.x + x.w / 2, x.y + x.h / 2) == Menu::Click::Inside);   // the cross
    CHECK(n.search().empty());
    CHECK(n.columns()[0].parent->children.size() == 4);
    CHECK(n.isOpen());
    n.text(L'z');
    CHECK(n.columns()[0].parent->children.empty());   // nothing: "No match"
    CHECK(n.key(VK_ESCAPE));
    CHECK(n.isOpen());
    CHECK(n.search().empty());   // escape clears first ...
    CHECK(n.key(VK_ESCAPE));
    CHECK_FALSE(n.isOpen());   // ... then closes
    Menu copy = opened();
    copy.text(L'k');
    Menu c2 = copy;   // (a copy keeps its search's column)
    CHECK(c2.columns()[0].parent->children.size() == copy.columns()[0].parent->children.size());
}

TEST_CASE("ooidget-ui menu: heading for an open sub-menu, the rows crossed wait; at rest, the one under the pointer opens", "[ooidget-ui]")
{
    double t = 0;
    Menu m = opened();
    m.now = [&t] { return t; };
    m.move(colX(m, 0), rowY(m, 0, 1));   // Drums: its column opens beside
    REQUIRE(m.columns().size() == 2);
    // diagonally down-right towards it, over Bass's row... (no: up is Bass; Default Setting below) - over the row below
    const auto& sub = m.columns()[1].r;
    const float x0 = colX(m, 0), y0 = rowY(m, 0, 1);
    const float x1 = sub.x - 3, y1 = rowY(m, 0, 3);   // the separator's row is skipped; row 3: Default Setting
    m.move(x0 + (x1 - x0) * .5f, y0 + (y1 - y0) * .5f);
    m.move(x1, y1);
    CHECK(m.columns().size() == 2);   // Drums stays open
    CHECK(m.waiting());
    t += 400;
    m.tick();   // at rest: the row under it now
    CHECK(m.columns().size() == 1);
    CHECK(m.columns()[0].hot == 3);
    // straight down (not towards the sub-menu): no wait
    Menu n = opened();
    n.now = [&t] { return t; };
    n.move(colX(n, 0), rowY(n, 0, 1));
    n.move(colX(n, 0) - 40, rowY(n, 0, 0));   // up and left, away: Bass at once
    CHECK(n.columns()[0].hot == 0);
    CHECK_FALSE(n.waiting());
}

TEST_CASE("ooidget-ui menu: the info column keeps one width whatever is under the pointer", "[ooidget-ui]")
{
    Menu m = opened();
    const float w0 = m.bounds().w;
    m.move(colX(m, 0), rowY(m, 0, 0));   // Bass (no info) ...
    const float w1 = m.bounds().w;
    m.move(colX(m, 1), rowY(m, 1, 1));   // ... DI Transformation (has info)
    CHECK(m.infoRect().w == m.style.infoW);
    m.move(colX(m, 1), rowY(m, 1, 0));   // ... Bass Balancer (none): the column stays
    CHECK(m.infoRect().w == m.style.infoW);
    CHECK(m.bounds().w == w1);
    CHECK(w0 > 0);
}

TEST_CASE("ooidget-ui controls: knob circle, fader track and value, segments, envelope corners", "[ooidget-ui]")
{
    // (the lines under a circle: one 18 px, two 32 px - the knob fonts 12 / 11)
    const Rect kc = knobCircle({ 10, 20, 50, 70 });
    CHECK(kc.w == 38);
    CHECK(kc.y == 20);
    CHECK(kc.x == 16);   // (two lines under it: the circle a little smaller)
    const Rect kn = knobCircle({ 0, 0, 80, 60 });   // (narrower than wide: the label's room taken from the height)
    CHECK(kn.w == 42);
    CHECK(kn.x == 19);
    const Rect k2 = knobCircle({ 0, 0, 50, 80 });   // (tall: two lines under the circle - the label and the value)
    CHECK(k2.w == 48);
    CHECK(k2.y + k2.h + 32 <= 80 + 1e-3f);
    const Rect vr{ 0, 0, 24, 116 };
    const Rect vt = faderTrack(vr, true);
    CHECK(faderValueAt(vr, true, 12, vt.y) == 1.f);
    CHECK(faderValueAt(vr, true, 12, vt.y + vt.h) == 0.f);
    CHECK(std::abs(faderValueAt(vr, true, 12, vt.y + vt.h / 2) - .5f) < 1e-5f);
    CHECK(faderValueAt(vr, true, 12, -50) == 1.f);   // (clamped)
    const Rect hr{ 0, 0, 200, 20 };
    const Rect ht = faderTrack(hr, false);
    CHECK(faderValueAt(hr, false, ht.x, 10) == 0.f);
    CHECK(faderValueAt(hr, false, ht.x + ht.w, 10) == 1.f);
    const auto segs = segmentRects({ 0, 0, 120, 20 }, 3);
    REQUIRE(segs.size() == 3);
    CHECK(segs[1].x == 40);
    CHECK(segs[2].w == 40);
    const auto vs = segmentRects({ 0, 0, 20, 90 }, 3, true);
    CHECK(vs[2].y == 60);
    const auto p = envelopePoints({ 0, 0, 200, 100 }, { 0, 1, .5f, 1 });
    REQUIRE(p.size() == 10);
    CHECK(p[2] == 0);   // (no attack: straight up)
    CHECK(p[3] < 5);   // the peak at the top
    CHECK(std::abs(p[5] - 50) < 1);   // sustain at half
    CHECK(p[4] > p[2]);
    CHECK(p[8] > p[6]);
    CHECK(p[8] <= 200);
    const auto q = envelopePoints({ 0, 0, 200, 100 }, { 1, 0, 1, 0 });
    CHECK(q[2] > 40);   // a long attack takes room
}

TEST_CASE("ooidget-ui modulation: rings in the gap inside the track and just outside it; their hits leave the track to the knob", "[ooidget-ui]")
{
    const Rect r{ 0, 0, 50, 80 };   // (its circle as knobCircle places it; the track as the knob draws it)
    const Rect o = knobCircle(r);
    const float cx = o.x + o.w / 2, cy = o.y + o.h / 2, R = o.w / 2 - 2, tw = std::max(2.f, o.w * .085f);
    const RingGeometry in = modRingGeometry(r, 0), out = modRingGeometry(r, 1);
    CHECK(in.cx == cx);
    CHECK(in.cy == cy);
    CHECK(in.radius + in.width / 2 <= R - tw / 2 + 1e-3f);   // inside the track
    CHECK(in.radius - in.width / 2 >= R - tw - 2 - 1e-3f);   // outside the body
    CHECK(out.radius - out.width / 2 >= R + tw / 2 - 1e-3f);   // outside the track
    CHECK(knobAngle(0) == -135);
    CHECK(knobAngle(.5f) == 0);
    CHECK(knobAngle(1) == 135);
    CHECK(knobAngle(2) == 135);
    CHECK(modRingHit(r, 1, cx, cy - in.radius));   // on lane 0
    CHECK_FALSE(modRingHit(r, 1, cx, cy - R));   // the track itself: the knob
    CHECK_FALSE(modRingHit(r, 1, cx, cy));   // the body: the knob
    CHECK_FALSE(modRingHit(r, 1, cx, cy - out.radius));   // one lane: nothing outside
    CHECK(modRingHit(r, 2, cx, cy - out.radius));   // two: lane 1 too
    CHECK_FALSE(modRingHit(r, 0, cx, cy - in.radius));   // no modulation: no rings
}

TEST_CASE("a long scrollbar's thumb: what is in view, either way, never too short, never out of its track", "[scrollthumb]")
{
    using ooidget_ui::Rect;
    using ooidget_ui::scrollThumb;
    const Rect across{ 100, 10, 1000, 12 }, down{ 10, 100, 12, 1000 };
    const Rect a = scrollThumb(across, 100, 25, 50, false);
    CHECK(a.x == 350);
    CHECK(a.w == 500);
    CHECK(a.y == 10);
    CHECK(a.h == 12);
    const Rect d = scrollThumb(down, 100, 25, 50, true);
    CHECK(d.y == 350);
    CHECK(d.h == 500);
    CHECK(d.x == 10);
    CHECK(d.w == 12);
    const Rect tiny = scrollThumb(across, 10000, 5000, 1, false);
    CHECK(tiny.w == 28);
    CHECK(std::abs(tiny.x - 586.05f) < .01f);
    const Rect atEnd = scrollThumb(across, 10000, 9999, 1, false);
    CHECK(atEnd.x + atEnd.w == 1100);
    CHECK(atEnd.w == 28);
    const Rect atStart = scrollThumb(across, 10000, 0, 1, false);
    CHECK(atStart.x == 100);
    CHECK(atStart.w == 28);
}

TEST_CASE("a long scrollbar's thumb: nothing to scroll fills the track, a short track holds it", "[scrollthumb]")
{
    using ooidget_ui::Rect;
    using ooidget_ui::scrollThumb;
    const Rect track{ 100, 10, 1000, 12 };
    for (const double total : { 0.0, -1.0 }) {
        const Rect t = scrollThumb(track, total, 0, 10, false);
        CHECK(t.x == 100);
        CHECK(t.w == 1000);
    }
    const Rect shortTrack{ 100, 10, 20, 12 };
    const Rect s = scrollThumb(shortTrack, 1000, 500, 1, false);
    CHECK(s.x == 100);
    CHECK(s.w == 20);
}
