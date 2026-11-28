#include "Bench.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace ooidget_ui {

const int kViews[4] = { 0, 1, 3, 4 };   // (the tabs' views: composite, layers, 3D, baked - when it has a bake)

namespace {
std::wstring W(const std::string& s) { return std::wstring(s.begin(), s.end()); }
}

std::vector<Bench::Card> Bench::cards(Rect prev, int nl, float aspect)
{
    const float a = std::max(.05f, aspect), pad = 12, head = 20, gap = 10;
    const float aw = prev.w - 20, ah = prev.h - 54;
    int cols = 1;
    float best = 0;
    for (int k = 1; k <= nl; ++k) {
        const int rows = (nl + k - 1) / k;
        const float cw = (aw - gap * (k - 1)) / k - pad * 2, chh = (ah - gap * (rows - 1)) / rows - pad * 2 - head;
        const float dw = std::min(cw, chh * a);
        if (dw > best) {
            best = dw;
            cols = k;
        }
    }
    const int rows = (nl + cols - 1) / cols;
    const float dw = std::max(8.f, best), dh = dw / a, cardW = dw + pad * 2, cardH = dh + pad * 2 + head;
    const float gx0 = prev.x + 10 + (aw - (cardW * cols + gap * (cols - 1))) / 2, gy0 = prev.y + 44 + (ah - (cardH * rows + gap * (rows - 1))) / 2;
    std::vector<Card> out;
    for (int k = 0; k < nl; ++k) {
        const Rect card{ gx0 + (k % cols) * (cardW + gap), gy0 + (k / cols) * (cardH + gap), cardW, cardH };
        out.push_back({ card, { card.x + pad, card.y + head + pad, dw, dh } });
    }
    return out;
}

void Bench::layout(Rect area, const BenchSubject& s)
{
    const bool only3D = s.layers <= 1 && s.draw3D && s.unitsW <= 0;
    baked_ = (bool)s.drawBaked;
    if (only3D && view != 4) view = 3;
    if (view == 4 && !baked_) view = 3;
    const float pw = std::min(panelWidth, area.w * .42f);
    stage_ = { area.x, area.y, area.w - pw, area.h };
    flat_ = !(view == 3 && s.draw3D) && !(view == 0 && s.unitsW > 0) && view != 4;   // (laid out, not drawn - headless, a page's: the middle button's pan the flat one too)
}

namespace {
uint32_t shade(uint32_t c, float k)   // (a colour, its channels scaled - clamped)
{
    uint32_t o = 0;
    for (int sh = 0; sh < 24; sh += 8) o |= (uint32_t)std::clamp((int)std::lround(((c >> sh) & 255) * k), 0, 255) << sh;
    return o;
}
// (a grid's ink against its ground: black on a light one, white on a dark - faint, its axes a little stronger)
struct GridInk {
    uint32_t ink;
    float faint, axis;
};
GridInk gridInk(uint32_t bg, float lightFaint, float lightAxis, float darkFaint, float darkAxis)
{
    const float lum = .2126f * (bg >> 16 & 255) + .7152f * (bg >> 8 & 255) + .0722f * (bg & 255);
    const bool light = lum > 140;
    return { light ? 0x000000u : 0xffffffu, light ? lightFaint : darkFaint, light ? lightAxis : darkAxis };
}
}

// one frame's drawing: the subject, the stage and the panel beside it, and the stage's controls - a modeller's: a button,
// and a row of them joined (a segmented switch)
struct Bench::Frame {
    Canvas& c;
    const BenchSubject& s;
    const BenchStyle& st;
    Rect prev, pan;   // (the stage, the panel)
    float px, py;   // (the pointer)
    bool only3D;   // (one piece, a solid: nothing for the flat views to show - 3D alone, no tabs)
    int nl;   // (its layers, at least one)
    float side, barY, rowY;   // (the stage's square; its controls: the view and shading switches, then a row under them)

    bool hot(Rect r) const { return r.contains(px, py); }
    void drawAt(Rect at, int k) const
    {
        if (s.draw) s.draw(at, k);
    }
    std::wstring name(int k) const { return s.layerName ? s.layerName(k) : std::to_wstring(k + 1); }
    void button(Rect r, const std::wstring& label, bool on) const
    {
        c.fill(r, on ? st.segmentOn : st.segment, .94f, 5);
        c.outline(r, 0x000000, 1, 5, .35f);
        if (hot(r) && !on) c.fill(r, 0xffffff, .05f, 5);
        c.text(r, label, 11, on ? st.text : st.label, on, true);
    }
    std::vector<Rect> segmented(float x, float y, const std::vector<std::wstring>& names, int on, float minW, bool fromRight) const
    {
        std::vector<Rect> rs;
        float total = 0;
        std::vector<float> ws;
        for (const auto& n : names) {
            ws.push_back(std::max(minW, c.textWidth(n, 11, true) + 22));
            total += ws.back();
        }
        if (fromRight) x -= total + 4;
        const Rect g{ x, y, total + 4, 26 };
        c.fill(g, st.segment, .94f, 6);
        c.outline(g, 0x000000, 1, 6, .35f);
        float cx = x + 2;
        for (size_t i = 0; i < names.size(); ++i) {
            const Rect r{ cx, y + 2, ws[i], 22 };
            if ((int)i == on) {
                c.fill(r, st.segmentOn, 1, 4);
                c.fill({ r.x + 8, r.y + r.h - 2, r.w - 16, 2 }, theme::accent, .9f, 1);
            } else if (hot(r)) c.fill(r, 0xffffff, .05f, 4);
            c.text(r, names[i], 11, (int)i == on ? st.text : st.label, (int)i == on, true);
            rs.push_back(r);
            cx += ws[i];
        }
        return rs;
    }
};

