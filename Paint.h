#pragma once
// Painters: JS that draws with ooidget_ui::Canvas's own calls - a layer { "paint": name }, its source the widget's
// "painters": { name: "(g, box, s, layer) => { g.fill([x, y, w, h], '#ff0000') ... }" } - in the layer's box, its units.
// The same source draws on the web (ooidget-web: as SVG). Natively it runs in the widget's QuickJS: g records each call,
// and the calls are replayed here on the Canvas. Colours: "#rgb", "#rrggbb" or 0xRRGGBB; rects [x, y, w, h]; gradient
// stops [[position, colour, alpha], ...]. The calls: fill, outline, line, polyline, polygon, circle, ellipse,
// ellipseOutline, arc, linearFill, radial, text, image, pushView, pushAffine, popTransform, pushOpacity, popOpacity,
// clip, clipRounded, unclip.
#include "Canvas.h"
#include "PaintScript.h"
#include "PaintTarget.h"
#include <nlohmann/json.hpp>
#include <functional>
#include <string>
#include <vector>

namespace ooidget_ui {

// the calls replayed on c (in its current transform); pictures by name from asset; the transforms, opacities and clips
// it left open closed
void paintCalls(Canvas& c, const nlohmann::json& calls, const std::function<const std::vector<unsigned char>*(const std::string&)>& asset = nullptr);
void paintCalls(PaintTarget& t, const nlohmann::json& calls);   // (on either target: the Canvas, or Skia)

// A painter compiled to C++ (tools/paintc.mjs): it draws straight on its target - the same pixels as its source run in
// QuickJS, at native speed. Known by its exact source: a painter changed is interpreted again until compiled again.
using AssetFn = std::function<const std::vector<unsigned char>*(const std::string&)>;
using NativePainter = void (*)(PaintTarget& t, const nlohmann::json& box, const nlohmann::json& s, const nlohmann::json& layer);
// this program's own (an app's compiled painters register here at start: the generated registerPainters())
void registerPainter(const std::string& source, NativePainter fn);
NativePainter nativePainter(const std::string& source);

}
