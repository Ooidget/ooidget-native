#pragma once
// What a painter draws on (Paint.h): its calls, by ooidget_ui::Canvas's names and arguments, on one of two targets -
// the window's Canvas (Direct2D), or Skia (PaintSkia.h: a raster surface, the same pixels CanvasKit draws on the web).
// Colours 0xRRGGBB with an alpha; rects in the painter's units; arcs' degrees 0 up, clockwise.
#include "Canvas.h"
#include <functional>
#include <string>
#include <vector>

namespace ooidget_ui {

struct PaintTarget {
    using Stops = std::vector<Canvas::Stop>;
    virtual ~PaintTarget() = default;
    virtual void fill(Rect r, uint32_t rgb, float alpha, float radius) = 0;
    virtual void outline(Rect r, uint32_t rgb, float width, float radius, float alpha) = 0;
    virtual void line(float x1, float y1, float x2, float y2, uint32_t rgb, float width, float alpha) = 0;
    virtual void polyline(const std::vector<float>& xy, uint32_t rgb, float width, float alpha, bool roundCaps) = 0;
    virtual void polygon(const std::vector<float>& xy, uint32_t rgb, float alpha) = 0;
    virtual void circle(float x, float y, float r, uint32_t rgb, float alpha) = 0;
    virtual void ellipse(float x, float y, float rx, float ry, uint32_t rgb, float alpha) = 0;
    virtual void ellipseOutline(float x, float y, float rx, float ry, uint32_t rgb, float width, float alpha) = 0;
    virtual void arc(float x, float y, float r, float fromDeg, float toDeg, uint32_t rgb, float width, float alpha, bool roundCaps) = 0;
    virtual void linearFill(Rect r, float x0, float y0, float x1, float y1, const Stops& stops, float radius) = 0;
    virtual void radial(float cx, float cy, float rx, float ry, float fx, float fy, const Stops& stops) = 0;
    virtual void text(Rect r, const std::wstring& s, float size, uint32_t rgb, bool bold, bool centred) = 0;
    virtual void image(Rect r, const std::string& name, int frame, int frames) = 0;
    virtual void pushView(float zx, float zy, float ox, float oy) = 0;
    virtual void pushAffine(float m11, float m12, float m21, float m22, float dx, float dy) = 0;
    virtual void popTransform() = 0;
    virtual void pushOpacity(float alpha) = 0;
    virtual void popOpacity() = 0;
    virtual void clip(Rect r) = 0;
    virtual void clipRounded(Rect r, float radius) = 0;
    virtual void unclip() = 0;
};

// the window's Canvas as a target (Direct2D): what painters drew before Skia, and still where Skia is not built in
struct CanvasTarget final : PaintTarget {
    Canvas& c;
    std::function<const std::vector<unsigned char>*(const std::string&)> asset;
    CanvasTarget(Canvas& canvas, std::function<const std::vector<unsigned char>*(const std::string&)> a = nullptr) : c(canvas), asset(std::move(a)) {}
    void fill(Rect r, uint32_t rgb, float a, float rad) override { c.fill(r, rgb, a, rad); }
    void outline(Rect r, uint32_t rgb, float w, float rad, float a) override { c.outline(r, rgb, w, rad, a); }
    void line(float x1, float y1, float x2, float y2, uint32_t rgb, float w, float a) override { c.line(x1, y1, x2, y2, rgb, w, a); }
    void polyline(const std::vector<float>& xy, uint32_t rgb, float w, float a, bool round) override { c.polyline(xy, rgb, w, a, round); }
    void polygon(const std::vector<float>& xy, uint32_t rgb, float a) override { c.polygon(xy, rgb, a); }
    void circle(float x, float y, float r, uint32_t rgb, float a) override { c.circle(x, y, r, rgb, a); }
    void ellipse(float x, float y, float rx, float ry, uint32_t rgb, float a) override { c.ellipse(x, y, rx, ry, rgb, a); }
    void ellipseOutline(float x, float y, float rx, float ry, uint32_t rgb, float w, float a) override { c.ellipseOutline(x, y, rx, ry, rgb, w, a); }
    void arc(float x, float y, float r, float f, float t, uint32_t rgb, float w, float a, bool round) override { c.arc(x, y, r, f, t, rgb, w, a, round); }
    void linearFill(Rect r, float x0, float y0, float x1, float y1, const Stops& s, float rad) override { c.linearFill(r, x0, y0, x1, y1, s, rad); }
    void radial(float cx, float cy, float rx, float ry, float fx, float fy, const Stops& s) override { c.radial(cx, cy, rx, ry, fx, fy, s); }
    void text(Rect r, const std::wstring& s, float size, uint32_t rgb, bool bold, bool centred) override { c.text(r, s, size, rgb, bold, centred); }
    void image(Rect r, const std::string& name, int frame, int frames) override;
    void pushView(float zx, float zy, float ox, float oy) override { c.pushView(zx, zy, ox, oy); }
    void pushAffine(float a, float b, float cc, float d, float dx, float dy) override { c.pushAffine(a, b, cc, d, dx, dy); }
    void popTransform() override { c.popTransform(); }
    void pushOpacity(float a) override { c.pushOpacity(a); }
    void popOpacity() override { c.popOpacity(); }
    void clip(Rect r) override { c.clip(r); }
    void clipRounded(Rect r, float rad) override { c.clipRounded(r, rad); }
    void unclip() override { c.unclip(); }
};

}