// What a frame starts from: last frame's hit areas cleared, the subject's hooks taken, laid out
void Bench::beginFrame(Rect area, const BenchSubject& s)
{
    sliders_.clear();
    shades_.clear();
    heads_.clear();
    editSeen_ = false;
    board_ = false;
    subjectDrag_ = s.drag;
    solid_ = (bool)s.draw3D;
    if (!(view == 3 && s.draw3D)) presets_.clear();
    cells_.clear();
    selectLayer_ = s.selectLayer;
    hit_ = s.hit;
    baked_ = (bool)s.drawBaked;
    bakedReach_ = s.bakedReach;
    layout(area, s);
}

// the 3D view's floor under the part, as a modeller's - the plane it stands on, seen by the view's camera: turned with its
// yaw, foreshortened by its tilt to a horizon from the side, panned and zoomed with it
void Bench::drawFloor(const Frame& f)
{
    Canvas& c = f.c;
    const Rect prev = f.prev;
    const float y = yaw * std::numbers::pi_v<float> / 180, t = std::clamp(tilt, 0.f, 89.5f) * std::numbers::pi_v<float> / 180;
    const float rx = std::cos(y), ry = std::sin(y);   // (the camera's right, level)
    const float ux = std::cos(t) * std::sin(y), uy = -std::cos(t) * std::cos(y);   // (its up's level part, as the baker's camera has it: whole from above, nothing from the side)
    const float ox = prev.x + prev.w / 2 + panX, oy = prev.y + prev.h / 2 + panY + std::sin(t) * std::min(prev.w, prev.h) * .25f * zoom;   // (the floor a little below the part's middle)
    const float sp = 40 * zoom, reach = std::hypot(prev.w, prev.h) / std::max(.15f, std::cos(t)) + std::hypot(panX, panY);
    const int n = std::min(400, (int)std::ceil(reach / sp));
    const auto [ink, faint, axis] = gridInk(f.st.stage3D, .07f, .14f, .035f, .08f);
    auto at = [&](float u, float v, float& sx, float& sy) {
        sx = ox + u * rx + v * ry;
        sy = oy - (u * ux + v * uy);
    };
    c.clip(prev);
    for (int k = -n; k <= n; ++k) {
        float x0, y0, x1, y1;
        const float a = k * sp, e = n * sp;
        at(a, -e, x0, y0);
        at(a, e, x1, y1);
        c.line(x0, y0, x1, y1, ink, 1, k == 0 ? axis : faint);   // (lines along v, and its axis)
        at(-e, a, x0, y0);
        at(e, a, x1, y1);
        c.line(x0, y0, x1, y1, ink, 1, k == 0 ? axis : faint);   // (along u)
    }
    c.unclip();
}

// the flat views' endless grid: it moves and scales with the pan and zoom - every 40 units, coarser when zoomed far out
void Bench::drawFlatGrid(const Frame& f)
{
    Canvas& c = f.c;
    const Rect prev = f.prev;
    const float z = flat_ ? flatZoom : 1.f;
    const float ox = prev.x + prev.w / 2 + (flat_ ? flatPanX : 0), oy = prev.y + prev.h / 2 + (flat_ ? flatPanY : 0);   // (the origin, on screen)
    float sp = 40 * z;
    while (sp < 12) sp *= 5;
    while (sp > 200) sp /= 5;
    const float x0 = ox - std::ceil((ox - prev.x) / sp) * sp, y0 = oy - std::ceil((oy - prev.y) / sp) * sp;
    // (its ink against the ground: faint white on a dark stage, faint black - a little stronger - on a light one)
    const auto [ink, faint, axis] = gridInk(view == 3 ? f.st.stage3D : f.s.background, .07f, .11f, .03f, .05f);
    for (float gx = x0; gx < prev.x + prev.w; gx += sp)
        if (gx >= prev.x) c.line(gx, prev.y, gx, prev.y + prev.h, ink, 1, faint);
    for (float gy = y0; gy < prev.y + prev.h; gy += sp)
        if (gy >= prev.y) c.line(prev.x, gy, prev.x + prev.w, gy, ink, 1, faint);
    if (ox >= prev.x && ox <= prev.x + prev.w) c.line(ox, prev.y, ox, prev.y + prev.h, ink, 1, axis);   // (its axes, a little stronger)
    if (oy >= prev.y && oy <= prev.y + prev.h) c.line(prev.x, oy, prev.x + prev.w, oy, ink, 1, axis);
}

// its bake played: as large as the stage allows, zoomed by the wheel's 3D zoom
void Bench::drawBakedView(const Frame& f)
{
    const float zs = f.side * zoom;
    const Rect at{ f.prev.x + (f.prev.w - zs) / 2 + panX, f.prev.y + (f.prev.h - zs) / 2 + panY, zs, zs };   // (panned by the middle button)
    bakedPart_ = { at.x + zs * .3f, at.y + zs * .3f, zs * .4f, zs * .4f };   // (a drag here turns it)
    f.s.drawBaked(at, bakedPitch, bakedYaw, bakedAngle);
}

