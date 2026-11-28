// Built without a Skia frame (CanvasSkia.h): the Canvas draws with Direct2D
#include "CanvasSkia.h"

namespace ooidget_ui::skf {

bool available() { return false; }
Frame* create(int, int, bool) { return nullptr; }
void destroy(Frame*) {}
void resize(Frame*, int, int) {}
void matrix(Frame*, const float*, float) {}
void clear(Frame*, uint32_t, float) {}
void rect(Frame*, float, float, float, float, uint32_t, float, float) {}
void strokeRect(Frame*, float, float, float, float, uint32_t, float, float, float) {}
void line(Frame*, float, float, float, float, uint32_t, float, float) {}
void polygon(Frame*, const std::vector<float>&, uint32_t, float) {}
void polyline(Frame*, const std::vector<float>&, uint32_t, float, float, bool) {}
void ellipse(Frame*, float, float, float, float, uint32_t, float) {}
void radial(Frame*, float, float, float, float, float, float, const std::vector<Stop>&) {}
void linear(Frame*, float, float, float, float, float, float, float, float, const std::vector<Stop>&, float) {}
void polygonLinear(Frame*, const std::vector<float>&, float, float, float, float, const std::vector<Stop>&) {}
void strokePolygon(Frame*, const std::vector<float>&, uint32_t, float, float, bool) {}
void strokeEllipse(Frame*, float, float, float, float, uint32_t, float, float) {}
void arc(Frame*, float, float, float, float, float, uint32_t, float, float, bool) {}
void dashedRect(Frame*, float, float, float, float, uint32_t, float, float, float, float, float, float) {}
void clipRect(Frame*, float, float, float, float, bool) {}
void clipRounded(Frame*, float, float, float, float, float) {}
void clipPath(Frame*, const std::vector<float>&) {}
void layer(Frame*, float, const float*) {}
void group(Frame*, int, const float*) {}
void backdrop(Frame*, const std::vector<float>&, float, const float*, float, float) {}
void filterGroup(Frame*, float, const float*, const std::vector<float>&) {}
void pop(Frame*) {}
void reset(Frame*) {}
bool drawKept(Frame*, const std::wstring&, uint64_t) { return false; }
void beginKept(Frame*) {}
void endKept(Frame*, const std::wstring&, uint64_t, bool) {}
void devicePixels(Frame*, int, int, int, int, const uint32_t*) {}
void image(Frame*, const uint32_t*, int, int, float, float, float, float, float, bool) {}
void imagePart(Frame*, const uint32_t*, int, int, float, float, float, float, float, float, float, float, float, bool) {}
void pattern(Frame*, const uint32_t*, int, float, float, float, float, float, float, float, float) {}
std::shared_ptr<FileTypeface> loadFileTypeface(const void*, size_t) { return {}; }
void addFontFile(const std::wstring&) {}
void addFontData(const void*, size_t, const std::vector<std::wstring>&) {}
void defaultFamily(const std::wstring&) {}
void text(Frame*, const Font&, std::wstring_view, float, float, uint32_t, float, bool) {}
float advance(const Font&, std::wstring_view) { return 0; }
void read(Frame*, std::vector<uint32_t>&, unsigned&, unsigned&) {}
const uint32_t* pixels(Frame*, unsigned&, unsigned&) { return nullptr; }

}