// the layers side by side, back to front (all of them together: the Composite view) - as many columns as make the cards
// largest, in order, left to right then down; each card its drawing, padded, under its name
void Bench::drawLayerCards(const Frame& f)
{
    Canvas& c = f.c;
    const auto cs = cards(f.prev, f.nl, f.s.cardAspect);
    for (int k = 0; k < f.nl; ++k) {
        const Rect card = cs[(size_t)k].card, cell = card;
        cells_.push_back(cell);
        if (f.s.hostCards) continue;   // (the host's components draw them)
        c.fill(card, 0x000000, .16f, 6);
        f.drawAt(cs[(size_t)k].drawing, k);
        if (k == f.s.selected) c.outline(card, theme::accent, 1.5f, 6);
        else if (f.hot(card)) c.outline(card, 0xffffff, 1, 6, .12f);
        c.text({ cell.x + 12, cell.y + 8, cell.w - 24, 16 }, std::to_wstring(k + 1) + L"  " + f.name(k), 11, k == f.s.selected ? f.st.text : f.st.label, false, false);
    }
}

// a board in 3D, facing it: nudged 5 degrees a click - or dragged - up, down, left, right
void Bench::drawNudges(const Frame& f)
{
    const std::pair<const wchar_t*, std::pair<float, float>> bs[] = {
        { L"Front", { 0, 0 } }, { L"chevron-up", { 0, -5 } }, { L"chevron-down", { 0, 5 } }, { L"chevron-left", { -5, 0 } }, { L"chevron-right", { 5, 0 } }
    };
    float x0 = f.prev.x + 10;
    for (const auto& [label, d] : bs) {
        const bool front = d.first == 0 && d.second == 0;
        const float w = front ? 54.f : 28.f;
        const Rect r{ x0, f.rowY, w, 24 };
        if (front) f.button(r, label, tiltX == 0 && tiltY == 0);
        else {
            f.button(r, L"", false);
            f.c.icon({ r.x + 7, r.y + 5, 14, 14 }, label, f.st.label);
        }   // (a nudge: its arrow, an icon)
        nudges_.push_back({ r, d });
        x0 += w + 4;
    }
    wchar_t tl[64];
    std::swprintf(tl, 64, L"tilt %.0f° left-right, %.0f° up-down", tiltX, tiltY);
    f.c.text({ f.prev.x + 12, f.rowY + 30, 260, 16 }, tl, 11, f.st.dim, false, false);
}

// a solid's camera presets, the one it is at lit, and its camera's readout
void Bench::drawPresets(const Frame& f)
{
    const std::pair<const wchar_t*, std::pair<float, float>> ps[] = { { L"Top", { 0.f, 0.f } }, { L"Front", { 0.f, 90.f } }, { L"Side", { 90.f, 90.f } }, { L"Iso", { 35.f, 55.f } } };
    std::vector<std::wstring> names;
    int on = -1;
    for (int i = 0; i < 4; ++i) {
        names.push_back(ps[i].first);
        if (std::abs(yaw - ps[i].second.first) < .5f && std::abs(tilt - ps[i].second.second) < .5f) on = i;
    }
    const auto rs = f.segmented(f.prev.x + 10, f.rowY, names, on, 46, false);
    for (int i = 0; i < 4; ++i) presets_.push_back({ rs[(size_t)i], ps[i].second });
    wchar_t cam[48];
    std::swprintf(cam, 48, L"yaw %.0f°   tilt %.0f°   zoom %.0f%%", yaw, tilt, zoom * 100);
    f.c.text({ f.prev.x + 12, f.prev.y + f.prev.h - 46, 260, 16 }, cam, 11, f.st.dim, false, false);
}

// 3D, a solid: drawn whole from the orbiting camera; presets as a modeller's
void Bench::drawSolid(const Frame& f)
{
    board_ = f.s.unitsW > 0;
    nudges_.clear();
    if (board_) {   // (a board faces the camera, tilted a little: its tilts as the camera's yaw and tilt - the picture turned back by the yaw)
        tilt = std::min(80.f, std::hypot(tiltX, tiltY));
        yaw = tilt > 1e-3f ? std::atan2(tiltX, -tiltY) * 180 / std::numbers::pi_v<float> : 0;
    }
    const float zs = f.side * zoom;
    const Rect at{ f.prev.x + (f.prev.w - zs) / 2 + panX, f.prev.y + (f.prev.h - zs) / 2 + panY, zs, zs };   // (panned by the middle button)
    f.s.draw3D(at, yaw, tilt, shading);
    if (f.s.overlay) f.s.overlay(f.c, at, yaw, tilt);
    // (the shading, Blender's four: wireframe, solid, shaded, rendered - by the stage's top right)
    shades_.clear();
    presets_.clear();
    if (!chrome) return;   // (the host's controls: the presets, the nudges, the readouts)
    shades_ = f.segmented(f.prev.x + f.prev.w - 10, f.barY, { L"Wire", L"Solid", L"Shaded", L"Rendered" }, shading, 54, true);
    if (board_) drawNudges(f);
    else drawPresets(f);
}

// 3D: the layers as sheets in space, stacked by height, seen from a camera tilted from straight above (tilt 0: the
// composite) to nearly edge on - orthographic: each sheet foreshortened by cos(tilt) and lifted by its height * sin(tilt),
// back to front from the bottom
void Bench::drawSheets(const Frame& f)
{
    Canvas& c = f.c;
    const Rect prev = f.prev;
    const float tl = std::clamp(tilt, 0.f, 88.f) * std::numbers::pi_v<float> / 180, ct = std::cos(tl), stl = std::sin(tl);
    const float yw = yaw * std::numbers::pi_v<float> / 180, cy0 = std::cos(yw), sy0 = std::sin(yw);
    const float s3 = f.side * .7f, gap = s3 * spread;
    const float cx = prev.x + prev.w / 2, cy = prev.y + prev.h / 2;
    hitR_ = s3 * f.s.hitRadius;
    hitCos_ = ct;
    hitX_ = cx;
    hitYs_.clear();
    for (int k = 0; k < f.nl; ++k) {
        const float z = (k - (f.nl - 1) / 2.f) * gap * stl;   // (its height, as the camera sees it)
        hitYs_.push_back(cy - z);
        // a point (u, v) of the sheet, from its centre: turned by the spin, its depth foreshortened, lifted by its height
        c.pushAffine(cy0, sy0 * ct, -sy0, cy0 * ct, cx - (cx * cy0 - cy * sy0), cy - z - (cx * sy0 + cy * cy0) * ct);
        const Rect sheet{ cx - s3 / 2, cy - s3 / 2, s3, s3 };
        wchar_t key[64];
        std::swprintf(key, 64, L"bench.layer|%zx|%d", f.s.key, k);
        if (!c.flatLayer(key, sheet, 1.5f, [&](Rect at) { f.drawAt(at, k); })) f.drawAt(sheet, k);
        c.popTransform();
        if (stl > .2f) {   // (its name, by the sheet's right edge as it lies now)
            const float ey = s3 / 2 * sy0 * ct, ex = s3 / 2 * cy0;
            c.text({ cx + std::abs(ex) + s3 * .55f, cy - z + ey - 8, 240, 16 }, std::to_wstring(k + 1) + L"  " + f.name(k), 11, f.st.label, false, false);
        }
    }
    topView_ = {};
    if (chrome) {
        topView_ = { prev.x + 10, f.rowY, 90, 24 };
        f.button(topView_, L"Top view", false);
    }
}

// a board: at its zoom (fitted until set), panned by a drag
void Bench::drawBoard(const Frame& f)
{
    const Rect prev = f.prev;
    const BenchSubject& s = f.s;
    fitZoom_ = std::min((prev.w - 40) / s.unitsW, (prev.h - 80) / s.unitsH);
    const float z = boardZoom > 0 ? boardZoom : fitZoom_;
    f.drawAt({ prev.x + prev.w / 2 - s.unitsW * z / 2 + panX, prev.y + prev.h / 2 - s.unitsH * z / 2 + panY, s.unitsW * z, s.unitsH * z }, -1);
    fit_ = {};
    full_ = {};
    if (!chrome) return;
    fit_ = { prev.x + 10, f.rowY, 52, 24 };
    full_ = { prev.x + 66, f.rowY, 52, 24 };
    f.button(fit_, L"Fit", boardZoom == 0);
    f.button(full_, L"100%", boardZoom == 1);
    wchar_t zt[32];
    std::swprintf(zt, 32, L"%.0f%%", z * 100);
    f.c.text({ prev.x + 128, f.rowY + 4, 80, 16 }, zt, 11, f.st.dim, false, false);
}

// the stage's subject, in the view shown
void Bench::drawView(const Frame& f)
{
    const BenchSubject& s = f.s;
    if (view == 4 && s.drawBaked) drawBakedView(f);
    else if (view == 1) drawLayerCards(f);
    else if (view == 3 && s.draw3D) drawSolid(f);
    else if (view == 3) drawSheets(f);
    else if ((board_ = s.unitsW > 0 && s.unitsH > 0)) drawBoard(f);
    else f.drawAt({ f.prev.x + (f.prev.w - f.side) / 2, f.prev.y + (f.prev.h - f.side) / 2, f.side, f.side }, -1);
}

// a zoomed flat view's way back, and its zoom
void Bench::drawFlatFit(const Frame& f)
{
    const Rect prev = f.prev;
    flatFit_ = {};
    if (!(chrome && flat_ && (flatZoom != 1 || flatPanX != 0 || flatPanY != 0))) return;
    flatFit_ = { prev.x + 10, prev.y + prev.h - 66, 52, 24 };
    f.button(flatFit_, L"Fit", false);
    wchar_t zt[16];
    std::swprintf(zt, 16, L"%.0f%%", flatZoom * 100);
    f.c.text({ flatFit_.x + 60, flatFit_.y + 4, 60, 16 }, zt, 11, f.st.dim, false, false);
}

// the view tabs: composite, layers side by side, 3D - and its bake played, when it has one (a solid alone: 3D and its bake)
void Bench::drawTabs(const Frame& f)
{
    tabs_.clear();
    if (!(chrome && (!f.only3D || baked_))) return;
    const wchar_t* names[] = { L"Composite", L"Layers", L"3D", L"Baked" };
    const int nt = baked_ ? 4 : 3;
    std::vector<std::wstring> shown;
    std::vector<int> which;
    int on = -1;
    for (int i = 0; i < nt; ++i) {
        if (f.only3D && kViews[i] != 3 && kViews[i] != 4) continue;
        if (kViews[i] == view) on = (int)shown.size();
        shown.push_back(names[i]);
        which.push_back(i);
    }
    const auto rs = f.segmented(f.prev.x + 10, f.barY, shown, on, 64, false);
    tabs_.assign((size_t)nt, Rect{});
    for (size_t k = 0; k < rs.size(); ++k) tabs_[(size_t)which[k]] = rs[k];
}

// a field being typed into: Blender's - the text, a caret, no fill
void Bench::drawEditField(const Frame& f, Rect field)
{
    Canvas& c = f.c;
    editSeen_ = true;
    c.fill(field, 0x101114, 1, 4);
    c.outline(field, theme::accent, 1, 4, .9f);
    const float tw = c.textWidth(editText_, 11);
    if (editFresh_ && !editText_.empty()) c.fill({ field.x + 8, field.y + 4, tw + 4, field.h - 8 }, f.st.value, 1, 2);   // (picked whole)
    c.text({ field.x + 10, field.y, field.w - 20, field.h }, editText_, 11, f.st.text, false, false);
    c.fill({ field.x + 11 + tw, field.y + 5, 1.5f, field.h - 10 }, theme::accent, 1);
}

// A parameter's row at y, its label and its field - filled to its value, its number in it: where the next row goes
float Bench::drawParam(const Frame& f, const BenchParam& p, float y)
{
    if (!p.value) return y;
    Canvas& c = f.c;
    const BenchStyle& st = f.st;
    const float bx = f.pan.x + 10, bw = f.pan.w - 20;
    const float lw = std::min(120.f, bw * .4f);
    const Rect field{ bx + 10 + lw, y + 2, bw - 20 - lw, 22 };
    c.text({ bx + 12, y + 2, lw - 8, 22 }, p.label, 11, st.label, false, false);
    if (p.value == editValue_) {
        drawEditField(f, field);
        return y + 26;
    }
    const bool on = f.hot(field) || (drag_ == SliderDrag && slider_ == (int)sliders_.size());   // (under the pointer, or being dragged)
    c.fill(field, on ? st.fieldHot : st.field, 1, 4);
    const float t = std::clamp((*p.value - p.lo) / (p.hi - p.lo), 0.f, 1.f);
    if (t > 0) {
        c.clip(field);
        c.fill({ field.x, field.y, std::max(4.f, field.w * t), field.h }, on ? st.valueHot : st.value, 1, 4);
        c.unclip();
    }
    c.outline(field, 0x000000, 1, 4, .3f);
    wchar_t num[32];
    std::swprintf(num, 32, L"%.*f", p.decimals, *p.value);
    const bool arrows = on && drag_ != SliderDrag;   // (under the pointer: arrows at its ends - it is dragged, or clicked into)
    const float nw = c.textWidth(num, 11), nx = field.x + field.w - nw - (arrows ? 22 : 10);   // (the value inside, clear of the right arrow)
    c.text({ nx, field.y, nw + 4, field.h }, num, 11, st.text, false, false);
    if (arrows) {
        c.icon({ field.x + 4, field.y + 5, 12, 12 }, L"chevron-left", st.label);
        c.icon({ field.x + field.w - 16, field.y + 5, 12, 12 }, L"chevron-right", st.label);
    }
    if (field.y + field.h > f.pan.y && field.y < f.pan.y + f.pan.h) sliders_.push_back({ field, p.value, p.lo, p.hi, p.decimals });
    return y + 26;
}

// A section's box at y: its heading (a click folds it), and unless folded its parameters - where the next box goes
float Bench::drawSection(const Frame& f, const BenchSection& sec, float y)
{
    Canvas& c = f.c;
    const BenchStyle& st = f.st;
    const float bx = f.pan.x + 10, bw = f.pan.w - 20;
    const bool shut = std::find(collapsed.begin(), collapsed.end(), sec.heading) != collapsed.end();
    const float bodyH = shut ? 0 : 8 + 26.f * sec.params.size();
    const Rect box{ bx, y, bw, 28 + bodyH }, head{ bx, y, bw, 28 };
    c.fill(box, st.box, 1, 6);
    c.fill(head, st.boxHead, 1, 6);
    if (!shut) c.fill({ head.x, head.y + 20, head.w, 8 }, st.boxHead, 1);
    if (f.hot(head)) c.fill(head, 0xffffff, .04f, 6);
    c.icon({ head.x + 8, head.y + 8, 12, 12 }, shut ? L"chevron-right" : L"chevron-down", st.label);
    c.text({ head.x + 26, head.y, head.w - 36, head.h }, sec.heading, 12, st.text, true, false);
    if (!sec.note.empty()) {
        const float nw = c.textWidth(sec.note, 10);
        c.text({ head.x + head.w - nw - 10, head.y, nw + 2, head.h }, sec.note, 10, st.dim, false, false);
    }
    heads_.push_back({ head, sec.heading });
    y += 28;
    if (!shut) {
        y += 4;
        for (const auto& p : sec.params) y = drawParam(f, p, y);
        y += 4;
    }
    return y + 8;
}

// the subject's definition under the sections at y, a line at a time as long as the panel lasts: where it ends
float Bench::drawDefinition(const Frame& f, float y)
{
    const BenchSubject& s = f.s;
    const Rect pan = f.pan;
    if (s.definition.empty()) return y;
    f.c.face(L"Consolas");   // (code in a monospace face)
    for (size_t a = 0; a < s.definition.size() && y < pan.y + pan.h - 14;) {
        const size_t b = std::min(s.definition.find('\n', a), s.definition.size());
        f.c.text({ pan.x + 14, y, pan.w - 28, 14 }, W(s.definition.substr(a, b - a)), 10, 0x9aa0aa, false, false);
        y += 13;
        a = b + 1;
    }
    f.c.face({});
    return y;
}

// the panel: Blender's properties - each section a box with its heading (a click folds it), its numbers as fields that
// fill to their value (dragged across: set), scrolled by the wheel when they are more than it holds
void Bench::drawPanel(const Frame& f)
{
    Canvas& c = f.c;
    const BenchSubject& s = f.s;
    const Rect pan = f.pan;
    c.fill(pan, f.st.panel, 1);
    c.line(pan.x + .5f, pan.y, pan.x + .5f, pan.y + pan.h, 0x000000, 1, .5f);
    std::vector<BenchSection> secs;
    if (view == 3 && (!s.draw3D || s.unitsW > 0)) secs.push_back({ L"Viewport", { { L"Explode", &spread, 0, 1.5f, 2 } } });   // (exploded: a 3D view's, its layers lifted apart)
    for (const auto& sec : s.sections) secs.push_back(sec);
    panelScroll = std::clamp(panelScroll, 0.f, std::max(0.f, panelContent_ - pan.h + 16));
    c.clip(pan);
    float y = pan.y + 10 - panelScroll;
    const float y0 = y;
    for (const auto& sec : secs) y = drawSection(f, sec, y);
    y = drawDefinition(f, y);
    c.unclip();
    panelContent_ = y - y0;
    if (panelContent_ > pan.h - 16) {   // (more than it holds: where it is scrolled, a thin bar)
        const float vh = pan.h - 16, th = std::max(24.f, vh * vh / panelContent_), ty = pan.y + 8 + (vh - th) * panelScroll / std::max(1.f, panelContent_ - vh);
        c.fill({ pan.x + pan.w - 5, ty, 3, th }, 0xffffff, .18f, 1.5f);
    }
}

void Bench::draw(Canvas& c, Rect area, const BenchSubject& s)
{
    beginFrame(area, s);
    const float pw = std::min(panelWidth, area.w * .42f);
    const Rect prev{ area.x, area.y, area.w - pw, area.h }, pan{ area.x + area.w - pw, area.y, pw, area.h };
    const Frame f{ c, s, style, prev, pan, pointerX, pointerY, s.layers <= 1 && s.draw3D && s.unitsW <= 0, std::max(1, s.layers), std::min(prev.w, prev.h) - 40, prev.y + 10, prev.y + 44 };
    // the stage: the component's background (the 3D view's its own grey), under a faint grid centred on it - every view
    // (a modeller's viewport: lighter at the top, darker at the foot)
    const uint32_t bg = view == 3 ? style.stage3D : s.background;
    c.gradient(prev, shade(bg, 1.22f), shade(bg, .82f));
    if (view == 3 && s.draw3D) drawFloor(f);
    else if (view != 1) drawFlatGrid(f);   // (the layers view: cards, no grid)
    c.clip(prev);
    // (the views without their own zoom - flat, layered, a preview: the wheel's, about the stage's centre, panned)
    if (flat_) c.pushView(flatZoom, (prev.x + prev.w / 2) * (1 - flatZoom) + flatPanX, (prev.y + prev.h / 2) * (1 - flatZoom) + flatPanY);
    drawView(f);
    if (flat_) c.popTransform();
    c.unclip();
    drawFlatFit(f);
    drawTabs(f);
    if (chrome && !s.hint.empty()) c.text({ prev.x + 12, prev.y + prev.h - 26, prev.w - 24, 18 }, s.hint, 11, style.dim, false, false);   // (under the stage: clear of the view tabs)
    panel_ = pan;
    if (panelShown) drawPanel(f);   // (else the host's panel: its place kept, nothing drawn)
}

// a press on a view tab, a shading, the top view or a camera preset: that view, that shading, that camera
bool Bench::clickViewControl(float x, float y)
{
    for (size_t i = 0; i < tabs_.size(); ++i)
        if (tabs_[i].w > 0 && tabs_[i].contains(x, y)) {
            view = kViews[i];
            return true;
        }
    if (view == 3 && solid_)
        for (size_t i = 0; i < shades_.size(); ++i)
            if (shades_[i].contains(x, y)) {
                shading = (int)i;
                return true;
            }
    if (view == 3 && topView_.contains(x, y)) {
        tilt = 0;
        yaw = 0;
        return true;
    }
    for (const auto& [r, yt] : presets_)
        if (r.contains(x, y)) {
            yaw = yt.first;
            tilt = yt.second;
            return true;
        }
    return false;
}

// a press on a zoom's way back (a flat view's Fit; a board's Fit or 100%) or a board's tilt nudge
bool Bench::clickZoomControl(float x, float y)
{
    if (flat_ && flatFit_.contains(x, y)) {
        flatZoom = 1;
        flatPanX = flatPanY = 0;
        return true;
    }
    if (board_ && view == 0 && fit_.contains(x, y)) {
        boardZoom = 0;
        panX = panY = 0;
        return true;
    }
    if (board_ && view == 0 && full_.contains(x, y)) {
        boardZoom = 1;
        return true;
    }
    return board_ && view == 3 && clickNudge(x, y);
}

bool Bench::clickNudge(float x, float y)
{
    for (const auto& [r, d] : nudges_)
        if (r.contains(x, y)) {
            if (d.first == 0 && d.second == 0) {
                tiltX = tiltY = 0;
                panX = panY = 0;
            } else {
                tiltX = std::clamp(tiltX + d.first, -60.f, 60.f);
                tiltY = std::clamp(tiltY + d.second, -60.f, 60.f);
            }
            return true;
        }
    return false;
}

// whether a press on the stage is on the part (worked by hand) - in 3D, on any sheet's outline - or beside it
bool Bench::onPart(float x, float y) const
{
    bool on = view != 3 && !(solid_ && view == 3);
    if (view == 3 && solid_ && hit_ && hit_(x, y)) on = true;
    if (view == 3)
        for (float ly : hitYs_) {
            const float dx = (x - hitX_) / std::max(1.f, hitR_), dy = (y - ly) / std::max(1.f, hitR_ * std::max(.05f, hitCos_));
            if (dx * dx + dy * dy <= 1) {
                on = true;
                break;
            }
        }
    return on;
}

// (the stage: the component worked by hand; beside it the camera orbits - a board's tilts)
void Bench::pressPart(float x, float y)
{
    if (view == 1 && selectLayer_)
        for (size_t k = 0; k < cells_.size(); ++k)
            if (cells_[k].contains(x, y)) {
                selectLayer_((int)k);
                break;
            }
    drag_ = onPart(x, y) ? Part : board_ && view == 3 ? Tilt : Orbit;
    lastX_ = x;
    lastY_ = y;
    if (drag_ == Part && subjectDrag_) subjectDrag_(x, y, 0, 0, shift_, ctrl_, stage_);
}

// a press on the stage: a bake leaned or turned, a board panned, or the part (or the camera) dragged
bool Bench::pressStage(float x, float y)
{
    if (!stage_.contains(x, y)) return false;
    if (view == 4) drag_ = bakedPart_.contains(x, y) ? BakedTurn : BakedLean;
    else if (board_ && view == 0) drag_ = Pan;
    else {
        pressPart(x, y);
        return true;
    }
    lastX_ = x;
    lastY_ = y;
    return true;
}

// a press on the panel: a section's heading folded or opened, or a field held (dragged from its value, or - a click -
// typed into)
void Bench::pressPanel(float x, float y)
{
    for (const auto& [r, h] : heads_)
        if (r.contains(x, y)) {
            auto it = std::find(collapsed.begin(), collapsed.end(), h);
            if (it == collapsed.end()) collapsed.push_back(h);
            else collapsed.erase(it);
            return;
        }
    for (size_t i = 0; i < sliders_.size(); ++i)
        if (sliders_[i].r.contains(x, y)) {
            slider_ = (int)i;
            drag_ = SliderDrag;
            pressX_ = x;
            startValue_ = *sliders_[i].v;
            moved_ = false;
            return;
        }
}

bool Bench::mouseDown(float x, float y, bool shift, bool ctrl)
{
    drag_ = None;
    shift_ = shift;
    ctrl_ = ctrl;
    endEdit(true);   // (a value being typed: kept, wherever the click is)
    if (clickViewControl(x, y) || clickZoomControl(x, y) || pressStage(x, y)) return true;
    if (!panel_.contains(x, y)) return false;
    pressPanel(x, y);
    return true;
}

// a baked part turned round its centre: by the angle the pointer swept
void Bench::turnBaked(float x, float y)
{
    const float cx = bakedPart_.x + bakedPart_.w / 2, cy = bakedPart_.y + bakedPart_.h / 2;
    float d = std::atan2(y - cy, x - cx) - std::atan2(lastY_ - cy, lastX_ - cx);
    while (d > std::numbers::pi_v<float>) d -= 6.2831853f;
    while (d < -std::numbers::pi_v<float>) d += 6.2831853f;
    bakedAngle += d * 180 / std::numbers::pi_v<float>;
}

// a field held: once moved, set from the value it had, by how far across the field - a tenth as far with Shift held
void Bench::dragSlider(float x)
{
    const auto& s = sliders_[(size_t)slider_];
    if (std::abs(x - pressX_) > 3) moved_ = true;
    if (moved_) {
        const float d = (x - pressX_) / std::max(1.f, s.r.w) * (s.hi - s.lo) * (fine ? .1f : 1.f);
        *s.v = std::clamp(startValue_ + d, std::min(s.lo, startValue_), std::max(s.hi, startValue_));
    }
}

void Bench::mouseMove(float x, float y)
{
    if (drag_ == Orbit) {
        tilt = std::clamp(tilt + (y - lastY_) * .35f, 0.f, solid_ ? 90.f : 88.f);
        yaw += (x - lastX_) * .4f;
    } else if (drag_ == Tilt) {
        tiltX = std::clamp(tiltX + (x - lastX_) * .15f, -60.f, 60.f);
        tiltY = std::clamp(tiltY + (y - lastY_) * .15f, -60.f, 60.f);
    } else if (drag_ == FlatPan) {
        flatPanX += x - lastX_;
        flatPanY += y - lastY_;
    } else if (drag_ == Pan) {
        panX += x - lastX_;
        panY += y - lastY_;
    } else if (drag_ == BakedLean) {
        const float r = std::max(0.f, bakedReach_);
        bakedYaw = std::clamp(bakedYaw + (x - lastX_) * .08f, -r, r);
        bakedPitch = std::clamp(bakedPitch + (y - lastY_) * .08f, -r, r);
    } else if (drag_ == BakedTurn) turnBaked(x, y);
    else if (drag_ == Part) {
        if (subjectDrag_) subjectDrag_(x, y, x - lastX_, y - lastY_, shift_, ctrl_, stage_);
    } else if (drag_ == SliderDrag && slider_ >= 0 && slider_ < (int)sliders_.size()) dragSlider(x);
    lastX_ = x;
    lastY_ = y;
}

void Bench::mouseUp()
{
    if (drag_ == SliderDrag && !moved_ && slider_ >= 0 && slider_ < (int)sliders_.size()) {   // (clicked, not dragged: typed into)
        const auto& s = sliders_[(size_t)slider_];
        wchar_t num[32];
        std::swprintf(num, 32, L"%.*f", std::max(s.decimals, 2), *s.v);
        editValue_ = s.v;
        editText_ = num;
        editSeen_ = true;
        editFresh_ = true;   // (all of it picked: the first key replaces it)
    }
    drag_ = None;
    slider_ = -1;
}

bool Bench::endEdit(bool keep)
{
    if (!editValue_) return false;
    if (keep && editSeen_) {
        wchar_t* end = nullptr;
        const float v = std::wcstof(editText_.c_str(), &end);
        if (end != editText_.c_str() && std::isfinite(v)) *editValue_ = v;
    }
    editValue_ = nullptr;
    editText_.clear();
    return true;
}

bool Bench::key(unsigned vk)
{
    if (!editValue_) return false;
    if (vk == 0x0D) endEdit(true);   // (Enter: kept)
    else if (vk == 0x1B) endEdit(false);   // (Escape: as it was)
    return true;
}

bool Bench::character(wchar_t ch)
{
    if (!editValue_) return false;
    if (editFresh_) {
        editFresh_ = false;
        if (ch == 8 || ch >= 32) editText_.clear();
        if (ch == 8) return true;
    }
    if (ch == 8) {
        if (!editText_.empty()) editText_.pop_back();
    } else if ((ch >= L'0' && ch <= L'9') || ch == L'.' || ch == L'-' || ch == L'+' || ch == L'e' || ch == L'E') editText_ += ch;
    return true;
}

bool Bench::grab(float x, float y)
{
    if (!stage_.contains(x, y)) return false;   // (every view: the middle button pans it)
    drag_ = flat_ ? FlatPan : Pan;
    lastX_ = x;
    lastY_ = y;
    return true;
}

bool Bench::wheel(float x, float y, float notches, bool shift)
{
    if (panel_.contains(x, y)) {
        panelScroll = std::max(0.f, panelScroll - notches * 48);
        return true;
    }   // (the parameters: scrolled)
    if (board_ && view == 0 && stage_.contains(x, y)) {   // (a board: zoomed about the pointer)
        const float z0 = boardZoom > 0 ? boardZoom : fitZoom_, z1 = std::clamp(z0 * std::pow(1.15f, notches), .05f, 8.f);
        const float cx = stage_.x + stage_.w / 2 + panX, cy = stage_.y + stage_.h / 2 + panY;
        panX += (x - cx) * (1 - z1 / z0);
        panY += (y - cy) * (1 - z1 / z0);
        boardZoom = z1;
        return true;
    }
    if (flat_ && stage_.contains(x, y)) {   // (about the pointer)
        const float z0 = flatZoom, z1 = std::clamp(z0 * std::pow(1.15f, notches), .2f, 12.f);
        const float cx = stage_.x + stage_.w / 2, cy = stage_.y + stage_.h / 2;
        // (a point p shows at c + (p - c) z + pan: the one under the pointer kept there)
        flatPanX = (x - cx) - (x - cx - flatPanX) * z1 / z0;
        flatPanY = (y - cy) - (y - cy - flatPanY) * z1 / z0;
        flatZoom = z1;
        return true;
    }
    if (view == 4 && baked_ && stage_.contains(x, y) && shift) {
        bakedAngle += notches * 6;
        return true;
    }   // (its bake: Shift and the wheel turn it, a notch 6 degrees)
    if (!((view == 3 || view == 4) && stage_.contains(x, y))) return false;
    {   // (a solid, its bake: zoomed about the pointer - the point under it kept there)
        const float z0 = zoom, z1 = std::clamp(z0 * std::pow(1.15f, notches), .4f, 6.f);
        const float cx = stage_.x + stage_.w / 2, cy = stage_.y + stage_.h / 2;
        panX = (x - cx) - (x - cx - panX) * z1 / z0;
        panY = (y - cy) - (y - cy - panY) * z1 / z0;
        zoom = z1;
    }
    return true;
}

}
