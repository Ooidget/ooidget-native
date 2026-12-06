#include "Canvas.h"
#if OOIDGET_UI_GL
#include "compat/d2dshim_gl.h"
#endif
#include "BackdropFilter.h"
#include "Blend.h"
#include "CanvasSkia.h"
#include "GlyphInk.h"
#include "TextDefaults.h"
#include "Trace.h"
#include <hb.h>
#include <hb-ot.h>
#include <chrono>
#include <filesystem>
#include <cstdio>
#include <atomic>
#include <set>
#include <deque>
#include <thread>
#include <tuple>
#include <condition_variable>
#include <mutex>
#include <intrin.h>
#include "Assets.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <shlwapi.h>
#include <wincodec.h>
#include <d2d1effects.h>
#include <numbers>
#ifdef _WIN32
#include <regex>
#endif
#pragma comment(lib, "dxguid.lib")   // (CLSID_D2D1GaussianBlur)

namespace ooidget_ui {
static D2D1_RECT_F native(Rect r) { return D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h); }
D2D1_RECT_F Canvas::snapped(Rect r) const
{
    auto sn = [&](float v) { return std::round(v * scale) / scale; };
    float x0 = sn(r.x), y0 = sn(r.y), x1 = sn(r.x + r.w), y1 = sn(r.y + r.h);
    if (x1 <= x0) x1 = x0 + 1 / scale;
    if (y1 <= y0) y1 = y0 + 1 / scale;
    return D2D1::RectF(x0, y0, x1, y1);
}
namespace {
// Adds the time until the end of the scope to a primitive's total (only while profiling; nested calls count in both).
struct ProfTick {
    Canvas& c;
    int k;
    LARGE_INTEGER t0{};
    ProfTick(Canvas& cv, int kind) : c(cv), k(kind)
    {
        if (c.profiling) QueryPerformanceCounter(&t0);
    }
    ~ProfTick()
    {
        if (!c.profiling) return;
        LARGE_INTEGER t, f;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&f);
        c.profMs[k] += (double)(t.QuadPart - t0.QuadPart) * 1000 / f.QuadPart;
        ++c.profCalls[k];
    }
};
// (a view turned or skewed: no rows and columns of device pixels for a picture to land on)
bool turned(const D2D1_MATRIX_3X2_F& m) { return std::abs(m._12) > 1e-4f || std::abs(m._21) > 1e-4f; }
// (a view neither turned nor skewed: the same test the other way round)
bool upright(const D2D1_MATRIX_3X2_F& m) { return std::abs(m._12) < 1e-4f && std::abs(m._21) < 1e-4f; }
// (a picture W x H device pixels that cannot be made: none, or past what a bitmap holds)
bool unmakeable(UINT W, UINT H) { return !W || !H || W > 8192 || H > 8192; }
// (a premultiplied BGRA bitmap's properties - a picture made from pixels, or drawn into with options' TARGET)
D2D1_BITMAP_PROPERTIES1 premultiplied(D2D1_BITMAP_OPTIONS options, float dpiX, float dpiY)
{ return D2D1::BitmapProperties1(options, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY); }
// (the family a text format names)
std::wstring familyName(IDWriteTextFormat* f)
{
    std::wstring fam(f->GetFontFamilyNameLength() + 1, L'\0');
    f->GetFontFamilyName(fam.data(), (UINT32)fam.size());
    fam.resize(fam.size() - 1);
    return fam;
}
// (a family's name in UTF-8, as the font outlines know it - GlyphInk.h; empty when it does not fit 256 bytes)
std::string utf8Name(const std::wstring& family)
{
    char u8[256];
    const int n = WideCharToMultiByte(CP_UTF8, 0, family.c_str(), (int)family.size(), u8, sizeof u8, nullptr, nullptr);
    return n > 0 ? std::string(u8, n) : std::string();
}
std::vector<unsigned char> readFontBytes(const std::wstring& path)
{
    const std::unique_ptr<FILE, decltype(&fclose)> file(_wfopen(path.c_str(), L"rb"), fclose);
    if (!file) return {};
    std::vector<unsigned char> bytes;
    unsigned char buf[65536];
    size_t got;
    while ((got = fread(buf, 1, sizeof buf, file.get())) > 0) bytes.insert(bytes.end(), buf, buf + got);
    return ferror(file.get()) ? std::vector<unsigned char>() : std::move(bytes);
}
}
bool Canvas::initialise(HWND hwnd)
{
    window = hwnd;
    // (OOIDGET_UI_SOFTWARE=1: drawn on the CPU from the start (WARP) - no graphics card, nothing compiled for one: a window
    //  whose pictures are baked shows at once whatever the GPU, and leaves it to others)
    if (const char* s = std::getenv("OOIDGET_UI_SOFTWARE"); s && *s && *s != '0') software = true;
    return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) && initialiseText() && createTarget();
}
bool Canvas::ensureTextFactory() { return fonts || SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(fonts.GetAddressOf()))); }
bool Canvas::initialiseText() { return ensureTextFactory() && (loadFonts(), true); }
Canvas::~Canvas()
{
    if (skFrame) skf::destroy(skFrame);
#ifdef _WIN32
    if (fontLoader) fonts->UnregisterFontFileLoader(fontLoader.Get());
#endif
}
bool Canvas::readBitmap(ID2D1Bitmap1* bitmap, std::vector<uint32_t>& px, unsigned& w, unsigned& h)
{
    if (!bitmap || !target) return false;
    const D2D1_SIZE_U size = bitmap->GetPixelSize();
    float dx = 96, dy = 96;
    bitmap->GetDpi(&dx, &dy);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpu;
    D2D1_MAPPED_RECT mapped{};
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, bitmap->GetPixelFormat(), dx, dy);
    if (FAILED(target->CreateBitmap(size, nullptr, 0, props, cpu.GetAddressOf())) || FAILED(cpu->CopyFromBitmap(nullptr, bitmap, nullptr)) || FAILED(cpu->Map(D2D1_MAP_OPTIONS_READ, &mapped)))
        return false;
    w = size.width;
    h = size.height;
    px.resize((size_t)w * h);
    for (unsigned y = 0; y < h; ++y) std::memcpy(px.data() + (size_t)y * w, mapped.bits + (size_t)y * mapped.pitch, (size_t)w * 4);
    cpu->Unmap();
    return true;
}
void Canvas::drawBitmap(ID2D1Bitmap1* bitmap, const D2D1_RECT_F& dest, float alpha, D2D1_INTERPOLATION_MODE mode, const D2D1_RECT_F* src)
{
    if (!bitmap) return;
    if (!sk()) {
        target->DrawBitmap(bitmap, dest, alpha, mode, src, nullptr);
        return;
    }
    wchar_t k[40];
    swprintf_s(k, L"bmp|%p", (void*)bitmap);
    const SkPixels* px = skRead(k, bitmap, bitmapGen[bitmap]);
    if (!px) return;
    skSync();
    const bool smooth = mode != D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
    if (src)
        skf::imagePart(skFrame, px->px.data(), (int)px->w, (int)px->h, src->left, src->top, src->right - src->left, src->bottom - src->top, dest.left, dest.top, dest.right - dest.left,
                       dest.bottom - dest.top, alpha, smooth);
    else skf::image(skFrame, px->px.data(), (int)px->w, (int)px->h, dest.left, dest.top, dest.right - dest.left, dest.bottom - dest.top, alpha, smooth);
}
const Canvas::SkPixels* Canvas::skRead(const std::wstring& key, ID2D1Bitmap1* bitmap, uint64_t painted)
{
    auto& k = skPixels[key];
    k.frame = frameNo;
    if (k.bitmap != bitmap || k.painted != painted || k.px.empty()) {
        if (!readBitmap(bitmap, k.px, k.w, k.h)) {
            skPixels.erase(key);
            return nullptr;
        }
        k.bitmap = bitmap;
        k.painted = painted;
    }
    return &k;
}
void Canvas::skSync()
{
    D2D1_MATRIX_3X2_F m;
    target->GetTransform(&m);
    const float v[6] = { m._11, m._12, m._21, m._22, m._31, m._32 };
    skf::matrix(skFrame, v, scale);
}
bool Canvas::initialiseOffscreen(unsigned w, unsigned h, float dpi, bool alpha)
{
    offAlpha = alpha;
    offscreen = true;
    offW = std::max(1u, w);
    offH = std::max(1u, h);
    offDpi = dpi;
    if ((skiaFrame || std::getenv("OOIDGET_SKIA_FRAME")) && skf::available() && !skFrame)
        skFrame = skf::create((int)offW, (int)offH, alpha);   // (OOIDGET_SKIA_FRAME: every offscreen canvas's, to try it)
    return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())) && initialiseText() && createTarget();
}
bool Canvas::resizeOffscreen(unsigned w, unsigned h)
{
    if (!offscreen) return false;
    w = std::max(1u, w);
    h = std::max(1u, h);
    if (w == offW && h == offH && output) return true;
    offW = w;
    offH = h;
    if (skFrame) skf::resize(skFrame, (int)w, (int)h);
    if (!target) return createTarget();
    target->SetTarget(nullptr);
    output.Reset();
    return attachOffscreen();
}
bool Canvas::attachOffscreen()
{   // (the picture drawn into: a target bitmap, not a swap chain's buffer)
    const auto props =
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, offAlpha ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE), offDpi, offDpi);
    if (FAILED(target->CreateBitmap(D2D1::SizeU(offW, offH), nullptr, 0, props, output.ReleaseAndGetAddressOf()))) return false;
    const float dpi = offDpi * uiZoom;
    target->SetTarget(output.Get());
    target->SetDpi(dpi, dpi);
    scale = dpi / 96.f;
    target->SetTextAntialiasMode(grayText || offAlpha ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);   // (over transparent: no ClearType)
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    return true;
}
void Canvas::loadFonts()
{
    Microsoft::WRL::ComPtr<IDWriteFactory5> f5;
    if (FAILED(fonts.As(&f5))) return;
    Microsoft::WRL::ComPtr<IDWriteFontSetBuilder1> builder;
    if (FAILED(f5->CreateFontSetBuilder(&builder))) return;
    // The app's built-in faces (Assets.h), read from its resources, not from files beside it - each known by the family its
    // own file names (its name table): the interface's (uiFace, what text is drawn in by default), a display face's
    // (displayFace), the handwritten labels'. Their outlines measured too (GlyphInk.h), as on the page.
    const auto inter = assets::font();
    if (inter.empty()) return;
    if (!ensureFontLoader(f5.Get())) return;
    const std::wstring ui = addFaces(builder.Get(), inter);
    if (ui.empty()) return;
    Microsoft::WRL::ComPtr<IDWriteFontSet> set;
    if (FAILED(builder->CreateFontSet(&set)) || !collectFaces(f5.Get(), set.Get())) return;
    skf::defaultFamily(ui);   // (a family not here: the interface's face, natively as on the page - never the system's substitute)
    if (hasFace(ui)) uiFamily = ui;
    // (a name the collection does not answer to: the UI keeps Segoe UI - uiFamily unchanged - but the collection stays for the built-in faces)
}
bool Canvas::ensureFontLoader(IDWriteFactory5* f5)
{
    if (fontLoader) return true;
    if (SUCCEEDED(f5->CreateInMemoryFontFileLoader(&fontLoader)) && SUCCEEDED(fonts->RegisterFontFileLoader(fontLoader.Get()))) return true;
    fontLoader.Reset();
    return false;
}
// loadFonts' faces added to the set being built: the interface's (inter), the labels', the display face's and the font files
// a document named. The interface's family back, "" when it could not be added (and nothing after it is).
std::wstring Canvas::addFaces(IDWriteFontSetBuilder1* builder, std::string_view inter)
{
    const auto builtIn = [&](std::string_view bytes) {
        std::vector<unsigned char> copy(bytes.begin(), bytes.end());
        const std::string family = ooidget::FontOutlines::files().add(std::move(copy));
        skf::addFontData(bytes.data(), bytes.size());   // (the Skia frame's faces: the same, by their own names)
        Microsoft::WRL::ComPtr<IDWriteFontFile> file;
        const bool added = SUCCEEDED(fontLoader->CreateInMemoryFontFileReference(fonts.Get(), bytes.data(), (UINT32)bytes.size(), nullptr, &file)) && SUCCEEDED(builder->AddFontFile(file.Get()));
        std::wstring out(added ? family.size() : 0, L' ');
        if (!out.empty()) out.resize((size_t)MultiByteToWideChar(CP_UTF8, 0, family.data(), (int)family.size(), out.data(), (int)out.size()));
        return out;
    };
    const std::wstring ui = builtIn(inter);
    if (ui.empty()) return ui;
    if (const auto hand = assets::labelFont(); !hand.empty()) builtIn(hand);
    displayFamily.clear();
    if (const auto disp = assets::displayFont(); !disp.empty()) displayFamily = builtIn(disp);
    for (const auto& path : fontFiles) {   // (font files a document named)
        Microsoft::WRL::ComPtr<IDWriteFontFile> f4;
        if (SUCCEEDED(fonts->CreateFontFileReference(path.c_str(), nullptr, &f4))) builder->AddFontFile(f4.Get());
        skf::addFontFile(path);
    }
    return ui;
}
// The set made the built-in collection (uiFonts); false, and none, when it could not be.
bool Canvas::collectFaces(IDWriteFactory5* f5, IDWriteFontSet* set)
{
    // (the typographic model, as the web's: a variable face one family - "Inter Variable", its axes all there - not its
    // named instances, each pinned to its own optical size)
#ifdef _WIN32
    Microsoft::WRL::ComPtr<IDWriteFactory6> f6;
    Microsoft::WRL::ComPtr<IDWriteFontCollection2> typo;
    if (SUCCEEDED(fonts.As(&f6)) && SUCCEEDED(f6->CreateFontCollectionFromFontSet(set, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &typo))) {
        uiFonts = typo;
        uiTypographic = true;
        return true;
    }
#endif
    if (FAILED(f5->CreateFontCollectionFromFontSet(set, &uiFonts))) {
        uiFonts.Reset();
        return false;
    }
    return true;
}
Canvas::LineMetrics Canvas::lineMetrics(float size, bool bold)
{
    LineMetrics out;
    out.baseline = size * .8f;
    out.height = size * 1.2f;
    out.cap = size * .7f;   // (fallbacks)
    IDWriteTextFormat* f = format(size, bold, false);
    if (!f) return out;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (SUCCEEDED(fonts->CreateTextLayout(L"0", 1, f, 1000, 1000, &layout))) {
        DWRITE_LINE_METRICS lm{};
        UINT32 n = 0;
        if (SUCCEEDED(layout->GetLineMetrics(&lm, 1, &n)) && n) {
            out.baseline = lm.baseline;
            out.height = lm.height;
        }
    }
    out.central = out.baseline - out.height / 2;   // (without the face's own metrics: the line's middle)
#ifndef _WIN32
    float a = 0, d = 0;
    if (layout && layout->faceMetrics(&a, &d)) out.central = (a - d) / 2;   // (CoreText's ascent and descent: Chrome's fontBoundingBox)
#endif
#ifdef _WIN32
    faceMetrics(f, size, out);
#endif
    // (a face whose file is here: its cap height from its outlines - GlyphInk.h - the page's number too)
    const int weight = fontWeight(bold);
    if (const FontAlias* alias = selectedAlias(weight)) {
        if (const auto cap = alias->outlines->capHeight({}, size, weight)) out.cap = *cap;
    } else if (const auto cap = ooidget::FontOutlines::files().capHeight(utf8Name(familyName(f)), size, weight)) {
        out.cap = *cap;
    }
    return out;
}
#ifdef _WIN32
// lineMetrics' cap height and central baseline from the face's own metrics, where its collection finds it
void Canvas::faceMetrics(IDWriteTextFormat* f, float size, LineMetrics& out)
{
    Microsoft::WRL::ComPtr<IDWriteFontCollection> col;
    f->GetFontCollection(&col);
    if (!col) fonts->GetSystemFontCollection(&col);
    const std::wstring fam = familyName(f);
    UINT32 at = 0;
    BOOL has = FALSE;
    Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
    Microsoft::WRL::ComPtr<IDWriteFont> font;
    if (col && SUCCEEDED(col->FindFamilyName(fam.c_str(), &at, &has)) && has && SUCCEEDED(col->GetFontFamily(at, &family)) &&
        SUCCEEDED(family->GetFirstMatchingFont(f->GetFontWeight(), f->GetFontStretch(), f->GetFontStyle(), &font))) {
        DWRITE_FONT_METRICS m{};
        font->GetMetrics(&m);
        if (m.designUnitsPerEm) {
            out.cap = m.capHeight * size / m.designUnitsPerEm;
            out.central = ((float)m.ascent - (float)m.descent) / 2 * size / m.designUnitsPerEm;
        }
    }
}
#endif
float Canvas::opticalShift(float size, bool bold)
{
    const LineMetrics m = lineMetrics(size, bold);
    return m.cap / 2 + m.height / 2 - m.baseline;   // (the line box centred puts the baseline at the middle + baseline - height / 2; the caps' middle there instead)
}
Canvas::Ink Canvas::ink(std::wstring_view s, float size, bool bold)
{
    Ink out;
    // (a face from a font file: its outlines' numbers, the page's too - GlyphInk.h. The program's files are named by family
    // and weight alone: an italic of theirs is measured as drawn)
    const int weight = fontWeight(bold);
    const FontAlias* alias = familyOverride.empty() ? nullptr : selectedAlias(weight);
    if (s.size() == 1 && !familyOverride.empty() && stretchOverride == 0 && axesOverride.empty() && (alias || !italicOverride)) {
        const auto& files = alias ? *alias->outlines : ooidget::FontOutlines::files();
        const auto family = alias ? std::string() : utf8Name(familyOverride);
        if (const auto i = files.ink(family, (char32_t)s[0], size, weight)) return { i->left, i->right, i->advance };
    }
    IDWriteTextFormat* f = format(size, bold, false);
    if (!f) return out;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(fonts->CreateTextLayout(s.data(), (UINT32)s.size(), f, 10000, 10000, &layout))) return out;
    DWRITE_TEXT_METRICS tm{};
    layout->GetMetrics(&tm);
    out.advance = tm.widthIncludingTrailingWhitespace;
    layout->SetMaxWidth(out.advance);   // (overhangs: the ink past the layout's box - its box the advance)
    DWRITE_OVERHANG_METRICS ov{};
    layout->GetOverhangMetrics(&ov);
    out.left = -ov.left;
    out.right = out.advance + ov.right;
    return out;
}
bool Canvas::addFontFile(const std::wstring& path)
{
    for (const auto& p : fontFiles)
        if (p == path) return true;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    fontFiles.push_back(path);
    styles.clear();
    ++fontGen;
    if (fonts) loadFonts();
    ooidget::FontOutlines::files().add(readFontBytes(path));   // (its glyphs measured as on the page)
    return true;   // (the collection rebuilt; text formats made again)
}
bool Canvas::FontAlias::identifyFace()
{
#ifdef _WIN32
    // Use the collection's own names and style; asking for normal can select a different face or simulate a style.
    Microsoft::WRL::ComPtr<IDWriteFontFamily> group;
    Microsoft::WRL::ComPtr<IDWriteLocalizedStrings> names;
    Microsoft::WRL::ComPtr<IDWriteFont> face;
    UINT32 length = 0;
    IDWriteFontCollection* from = collection.Get();
    if (FAILED(from->GetFontFamily(0, &group)) || FAILED(group->GetFamilyNames(&names)) || FAILED(names->GetStringLength(0, &length)) || FAILED(group->GetFont(0, &face))) return false;
    family.resize(length + 1);
    if (FAILED(names->GetString(0, family.data(), length + 1))) return false;
    family.resize(length);
    style = face->GetStyle();
#else
    if (collection->families.empty()) return false;
    family = collection->families.front();
#endif
    return !family.empty();
}
bool Canvas::FontAlias::readTraits(const std::vector<unsigned char>& bytes)
{
    if (bytes.empty() || bytes.size() > UINT32_MAX) return false;
    const std::unique_ptr<hb_blob_t, decltype(&hb_blob_destroy)> blob(hb_blob_create(reinterpret_cast<const char*>(bytes.data()), (unsigned)bytes.size(), HB_MEMORY_MODE_READONLY, nullptr, nullptr),
                                                                      hb_blob_destroy);
    if (hb_face_count(blob.get()) != 1) return false;
    const std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)> face(hb_face_create(blob.get(), 0), hb_face_destroy);
    if (!hb_face_get_glyph_count(face.get())) return false;
    const std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)> font(hb_font_create(face.get()), hb_font_destroy);
    hb_ot_var_axis_info_t axis;
    if (hb_ot_var_find_axis_info(face.get(), HB_STYLE_TAG_WEIGHT, &axis)) {
        minWeight = (int)axis.min_value;
        maxWeight = (int)axis.max_value;
    } else {
        minWeight = maxWeight = (int)hb_style_get_value(font.get(), HB_STYLE_TAG_WEIGHT);
    }
#ifndef _WIN32
    if (hb_style_get_value(font.get(), HB_STYLE_TAG_ITALIC) > 0) style = DWRITE_FONT_STYLE_ITALIC;
    else if (hb_style_get_value(font.get(), HB_STYLE_TAG_SLANT_ANGLE) != 0) style = DWRITE_FONT_STYLE_OBLIQUE;
#endif
    return true;
}
bool Canvas::FontAlias::sameStyle(const FontAlias& other) const { return style == other.style && minWeight == other.minWeight && maxWeight == other.maxWeight; }
int Canvas::FontAlias::nearestWeight(int weight) const { return std::clamp(weight, minWeight, maxWeight); }
bool Canvas::loadFontAlias(FontAlias& entry)
{
    auto bytes = readFontBytes(entry.path);
    if (!entry.readTraits(bytes) || !ensureTextFactory()) return false;
    // Keep one face per collection so neither the platform nor another alias can substitute a same-named file.
    Microsoft::WRL::ComPtr<IDWriteFactory5> f5;
    Microsoft::WRL::ComPtr<IDWriteFontFile> file;
    Microsoft::WRL::ComPtr<IDWriteFontSetBuilder1> builder;
    Microsoft::WRL::ComPtr<IDWriteFontSet> set;
    // A null owner makes DirectWrite copy the bytes (CreateInMemoryFontFileReference: "If this parameter is NULL, the
    // method makes a copy of the font data"); both shims also copy them into the file.
    if (FAILED(fonts.As(&f5)) || !ensureFontLoader(f5.Get()) || FAILED(fontLoader->CreateInMemoryFontFileReference(fonts.Get(), bytes.data(), (UINT32)bytes.size(), nullptr, &file)) ||
        FAILED(f5->CreateFontSetBuilder(&builder)) || FAILED(builder->AddFontFile(file.Get())) || FAILED(builder->CreateFontSet(&set)) ||
        FAILED(f5->CreateFontCollectionFromFontSet(set.Get(), &entry.collection)) || !entry.identifyFace())
        return false;
    if (skf::available() && !(entry.skia = skf::loadFileTypeface(bytes.data(), bytes.size()))) return false;
    // Keep the selected file's outlines, not the embedded family's first registered face.
    // The collection has its own copy, so moving these bytes does not affect cached layouts.
    entry.outlines = std::make_shared<ooidget::FontOutlines>();
    return entry.outlines->add({}, std::move(bytes));
}
bool Canvas::addFontFile(const std::wstring& path, const std::wstring& alias)
{
    if (alias.empty() || path.empty()) return false;
    if (const auto it = fontAliases.find(alias); it != fontAliases.end())
        if (std::any_of(it->second.begin(), it->second.end(), [&](const FontAlias& entry) { return entry.path == path; })) return true;
    FontAlias entry;
    entry.path = path;
    if (!loadFontAlias(entry)) return false;
    auto& faces = fontAliases[alias];
    const auto previous = std::find_if(faces.begin(), faces.end(), [&](const FontAlias& face) { return entry.sameStyle(face); });
    if (previous != faces.end()) *previous = std::move(entry);
    else faces.push_back(std::move(entry));
    styles.clear();
    ++fontGen;
    return true;
}
int Canvas::fontWeight(bool bold) const { return weightOverride ? weightOverride : bold ? ooidget::render::boldWeight : ooidget::render::normalWeight; }
const Canvas::FontAlias* Canvas::fontAlias(const std::wstring& name, int weight) const
{
    const auto it = fontAliases.find(name);
    if (it == fontAliases.end()) return nullptr;
    const auto rank = [&](const FontAlias& face) {
        // The slant asked first (upright faces unless italic); an exact static face then takes precedence over a variable range
        // covering the same weight.
        return std::tuple((face.style != DWRITE_FONT_STYLE_NORMAL) != italicOverride, std::abs((int64_t)weight - face.nearestWeight(weight)), face.maxWeight - face.minWeight);
    };
    const auto& faces = it->second;
    return &*std::min_element(faces.begin(), faces.end(), [&](const FontAlias& a, const FontAlias& b) { return rank(a) < rank(b); });
}
const Canvas::FontAlias* Canvas::selectedAlias(int weight) const { return fontAliases.empty() ? nullptr : fontAlias(firstFace(familyOverride), weight); }
bool Canvas::hasFace(const std::wstring& family) const
{
    if (fontAliases.contains(family)) return true;
    UINT32 at = 0;
    BOOL has = FALSE;
    return uiFonts && SUCCEEDED(uiFonts->FindFamilyName(family.c_str(), &at, &has)) && has;
}
bool Canvas::createTarget()
{
    images.clear();
    kept.Reset();
    dust.clear();
    oldKept.Reset();
    oldDust.clear();
    grainBatch.Reset();
    glowBatch.Reset();
    glowDot.Reset();   // device-bound; reloaded lazily on the new target
    glowCache = SoftGlow{};
    gradients.clear();
    sprites.clear();
    blurScratch.Reset();
    blurScratchW = blurScratchH = 0;
    blurFx.Reset();
    shadowFx.Reset();
    gpuPassState.reset();
    deviceLost();   // (and an app's own: deviceLost)
    RECT r{};
    if (!offscreen) GetClientRect(window, &r);
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi;
    if (!createDevice(dxgi)) return false;
    if (offscreen) return attachOffscreen() && SUCCEEDED(target->CreateSolidColorBrush(D2D1::ColorF(0xffffff), brush.GetAddressOf()));
    if (!createSwapChain(dxgi.Get(), r) || !attachSurface()) return false;
    return SUCCEEDED(target->CreateSolidColorBrush(D2D1::ColorF(0xffffff), brush.GetAddressOf()));
}
// createTarget's device: the graphics card's (or WARP, the software renderer's), its Direct2D device and the contexts drawn
// with - the frame's and the sprites'
bool Canvas::createDevice(Microsoft::WRL::ComPtr<IDXGIDevice>& dxgi)
{
    auto flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    auto result = software ? E_FAIL : D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, gpu.ReleaseAndGetAddressOf(), nullptr, nullptr);
    if (FAILED(result)) result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, gpu.ReleaseAndGetAddressOf(), nullptr, nullptr);
    if (FAILED(result)) return false;
    if (FAILED(gpu.As(&dxgi))) return false;
    Microsoft::WRL::ComPtr<ID2D1Device> device;
    if (FAILED(factory->CreateDevice(dxgi.Get(), device.GetAddressOf()))) return false;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> context;
    if (FAILED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.GetAddressOf())) || FAILED(context.As(&target))) return false;
    d2dDevice = device;
    spriteContext.Reset();
    blurContext.Reset();
    groups.clear();
    groupDepth = 0;
    {
        Microsoft::WRL::ComPtr<ID2D1DeviceContext> sc;
        if (SUCCEEDED(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, sc.GetAddressOf()))) sc.As(&spriteContext);
    }
    return true;
}
// createTarget's swap chain for the window, r its client area
bool Canvas::createSwapChain(IDXGIDevice* dxgi, const RECT& r)
{
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    if (FAILED(dxgi->GetAdapter(adapter.GetAddressOf()))) return false;
    Microsoft::WRL::ComPtr<IDXGIFactory2> dxgiFactory;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(dxgiFactory.GetAddressOf())))) return false;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = std::max(1L, r.right);
    desc.Height = std::max(1L, r.bottom);
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 1;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    desc.Scaling = DXGI_SCALING_STRETCH;   // blt model: keeps native child inputs visible
#ifdef _WIN32
    if (composition) {
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        if (SUCCEEDED(dxgiFactory->CreateSwapChainForComposition(gpu.Get(), &desc, nullptr, swapchain.ReleaseAndGetAddressOf())) && composeWindow(dxgi)) return true;
        compositionVisual.Reset();
        compositionTarget.Reset();
        compositor.Reset();
        composition = false;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        desc.BufferCount = 1;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    }
#endif
    if (flip) {
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    }
    if (FAILED(dxgiFactory->CreateSwapChainForHwnd(gpu.Get(), window, &desc, nullptr, nullptr, swapchain.ReleaseAndGetAddressOf()))) return false;
    dxgiFactory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    return true;
}
#ifdef _WIN32
bool Canvas::composeWindow(IDXGIDevice* dxgi)
{
    return SUCCEEDED(DCompositionCreateDevice(dxgi, IID_PPV_ARGS(compositor.ReleaseAndGetAddressOf()))) &&
           SUCCEEDED(compositor->CreateTargetForHwnd(window, TRUE, compositionTarget.ReleaseAndGetAddressOf())) && SUCCEEDED(compositor->CreateVisual(compositionVisual.ReleaseAndGetAddressOf())) &&
           SUCCEEDED(compositionVisual->SetContent(swapchain.Get())) && SUCCEEDED(compositionTarget->SetRoot(compositionVisual.Get())) && SUCCEEDED(compositor->Commit());
}
#endif
bool Canvas::attachSurface()
{
    Microsoft::WRL::ComPtr<IDXGISurface> surface;
    if (FAILED(swapchain->GetBuffer(0, IID_PPV_ARGS(surface.GetAddressOf())))) return false;
    float dpi = forcedDpi > 0 ? forcedDpi : (float)GetDpiForWindow(window);   // (a UI test may render at a scale of its own)
    auto alpha = D2D1_ALPHA_MODE_IGNORE;
#ifdef _WIN32
    if (composition) alpha = D2D1_ALPHA_MODE_PREMULTIPLIED;
#endif
    auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, alpha), dpi, dpi);
    if (FAILED(target->CreateBitmapFromDxgiSurface(surface.Get(), &props, output.ReleaseAndGetAddressOf()))) return false;
    dpi *= uiZoom;
    target->SetTarget(output.Get());
    target->SetDpi(dpi, dpi);
    scale = dpi / 96.f;
    if (alpha == D2D1_ALPHA_MODE_IGNORE && (skiaFrame || std::getenv("OOIDGET_SKIA_WINDOW")) && skf::available()) {   // (a window's frame drawn by Skia: OOIDGET_SKIA_WINDOW to try it)
        const auto ps = output->GetPixelSize();
        if (!skFrame) skFrame = skf::create((int)ps.width, (int)ps.height, false);
        else skf::resize(skFrame, (int)ps.width, (int)ps.height);
        skShown.Reset();
    }
    target->SetTextAntialiasMode((grayText || alpha != D2D1_ALPHA_MODE_IGNORE) ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    return true;
}
void Canvas::resize(unsigned w, unsigned h)
{
    if (target && w && h) {
        target->SetTarget(nullptr);
        output.Reset();
        if (FAILED(swapchain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0)) || !attachSurface()) releaseTarget();
    }
}
// The target and what is drawn with it let go (made anew by the next begin)
void Canvas::releaseTarget()
{
    icons.clear();
    patterns.clear();
    textures.clear();
    transforms.clear();
    brush.Reset();
    output.Reset();
    target.Reset();
#ifdef _WIN32
    compositionVisual.Reset();
    compositionTarget.Reset();
    compositor.Reset();
#endif
    swapchain.Reset();
    gpu.Reset();
}
bool Canvas::begin()
{
    if (!target || !brush || !output || (!swapchain && !offscreen)) {
        releaseTarget();
        if (!createTarget()) {
            failed(E_FAIL);
            return false;
        }
    }
    moreFrames = false;
    clipLayers.clear();
    skOpacity.clear();
    target->BeginDraw();
    if (skFrame) {
        const auto ps = output->GetPixelSize();
        skf::resize(skFrame, (int)ps.width, (int)ps.height);
        skf::reset(skFrame);
    }
    return true;   // (Direct2D's stack starts empty: so does ours)
}
// A frame that could not be made or shown. Kept failing on the graphics card, drawing goes to the software renderer:
// slower, but on screen (rebuilding the card's device every frame showed nothing and kept the window busy).
void Canvas::failed(long hr)
{
    lastError = hr;
    if (++failures >= kFailLimit && !software) {
        software = true;
        fellBack = true;
        failures = 0;
    }
}
bool Canvas::end()
{
    newSpritesThisFrame = 0;
    newPicturesThisFrame = 0;
    picturesLeft = std::exchange(picturesLeftNow, false);
    asyncMissed = false;   // (a miss drawn directly this frame: nothing provisional carries it into the next)
    asyncUpkeep();
    if (frameNo % 30 == 0 || sprites.size() != spritesAtBudget) budgetSprites();   // (checked as new ones come - an app that paints rarely too)
    if (++frameNo % 120 == 0) trimStale();
    unclipTo(0);   // never an unbalanced frame (it would show nothing)
    if (skFrame && !offscreen) showSkiaFrame();
    auto result = target->EndDraw();
    if (SUCCEEDED(result) && captureNext) captureFrame();
    if (SUCCEEDED(result) && keepFrameNext) keepFrame();
    result = present(result);
    if (FAILED(result)) {
        sprites.clear();
        spriteLatest.clear();
        rasterLatest.clear();
        rasterShownSeq.clear();
        releaseTarget();
        failed(result);
    } else {
        failures = 0;
        ++presented;
    }
    return SUCCEEDED(result);
}
// end()'s stages. The bitmaps' memory kept under its budget: the least recently drawn go first.
void Canvas::budgetSprites()
{
    spritesAtBudget = sprites.size();
    size_t bytes = 0;
    std::vector<std::pair<uint64_t, const std::wstring*>> byAge;
    for (auto& [k, sp] : sprites)
        if (sp.bitmap) {
            const auto sz = sp.bitmap->GetPixelSize();
            bytes += (size_t)sz.width * sz.height * 4;
            byAge.push_back({ sp.frame, &k });
        }
    spriteBytesNow = bytes;
    if (bytes <= spriteBudgetBytes) return;
    std::sort(byAge.begin(), byAge.end());
    std::vector<std::wstring> drop;
    for (auto& [f, k] : byAge) {
        if (bytes <= spriteBudgetBytes * 3 / 4 || f >= frameNo) break;
        auto& sp = sprites[*k];
        const auto sz = sp.bitmap->GetPixelSize();
        bytes -= (size_t)sz.width * sz.height * 4;
        drop.push_back(*k);
    }
    for (auto& k : drop) sprites.erase(k);
    spriteBytesNow = bytes;
    spritesAtBudget = sprites.size();
}
// Shapes not drawn for a while (scrolled past, zoomed away) go; the caches stay bounded.
void Canvas::trimStale()
{
    trimCaches();   // (an app's own caches: its drawings' shapes, its lookups)
    for (auto it = sprites.begin(); it != sprites.end();) it = frameNo - it->second.frame > 600 ? sprites.erase(it) : std::next(it);
    for (auto it = skPixels.begin(); it != skPixels.end();) it = frameNo - it->second.frame > 600 ? skPixels.erase(it) : std::next(it);
    for (auto it = keptGroups.begin(); it != keptGroups.end();) it = frameNo - it->second.frame > 600 ? keptGroups.erase(it) : std::next(it);
    for (auto it = layouts.begin(); it != layouts.end();) it = frameNo - it->second.frame > 600 ? layouts.erase(it) : std::next(it);
    if (gradients.size() > 2048) gradients.clear();
}
// A window's Skia frame: its pixels uploaded and drawn over the whole target, unscaled.
void Canvas::showSkiaFrame()
{
    unsigned w = 0, h = 0;
    const uint32_t* px = skf::pixels(skFrame, w, h);
    if (!px || !w || !h) return;
    if (skShown) {
        const auto sz = skShown->GetPixelSize();
        if (sz.width != w || sz.height != h) skShown.Reset();
    }
    if (!skShown)
        target->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0,
                             D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96 * scale, 96 * scale), skShown.GetAddressOf());
    if (skShown && SUCCEEDED(skShown->CopyFromMemory(nullptr, px, w * 4))) {
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        target->DrawBitmap(skShown.Get(), D2D1::RectF(0, 0, w / scale, h / scale), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    }
}
// The frame drawn, read into `captured` (UI tests): the frame Skia drew, else the target's - read back before Present (a
// discarded buffer is undefined after it).
void Canvas::captureFrame()
{
    captureNext = false;
    if (skFrame) {
        skf::read(skFrame, captured, capturedW, capturedH);
        if (!offAlpha)
            for (auto& p : captured) p |= 0xff000000u;
        return;
    }
    captured.clear();
    capturedW = capturedH = 0;
    const D2D1_SIZE_U size = output->GetPixelSize();
    float dx = 96, dy = 96;
    output->GetDpi(&dx, &dy);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpu;
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                               D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, offAlpha ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE), dx, dy);
    D2D1_MAPPED_RECT mapped{};
    if (FAILED(target->CreateBitmap(size, nullptr, 0, props, cpu.GetAddressOf())) || FAILED(cpu->CopyFromBitmap(nullptr, output.Get(), nullptr)) || FAILED(cpu->Map(D2D1_MAP_OPTIONS_READ, &mapped)))
        return;
    capturedW = size.width;
    capturedH = size.height;
    captured.resize((size_t)capturedW * capturedH);
    for (unsigned y = 0; y < capturedH; ++y) std::memcpy(captured.data() + (size_t)y * capturedW, mapped.bits + (size_t)y * mapped.pitch, (size_t)capturedW * 4);
    if (!offAlpha)
        for (auto& p : captured) p |= 0xff000000u;   // opaque (alpha ignored) - else as drawn, premultiplied
    cpu->Unmap();
}
// The frame, drawn (result: its EndDraw's), shown - a window's; offscreen: nothing to show - and failed as asked (UI tests).
HRESULT Canvas::present(HRESULT result)
{
    lastWindowPresent = S_FALSE;
    lastWindowPresentMs = 0;
    if (SUCCEEDED(result) && swapchain) {
        const auto began = std::chrono::steady_clock::now();
        lastWindowPresent = result = swapchain->Present(1, 0);
        lastWindowPresentMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    }
    if (SUCCEEDED(result) && failNext > 0) {
        --failNext;
        result = DXGI_ERROR_DEVICE_HUNG;
    }
    return result;
}
// The frame, kept (the dissolve's): a dissolve still going handed on as the one before.
void Canvas::keepFrame()
{
    keepFrameNext = false;
    if (!dust.empty() && kept) {
        oldDust = std::move(dust);
        dust.clear();
        oldKept = kept;
        oldRect = dustRect;
        oldFloor = dustFloor;
        oldCell = dustCell;
        oldLast = dustLast;
        oldOffset = dustLast;
    }
    kept.Reset();
    const D2D1_SIZE_U size = output->GetPixelSize();
    float dx = 96, dy = 96;
    output->GetDpi(&dx, &dy);
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), dx, dy);
    if (FAILED(target->CreateBitmap(size, nullptr, 0, props, kept.GetAddressOf())) || FAILED(kept->CopyFromBitmap(nullptr, output.Get(), nullptr))) kept.Reset();
}
void Canvas::colour(uint32_t c, float a) { brush->SetColor(D2D1::ColorF(c, a)); }
bool Canvas::textGray(bool on)
{
    const bool was = grayText;
    grayText = on || grayAlways;
    on = on || grayAlways || inSprite || offAlpha;   // (over transparent - a picture being made, an offscreen with alpha: grey whatever is asked, ClearType needs what is under it)
#ifdef _WIN32
    // A composited window also has a premultiplied surface, even when drawing live text.
    on = on || windowComposition();
#endif
    if (target) target->SetTextAntialiasMode(on ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    IDWriteRenderingParams* params = textParams(on);
    for (auto* dc : { target.Get(), spriteContext.Get() })
        if (dc) dc->SetTextRenderingParams(params);
    return was;
}
// textGray's rendering parameters, grey or ClearType: made once each (and kept for every canvas)
IDWriteRenderingParams* Canvas::textParams(bool gray)
{
    if (gray) {
        // (grey text drawn the same live and into a transparent picture: set params, no contrast boost - the defaults differ
        // between the two, so cached text would come out heavier. Gamma 1.8, DirectWrite's own: a glyph's weight as Chrome
        // draws it - Segoe UI Variable within the web parity's tolerance light on dark and dark on light; at 1.0 it was thin)
        static Microsoft::WRL::ComPtr<IDWriteRenderingParams> flat;
        if (!flat && fonts) fonts->CreateCustomRenderingParams(1.8f, 0.0f, 0.0f, DWRITE_PIXEL_GEOMETRY_FLAT, DWRITE_RENDERING_MODE_DEFAULT, flat.GetAddressOf());
        return flat.Get();
    }
    static Microsoft::WRL::ComPtr<IDWriteRenderingParams> lcd;
    // (ClearType as Chrome's on Windows: gamma 2.2, full ClearType, RGB stripes - its fringes, against its screenshots, half
    // grey text's difference; the contrast made no difference)
    if (!lcd && fonts) fonts->CreateCustomRenderingParams(2.2f, .5f, 1.f, DWRITE_PIXEL_GEOMETRY_RGB, DWRITE_RENDERING_MODE_DEFAULT, lcd.GetAddressOf());
    return lcd.Get();
}
void Canvas::grayscaleText()
{
    grayAlways = true;
    textGray(true);
}   // (all its text grey from now on, whatever a layer asks)
ID2D1LinearGradientBrush* Canvas::linear(const D2D1_GRADIENT_STOP* stops, int count, D2D1_POINT_2F from, D2D1_POINT_2F to)
{
    std::string key(reinterpret_cast<const char*>(stops), sizeof(D2D1_GRADIENT_STOP) * (size_t)count);
    auto& g = gradients[key];
    if (!g) {
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
        if (FAILED(target->CreateGradientStopCollection(stops, (UINT32)count, collection.GetAddressOf())) ||
            FAILED(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(from, to), collection.Get(), g.GetAddressOf()))) {
            gradients.erase(key);
            return nullptr;
        }
    }
    g->SetStartPoint(from);
    g->SetEndPoint(to);
    g->SetOpacity(1);
    return g.Get();
}
bool Canvas::cachedAt(const std::wstring& key, Rect box, const std::function<void()>& paint)
{
    if (sk()) {
        skSync();
        if (!skf::drawKept(skFrame, key, 0)) {
            const bool was = asyncMissed;
            asyncMissed = false;
            skf::beginKept(skFrame);
            paint();
            skf::endKept(skFrame, key, 0, !asyncMissed);
            asyncMissed |= was;
        }
        return true;
    }   // (a Skia picture: its commands kept - not while a bake it waits for is pending)
    return cachedDrawing(key, box, [&](Rect at) {
        pushView(1, at.x - box.x, at.y - box.y);
        paint();
        popTransform();
    });
}
uint64_t Canvas::placedVersion(uint64_t version, Rect box)
{
    for (const float v : { box.x, box.y }) {
        uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        version = (version ^ bits) * 0x100000001b3ull;
    }
    return version;
}
bool Canvas::keptAt(const std::wstring& key, uint64_t version, Rect box, const std::function<void()>& paint, bool opaque)
{
    if (sk()) {
        skSync();
        // (a Skia picture is played back where it was recorded, its commands absolute: kept only while its box is where
        // it was - the same version elsewhere, a part moved by a scroll, is recorded again there. The sprites below are
        // laid down at the box: moved with it)
        version = placedVersion(version, box);
        if (!skf::drawKept(skFrame, key, version)) {
            const bool was = asyncMissed;
            asyncMissed = false;
            skf::beginKept(skFrame);
            paint();
            skf::endKept(skFrame, key, version, !asyncMissed);
            asyncMissed |= was;
        }
        return true;
    }
    spriteOpaque = opaque;
    const bool ok = sprite(
        L"kept|" + key, box,
        [&](Rect at) {
            pushView(1, at.x - box.x, at.y - box.y);
            paint();
            popTransform();
        },
        &version);
    spriteOpaque = false;
    return ok;
}
bool Canvas::cachedDrawing(const std::wstring& key, Rect r, const std::function<void(Rect)>& paint) { return sprite(L"drawing|" + std::to_wstring(key.size()) + L"|" + key, r, paint); }
bool Canvas::readCachedDrawing(const std::wstring& key, Rect r, std::vector<uint32_t>& px, int& W, int& H)
{
    if (!target || r.w <= 0 || r.h <= 0) return false;
    D2D1_MATRIX_3X2_F view;
    target->GetTransform(&view);   // (its size as sprite() made it)
    const float zx = view._11 * scale, zy = view._22 * scale;
    const UINT w = (UINT)std::ceil(r.w * zx), h = (UINT)std::ceil(r.h * zy);
    wchar_t size[32];
    swprintf_s(size, L"|%ux%u", w, h);
    auto it = sprites.find(L"drawing|" + std::to_wstring(key.size()) + L"|" + key + size);
    if (it == sprites.end() || !it->second.bitmap) return false;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpu;
    D2D1_MAPPED_RECT mapped{};
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
    if (FAILED(target->CreateBitmap(D2D1::SizeU(w, h), nullptr, 0, props, cpu.GetAddressOf())) || FAILED(cpu->CopyFromBitmap(nullptr, it->second.bitmap.Get(), nullptr)) ||
        FAILED(cpu->Map(D2D1_MAP_OPTIONS_READ, &mapped)))
        return false;
    px.resize((size_t)w * h);
    for (UINT y = 0; y < h; ++y) std::memcpy(px.data() + (size_t)y * w, mapped.bits + (size_t)y * mapped.pitch, (size_t)w * 4);
    cpu->Unmap();
    W = (int)w;
    H = (int)h;
    return true;
}
// Background bakes: a few worker threads (half the cores, at most 3), a queue of pixel jobs, their results picked up by
// the UI thread on its next frame (bitmaps are made there: Direct2D's resources stay on its thread)
struct Canvas::AsyncBakes {
    struct Job {
        std::wstring key;
        int W, H;
        std::function<void(uint32_t*, int, int)> make;
        std::wstring fam;
        uint64_t seq = 0;
    };   // (seq: its family's count when asked - the newer, the higher)
    std::mutex m;
    std::condition_variable cv;
    std::deque<Job> queue;
    std::set<std::wstring> queued;
    struct Done {
        std::vector<uint32_t> px;
        int W = 0, H = 0;
        uint64_t landed = 0;
        std::wstring fam;
        uint64_t seq = 0;
    };
    std::unordered_map<std::wstring, uint64_t> famSeq;   // (each family's images asked for, counted)
    std::unordered_map<std::wstring, Done> done;
    std::atomic<uint64_t> clock{ 0 };   // (clock: the UI's frame, for the stamps)
    std::vector<std::thread> threads;
    bool stop = false;
    std::atomic<uint64_t> gen{ 0 };
    std::atomic<bool> woken{ false };   // (a frame already asked for since the last one ended: bakes landing together wake it once)
    std::function<void()> ready;
    AsyncBakes()
    {
        const unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 3u);
        for (unsigned i = 0; i < n; ++i)
            threads.emplace_back([this] {
                for (;;) {
                    Job job;
                    {
                        std::unique_lock l(m);
                        cv.wait(l, [this] { return stop || !queue.empty(); });
                        if (stop) return;
                        job = std::move(queue.front());
                        queue.pop_front();
                    }
                    std::vector<uint32_t> px((size_t)job.W * job.H, 0);
                    try {
                        job.make(px.data(), job.W, job.H);
                    } catch (...) {}
                    std::function<void()> r;
                    {
                        std::lock_guard l(m);
                        queued.erase(job.key);
                        done[job.key] = { std::move(px), job.W, job.H, clock.load(), job.fam, job.seq };
                        r = ready;
                    }
                    ++gen;
                    if (r && !woken.exchange(true)) r();
                }
            });
    }
    ~AsyncBakes()
    {
        {
            std::lock_guard l(m);
            stop = true;
        }
        cv.notify_all();
        for (auto& t : threads) t.join();
    }
    // (the rest with m held) Jobs still waiting whose key starts with a or b (an empty one: none) let go - superseded.
    void supersede(const std::wstring& a, const std::wstring& b)
    {
        const auto starts = [](const std::wstring& key, const std::wstring& stem) { return !stem.empty() && key.compare(0, stem.size(), stem) == 0; };
        for (auto q = queue.begin(); q != queue.end();)
            if (starts(q->key, a) || starts(q->key, b)) {
                queued.erase(q->key);
                q = queue.erase(q);
            } else ++q;
    }
    // A job queued, a worker woken for it.
    void enqueue(Job job)
    {
        queued.insert(job.key);
        queue.push_back(std::move(job));
        cv.notify_one();
    }
    // The family's newest landed image newer than the one shown (seq `shown`): taken (into key and newest; key left empty
    // when there is none), and the family's older ones dropped - never shown now.
    void takeNewest(const std::wstring& family, uint64_t shown, std::wstring& key, Done& newest)
    {
        auto best = done.end();
        for (auto it = done.begin(); it != done.end(); ++it)
            if (it->second.fam == family && it->second.seq > shown && (best == done.end() || it->second.seq > best->second.seq)) best = it;
        if (best != done.end()) {
            key = best->first;
            newest = std::move(best->second);
            done.erase(best);
        }
        for (auto it = done.begin(); it != done.end();) it = it->second.fam == family && it->second.seq <= std::max(shown, newest.seq) ? done.erase(it) : std::next(it);
    }
};
void Canvas::asyncUpkeep()
{   // (the bakes' clock; results nobody came back for, after a while, go)
    if (!async) return;
    async->clock = frameNo;
    async->woken = false;
    if (frameNo % 120 == 0)
        for (auto it = pixelsKept.begin(); it != pixelsKept.end();) it = frameNo - it->second.frame > 600 ? pixelsKept.erase(it) : std::next(it);
    if (frameNo % 120 == 0) {
        std::lock_guard l(async->m);
        for (auto it = async->done.begin(); it != async->done.end();) it = frameNo - it->second.landed > 600 ? async->done.erase(it) : std::next(it);
    }
}
size_t Canvas::asyncPending() const
{
    if (!async) return 0;
    std::lock_guard l(async->m);
    return async->queue.size() + async->queued.size();
}
// rasterImageAsync's request through its stages: the image asked for and where it is drawn, then what the bakes gave
struct Canvas::RasterBake {
    const std::wstring& key;
    const std::wstring& family;
    Rect r;
    float alpha, angle;
    D2D1_MATRIX_3X2_F old{};   // (the view it is drawn under)
    UINT W = 0, H = 0;
    std::wstring full;   // (its sprite's key: the image at that size)
    std::vector<uint32_t> px;   // (have: its pixels landed, seq their count in the family)
    bool have = false;
    uint64_t seq = 0;
    std::wstring newestKey;   // (the family's newest landed image, newer than the one shown: shown while this one is made)
    AsyncBakes::Done newest;
};
bool Canvas::rasterImageAsync(const std::wstring& key, Rect r, std::function<void(uint32_t*, int, int)> make, float alpha, float angle, const std::wstring& family)
{
    if (!target || r.w <= 0 || r.h <= 0) return false;
    RasterBake b{ key, family, r, alpha, angle };
    target->GetTransform(&b.old);
    if (turned(b.old) || !rasterSize(b)) return false;
    if (!async) async = std::make_shared<AsyncBakes>();
    {
        std::lock_guard l(async->m);
        async->ready = onAsyncReady;
    }
    auto& sp = sprites[b.full];
    sp.frame = frameNo;
    if (!sp.bitmap) {
        rasterTake(b, std::move(make));
        if (!b.have) return rasterStandIn(b);
        if (!rasterAdopt(b, sp)) return false;
    }
    drawTurned(sp.bitmap.Get(), r, alpha, angle, b.old);
    return true;
}
// rasterImageAsync's stages. Its pixel size (W x H) and its sprite's key; false: none that can be made.
bool Canvas::rasterSize(RasterBake& b) const
{
    const float zx = std::abs(b.old._11) * scale, zy = std::abs(b.old._22) * scale;
    b.W = (UINT)std::ceil(b.r.w * zx);
    b.H = (UINT)std::ceil(b.r.h * zy);
    if (rasterStep > 1 && b.W && b.H) {   // (its size in steps: the larger side rounded up to a power of the step, the other in proportion)
        const float big = (float)std::max(b.W, b.H), stepped = std::pow(rasterStep, std::ceil(std::log(big) / std::log(rasterStep)));
        b.W = (UINT)std::ceil(b.W * stepped / big);
        b.H = (UINT)std::ceil(b.H * stepped / big);
    }
    if (unmakeable(b.W, b.H)) return false;
    wchar_t sz[40];
    swprintf_s(sz, L"|%ux%u", b.W, b.H);
    b.full = L"raster|" + b.key + sz;
    return true;
}
// Its pixels taken if they have landed; else its bake queued (superseding the waiting ones it replaces) and, for a family,
// the family's newest landed image newer than the one shown taken instead - a drag's views follow the renders as they land,
// never the picture from before it, never an older one landing late.
void Canvas::rasterTake(RasterBake& b, std::function<void(uint32_t*, int, int)> make)
{
    std::lock_guard l(async->m);
    if (auto it = async->done.find(b.full); it != async->done.end()) {
        b.px = std::move(it->second.px);
        b.seq = it->second.seq;
        async->done.erase(it);
        b.have = true;
    } else if (!preferStale && !async->queued.count(b.full)) {   // (resizing: no bake for a size passing by - the stale one stretched until it settles)
        const std::wstring stem = L"raster|" + b.key + L"|";   // (the same image at another size, still waiting: superseded)
        const std::wstring fam = b.family.empty() ? std::wstring() : L"raster|" + b.family + L"#";   // (and the family's older ones: superseded)
        async->supersede(stem, fam);
        async->enqueue({ b.full, (int)b.W, (int)b.H, std::move(make), b.family, b.family.empty() ? 0 : ++async->famSeq[b.family] });
    }
    if (!b.have && !b.family.empty()) async->takeNewest(b.family, rasterShownSeq[b.family], b.newestKey, b.newest);
}
// Its landed pixels made its sprite's picture, and the latest of its key and family; false: not made (the sprite gone).
bool Canvas::rasterAdopt(RasterBake& b, Sprite& sp)
{
    if (FAILED(target->CreateBitmap(D2D1::SizeU(b.W, b.H), b.px.data(), b.W * 4, premultiplied(D2D1_BITMAP_OPTIONS_NONE, 96, 96), sp.bitmap.GetAddressOf()))) {
        sprites.erase(b.full);
        return false;
    }
    rasterLatest[b.key] = b.full;
    if (!b.family.empty()) {
        rasterLatest[b.family] = b.full;
        rasterShownSeq[b.family] = std::max(rasterShownSeq[b.family], b.seq);
    }
    return true;
}
// Not landed yet: the family's newest landed made a picture (the family's from now), and the family's latest - the newest
// shown - else the key's own last size drawn stretched in its place; false: none.
bool Canvas::rasterStandIn(RasterBake& b)
{
    if (!b.newestKey.empty()) {   // (the family's newest landed: made a picture, and the family's from now)
        auto& np = sprites[b.newestKey];
        np.frame = frameNo;
        const auto props = premultiplied(D2D1_BITMAP_OPTIONS_NONE, 96, 96);
        if (SUCCEEDED(target->CreateBitmap(D2D1::SizeU(b.newest.W, b.newest.H), b.newest.px.data(), b.newest.W * 4, props, np.bitmap.ReleaseAndGetAddressOf()))) {
            rasterLatest[b.family] = b.newestKey;
            rasterShownSeq[b.family] = b.newest.seq;
        } else sprites.erase(b.newestKey);
    }
    asyncMissed = true;   // (whatever caches this frame's drawing: provisional)
    ID2D1Bitmap1* stale = nullptr;
    for (const std::wstring* k : { &b.family, &b.key })
        if (!stale && !k->empty())   // (the family's latest - the newest shown; else its own last size)
            if (auto lt = rasterLatest.find(*k); lt != rasterLatest.end())
                if (auto o = sprites.find(lt->second); o != sprites.end() && o->second.bitmap) {
                    o->second.frame = frameNo;
                    stale = o->second.bitmap.Get();
                }
    if (!stale) return false;
    drawTurned(stale, b.r, b.alpha, b.angle, b.old);
    return true;
}
// A raster's picture drawn into r, turned by angle degrees about its centre (under the view `old`, put back after).
void Canvas::drawTurned(ID2D1Bitmap1* bitmap, Rect r, float alpha, float angle, const D2D1_MATRIX_3X2_F& old)
{
    if (angle != 0) target->SetTransform(D2D1::Matrix3x2F::Rotation(angle, D2D1::Point2F(r.x + r.w / 2, r.y + r.h / 2)) * old);
    drawBitmap(bitmap, D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), std::clamp(alpha, 0.f, 1.f), D2D1_INTERPOLATION_MODE_LINEAR);
    if (angle != 0) target->SetTransform(old);
}
std::shared_ptr<const Canvas::RasterPixels> Canvas::rasterPixelsAsync(const std::wstring& key, Rect r, std::function<void(uint32_t*, int, int)> make, const std::wstring& family)
{
    if (!target || r.w <= 0 || r.h <= 0) return nullptr;
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    const UINT W = (UINT)std::ceil(r.w * std::abs(old._11) * scale), H = (UINT)std::ceil(r.h * std::abs(old._22) * scale);
    if (unmakeable(W, H)) return nullptr;
    wchar_t sz[40];
    swprintf_s(sz, L"|%ux%u", W, H);
    const std::wstring full = L"pixels|" + key + sz;
    if (auto it = pixelsKept.find(full); it != pixelsKept.end()) {
        it->second.frame = frameNo;
        return it->second.px;
    }
    if (!async) async = std::make_shared<AsyncBakes>();
    if (std::shared_ptr<RasterPixels> landed = pixelsTake(full, W, H, std::move(make), family)) {
        pixelsKept[full] = { landed, frameNo };
        if (!family.empty()) rasterLatest[L"pixels#" + family] = full;
        return landed;
    }
    asyncMissed = true;   // (whatever caches this frame's drawing: provisional)
    if (!family.empty())
        if (auto lt = rasterLatest.find(L"pixels#" + family); lt != rasterLatest.end())
            if (auto o = pixelsKept.find(lt->second); o != pixelsKept.end()) {
                o->second.frame = frameNo;
                return o->second.px;
            }
    return nullptr;
}
// rasterPixelsAsync's bake: its pixels taken if they have landed (null if not), else queued - the family's older ones
// still waiting superseded
std::shared_ptr<Canvas::RasterPixels> Canvas::pixelsTake(const std::wstring& full, UINT W, UINT H, std::function<void(uint32_t*, int, int)> make, const std::wstring& family)
{
    std::shared_ptr<RasterPixels> landed;
    std::lock_guard l(async->m);
    async->ready = onAsyncReady;
    if (auto it = async->done.find(full); it != async->done.end()) {
        landed = std::make_shared<RasterPixels>();
        landed->px = std::move(it->second.px);
        landed->W = it->second.W;
        landed->H = it->second.H;
        async->done.erase(it);
    } else if (!async->queued.count(full)) {   // (the family's older ones still waiting: superseded)
        async->supersede(family.empty() ? std::wstring() : L"pixels|" + family + L"#", {});
        async->enqueue({ full, (int)W, (int)H, std::move(make), family, 0 });
    }
    return landed;
}
// The bake log (OOIDGET_UI_BAKE_LOG, a file): which bakes stall the UI thread, and for how long - one begun at t0.
static void logBake(std::chrono::steady_clock::time_point t0, UINT W, UINT H, const std::wstring& key)
{
    if (static const char* log = std::getenv("OOIDGET_UI_BAKE_LOG"); log) {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (ms > 2)
            if (FILE* f = _wfopen(std::filesystem::path(log).c_str(), L"a")) {
                fwprintf(f, L"%.1f ms  %ux%u  %ls\n", ms, W, H, key.c_str());
                fclose(f);
            }
    }
}
bool Canvas::rasterImage(const std::wstring& key, Rect r, const std::function<void(uint32_t*, int, int)>& make, float alpha, float angle)
{
    if (!target || r.w <= 0 || r.h <= 0) return false;
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    if (turned(old)) return false;
    const float zx = std::abs(old._11) * scale, zy = std::abs(old._22) * scale;
    const UINT W = (UINT)std::ceil(r.w * zx), H = (UINT)std::ceil(r.h * zy);
    if (unmakeable(W, H)) return false;
    wchar_t sz[40];
    swprintf_s(sz, L"|%ux%u", W, H);
    auto& sp = sprites[L"raster|" + key + sz];
    sp.frame = frameNo;
    if (!sp.bitmap) {
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<uint32_t> px((size_t)W * H, 0);
        make(px.data(), (int)W, (int)H);
        logBake(t0, W, H, key);
        if (FAILED(target->CreateBitmap(D2D1::SizeU(W, H), px.data(), W * 4, premultiplied(D2D1_BITMAP_OPTIONS_NONE, 96, 96), sp.bitmap.GetAddressOf()))) {
            sprites.erase(L"raster|" + key + sz);
            return false;
        }
    }
    drawTurned(sp.bitmap.Get(), r, alpha, angle, old);
    return true;
}
bool Canvas::blurred(const std::wstring& key, Rect r, float sigma, const std::function<void(Rect)>& paint, float alpha, const uint64_t* version)
{ return filtered(key, r, sigma, paint, alpha, false, 0, version); }
bool Canvas::shadowOf(const std::wstring& key, Rect r, float sigma, uint32_t colour, const std::function<void(Rect)>& paint, float alpha, const uint64_t* version)
{ return filtered(L"shadow|" + key, r, sigma, paint, alpha, true, colour, version); }
// filtered's drawing through its stages: what it is made from and how
struct Canvas::FilterBake {
    Rect r;
    float sigma;
    const std::function<void(Rect)>& paint;
    bool asShadow;
    uint32_t colour;
    float zx = 0, zy = 0, pad = 0;   // (device pixels a unit across and down; the room round it the blur spills into, in units)
    UINT W = 0, H = 0;   // (its picture's pixels, that room included)
    // the effect's values: its shape in one colour, blurred (a shadow), or the drawing blurred
    void setValues(ID2D1Effect* fx) const
    {
        if (asShadow) {   // (its shape in one colour, blurred: a shadow)
            fx->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, sigma * zx);
            fx->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(((colour >> 16) & 255) / 255.f, ((colour >> 8) & 255) / 255.f, (colour & 255) / 255.f, 1.f));
            fx->SetValue(D2D1_SHADOW_PROP_OPTIMIZATION, D2D1_SHADOW_OPTIMIZATION_QUALITY);
        } else {
            fx->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigma * zx);
            fx->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
            fx->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY);
        }
    }
};
bool Canvas::filtered(const std::wstring& key, Rect r, float sigma, const std::function<void(Rect)>& paint, float alpha, bool asShadow, uint32_t colour, const uint64_t* version)
{
    if (sk()) return false;   // (the Skia frame: drawn directly by the caller)
    if (!target || !d2dDevice || r.w <= 0 || r.h <= 0 || sigma <= 0) return false;
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    if (turned(old)) return false;   // (a turned view: not here)
    FilterBake f{ r, sigma, paint, asShadow, colour };
    f.zx = std::abs(old._11) * scale;
    f.zy = std::abs(old._22) * scale;
    f.pad = sigma * 3;
    const Rect box{ r.x - f.pad, r.y - f.pad, r.w + 2 * f.pad, r.h + 2 * f.pad };
    f.W = (UINT)std::ceil(box.w * f.zx);
    f.H = (UINT)std::ceil(box.h * f.zy);
    if (unmakeable(f.W, f.H)) return false;
    wchar_t sz[64];
    swprintf_s(sz, L"|%ux%u|%.3f", f.W, f.H, sigma);
    const std::wstring id = L"blur|" + key + sz;
    auto& sp = sprites[id];
    sp.frame = frameNo;
    if (!filterReady(sp, f, version)) {
        sprites.erase(id);
        return false;
    }
    drawBitmap(sp.bitmap.Get(), D2D1::RectF(box.x, box.y, box.x + box.w, box.y + box.h), std::clamp(alpha, 0.f, 1.f), D2D1_INTERPOLATION_MODE_LINEAR);
    return true;
}
// filtered's stages. Its picture there to draw: made, or - kept under one key - painted again in place for its new version;
// false: not made.
bool Canvas::filterReady(Sprite& sp, const FilterBake& f, const uint64_t* version)
{
    const bool stale = sp.bitmap && version && sp.version != *version;
    if (sp.bitmap && !stale) return true;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> dst = stale ? sp.bitmap : nullptr;
    if (!filterMake(f, dst)) return false;
    sp.bitmap = std::move(dst);
    if (version) sp.version = *version;
    return true;
}
// Its picture made in dst (made too, when null): the drawing painted sharp, then blurred into it; false: not made.
bool Canvas::filterMake(const FilterBake& f, Microsoft::WRL::ComPtr<ID2D1Bitmap1>& dst)
{
    if (!blurReady(f.W, f.H)) return false;
    const Microsoft::WRL::ComPtr<ID2D1Bitmap1> src = blurScratch;
    if (!dst && FAILED(blurContext->CreateBitmap(D2D1::SizeU(f.W, f.H), nullptr, 0, premultiplied(D2D1_BITMAP_OPTIONS_TARGET, 96, 96), dst.GetAddressOf()))) return false;
    std::swap(target, blurContext);
    filterPaint(f, src.Get());
    const bool ok = filterBlur(f, src, dst.Get());
    target->SetTarget(nullptr);
    std::swap(target, blurContext);
    return ok;
}
// Its own context, and the sharp drawing's bitmap (one, grown as needed) at least W x H; false: either not made.
bool Canvas::blurReady(UINT W, UINT H)
{
    if (!blurContext) {
        Microsoft::WRL::ComPtr<ID2D1DeviceContext> bc;
        if (SUCCEEDED(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, bc.GetAddressOf()))) bc.As(&blurContext);
    }
    if (!blurContext) return false;
    if (blurScratch && blurScratchW >= W && blurScratchH >= H) return true;
    blurScratch.Reset();
    blurScratchW = std::max(W, blurScratchW);
    blurScratchH = std::max(H, blurScratchH);
    if (FAILED(blurContext->CreateBitmap(D2D1::SizeU(blurScratchW, blurScratchH), nullptr, 0, premultiplied(D2D1_BITMAP_OPTIONS_TARGET, 96, 96), blurScratch.GetAddressOf()))) {
        blurScratch.Reset();
        blurScratchW = blurScratchH = 0;
        return false;
    }
    return true;
}
// The drawing, sharp: painted by the caller into src with this context as the target (one unit = zx x zy pixels).
void Canvas::filterPaint(const FilterBake& f, ID2D1Bitmap1* src)
{
    target->SetTarget(src);
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0, 0, 0));
    target->SetTransform(D2D1::Matrix3x2F::Scale(f.zx, f.zy));
    const size_t depth = clipLayers.size();
    const bool was = inSprite;
    inSprite = true;
    f.paint({ f.pad, f.pad, f.r.w, f.r.h });
    inSprite = was;
    while (clipLayers.size() > depth) unclip();
    target->EndDraw();
}
// The sharp drawing blurred into its own bitmap, dst, once; false: the effect not made, or not drawn.
bool Canvas::filterBlur(const FilterBake& f, const Microsoft::WRL::ComPtr<ID2D1Bitmap1>& src, ID2D1Bitmap1* dst)
{
    Microsoft::WRL::ComPtr<ID2D1Effect>& fx = f.asShadow ? shadowFx : blurFx;
    if (!fx && FAILED(target->CreateEffect(f.asShadow ? CLSID_D2D1Shadow : CLSID_D2D1GaussianBlur, fx.GetAddressOf()))) return false;
    // (the scratch bitmap may be larger: the drawing's own W x H of it, through a crop)
    Microsoft::WRL::ComPtr<ID2D1Image> in = src;
    if (blurScratchW != f.W || blurScratchH != f.H) {
        Microsoft::WRL::ComPtr<ID2D1Effect> crop;
        if (SUCCEEDED(target->CreateEffect(CLSID_D2D1Crop, crop.GetAddressOf()))) {
            crop->SetInput(0, src.Get());
            crop->SetValue(D2D1_CROP_PROP_RECT, D2D1::Vector4F(0, 0, (float)f.W, (float)f.H));
            crop->GetOutput(in.ReleaseAndGetAddressOf());
        }
    }
    fx->SetInput(0, in.Get());
    f.setValues(fx.Get());
    target->SetTarget(dst);
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0, 0, 0));
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->DrawImage(fx.Get());
    return SUCCEEDED(target->EndDraw());
}
void Canvas::discardCachedDrawing(const std::wstring& key)
{
    const std::wstring prefix = L"drawing|" + std::to_wstring(key.size()) + L"|" + key + L"|";
    for (auto it = sprites.begin(); it != sprites.end();) it = it->first.compare(0, prefix.size(), prefix) == 0 ? sprites.erase(it) : std::next(it);
}
// The clips a picture's painting left pushed past depth (the frame's, below its own) popped, and counted as leaks.
void Canvas::unclipTo(size_t depth)
{
    if (clipLayers.size() <= depth) return;
    ++clipLeaks;
    while (clipLayers.size() > depth) unclip();
}
ID2D1Bitmap1* Canvas::spriteBitmap(const std::wstring& key, UINT W, UINT H, const std::function<void(Rect)>& paint)
{
    if (sk()) return nullptr;   // (the Skia frame: drawn directly by the caller)
    if (!W || !H || inSprite) return nullptr;
    wchar_t size[32];
    swprintf_s(size, L"|%ux%u", W, H);
    auto& sp = sprites[key + size];
    sp.frame = frameNo;
    if (!sp.bitmap) {
        if (!spriteContext) {
            sprites.erase(key + size);
            return nullptr;
        }
        const float dpi = 96 * scale;
        if (FAILED(spriteContext->CreateBitmap(D2D1::SizeU(W, H), nullptr, 0, premultiplied(D2D1_BITMAP_OPTIONS_TARGET, dpi, dpi), sp.bitmap.GetAddressOf()))) {
            sprites.erase(key + size);
            return nullptr;
        }
        std::swap(target, spriteContext);
        target->SetTarget(sp.bitmap.Get());
        target->SetDpi(dpi, dpi);
        target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        target->BeginDraw();
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        target->Clear(D2D1::ColorF(0, 0, 0, 0));
        const size_t depth = clipLayers.size();
        inSprite = true;
        paint({ 0, 0, W / scale, H / scale });
        inSprite = false;
        unclipTo(depth);
        const HRESULT hr = target->EndDraw();
        target->SetTarget(nullptr);
        std::swap(target, spriteContext);
        if (FAILED(hr)) {
            sprites.erase(key + size);
            return nullptr;
        }
    }
    return sp.bitmap.Get();
}
// A sprite under an upright view: r, its key at its size, its device pixels (zx x zy a unit, W x H in all) and where it
// lands - its top left on whole device pixels: the bitmap's pixels on the screen's, unscaled
struct Canvas::SpriteAt {
    Rect r;
    std::wstring full;
    float zx = 1, zy = 1;
    UINT W = 0, H = 0;
    float x = 0, y = 0;
};
Canvas::SpriteAt Canvas::spriteAt(const std::wstring& key, Rect r, const D2D1_MATRIX_3X2_F& view) const
{
    SpriteAt at;
    at.r = r;
    at.zx = view._11 * scale;
    at.zy = view._22 * scale;
    at.W = (UINT)std::ceil(r.w * at.zx);
    at.H = (UINT)std::ceil(r.h * at.zy);
    wchar_t size[32];
    swprintf_s(size, L"|%ux%u", at.W, at.H);
    at.full = key + size;
    const float dx = view._31 * scale, dy = view._32 * scale;   // (the view's offset, in device pixels)
    at.x = (std::round(r.x * at.zx + dx) - dx) / at.zx;
    at.y = (std::round(r.y * at.zy + dy) - dy) / at.zy;
    return at;
}
bool Canvas::sprite(const std::wstring& key, Rect r, const std::function<void(Rect)>& paint, const uint64_t* version)
{
    if (sk()) return spriteSkia(key, r, paint, version);
    if (r.w <= 0 || r.h <= 0) return false;
    // at the view's zoom too (a front scaled to fit): its pixels are the screen's, not magnified (blocky text)
    D2D1_MATRIX_3X2_F view;
    target->GetTransform(&view);
    if (turned(view) || view._11 <= 0 || view._22 <= 0) return false;   // (a turned or mirrored view: drawn directly)
    const SpriteAt at = spriteAt(key, r, view);
    if (inSprite) return spriteNested(at, version);
    if (preferStale && spriteStale(key, at)) return true;
    auto& sp = sprites[at.full];
    sp.frame = frameNo;
    if (!spriteReady(sp, key, at, paint, version)) return false;
    if (!spritesMadeOnly) drawBitmap(sp.bitmap.Get(), D2D1::RectF(at.x, at.y, at.x + at.W / at.zx, at.y + at.H / at.zy), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    return true;
}
// sprite's stages. The Skia frame's: the sprite made by Direct2D as ever - its painting Direct2D's - then its pixels, read
// back once, drawn by Skia.
bool Canvas::spriteSkia(const std::wstring& key, Rect r, const std::function<void(Rect)>& paint, const uint64_t* version)
{
    if (r.w <= 0 || r.h <= 0 || inSprite) return false;
    D2D1_MATRIX_3X2_F view;
    target->GetTransform(&view);
    if (turned(view) || view._11 <= 0 || view._22 <= 0) return false;
    skf::Frame* f = skFrame;
    skFrame = nullptr;
    const bool madeOnly = spritesMadeOnly;
    spritesMadeOnly = true;
    const bool made = sprite(key, r, paint, version);
    spritesMadeOnly = madeOnly;
    skFrame = f;
    if (!made || spritesMadeOnly) return made;
    const SpriteAt at = spriteAt(key, r, view);
    const auto it = sprites.find(at.full);
    if (it == sprites.end() || !it->second.bitmap) return false;
    const SkPixels* px = skRead(at.full, it->second.bitmap.Get(), it->second.painted);
    if (!px) return false;
    skSync();
    skf::image(skFrame, px->px.data(), (int)px->w, (int)px->h, at.x, at.y, at.W / at.zx, at.H / at.zy, 1, false);
    return true;
}
// One inside another's painting: one already made, as it is, drawn into it - the same pixels the frame shows, not drawn
// again another way; false: none (drawn into it directly).
bool Canvas::spriteNested(const SpriteAt& at, const uint64_t* version)
{
    auto ex = sprites.find(at.full);
    if (ex == sprites.end() || !ex->second.bitmap || (version && ex->second.version != *version)) return false;
    if (ex->second.lacksPicture) spriteLacksPicture = true;
    if (ex->second.provisional) asyncMissed = true;   // (shown as the frame shows it - and the picture made with it provisional too)
    ex->second.frame = frameNo;
    if (!spritesMadeOnly) target->DrawBitmap(ex->second.bitmap.Get(), D2D1::RectF(at.x, at.y, at.x + at.W / at.zx, at.y + at.H / at.zy), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    return true;
}
// Resizing, none at this size yet: the last size's bitmap drawn stretched (made again once the size settles); false: none.
bool Canvas::spriteStale(const std::wstring& key, const SpriteAt& at)
{
    if (auto ex = sprites.find(at.full); ex != sprites.end() && ex->second.bitmap) return false;
    auto lt = spriteLatest.find(key);
    if (lt == spriteLatest.end()) return false;
    auto old = sprites.find(lt->second);
    if (old == sprites.end() || !old->second.bitmap) return false;
    old->second.frame = frameNo;
    // (on whole pixels, as a fresh one lands; its drawing on r: its rounded-up margin past it)
    if (!spritesMadeOnly) drawBitmap(old->second.bitmap.Get(), D2D1::RectF(at.x, at.y, at.x + at.r.w / old->second.fx, at.y + at.r.h / old->second.fy), 1, D2D1_INTERPOLATION_MODE_LINEAR);
    return true;
}
// Painted with bakes pending, and they have landed since (all of them, or a good many): to be painted again - once, not per bake.
bool Canvas::spriteOutdated(const Sprite& sp) const { return sp.bitmap && sp.provisional && async && sp.gen != async->gen.load() && (asyncPending() == 0 || async->gen.load() - sp.gen >= 8); }
// Its bitmap there to draw: made, or painted again (its bakes landed, or - kept under one key - its new version painted over
// the old, in place); false: none.
bool Canvas::spriteReady(Sprite& sp, const std::wstring& key, const SpriteAt& at, const std::function<void(Rect)>& paint, const uint64_t* version)
{
    if (spriteOutdated(sp)) sp.bitmap.Reset();
    const bool stale = sp.bitmap && version && sp.version != *version;
    if (sp.bitmap && !stale && !sp.lacksPicture) return true;
    return spritePaint(sp, key, at, paint, version);
}
bool Canvas::spritePaint(Sprite& sp, const std::wstring& key, const SpriteAt& at, const std::function<void(Rect)>& paint, const uint64_t* version)
{
    if (!spriteContext) return false;
    const float dpiX = 96 * at.zx, dpiY = 96 * at.zy;
    if (!sp.bitmap && !spriteAllocate(sp, key, at, dpiX, dpiY)) return false;
    if (version) sp.version = *version;
    if (FAILED(spriteRender(sp, at, paint, dpiX, dpiY))) {
        sprites.erase(at.full);
        return false;
    }
    return true;
}
// A new one's bitmap - none past this frame's budget (drawn directly); false, and the sprite gone, when not made.
bool Canvas::spriteAllocate(Sprite& sp, const std::wstring& key, const SpriteAt& at, float dpiX, float dpiY)
{
    if (newSpritesThisFrame >= newSpriteBudget) {
        sprites.erase(at.full);
        ++budgetSkips;
        return false;
    }   // (over this frame's budget: drawn directly)
    ++newSpritesThisFrame;
    spriteLatest[key] = at.full;
    sp.fx = at.r.w * at.zx / at.W;
    sp.fy = at.r.h * at.zy / at.H;
    // (an opaque one without alpha: ClearType text needs it - on a premultiplied bitmap it falls back to greyscale)
    const auto props =
        D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, spriteOpaque ? D2D1_ALPHA_MODE_IGNORE : D2D1_ALPHA_MODE_PREMULTIPLIED), dpiX, dpiY);
    if (FAILED(spriteContext->CreateBitmap(D2D1::SizeU(at.W, at.H), nullptr, 0, props, sp.bitmap.GetAddressOf()))) {
        sprites.erase(at.full);
        return false;
    }
    return true;
}
// Its picture painted, by the sprite context: the drawing calls go to `target`, so it stands in for the frame's while
// painting. The painting's EndDraw back.
HRESULT Canvas::spriteRender(Sprite& sp, const SpriteAt& at, const std::function<void(Rect)>& paint, float dpiX, float dpiY)
{
    Microsoft::WRL::ComPtr<IDWriteRenderingParams> params;
    target->GetTextRenderingParams(params.GetAddressOf());
    const auto textAntialias = target->GetTextAntialiasMode();
    std::swap(target, spriteContext);
    // Gamma and contrast must match live text even on a transparent cache.
    // Resetting to defaults changes glyph weight whenever a picture is reused.
    target->SetTextRenderingParams(params.Get());
    target->SetTarget(sp.bitmap.Get());
    target->SetDpi(dpiX, dpiY);
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    target->SetTextAntialiasMode(spriteOpaque ? textAntialias : D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);   // (transparent pictures require grayscale; opaque pictures preserve the caller's mode)
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->Clear(D2D1::ColorF(0, 0, 0, 0));
    const size_t depth = clipLayers.size();   // (the frame's clips, below the sprite's)
    const bool missedBefore = asyncMissed;
    asyncMissed = false;
    const uint64_t genBefore = async ? async->gen.load() : 0;
    {
        OOIDGET_UI_TRACE("canvas.picture");
        inSprite = true;
        spriteLacksPicture = false;
        paint({ 0, 0, at.r.w, at.r.h });
        sp.lacksPicture = std::exchange(spriteLacksPicture, false);
        inSprite = false;
    }
    ++sp.painted;
    ++bitmapGen[sp.bitmap.Get()];
    sp.provisional = asyncMissed;
    sp.gen = genBefore;
    asyncMissed = missedBefore || asyncMissed;
    unclipTo(depth);
    const HRESULT hr = target->EndDraw();
    target->SetTarget(nullptr);
    std::swap(target, spriteContext);
    return hr;
}
bool Canvas::fillPattern(Rect r, const std::wstring& key, int size, const std::function<void(uint32_t*, int)>& make, float alpha, float patternScale)
{
    if (!target || r.w <= 0 || r.h <= 0 || size <= 0) return false;
    auto it = patterns.find(key);
    if (it == patterns.end()) {
        std::vector<uint32_t> px((size_t)size * size, 0);
        make(px.data(), size);
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bmp;
        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (FAILED(target->CreateBitmap(D2D1::SizeU((UINT)size, (UINT)size), px.data(), (UINT)size * 4, props, bmp.GetAddressOf()))) return false;
        it = patterns.emplace(key, std::move(bmp)).first;
        patternPixels[key] = std::move(px);   // (the tile's pixels kept: the Skia frame tiles them itself)
    }
    if (sk()) {
        const auto pp = patternPixels.find(key);
        if (pp == patternPixels.end()) return false;
        skSync();
        skf::pattern(skFrame, pp->second.data(), size, r.x, r.y, r.w, r.h, patternScale == 1 ? std::round(r.x) : r.x, patternScale == 1 ? std::round(r.y) : r.y, patternScale, alpha);
        return true;
    }
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush1> br;
    if (FAILED(target->CreateBitmapBrush(it->second.Get(), D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_INTERPOLATION_MODE_LINEAR), br.GetAddressOf())))
        return false;
    br->SetOpacity(alpha);
    // (anchored to the rect: no texture sliding as the layout moves; scaled with it when asked - a layout that scales)
    br->SetTransform(D2D1::Matrix3x2F::Scale(patternScale, patternScale) * D2D1::Matrix3x2F::Translation(patternScale == 1 ? std::round(r.x) : r.x, patternScale == 1 ? std::round(r.y) : r.y));
    target->FillRectangle(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), br.Get());
    return true;
}
bool Canvas::spriteStretched(const std::wstring& keyWithSize, Rect dest)
{
    auto it = sprites.find(keyWithSize);
    if (it == sprites.end() || !it->second.bitmap) return false;
    it->second.frame = frameNo;   // in use: kept
    drawBitmap(it->second.bitmap.Get(), native(dest), 1, D2D1_INTERPOLATION_MODE_LINEAR);
    return true;
}
void Canvas::clear(uint32_t c)
{
    if (sk()) {
        skf::clear(skFrame, c, 1);
        return;
    }
    target->Clear(D2D1::ColorF(c));
}
void Canvas::clearTransparent()
{
    if (sk()) {
        skf::clear(skFrame, 0, 0);
        return;
    }
    target->Clear(D2D1::ColorF(0, 0, 0, 0));
}
bool Canvas::drawScene(std::span<const prim::Primitive> primitives)
{
#if OOIDGET_UI_GL
    return target && !sk() && d2dshim::gpu::drawScene(*target.Get(), primitives);
#else
    (void)primitives;
    return false;
#endif
}
bool Canvas::sceneSelected()
{
#if OOIDGET_UI_GL
    return d2dshim::gpu::sceneSelected();
#else
    return false;
#endif
}
Canvas::SceneTextCounts Canvas::sceneTextCounts()
{
#if OOIDGET_UI_GL
    const auto counts = d2dshim::gpu::sceneTextCounts();
    return { counts.drawn, counts.fallback };
#else
    return {};
#endif
}

void Canvas::fill(Rect r, uint32_t c, float a, float radius)
{
    ProfTick profTick(*this, 0);
    if (r.w <= 0 || r.h <= 0) return;
    if (sk()) {
        skSync();
        const auto s = snapped(r);
        skf::rect(skFrame, s.left, s.top, s.right - s.left, s.bottom - s.top, c, a, radius);
        return;
    }
    colour(c, a);
    if (radius > 0) target->FillRoundedRectangle(D2D1::RoundedRect(snapped(r), radius, radius), brush.Get());
    else target->FillRectangle(snapped(r), brush.Get());
}
void Canvas::outline(Rect r, uint32_t c, float width, float radius, float alpha)
{
    ProfTick profTick(*this, 1);
    if (r.w <= 0 || r.h <= 0) return;
    colour(c, alpha);
    float px = std::max(1.f, std::round(width * scale)), half = ((int)px % 2) ? .5f : 0.f;
    auto sn = [&](float v) { return (std::round(v * scale) + half) / scale; };
    r = { sn(r.x), sn(r.y), sn(r.x + r.w) - sn(r.x), sn(r.y + r.h) - sn(r.y) };
    width = px / scale;
    if (sk()) {
        skSync();
        skf::strokeRect(skFrame, r.x, r.y, r.w, r.h, c, alpha, width, radius);
        return;
    }
    if (radius > 0) target->DrawRoundedRectangle(D2D1::RoundedRect(native(r), radius, radius), brush.Get(), width);
    else target->DrawRectangle(native(r), brush.Get(), width);
}
void Canvas::dashedOutline(Rect r, uint32_t c, float width, float radius, float alpha, float dash, float gap, float offset)
{
    ProfTick profTick(*this, 1);
    if (r.w <= 0 || r.h <= 0 || dash <= 0) return;
    colour(c, alpha);
    float px = std::max(1.f, std::round(width * scale)), half = ((int)px % 2) ? .5f : 0.f;
    auto sn = [&](float v) { return (std::round(v * scale) + half) / scale; };
    r = { sn(r.x), sn(r.y), sn(r.x + r.w) - sn(r.x), sn(r.y + r.h) - sn(r.y) };
    width = px / scale;
    if (sk()) {
        skSync();
        skf::dashedRect(skFrame, r.x, r.y, r.w, r.h, c, alpha, width, radius, dash, gap, offset);
        return;
    }
    const float pattern[2] = { dash / width, std::max(.01f, gap) / width };   // (in stroke widths)
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> style;
    if (FAILED(factory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10.f, D2D1_DASH_STYLE_CUSTOM, -offset / width), pattern, 2, &style))) {
        outline(r, c, width, radius, alpha);
        return;
    }
    if (radius > 0) target->DrawRoundedRectangle(D2D1::RoundedRect(native(r), radius, radius), brush.Get(), width, style.Get());
    else target->DrawRectangle(native(r), brush.Get(), width, style.Get());
}
void Canvas::line(float x, float y, float xx, float yy, uint32_t c, float width, float a)
{
    ProfTick profTick(*this, 2);
    colour(c, a);
    float px = std::max(1.f, std::round(width * scale));
    // Odd widths: centre on the pixel just before the rounded boundary, the same
    // rounding as rect edges (snapped), so a region ending on a bar line ends on it.
    auto centre = [&](float v) {
        float d = v * scale;
        return ((int)px % 2 ? std::round(d) - .5f : std::round(d)) / scale;
    };
    if (x == xx) {
        x = xx = centre(x);
        width = px / scale;
    } else if (y == yy) {
        y = yy = centre(y);
        width = px / scale;
    }
    if (sk()) {
        skSync();
        skf::line(skFrame, x, y, xx, yy, c, a, width);
        return;
    }
    target->DrawLine(D2D1::Point2F(x, y), D2D1::Point2F(xx, yy), brush.Get(), width);
}
namespace {
// (a CSS font-family list's names, in order, trimmed of spaces and quotes)
std::vector<std::wstring> familyList(const std::wstring& list)
{
    const auto trim = [](wchar_t c) { return c == L' ' || c == L'"' || c == L'\''; };
    std::vector<std::wstring> names;
    for (size_t i = 0; i <= list.size();) {
        size_t j = list.find(L',', i);
        if (j == std::wstring::npos) j = list.size();
        std::wstring n = list.substr(i, j - i);
        while (!n.empty() && trim(n.front())) n.erase(n.begin());
        while (!n.empty() && trim(n.back())) n.pop_back();
        if (!n.empty()) names.push_back(n);
        i = j + 1;
    }
    return names;
}
// (a CSS generic family as the platform names it - each OS its own; any other name as it is)
std::wstring platformFamily(std::wstring n)
{
#ifdef _WIN32
    if (n == L"monospace" || n == L"ui-monospace") n = L"Consolas";
    else if (n == L"sans-serif" || n == L"system-ui") n = L"Segoe UI";
#else
    if (n == L"monospace" || n == L"ui-monospace") n = L"Menlo";
    else if (n == L"system-ui" || n == L"-apple-system") n = L".AppleSystemUIFont";
    else if (n == L"sans-serif") n = L"Helvetica";   // (as Chrome maps them here)
#endif
    return n;
}
#ifdef _WIN32
using Axes = std::vector<std::pair<std::string, float>>;
// (a document's axis values - CSS font-variation-settings, four-character tags - as DirectWrite takes them, the weight w
// added when they set none)
std::vector<DWRITE_FONT_AXIS_VALUE> axisValues(const Axes& axes, DWRITE_FONT_WEIGHT w)
{
    std::vector<DWRITE_FONT_AXIS_VALUE> v;
    bool hasWeight = false;
    for (const auto& [tag, val] : axes)
        if (tag.size() == 4) {
            v.push_back({ DWRITE_MAKE_FONT_AXIS_TAG(tag[0], tag[1], tag[2], tag[3]), val });
            hasWeight |= tag == "wght";
        }
    if (!hasWeight) v.push_back({ DWRITE_FONT_AXIS_TAG_WEIGHT, (float)w });
    return v;
}
// (a built-in face's axis values: its weight w and its width - stretch, CSS font-stretch 1..9 - with the document's own over them)
std::vector<DWRITE_FONT_AXIS_VALUE> builtInAxes(const Axes& axes, DWRITE_FONT_WEIGHT w, int stretch)
{
    static const float widths[] = { 100, 50, 62.5f, 75, 87.5f, 100, 112.5f, 125, 150, 200 };   // (CSS font-stretch 1..9: its wdth, percent)
    std::vector<DWRITE_FONT_AXIS_VALUE> v{ { DWRITE_FONT_AXIS_TAG_WEIGHT, (float)w } };
    if (stretch > 0 && stretch <= 9) v.push_back({ DWRITE_FONT_AXIS_TAG_WIDTH, widths[stretch] });
    for (const auto& [tag, val] : axes)
        if (tag.size() == 4) {
            const DWRITE_FONT_AXIS_TAG t = DWRITE_MAKE_FONT_AXIS_TAG(tag[0], tag[1], tag[2], tag[3]);
            bool set = false;
            for (auto& a : v)
                if (a.axisTag == t) {
                    a.value = val;
                    set = true;
                }
            if (!set) v.push_back({ t, val });
        }
    return v;
}
#endif
}
// A CSS font-family list ("Consolas, Menlo, monospace"): its first face built in or installed here - each OS its own -
// the generic names the platform's; none there, the first (the fallback after it as for a single name). One name as it is.
std::wstring Canvas::firstFace(const std::wstring& list) const
{
    static const std::wstring generic[] = { L"monospace", L"ui-monospace", L"system-ui", L"-apple-system", L"sans-serif" };
    if (list.find(L',') == std::wstring::npos && std::find(std::begin(generic), std::end(generic), list) == std::end(generic)) return list;   // (one name, not a generic one: as it is)
    const std::vector<std::wstring> names = familyList(list);
    Microsoft::WRL::ComPtr<IDWriteFontCollection> sys;
    if (fonts) fonts->GetSystemFontCollection(&sys);
    for (const auto& name : names)
        if (const std::wstring n = platformFamily(name); faceHere(n, sys.Get())) return n;
    return names.empty() ? list : names.front();
}
// firstFace's test: a face built in, or installed (sys: the system's collection, null when there is none)
bool Canvas::faceHere(const std::wstring& n, IDWriteFontCollection* sys) const
{
    if (hasFace(n)) return true;
    UINT32 at = 0;
    BOOL has = FALSE;
    if (sys && SUCCEEDED(sys->FindFamilyName(n.c_str(), &at, &has)) && has) return true;
#ifdef _WIN32
    Microsoft::WRL::ComPtr<IDWriteFactory6> f6;
    Microsoft::WRL::ComPtr<IDWriteFontCollection2> typo;   // (a variable family the typographic model alone names: "Segoe UI Variable")
    if (fonts && SUCCEEDED(fonts.As(&f6)) && SUCCEEDED(f6->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, typo.GetAddressOf())) &&
        SUCCEEDED(typo->FindFamilyName(n.c_str(), &at, &has)) && has)
        return true;
#endif
    return false;
}
// The installed fonts followed while the app runs (Linux: fontconfig's, checked by the shim at most about once a second):
// a font installed, removed or turned off, the formats are made again, as when a font file is added. Each caller of
// format uses its format before it asks for another, so the ones dropped here are no longer in use.
void Canvas::followInstalledFonts()
{
#if defined(__linux__)
    const unsigned now = d2dshimFontsGeneration();
    if (now == installedFontsSeen) return;
    installedFontsSeen = now;
    styles.clear();
    ++fontGen;
#endif
}
IDWriteTextFormat* Canvas::format(float size, bool bold, bool centred)
{
    followInstalledFonts();
    if (IDWriteTextFormat* made = madeFormat(size, bold, centred)) return made;
    TextStyle style{ size, bold, centred, {}, {}, weightOverride, familyOverride, stretchOverride, axesOverride, italicOverride };
    const std::wstring pick = firstFace(familyOverride);   // (a list - CSS font-family: its first face built in or installed)
    const int requested = fontWeight(bold);
    const FontAlias* alias = fontAlias(pick, requested);
    // The resolver already picked a file; do not let DirectWrite synthesize a different weight for a static face.
    const auto w = (DWRITE_FONT_WEIGHT)(alias ? alias->nearestWeight(requested) : requested);
    std::wstring family = alias ? alias->family : pick.empty() ? uiFamily : pick;
    IDWriteFontCollection* from = alias ? alias->collection.Get() : formatCollection(pick, family);
    // Skia drawing can apply alias axis overrides (except on macOS); DirectWrite and Linux shim layout do not guarantee them.
#ifdef _WIN32
    if (!alias && !italicOverride && axisFormat(style, pick, family, from, w)) return keepFormat(std::move(style));
#endif
    const auto slant = alias ? alias->style : italicOverride ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
    if (FAILED(fonts->CreateTextFormat(family.c_str(), from, w, slant, stretchOverride > 0 ? (DWRITE_FONT_STRETCH)stretchOverride : DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                       style.format.GetAddressOf())))
        return nullptr;
#ifdef _WIN32
    applyAxes(style.format, w);
#endif
    return keepFormat(std::move(style));
}
// format's stages. The format already made for this size, weight and face (null: none yet).
IDWriteTextFormat* Canvas::madeFormat(float size, bool bold, bool centred) const
{
    for (auto& style : styles)
        if (style.size == size && style.bold == bold && style.centred == centred && style.weight == weightOverride && style.family == familyOverride && style.stretch == stretchOverride &&
            style.axes == axesOverride && style.italic == italicOverride)
            return style.format.Get();
    return nullptr;
}
// The collection the face picked is found in (pick: "" for the interface's), its family put back to the interface's when
// it is in none: the built-in faces; else the system's (null) - or, not there either, the built-in face, as the web runtime
// falls back to it; never the system's substitute.
IDWriteFontCollection* Canvas::formatCollection(const std::wstring& pick, std::wstring& family) const
{
    IDWriteFontCollection* from = uiFonts.Get();   // (a face not built in - a system one, a code font: the system's fonts)
    if (!pick.empty() && from) {
        UINT32 at = 0;
        BOOL has = FALSE;
        if (FAILED(from->FindFamilyName(pick.c_str(), &at, &has)) || !has) from = nullptr;
    }
    if (from) return from;
    Microsoft::WRL::ComPtr<IDWriteFontCollection> sys;
    UINT32 at = 0;
    BOOL has = FALSE;
    if (FAILED(fonts->GetSystemFontCollection(&sys)) || FAILED(sys->FindFamilyName(family.c_str(), &at, &has)) || !has) {
        family = uiFamily;
        return uiFonts.Get();
    }
    return nullptr;
}
// A format made, kept: on one line, centred up and down (and across, when asked) - in the styles, for the next to ask.
IDWriteTextFormat* Canvas::keepFormat(TextStyle&& style)
{
    style.format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    style.format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (style.centred) style.format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    auto* f = style.format.Get();
    styles.push_back(std::move(style));
    return f;
}
#ifdef _WIN32
// A face on its axes (the typographic model) made into style.format: a system variable font at the document's axis values,
// else a built-in face; false: neither - made the usual way.
bool Canvas::axisFormat(TextStyle& style, const std::wstring& pick, const std::wstring& family, IDWriteFontCollection* from, DWRITE_FONT_WEIGHT w)
{
    const bool builtIn = hasFace(pick);   // (a built-in face kept: its own axes as before)
    if (!axesOverride.empty() && pick.size() && !builtIn && variableFormat(style, pick, w)) return true;   // (before any fallback: the weight model has no "Segoe UI Variable", only its instances)
    return from == uiFonts.Get() && uiTypographic && builtInFormat(style, family, from, w);
}
// (a system variable font at these axis values - CSS font-variation-settings: its family as the typographic model names it
// - "Segoe UI Variable", not its named instances - for the axes to be taken; its weight an axis too, as CSS's)
bool Canvas::variableFormat(TextStyle& style, const std::wstring& pick, DWRITE_FONT_WEIGHT w)
{
    Microsoft::WRL::ComPtr<IDWriteFactory6> f6;
    Microsoft::WRL::ComPtr<IDWriteFontCollection2> typo;
    if (FAILED(fonts.As(&f6)) || FAILED(f6->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, typo.GetAddressOf()))) return false;
    UINT32 at = 0;
    BOOL has = FALSE;
    if (FAILED(typo->FindFamilyName(pick.c_str(), &at, &has)) || !has) return false;
    const std::vector<DWRITE_FONT_AXIS_VALUE> v = axisValues(axesOverride, w);
    Microsoft::WRL::ComPtr<IDWriteTextFormat3> f3;
    if (FAILED(f6->CreateTextFormat(pick.c_str(), typo.Get(), v.data(), (UINT32)v.size(), style.size, L"en-us", f3.GetAddressOf()))) return false;
    style.format = f3;
    return true;
}
// (a built-in face: as the web runtime sets it - its weight and its width on their axes, its optical size the face's default
// (font-optical-sizing: none); the document's own axes over them)
bool Canvas::builtInFormat(TextStyle& style, const std::wstring& family, IDWriteFontCollection* from, DWRITE_FONT_WEIGHT w)
{
    Microsoft::WRL::ComPtr<IDWriteFactory6> f6;
    if (FAILED(fonts.As(&f6))) return false;
    const std::vector<DWRITE_FONT_AXIS_VALUE> v = builtInAxes(axesOverride, w, stretchOverride);
    Microsoft::WRL::ComPtr<IDWriteTextFormat3> f3;
    if (FAILED(f6->CreateTextFormat(family.c_str(), from, v.data(), (UINT32)v.size(), style.size, L"en-us", f3.GetAddressOf()))) return false;
    style.format = f3;
    return true;
}
// (a variable font at these axis values - CSS font-variation-settings - on a format made the usual way)
void Canvas::applyAxes(const Microsoft::WRL::ComPtr<IDWriteTextFormat>& format, DWRITE_FONT_WEIGHT w) const
{
    if (axesOverride.empty()) return;
    Microsoft::WRL::ComPtr<IDWriteTextFormat3> f3;
    if (FAILED(format.As(&f3))) return;
    const std::vector<DWRITE_FONT_AXIS_VALUE> v = axisValues(axesOverride, w);   // (its weight kept: axis values set replace the format's)
    f3->SetFontAxisValues(v.data(), (UINT32)v.size());
}
#endif
float Canvas::naturalWidth(IDWriteTextFormat* f, std::wstring_view s)
{
    wchar_t head[40];
    swprintf_s(head, L"%p|%u|", (void*)f, fontGen);   // (fontGen: a format made again after a font file came may have an old one's address)
    std::wstring key = head;
    key.append(s);
    if (auto it = widths.find(key); it != widths.end()) return it->second;
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS m{};
    if (FAILED(fonts->CreateTextLayout(s.data(), (UINT32)s.size(), f, 10000, 100, layout.GetAddressOf())) || FAILED(layout->GetMetrics(&m))) return 0;
    if (widths.size() > 20000) widths.clear();
    return widths[key] = m.widthIncludingTrailingWhitespace;
}
float Canvas::textWidth(std::wstring_view s, float size, bool bold)
{
    ProfTick profTick(*this, 4);
    auto* f = format(size, bold, false);
    if (!f || s.empty()) return 0;
    return naturalWidth(f, s);
}
std::vector<float> Canvas::caretStops(std::wstring_view s, float size, bool bold)
{
    IDWriteTextFormat* f = format(size, bold, false);
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (!f || FAILED(fonts->CreateTextLayout(s.data(), (UINT32)s.size(), f, 10000, 100, layout.GetAddressOf()))) return {};
    UINT32 n = 0;
    layout->GetClusterMetrics(nullptr, 0, &n);
    std::vector<DWRITE_CLUSTER_METRICS> clusters(n);
    if (s.empty()) return { 0.f };
    if (!n || FAILED(layout->GetClusterMetrics(clusters.data(), n, &n))) return {};
    std::vector<float> at;
    at.reserve(s.size() + 1);
    float x = 0;
    for (const auto& c : clusters) {
        for (unsigned k = 0; k < c.length; ++k) at.push_back(x + c.width * k / c.length);
        x += c.width;
    }
    at.push_back(x);
    if (at.size() != s.size() + 1) return {};   // (clusters not covering the text: no answer)
    return at;
}
// (ClearType up to 48 device pixels, grey above - as Chrome draws text: its LCD glyphs stop there)
Canvas::LargeGray::LargeGray(Canvas& c, float size) : c(c)
{
    if (c.grayText || !c.target) return;
    D2D1_MATRIX_3X2_F m;
    c.target->GetTransform(&m);
    if (size * std::sqrt(m._11 * m._11 + m._12 * m._12) * c.scale > 48) {
        c.textGray(true);
        on = true;
    }
}
Canvas::LargeGray::~LargeGray()
{
    if (on) c.textGray(false);
}
void Canvas::text(Rect r, std::wstring_view s, float size, uint32_t c, bool bold, bool centred)
{
    ProfTick profTick(*this, 3);
    OOIDGET_UI_TRACE("canvas.text");
    if (r.w <= 0 || r.h <= 0 || s.empty()) return;
    IDWriteTextFormat* format = this->format(size, bold, centred);
    if (!format) return;
    // Fits: laid out at its own width (+1) and placed (centred by hand); doesn't: at the box's width in 2 px steps, trimmed.
    const float natural = naturalWidth(format, s);
    const bool fits = natural <= r.w - .5f;
    const float lw = fits ? std::ceil(natural) + 1 : std::max(2.f, std::floor(r.w / 2) * 2);
    wchar_t head[64];
    swprintf_s(head, L"%p|%u|%.1f|%.1f|%d|", (void*)format, fontGen, lw, r.h, fits ? 1 : 0);
    std::wstring key = head;
    key.append(s);
    const auto it = lineLayout(std::move(key), s, format, lw, r.h);
    if (it == layouts.end()) return;
    it->second.frame = frameNo;
    const LargeGray large(*this, size);
    const float x = centred ? r.x + (r.w - lw) / 2 : r.x;
    IDWriteTextLayout* lay = it->second.layout.Get();
    if (sk()) {   // (the Skia frame: the line where DirectWrite lays it out - its box, its baseline - its glyphs shaped and drawn by Skia)
        skSync();
        skiaLine(lay, skFont(format, size, bold ? ooidget::render::boldWeight : ooidget::render::normalWeight), s, c, x, r.y, lw, centred);
        return;
    }
    drawLine(lay, it->first, { x, r.y, lw, r.h }, c);
}
// text's stages. Its layout, made once a key - at its line's width lw and height h, trimmed with an ellipsis where it does
// not fit - and reused; layouts.end(): none made.
Canvas::Layouts::iterator Canvas::lineLayout(std::wstring key, std::wstring_view s, IDWriteTextFormat* format, float lw, float h)
{
    auto it = layouts.find(key);
    if (it != layouts.end()) return it;
    OOIDGET_UI_TRACE("canvas.layout");
    Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    if (FAILED(fonts->CreateTextLayout(s.data(), (UINT32)s.size(), format, lw, h, layout.GetAddressOf()))) return layouts.end();
    TextStyle* style = nullptr;
    for (auto& st : styles)
        if (st.format.Get() == format) style = &st;
    if (style && !style->ellipsis) fonts->CreateEllipsisTrimmingSign(format, style->ellipsis.GetAddressOf());
    DWRITE_TRIMMING trim{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
    layout->SetTrimming(&trim, style ? style->ellipsis.Get() : nullptr);
    if (layouts.size() > 20000) layouts.clear();   // a hard bound; unused ones go anyway (end())
    return layouts.emplace(std::move(key), CachedLayout{ std::move(layout), frameNo }).first;
}
// The Skia frame's line, from x on the layout's top y: where DirectWrite lays it out - centred in its width lw (by Skia's
// own advance), else from the layout's left.
void Canvas::skiaLine(IDWriteTextLayout* lay, const skf::Font& f, std::wstring_view s, uint32_t c, float x, float y, float lw, bool centred)
{
    DWRITE_TEXT_METRICS tm{};
    DWRITE_LINE_METRICS lm{};
    UINT32 nl = 0;
    lay->GetMetrics(&tm);
    lay->GetLineMetrics(&lm, 1, &nl);
    const float adv = skf::advance(f, s), at = centred ? x + (lw - adv) / 2 : x + tm.left;
    skf::text(skFrame, f, s, at, y + tm.top + lm.baseline, c, textAlpha, liveClearType());
}
uint64_t Canvas::nextSerial()
{
    static std::atomic<uint64_t> last{ 0 };
    return ++last;
}
void Canvas::dropTextGroup() noexcept
{
    grouping = false;
    groupLayouts.clear();
    groupPlaces.clear();
}
void Canvas::beginTextGroup(uint64_t version, D2D1_POINT_2F corner)
{
#ifndef _WIN32
    if (!keepsTextPictures()) return;
    grouping = true;
    groupVersion = version;
    groupCorner = corner;
    groupLayouts.clear();
    groupPlaces.clear();
#else
    (void)version;
    (void)corner;
#endif
}
bool Canvas::drawTextGroup(uint64_t version, D2D1_POINT_2F corner)
{
#ifndef _WIN32
    if (!keepsTextPictures()) return false;
    const auto it = keptGroups.find(version);
    if (it == keptGroups.end() || it->second.fontGen != fontGen) return false;
    KeptGroup& kept = it->second;
    kept.frame = frameNo;
    std::vector<ID2D1DeviceContext::TextItem> items;
    items.reserve(kept.layouts.size());
    for (size_t i = 0; i < kept.layouts.size(); ++i) items.push_back({ kept.layouts[i].Get(), { kept.places[i].first.x + corner.x, kept.places[i].first.y + corner.y }, kept.places[i].second });
    target->DrawTextLayouts(items.data(), (UINT32)items.size(), kept.version);
    return true;
#else
    (void)version;
    (void)corner;
    return false;
#endif
}
bool Canvas::keepsTextPictures()
{
#ifndef _WIN32
    return !sk() && target && target->KeepsTextPictures();
#else
    return false;
#endif
}
void Canvas::endTextGroup()
{
    if (!grouping) return;
    grouping = false;
#ifndef _WIN32
    std::vector<ID2D1DeviceContext::TextItem> items;
    items.reserve(groupLayouts.size());
    // (its layouts named too: the same text after a font file came - its layouts made again - is drawn again)
    uint64_t version = ((groupVersion ^ serial_) * 1099511628211ull ^ fontGen) * 1099511628211ull;
    for (size_t i = 0; i < groupLayouts.size(); ++i) {
        items.push_back({ groupLayouts[i].Get(), groupPlaces[i].first, groupPlaces[i].second });
        version = (version ^ (uint64_t)(uintptr_t)groupLayouts[i].Get()) * 1099511628211ull;
    }
    if (!items.empty()) {
        target->DrawTextLayouts(items.data(), (UINT32)items.size(), version);
        for (auto& place : groupPlaces) place.first = D2D1::Point2F(place.first.x - groupCorner.x, place.first.y - groupCorner.y);
        if ((keptGroupTexts += groupLayouts.size()) > 60000) {   // a hard bound; the ones drawn are kept again
            keptGroups.clear();
            keptGroupTexts = groupLayouts.size();
        }
        keptGroups[groupVersion] = { std::move(groupLayouts), std::move(groupPlaces), version, (unsigned)fontGen, (uint64_t)frameNo };
    }
#endif
    dropTextGroup();
}
// The line drawn into box: (a text drawn again as it was) one cached bitmap - DirectWrite's glyph run each frame was most of
// a status bar - unless it is ClearType, drawn onto what is under it each time, never into a transparent bitmap.
void Canvas::drawLine(IDWriteTextLayout* lay, const std::wstring& key, Rect box, uint32_t c)
{
    if (grouping) {   // (one of a group's: drawn with the others, at endTextGroup)
        groupLayouts.emplace_back(lay);
        groupPlaces.push_back({ D2D1::Point2F(box.x, box.y), D2D1::ColorF(c, textAlpha) });
        return;
    }
    wchar_t ck[32];
    swprintf_s(ck, L"|%06x|%.3f", c, textAlpha);
    // (a picture for a Skia frame: its baseline where Skia's live text has it, not snapped to a pixel - kept and live the same)
    const auto opts = skiaFrame ? D2D1_DRAW_TEXT_OPTIONS(D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_NO_SNAP) : D2D1_DRAW_TEXT_OPTIONS_CLIP;
    if (!inSprite && (grayText || !clearType) && sprite(L"text|" + key + ck, box, [&](Rect at) {
            colour(c, textAlpha);
            target->DrawTextLayout(D2D1::Point2F(at.x, at.y), lay, brush.Get(), opts);
        }))
        return;
    colour(c, textAlpha);
    target->DrawTextLayout(D2D1::Point2F(box.x, box.y), lay, brush.Get(), opts);
}
// The Skia frame's font for a format: its face, at size, its weight (the one set, else weight), width and axes.
skf::Font Canvas::skFont(IDWriteTextFormat* format, float size, int weight) const
{
    skf::Font f;
    f.size = size;
    f.weight = weightOverride > 0 ? weightOverride : weight;
    f.stretch = stretchOverride > 0 ? stretchOverride : 5;
    f.italic = italicOverride;
    f.axes = axesOverride;
    f.family = familyName(format);
    if (const FontAlias* alias = selectedAlias(f.weight)) {
        f.fileTypeface = alias->skia.get();
        f.weight = alias->nearestWeight(f.weight);
#ifdef __APPLE__
        // CoreText's layout supports weight but not explicit stretch or axes. Keep the alias on the same coordinates here.
        f.stretch = 5;
        f.axes.clear();
#endif
    }
    return f;
}
// (the Skia frame's text in ClearType: drawn live, onto what is under it - not grey, not into a picture)
bool Canvas::liveClearType() const { return !grayText && clearType && !inSprite; }
float Canvas::paragraphHeight(std::wstring_view s, float width, float size)
{
    if (width <= 0 || s.empty()) return 0;
    auto* format = this->format(size, false, false);
    if (!format) return 0;
    wchar_t head[64];
    swprintf_s(head, L"MH|%p|%u|%.1f|", (void*)format, fontGen, width);
    std::wstring key = head;
    key.append(s);
    auto it = layouts.find(key);
    if (it == layouts.end()) {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (FAILED(fonts->CreateTextLayout(s.data(), (UINT32)s.size(), format, width, 1000000, layout.GetAddressOf()))) return 0;
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        it = layouts.emplace(std::move(key), CachedLayout{ std::move(layout), frameNo }).first;
    }
    it->second.frame = frameNo;
    DWRITE_TEXT_METRICS metrics{};
    it->second.layout->GetMetrics(&metrics);
    return std::ceil(metrics.height);
}
void Canvas::paragraph(Rect r, std::wstring_view s, float size, uint32_t c, bool top)
{
    ProfTick profTick(*this, 3);
    if (r.w <= 0 || r.h <= 0 || s.empty()) return;
    IDWriteTextFormat* format = this->format(size, false, false);
    if (!format) return;
    wchar_t head[64];
    swprintf_s(head, L"W|%p|%u|%.1f|%.1f|%d|", (void*)format, fontGen, r.w, r.h, top ? 1 : 0);
    std::wstring key = head;
    key.append(s);
    auto it = layouts.find(key);
    if (it == layouts.end()) {
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        if (FAILED(fonts->CreateTextLayout(s.data(), (UINT32)s.size(), format, r.w, r.h, layout.GetAddressOf()))) return;
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        if (top) layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        it = layouts.emplace(std::move(key), CachedLayout{ std::move(layout), frameNo }).first;
    }
    it->second.frame = frameNo;
    if (sk()) {   // (the Skia frame: each line where DirectWrite wraps and places it, its glyphs Skia's)
        skSync();
        skiaParagraph(it->second.layout.Get(), skFont(format, size, ooidget::render::normalWeight), s, r, c);
        return;
    }
    colour(c);
    target->DrawTextLayout(D2D1::Point2F(r.x, r.y), it->second.layout.Get(), brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
// paragraph's lines on the Skia frame, those within r: each where DirectWrite wraps and places it.
void Canvas::skiaParagraph(IDWriteTextLayout* lay, const skf::Font& f, std::wstring_view s, Rect r, uint32_t c)
{
    DWRITE_TEXT_METRICS tm{};
    lay->GetMetrics(&tm);
    UINT32 n = 0;
    lay->GetLineMetrics(nullptr, 0, &n);
    std::vector<DWRITE_LINE_METRICS> lines(n);
    if (n) lay->GetLineMetrics(lines.data(), n, &n);
    float top = r.y + tm.top;
    size_t at = 0;
    for (const auto& lm : lines) {
        const size_t len = lm.length - lm.trailingWhitespaceLength;
        if (top + lm.height > r.y && top < r.y + r.h) skf::text(skFrame, f, s.substr(at, std::min(len, s.size() - at)), r.x + tm.left, top + lm.baseline, c, textAlpha, liveClearType());
        at += lm.length;
        top += lm.height;
    }
}
void Canvas::gradient(Rect r, uint32_t top, uint32_t bottom, float ta, float ba, float radius)
{
    ProfTick profTick(*this, 13);
    if (r.w <= 0 || r.h <= 0) return;
    if (sk()) {
        skSync();
        const auto sn = snapped(r);
        skf::linear(skFrame, sn.left, sn.top, sn.right - sn.left, sn.bottom - sn.top, r.x, r.y, r.x, r.y + r.h, { { 0, top, ta }, { 1, bottom, ba } }, radius);
        return;
    }
    D2D1_GRADIENT_STOP stops[] = { { 0, D2D1::ColorF(top, ta) }, { 1, D2D1::ColorF(bottom, ba) } };
    auto* g = linear(stops, 2, D2D1::Point2F(r.x, r.y), D2D1::Point2F(r.x, r.y + r.h));
    if (!g) return;
    if (radius > 0) target->FillRoundedRectangle(D2D1::RoundedRect(snapped(r), radius, radius), g);
    else target->FillRectangle(snapped(r), g);
}
void Canvas::gradientLine(Rect r, const std::vector<uint32_t>& colours, float alpha, float x0, float y0, float x1, float y1)
{
    ProfTick profTick(*this, 13);
    if (r.w <= 0 || r.h <= 0 || colours.size() < 2) return;
    if (sk()) {
        skSync();
        std::vector<skf::Stop> st;
        for (size_t i = 0; i < colours.size(); ++i) st.push_back({ (float)i / (float)(colours.size() - 1), colours[i], alpha });
        const auto sn = snapped(r);
        skf::linear(skFrame, sn.left, sn.top, sn.right - sn.left, sn.bottom - sn.top, x0, y0, x1, y1, st, 0);
        return;
    }
    std::vector<D2D1_GRADIENT_STOP> stops;
    for (size_t i = 0; i < colours.size(); ++i) stops.push_back({ (float)i / (float)(colours.size() - 1), D2D1::ColorF(colours[i]) });
    auto* g = linear(stops.data(), (int)stops.size(), D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1));
    if (!g) return;
    g->SetOpacity(alpha);
    target->FillRectangle(snapped(r), g);
}
void Canvas::shadow(Rect r, float radius, float spread, float alpha)
{
    ProfTick profTick(*this, 22);
    // Stacked expanding rounded rects approximate a gaussian falloff without
    // an effect graph; cheap enough for per-frame use.
    constexpr int steps = 7;
    for (int i = steps; i >= 1; --i) {
        float t = (float)i / steps, grow = spread * t;
        fill({ r.x - grow, r.y - grow + spread * .35f, r.w + 2 * grow, r.h + 2 * grow }, 0x000000, alpha * (1 - t) * (1 - t) * .6f, radius + grow);
    }
}
void Canvas::glow(float x, float y, float radius, uint32_t c, float alpha)
{
    ProfTick profTick(*this, 23);
    // drawn once into an image at the screen's pixels and copied after that (a gradient brush made per call before)
    wchar_t k[64];
    swprintf_s(k, L"glow|%.2f|%06x|%.3f", radius, c, alpha);
    if (radius > 0 && sprite(k, { x - radius, y - radius, 2 * radius, 2 * radius }, [&](Rect at) { glowShape(at.x + at.w / 2, at.y + at.h / 2, radius, c, alpha); })) return;
    glowShape(x, y, radius, c, alpha);
}
void Canvas::glowShape(float x, float y, float radius, uint32_t c, float alpha)
{
    // A smooth falloff (1 - smoothstep), in enough stops that it has no knee to show as a ring.
    if (sk()) {
        skSync();
        std::vector<skf::Stop> st;
        for (int i = 0; i < 9; ++i) {
            const float t = i / 8.f, k = 1 - t * t * (3 - 2 * t);
            st.push_back({ t, c, alpha * k });
        }
        skf::radial(skFrame, x, y, radius, radius, x, y, st);
        return;
    }
    D2D1_GRADIENT_STOP stops[9];
    for (int i = 0; i < 9; ++i) {
        const float t = i / 8.f, k = 1 - t * t * (3 - 2 * t);
        stops[i] = { t, D2D1::ColorF(c, alpha * k) };
    }
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
    if (FAILED(target->CreateGradientStopCollection(stops, 9, collection.GetAddressOf()))) return;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> g;
    if (FAILED(target->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(x, y), D2D1::Point2F(0, 0), radius, radius), collection.Get(), g.GetAddressOf()))) return;
    target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius), g.Get());
}
// softGlow's picture, W x H premultiplied BGRA: centred at (cx, cy), rad pixels across to its edge, in full precision and
// dithered as it is rounded to 8 bits
static std::vector<uint32_t> softGlowPixels(UINT W, UINT H, float cx, float cy, float rad, uint32_t c, float alpha)
{
    std::vector<uint32_t> px((size_t)W * H);
    const float cr = ((c >> 16) & 255) / 255.f, cg = ((c >> 8) & 255) / 255.f, cb = (c & 255) / 255.f;
    uint32_t seed = 0x2545F491u;
    auto rnd = [&] {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return (seed & 0xffff) / 65536.f;
    };
    for (UINT j = 0; j < H; ++j)
        for (UINT i = 0; i < W; ++i) {
            const float dx = (i + .5f - cx) / rad, dy = (j + .5f - cy) / rad, t2 = dx * dx + dy * dy;
            if (t2 >= 1) {
                px[(size_t)j * W + i] = 0;
                continue;
            }
            const float k = 1 - t2, a = alpha * k * k * k * 255;   // (1 - t^2)^3: soft at the centre, easing to nothing at the edge
            const float n = rnd() + rnd() - 1;   // triangular dither, -1..1 level, shared by the channels
            auto q = [&](float v) { return (uint32_t)std::clamp((int)std::floor(v + n + .5f), 0, 255); };
            const uint32_t A = q(a);
            px[(size_t)j * W + i] = (A << 24) | (std::min(A, q(a * cr)) << 16) | (std::min(A, q(a * cg)) << 8) | std::min(A, q(a * cb));   // premultiplied
        }
    return px;
}
void Canvas::softGlow(Rect r, float x, float y, float radius, uint32_t c, float alpha)
{
    ProfTick profTick(*this, 15);
    if (r.w <= 0 || r.h <= 0 || radius <= 0) return;
    // At a quarter of the screen's pixels (a glow this wide has no detail to lose; stretched smoothly, the dither still
    // breaks the steps up), and kept while the size stays within 25 %: a resize redraws it a handful of times, not on
    // every frame (it took ~100 ms a build at full size).
    const UINT W = std::max(2u, (UINT)std::ceil(r.w * scale / 4)), H = std::max(2u, (UINT)std::ceil(r.h * scale / 4));
    const float rx = (x - r.x) / r.w, ry = (y - r.y) / r.h, rr = radius / std::max(r.w, r.h);   // relative: unchanged by a resize
    auto& g = glowCache;
    const bool similar = g.bitmap && std::abs((float)W / g.w - 1) < .25f && std::abs((float)H / g.h - 1) < .25f;
    if (!similar || g.x != rx || g.y != ry || g.radius != rr || g.colour != c || g.alpha != alpha) {
        const std::vector<uint32_t> px = softGlowPixels(W, H, rx * W, ry * H, rr * std::max(W, H), c, alpha);
        g = SoftGlow{};
        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * scale / 4, 96 * scale / 4);
        if (FAILED(target->CreateBitmap(D2D1::SizeU(W, H), px.data(), W * 4, props, g.bitmap.GetAddressOf()))) return;
        g.w = W;
        g.h = H;
        g.x = rx;
        g.y = ry;
        g.radius = rr;
        g.colour = c;
        g.alpha = alpha;
    }
    drawBitmap(g.bitmap.Get(), native(r), 1, D2D1_INTERPOLATION_MODE_LINEAR);
}
void Canvas::glass(Rect r, float radius, uint32_t tint, float alpha)
{
    if (r.w <= 0 || r.h <= 0) return;
    gradient(r, tint, theme::well, alpha, alpha, radius);
    // Top sheen fades out over the upper third, like light on a glass edge.
    gradient({ r.x + 1, r.y + 1, r.w - 2, std::min(r.h * .45f, 90.f) }, 0xffffff, 0xffffff, .12f, 0, std::max(0.f, radius - 1));
    if (sk()) {
        skSync();
        const Rect in = r.inset(.5f);
        skf::strokeRect(skFrame, in.x, in.y, in.w, in.h, 0xffffff, .10f, 1, radius);
    } else {
        colour(0xffffff, .10f);
        target->DrawRoundedRectangle(D2D1::RoundedRect(native(r.inset(.5f)), radius, radius), brush.Get(), 1);
    }
    line(r.x + radius, r.y + 1, r.x + r.w - radius, r.y + 1, 0xffffff, 1, .14f);
}
void Canvas::raised(Rect r, float radius, uint32_t face, bool hover, bool active)
{
    ProfTick profTick(*this, 14);
    if (r.w <= 0 || r.h <= 0) return;
    // the same few faces every frame (a size and a state each): drawn once into an image and copied after that
    wchar_t k[64];
    swprintf_s(k, L"raised|%.2f|%.2f|%.2f|%d", r.w, r.h, radius, (active ? 2 : 0) | (hover ? 1 : 0));
    if (sprite(k, r, [&](Rect at) { raisedShape(at, radius, face, hover, active); })) return;
    raisedShape(r, radius, face, hover, active);
}
void Canvas::raisedShape(Rect r, float radius, uint32_t face, bool hover, bool active)
{
    (void)face;
    const bool square = radius <= 0;   // radius 0: the same face with square corners (a cell-filling button)
    // Vector button face, fitted by image diff to the original button art (mean error
    // 0.3-0.5 / 255). Geometry is designed at 40 px tall and scales with the button
    // height. Layers: dark outer ring; a translucent lavender sheet with a
    // vertical alpha gradient (raised = brighter top, pressed = brighter bottom);
    // three 1-px inner rim bands whose alpha follows y (top / sides / bottom).
    struct Band { float top, side, bottom, dark; };
    struct Face {
        float aTop, aBottom, f;
        Band band[3];
    };
    static const Face normal{ .1225f, .0488f, .0862f, { { .0725f, .0775f, .0725f, 1 }, { .030f, .0375f, .040f, 1 }, { .0125f, .015f, .0125f, 1 } } };
    static const Face hovered{ .1038f, .0412f, .1687f, { { .1775f, .0725f, .0725f, .3125f }, { .0925f, .035f, .035f, .15f }, { .0125f, .015f, .015f, .4625f } } };
    static const Face pressed{ .055f, .14f, .09f, { { .07f, .08f, .07f, 1 }, { .04f, .03f, .04f, 1 }, { .07f, 0, .065f, 1 } } };
    const Face& F = active ? pressed : hover ? hovered : normal;
    constexpr uint32_t sheet = 0xd4d0de, rimColour = 0xe9e7ef;
    const float k = r.h / 40, R = square ? 0 : 12 * k, ring = 2 * k;
    float br = 0;
    const Rect body = raisedBody(r, &br);   // = r inset by the ring, radius R - ring
    if (square) br = 0;
    colour(0x000000, .20f);   // lighter than the art's .32: it read as a heavy drop shadow
    target->DrawRoundedRectangle(D2D1::RoundedRect(native(r.inset(ring / 2)), std::max(0.f, R - ring / 2), std::max(0.f, R - ring / 2)), brush.Get(), ring);
    gradient(body, sheet, sheet, F.aTop, F.aBottom, br);
    auto rgb = [](uint32_t c, float m) { return D2D1::ColorF(((c >> 16) & 255) * m / 255.f, ((c >> 8) & 255) * m / 255.f, (c & 255) * m / 255.f); };
    for (int i = 0; i < 3; ++i) {
        const Band& B = F.band[i];
        auto c0 = rgb(rimColour, B.dark), c1 = rgb(rimColour, 1);
        D2D1_GRADIENT_STOP stops[] = { { 0, { c0.r, c0.g, c0.b, B.top } }, { F.f, { c1.r, c1.g, c1.b, B.side } }, { 1 - F.f, { c1.r, c1.g, c1.b, B.side } }, { 1, { c1.r, c1.g, c1.b, B.bottom } } };
        auto* rim = linear(stops, 4, D2D1::Point2F(body.x, body.y), D2D1::Point2F(body.x, body.y + body.h));
        if (!rim) continue;
        const float in = k * (i + .5f);
        target->DrawRoundedRectangle(D2D1::RoundedRect(native(body.inset(in)), std::max(0.f, br - in), std::max(0.f, br - in)), rim, k);
    }
}
void Canvas::well(Rect r, float radius)
{
    ProfTick profTick(*this, 19);
    if (r.w <= 0 || r.h <= 0) return;
    gradient(r, 0x23202a, 0x2d2b30, 1, 1, radius);   // darker at the top: reads as inset
    gradient({ r.x + 1, r.y + 1, r.w - 2, std::min(8.f, r.h * .3f) }, 0x000000, 0x000000, .35f, 0, std::max(0.f, radius - 1));
    if (sk()) {
        skSync();
        const Rect in = r.inset(.5f);
        skf::strokeRect(skFrame, in.x, in.y, in.w, in.h, 0x3d3b43, .55f, 1, radius);
        return;
    }
    colour(0x3d3b43, .55f);
    target->DrawRoundedRectangle(D2D1::RoundedRect(native(r.inset(.5f)), radius, radius), brush.Get(), 1);
}
void Canvas::diamond(float cx, float cy, float hw, float hh, uint32_t top, uint32_t bottom)
{
    ProfTick profTick(*this, 20);
    if (sk()) {
        skSync();
        auto pts = [&](float g) { return std::vector<float>{ cx, cy - hh - g, cx + hw + g, cy, cx, cy + hh + g, cx - hw - g, cy }; };
        skf::polygon(skFrame, pts(1), 0x000000, .5f);
        skf::polygonLinear(skFrame, pts(0), cx, cy - hh, cx, cy + hh, { { 0, top, 1 }, { 1, bottom, 1 } });
        skf::strokePolygon(skFrame, pts(0), 0xffffff, .35f, .8f);
        return;
    }
    auto shape = [&](float grow) {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return path;
        sink->BeginFigure({ cx, cy - hh - grow }, D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine({ cx + hw + grow, cy });
        sink->AddLine({ cx, cy + hh + grow });
        sink->AddLine({ cx - hw - grow, cy });
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        return path;
    };
    auto outer = shape(1.f), body = shape(0.f);
    if (!outer || !body) return;
    colour(0x000000, .5f);
    target->FillGeometry(outer.Get(), brush.Get());
    D2D1_GRADIENT_STOP stops[] = { { 0, D2D1::ColorF(top) }, { 1, D2D1::ColorF(bottom) } };
    if (auto* g = linear(stops, 2, D2D1::Point2F(cx, cy - hh), D2D1::Point2F(cx, cy + hh))) target->FillGeometry(body.Get(), g);
    colour(0xffffff, .35f);
    target->DrawGeometry(body.Get(), brush.Get(), .8f);
}
void Canvas::spinner(float cx, float cy, float rad, uint32_t c, float phase)
{
    circle(cx, cy, rad + 1.5f, 0x000000, .25f);
    const int N = 24;
    float a0 = phase * 6.2831853f;
    for (int k = 0; k < N; ++k) {
        float u = (float)k / N, a = a0 + u * 4.712389f, b = a0 + (k + 1.f) / N * 4.712389f;
        line(cx + rad * std::sin(a), cy - rad * std::cos(a), cx + rad * std::sin(b), cy - rad * std::cos(b), c, 2, .15f + .85f * u);
    }
}
static Microsoft::WRL::ComPtr<ID2D1PathGeometry> pathOf(ID2D1Factory1* f, const std::vector<float>& xy, bool closed)
{
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (xy.size() < 4 || FAILED(f->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return nullptr;
    sink->BeginFigure({ xy[0], xy[1] }, closed ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
    for (size_t i = 2; i + 1 < xy.size(); i += 2) sink->AddLine({ xy[i], xy[i + 1] });
    sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
    sink->Close();
    return path;
}
void Canvas::polygon(const std::vector<float>& xy, uint32_t c, float a)
{
    if (sk()) {
        skSync();
        skf::polygon(skFrame, xy, c, a);
        return;
    }
    if (auto p = pathOf(factory.Get(), xy, true)) {
        ProfTick profTick(*this, 8);
        colour(c, a);
        target->FillGeometry(p.Get(), brush.Get());
    }
}
// Polygon filled with a vertical linear gradient over [y0, y1].
void Canvas::polygonGradient(const std::vector<float>& xy, float y0, float y1, uint32_t top, uint32_t bottom, float ta, float ba)
{
    ProfTick profTick(*this, 9);
    if (sk()) {
        skSync();
        skf::polygonLinear(skFrame, xy, 0, y0, 0, y1, { { 0, top, ta }, { 1, bottom, ba } });
        return;
    }
    auto p = pathOf(factory.Get(), xy, true);
    if (!p) return;
    D2D1_GRADIENT_STOP stops[] = { { 0, D2D1::ColorF(top, ta) }, { 1, D2D1::ColorF(bottom, ba) } };
    if (auto* g = linear(stops, 2, D2D1::Point2F(0, y0), D2D1::Point2F(0, y1))) target->FillGeometry(p.Get(), g);
}
void Canvas::polyline(const std::vector<float>& xy, uint32_t c, float w, float a, bool roundCaps)
{
    if (sk()) {
        skSync();
        skf::polyline(skFrame, xy, c, a, w, roundCaps);
        return;
    }
    if (auto p = pathOf(factory.Get(), xy, false)) {
        ProfTick profTick(*this, 10);
        colour(c, a);
        if (roundCaps && !roundStroke) {
            D2D1_STROKE_STYLE_PROPERTIES1 sp = D2D1::StrokeStyleProperties1(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
            Microsoft::WRL::ComPtr<ID2D1StrokeStyle1> s;
            if (SUCCEEDED(factory->CreateStrokeStyle(sp, nullptr, 0, s.GetAddressOf()))) roundStroke = s;
        }
        target->DrawGeometry(p.Get(), brush.Get(), w, roundCaps ? roundStroke.Get() : nullptr);
    }
}
void Canvas::strokeClosed(const std::vector<float>& xy, uint32_t c, float w, float a)
{
    if (sk()) {
        skSync();
        skf::strokePolygon(skFrame, xy, c, a, w, true);
        return;
    }   // (the Skia frame: the same closed, round-joined stroke)
    if (auto p = pathOf(factory.Get(), xy, true)) {
        ProfTick profTick(*this, 10);
        colour(c, a);
        if (!roundJoin) {   // (as SVG's stroke-linejoin="round" on a closed path: no ends, every corner rounded)
            const D2D1_STROKE_STYLE_PROPERTIES1 sp = D2D1::StrokeStyleProperties1(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND);
            Microsoft::WRL::ComPtr<ID2D1StrokeStyle1> s;
            if (SUCCEEDED(factory->CreateStrokeStyle(sp, nullptr, 0, s.GetAddressOf()))) roundJoin = s;
        }
        target->DrawGeometry(p.Get(), brush.Get(), w, roundJoin.Get());
    }
}
void Canvas::circle(float x, float y, float r, uint32_t c, float a)
{
    ProfTick profTick(*this, 21);
    if (sk()) {
        skSync();
        skf::ellipse(skFrame, x, y, r, r, c, a);
        return;
    }
    colour(c, a);
    target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), r, r), brush.Get());
}
// Full-colour SVG (its own fills/gradients), viewBox vw x vh, fitted into r.
bool Canvas::graphic(Rect r, std::wstring_view name, float vw, float vh)
{
    ProfTick profTick(*this, 6);
    if (sk() && !inSprite) return sprite(L"graphic|" + std::wstring(name), r, [&](Rect at) { graphic(at, name, vw, vh); });   // (the Skia frame: made by Direct2D, drawn by Skia)
    auto key = L"#" + std::wstring(name);
    auto it = icons.find(key);
    if (it == icons.end()) {
        const auto bytes = assets::svg(name);
        if (bytes.empty()) return false;
        Microsoft::WRL::ComPtr<IStream> stream;
        Microsoft::WRL::ComPtr<ID2D1SvgDocument> svg;
        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), (UINT)bytes.size()));
        if (!stream || FAILED(target->CreateSvgDocument(stream.Get(), D2D1::SizeF(vw, vh), svg.GetAddressOf()))) return false;
        it = icons.emplace(std::move(key), std::move(svg)).first;
    }
    float k = std::min(r.w / vw, r.h / vh);
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    target->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(r.x + (r.w - vw * k) / 2, r.y + (r.h - vh * k) / 2) * old);
    target->DrawSvgDocument(it->second.Get());
    target->SetTransform(old);
    return true;
}
void Canvas::pushOpacity(float alpha)
{
    if (sk()) {
        skSync();
        skf::layer(skFrame, alpha, nullptr);
        return;
    }
    target->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), std::clamp(alpha, 0.f, 1.f)), nullptr);
}
void Canvas::popOpacity()
{
    if (sk()) {
        skf::pop(skFrame);
        return;
    }
    target->PopLayer();
}
bool Canvas::targetBitmap(Microsoft::WRL::ComPtr<ID2D1Bitmap1>& out) const
{
    if (!target) return false;
    Microsoft::WRL::ComPtr<ID2D1Image> img;
    target->GetTarget(img.GetAddressOf());
    return img && SUCCEEDED(img.As(&out));
}
// (device pixels x0, y0, W x H of a bitmap, premultiplied BGRA, read back through a CPU copy)
bool Canvas::readBack(ID2D1Bitmap1* from, int x0, int y0, UINT W, UINT H, std::vector<uint8_t>& out)
{
    float dx = 96, dy = 96;
    target->GetDpi(&dx, &dy);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpu;
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, from->GetPixelFormat(), dx, dy);   // (its own format: an opaque window's alpha ignored)
    if (FAILED(target->CreateBitmap(D2D1::SizeU(W, H), nullptr, 0, props, cpu.GetAddressOf()))) return false;
    const D2D1_POINT_2U at = D2D1::Point2U(0, 0);
    const D2D1_RECT_U rect = D2D1::RectU(x0, y0, x0 + W, y0 + H);
    if (FAILED(cpu->CopyFromBitmap(&at, from, &rect))) return false;
    D2D1_MAPPED_RECT m;
    if (FAILED(cpu->Map(D2D1_MAP_OPTIONS_READ, &m))) return false;
    out.resize((size_t)W * H * 4);
    for (UINT y = 0; y < H; ++y) memcpy(&out[(size_t)y * W * 4], m.bits + (size_t)y * m.pitch, (size_t)W * 4);
    cpu->Unmap();
    return true;
}
namespace {
// (a device rectangle's whole pixels within a surface of that size: x0..x1 across, y0..y1 down - none when x1 <= x0 or y1 <= y0)
struct DeviceSpan { int x0, y0, x1, y1; };
DeviceSpan deviceSpan(Rect dev, D2D1_SIZE_U size)
{
    return { std::max(0, (int)std::floor(dev.x)), std::max(0, (int)std::floor(dev.y)), std::min((int)size.width, (int)std::ceil(dev.x + dev.w)),
             std::min((int)size.height, (int)std::ceil(dev.y + dev.h)) };
}
// (n premultiplied BGRA pixels of a group, src, blended onto the backdrop's, back, by the mode's formula - BGRA in and
// out, the formulas' RGBA)
std::vector<uint8_t> blendPixels(ooidget_ui::blend::Mode mode, const std::vector<uint8_t>& src, const std::vector<uint8_t>& back, size_t n)
{
    std::vector<uint8_t> out(n * 4);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t s[4] = { src[i * 4 + 2], src[i * 4 + 1], src[i * 4], src[i * 4 + 3] }, b[4] = { back[i * 4 + 2], back[i * 4 + 1], back[i * 4], back[i * 4 + 3] };
        uint8_t o[4];
        ooidget_ui::blend::pixel(mode, s, b, o);
        out[i * 4] = o[2];
        out[i * 4 + 1] = o[1];
        out[i * 4 + 2] = o[0];
        out[i * 4 + 3] = o[3];
    }
    return out;
}
}
void Canvas::backdrop(const std::vector<float>& P, float sigma, const std::array<float, 20>& matrix, float refract, float refractWidth)
{
    if (P.size() < 6) return;
    float x0f = P[0], y0f = P[1], x1f = P[0], y1f = P[1];
    for (size_t i = 0; i + 1 < P.size(); i += 2) {
        x0f = std::min(x0f, P[i]);
        x1f = std::max(x1f, P[i]);
        y0f = std::min(y0f, P[i + 1]);
        y1f = std::max(y1f, P[i + 1]);
    }
    const float pad = 3 * sigma + 1;
    Rect dev;
    if (!deviceRect({ x0f - pad, y0f - pad, x1f - x0f + 2 * pad, y1f - y0f + 2 * pad }, dev)) return;
    const float k = dev.w / (x1f - x0f + 2 * pad);   // (device pixels per unit, here)
    if (sk()) {
        skSync();
        skf::backdrop(skFrame, P, sigma * k, matrix.data(), refract * k, refractWidth * k);
        return;
    }
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> under;
    if (!targetBitmap(under)) return;
    const auto [x0, y0, x1, y1] = deviceSpan(dev, under->GetPixelSize());
    if (x1 <= x0 || y1 <= y0) return;
    const UINT W = (UINT)(x1 - x0), H = (UINT)(y1 - y0);
    target->Flush();
    std::vector<uint8_t> bytes;
    if (!readBack(under.Get(), x0, y0, W, H, bytes)) return;
    std::vector<uint32_t> px((size_t)W * H);
    memcpy(px.data(), bytes.data(), bytes.size());
    if (under->GetPixelFormat().alphaMode == D2D1_ALPHA_MODE_IGNORE)
        for (auto& v : px) v |= 0xff000000u;   // (an opaque window: its alpha whatever it holds)
    ooidget_ui::backdrop::apply(px, (int)W, (int)H, sigma * k, matrix);
    if (refract > 0 && refractWidth > 0) {   // (refraction: the map on these device pixels, the outline put on them)
        std::vector<float> dp(P.size());
        for (size_t i = 0; i + 1 < P.size(); i += 2) {
            dp[i] = dev.x + (P[i] - (x0f - pad)) * k;
            dp[i + 1] = dev.y + (P[i + 1] - (y0f - pad)) * k;
        }
        const auto map = ooidget_ui::backdrop::refractionMap(dp, x0, y0, 1, (int)W, (int)H, refract * k, refractWidth * k);
        ooidget_ui::backdrop::displace(px, (int)W, (int)H, map, 2 * refract * k);
    }
    float dx = 96, dy = 96;
    target->GetDpi(&dx, &dy);
    const float s = dx / 96;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> made;
    const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dx, dy);
    if (FAILED(target->CreateBitmap(D2D1::SizeU(W, H), px.data(), W * 4, props, made.GetAddressOf()))) return;
    clipPath(P);
    D2D1_MATRIX_3X2_F view;
    target->GetTransform(&view);
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->DrawBitmap(made.Get(), D2D1::RectF(x0 / s, y0 / s, x1 / s, y1 / s), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);   // (over what was there: the filtered copy of it)
    target->SetTransform(view);
    unclip();
}
bool Canvas::pushGroup(uint8_t mode, Rect r)
{
    if (sk()) {
        skSync();
        const float b[4] = { r.x, r.y, r.w, r.h };
        skf::group(skFrame, mode, mode ? b : nullptr);   // (isolated: all of it, as Direct2D's whole surface)
        groupAt(mode, r, true, false);
        ++groupDepth;
        return true;
    }
    if (!target || !d2dDevice) return false;
    Microsoft::WRL::ComPtr<ID2D1Image> img;
    target->GetTarget(img.GetAddressOf());
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> under;
    if (!img || FAILED(img.As(&under))) return false;
    const D2D1_SIZE_U size = under->GetPixelSize();
    float dx = 96, dy = 96;
    target->GetDpi(&dx, &dy);
    Group& g = groupAt(mode, r, false, false);
    if (!groupSurface(g, size, dx, dy)) return false;
    D2D1_MATRIX_3X2_F view;
    target->GetTransform(&view);
    g.context->SetTarget(g.bitmap.Get());
    g.context->SetDpi(dx, dy);
    g.context->SetAntialiasMode(target->GetAntialiasMode());
    g.context->SetTextAntialiasMode(target->GetTextAntialiasMode());
    g.context->BeginDraw();
    g.context->SetTransform(D2D1::Matrix3x2F::Identity());
    g.context->Clear(D2D1::ColorF(0, 0, 0, 0));
    g.context->SetTransform(view);
    std::swap(target, g.context);
    ++groupDepth;
    return true;
}
// The group at the next nesting level (one context and surface a level, kept), set for mode over r - drawn by Skia, or a filter.
Canvas::Group& Canvas::groupAt(uint8_t mode, Rect r, bool skia, bool filter)
{
    if (groups.size() <= groupDepth) groups.emplace_back();
    Group& g = groups[groupDepth];
    g.mode = mode;
    g.r = r;
    g.skia = skia;
    g.filter = filter;
    return g;
}
// A group's context, and its surface at the size (and DPI) of the one drawn on; false: either not made.
bool Canvas::groupSurface(Group& g, D2D1_SIZE_U size, float dx, float dy)
{
    if (!g.context) {
        Microsoft::WRL::ComPtr<ID2D1DeviceContext> dc;
        if (FAILED(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, dc.GetAddressOf())) || FAILED(dc.As(&g.context))) return false;
    }
    if (g.bitmap && g.bitmap->GetPixelSize().width == size.width && g.bitmap->GetPixelSize().height == size.height) return true;
    g.bitmap.Reset();
    return SUCCEEDED(g.context->CreateBitmap(size, nullptr, 0, premultiplied(D2D1_BITMAP_OPTIONS_TARGET, dx, dy), g.bitmap.GetAddressOf()));
}
bool Canvas::pushFilter(float sigma, const std::array<float, 20>& matrix, const std::vector<float>& clip, Rect r)
{
    if (sk()) {
        Rect dev;
        const float k = deviceRect(r, dev) && r.w > 0 ? dev.w / r.w : 1;
        skSync();
        skf::filterGroup(skFrame, sigma * k, matrix.data(), clip);
        groupAt(0, r, true, true);
        ++groupDepth;
        return true;
    }
    if (!pushGroup(0, r)) return false;
    Group& g = groups[groupDepth - 1];
    g.filter = true;
    g.sigma = sigma;
    g.matrix = matrix;
    g.clip = clip;
    return true;
}
void Canvas::popGroup()
{
    if (!groupDepth) return;
    Group& g = groups[--groupDepth];
    if (g.skia) {
        skf::pop(skFrame);
        return;
    }
    D2D1_MATRIX_3X2_F view;
    target->GetTransform(&view);
    target->EndDraw();
    target->SetTarget(nullptr);
    std::swap(target, g.context);
    target->SetTransform(view);
    float dx = 96, dy = 96;
    target->GetDpi(&dx, &dy);
    const D2D1_SIZE_U size = g.bitmap->GetPixelSize();
    const float k = dx / 96;
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    if (g.filter) {   // (filtered: its pixels over the area it reaches, blurred and put through the matrix, laid over what is under it)
        target->SetTransform(view);
        popFiltered(g, view, dx, dy);
        return;
    }
    if (!g.mode) {   // (isolated: laid over what is under it as one picture)
        target->DrawBitmap(g.bitmap.Get(), D2D1::RectF(0, 0, size.width / k, size.height / k), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        target->SetTransform(view);
        return;
    }
    // (blended: the backdrop under the area it reaches read back, each pixel blended by the mode's formula, put back in its place)
    target->SetTransform(view);
    popBlended(g, view, dx, dy);
}
// popGroup's filtered group: its pixels over the area it reaches (r through the view) blurred and put through the matrix,
// then laid over what is under it - inside its clip outline, when it has one.
void Canvas::popFiltered(const Group& g, const D2D1_MATRIX_3X2_F& view, float dx, float dy)
{
    const D2D1_SIZE_U size = g.bitmap->GetPixelSize();
    const float k = dx / 96;
    const Rect r = g.r;
    Rect dev;
    if (!deviceRect(r, dev)) return;
    const auto [x0, y0, x1, y1] = deviceSpan(dev, size);
    if (x1 <= x0 || y1 <= y0) return;
    const UINT W = (UINT)(x1 - x0), H = (UINT)(y1 - y0);
    std::vector<uint8_t> bytes;
    if (!readBack(g.bitmap.Get(), x0, y0, W, H, bytes)) return;
    std::vector<uint32_t> px((size_t)W * H);
    memcpy(px.data(), bytes.data(), bytes.size());
    ooidget_ui::backdrop::apply(px, (int)W, (int)H, g.sigma * (r.w > 0 ? dev.w / r.w : 1), g.matrix);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> made;
    if (FAILED(target->CreateBitmap(D2D1::SizeU(W, H), px.data(), W * 4, premultiplied(D2D1_BITMAP_OPTIONS_NONE, dx, dy), made.GetAddressOf()))) return;
    const bool clipped = g.clip.size() >= 6;
    if (clipped) clipPath(g.clip);
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->DrawBitmap(made.Get(), D2D1::RectF(x0 / k, y0 / k, x1 / k, y1 / k), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    target->SetTransform(view);
    if (clipped) unclip();
}
// popGroup's blended group: the backdrop under the area it reaches (r through the view; all of it, when that is no box)
// read back, each pixel blended by the mode's formula, put back in its place.
void Canvas::popBlended(const Group& g, const D2D1_MATRIX_3X2_F& view, float dx, float dy)
{
    const D2D1_SIZE_U size = g.bitmap->GetPixelSize();
    const float k = dx / 96;
    Rect dev;
    if (!deviceRect(g.r, dev)) dev = { 0, 0, (float)size.width, (float)size.height };
    const auto [x0, y0, x1, y1] = deviceSpan(dev, size);
    if (x1 <= x0 || y1 <= y0) return;
    const UINT W = (UINT)(x1 - x0), H = (UINT)(y1 - y0);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> under;
    if (!targetBitmap(under)) return;
    target->Flush();
    std::vector<uint8_t> back, src;
    if (!readBack(under.Get(), x0, y0, W, H, back) || !readBack(g.bitmap.Get(), x0, y0, W, H, src)) return;
    const std::vector<uint8_t> out = blendPixels((ooidget_ui::blend::Mode)g.mode, src, back, (size_t)W * H);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> made;
    if (FAILED(target->CreateBitmap(D2D1::SizeU(W, H), out.data(), W * 4, premultiplied(D2D1_BITMAP_OPTIONS_NONE, dx, dy), made.GetAddressOf()))) return;
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_COPY);
    target->DrawBitmap(made.Get(), D2D1::RectF(x0 / k, y0 / k, x1 / k, y1 / k), 1, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    target->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    target->SetTransform(view);
}
// svg's drawing through its stages: the document, where it is drawn and how, and - drawn live - its upright raster's pixels
struct Canvas::SvgDraw {
    Rect r;
    const std::wstring& key;
    ID2D1SvgDocument* doc;
    float vw, vh, angle, alpha;
    D2D1_MATRIX_3X2_F old{};   // (the view it is drawn under)
    float zx = 1, zy = 1;   // (device pixels a unit across and down)
    UINT W = 0, H = 0;
};
bool Canvas::svg(Rect r, const std::wstring& key, std::string_view text, float vw, float vh, float angle, float alpha)
{
    ProfTick profTick(*this, 6);
    OOIDGET_UI_TRACE("canvas.svg");
    if (sk() && !inSprite) {
        wchar_t k[64];
        swprintf_s(k, L"svgdoc|%.2f|%.3f|", angle, alpha);
        return sprite(k + key, r, [&](Rect at) { svg(at, key, text, vw, vh, angle, alpha); });
    }   // (the Skia frame: made by Direct2D, drawn by Skia)
    if (r.w <= 0 || r.h <= 0 || vw <= 0 || vh <= 0) return false;
    ID2D1SvgDocument* doc = svgDocument(L"svg|" + key, text, vw, vh);
    if (!doc) return false;
    SvgDraw d{ r, key, doc, vw, vh, angle, alpha };
    target->GetTransform(&d.old);
    // drawn live (a frame's parts): rasterised once, upright, at the device pixels it covers (the transform's zoom
    // included) and blitted - turned by the angle - instead of the SVG renderer every frame; inside a cached drawing
    // (already a bitmap) it draws directly
    if (!inSprite && upright(d.old) && svgPicture(d)) return true;
    const bool faded = alpha < 1;   // (as a whole, through a layer: its overlapping parts don't show through each other)
    if (faded) target->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), std::max(0.f, alpha)), nullptr);
    target->SetTransform(D2D1::Matrix3x2F::Rotation(angle, D2D1::Point2F(vw / 2, vh / 2)) * D2D1::Matrix3x2F::Scale(r.w / vw, r.h / vh) * D2D1::Matrix3x2F::Translation(r.x, r.y) * d.old);
    target->DrawSvgDocument(doc);
    target->SetTransform(d.old);
    if (faded) target->PopLayer();
    return true;
}
namespace {
#ifdef _WIN32
// (one tag's colours written #rrggbbaa or #rgba made opaque, each one's alpha its own opacity attribute)
std::string tagWithOpacity(const std::string& tag, const std::regex& colours)
{
    std::string out;
    auto from = tag.cbegin();
    for (std::sregex_iterator hit(tag.begin(), tag.end(), colours), end; hit != end; ++hit) {
        const std::string attribute = (*hit)[1], quote = (*hit)[2];
        std::string hex = (*hit)[3];
        if (hex.size() == 4) hex = std::string{ hex[0], hex[0], hex[1], hex[1], hex[2], hex[2], hex[3], hex[3] };
        const std::string opacity = attribute == "stop-color" ? "stop-opacity" : attribute + "-opacity";
        char alpha[16];
        std::snprintf(alpha, sizeof alpha, "%.4g", std::stoi(hex.substr(6), nullptr, 16) / 255.0);
        out.append(from, (*hit)[0].first);
        out += attribute + "=" + quote + "#" + hex.substr(0, 6) + quote;
        if (tag.find(opacity + "=") == std::string::npos) out += " " + opacity + "=" + quote + alpha + quote;
        from = (*hit)[0].second;
    }
    out.append(from, tag.cend());
    return out;
}
// An SVG as the target's reader takes it. Direct2D's reads #rrggbb, not #rrggbbaa or #rgba: it draws such a fill or
// stroke black (the reader's listings and tables, #0000000a, came out solid). The alpha goes to the element's own opacity
// attribute, as SVG 1.1 has it; one that has the attribute already keeps it (the colour made opaque).
std::string svgForReader(std::string_view svg)
{
    static const std::regex tags(R"(<[A-Za-z][^>]*>)");
    // (escaped, not a raw string: lizard loses its place at a raw one holding quotes and counts the file's rest as one function)
    static const std::regex colours("\\b(fill|stroke|stop-color)\\s*=\\s*([\"'])#([0-9a-fA-F]{8}|[0-9a-fA-F]{4})\\2");
    std::string out;
    const std::string text(svg);
    auto last = text.cbegin();
    for (std::sregex_iterator tag(text.begin(), text.end(), tags), end; tag != end; ++tag) {
        out.append(last, (*tag)[0].first);
        out += tagWithOpacity(tag->str(), colours);
        last = (*tag)[0].second;
    }
    out.append(last, text.cend());
    return out;
}
#else
// An SVG as the target's reader takes it: as written. The stand-ins' readers take a colour's own alpha (the core's
// parser) and multiply the opacity attributes by it, which a rewrite into those attributes would lose.
std::string_view svgForReader(std::string_view svg) { return svg; }
#endif
}
// svg's stages. Its document, parsed once a key (a failed one stays null: not parsed again each frame).
ID2D1SvgDocument* Canvas::svgDocument(const std::wstring& k, std::string_view text, float vw, float vh)
{
    auto it = icons.find(k);
    if (it == icons.end()) {
        Microsoft::WRL::ComPtr<IStream> stream;
        Microsoft::WRL::ComPtr<ID2D1SvgDocument> doc;
        const auto source = svgForReader(text);
        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(source.data()), (UINT)source.size()));
        if (!stream || FAILED(target->CreateSvgDocument(stream.Get(), D2D1::SizeF(vw, vh), doc.GetAddressOf()))) doc.Reset();
        it = icons.emplace(k, std::move(doc)).first;
    }
    return it->second.Get();
}
// Drawn live: its upright raster - one a size - blitted, turned by the angle; false: no raster (drawn as vectors).
bool Canvas::svgPicture(SvgDraw& d)
{
    d.zx = std::abs(d.old._11) * scale;
    d.zy = std::abs(d.old._22) * scale;
    d.W = (UINT)std::ceil(d.r.w * d.zx - 1e-3f);   // (whole pixels but for float's error: never one more)
    d.H = (UINT)std::ceil(d.r.h * d.zy - 1e-3f);
    auto* doc = d.doc;
    auto* bmp = spriteBitmap(L"svgbmp|" + d.key, d.W, d.H, [&](Rect at) {
        target->SetTransform(D2D1::Matrix3x2F::Scale(at.w / d.vw, at.h / d.vh));
        target->DrawSvgDocument(doc);
        target->SetTransform(D2D1::Matrix3x2F::Identity());
    });
    if (!bmp) return false;
    if (d.angle != 0) {
        if (svgTurned(d, bmp)) return true;
        target->SetTransform(D2D1::Matrix3x2F::Rotation(d.angle, D2D1::Point2F(d.r.x + d.r.w / 2, d.r.y + d.r.h / 2)) * d.old);
    }
    drawBitmap(bmp, D2D1::RectF(d.r.x, d.r.y, d.r.x + d.r.w, d.r.y + d.r.h), std::clamp(d.alpha, 0.f, 1.f), d.angle != 0 ? D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC : D2D1_INTERPOLATION_MODE_LINEAR);
    target->SetTransform(d.old);
    return true;
}
// Turned: each half degree turned once (high quality) into a bitmap of its own, then blitted as it is - a cubic turn of the
// bitmap every frame was most of a front's frame (a knob's pointer: dozens a frame); false: not made.
bool Canvas::svgTurned(const SvgDraw& d, ID2D1Bitmap1* bmp)
{
    const Rect r = d.r;
    const float zx = d.zx, zy = d.zy;
    const int q = (int)std::lround(d.angle * 2);
    const float qa = q / 2.f;
    const float side = std::ceil(std::sqrt(r.w * r.w + r.h * r.h));   // (room for its corners at any angle)
    const UINT S = (UINT)std::ceil(side * std::max(zx, zy));
    auto* turned = spriteBitmap(L"svgrot|" + d.key + L"|" + std::to_wstring(d.W) + L"x" + std::to_wstring(d.H) + L"|" + std::to_wstring(q), S, S,
                                [&](Rect at) { /* (its upright raster's size in the key: re-rendered, turned anew) */
                                               const float cx = at.w / 2, cy = at.h / 2;
                                               target->SetTransform(D2D1::Matrix3x2F::Rotation(qa, D2D1::Point2F(cx, cy)));
                                               drawBitmap(bmp, D2D1::RectF(cx - r.w / 2 * zx / scale, cy - r.h / 2 * zy / scale, cx + r.w / 2 * zx / scale, cy + r.h / 2 * zy / scale), 1,
                                                          D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
                                               target->SetTransform(D2D1::Matrix3x2F::Identity());
                                });
    if (!turned) return false;
    const float cx = r.x + r.w / 2, cy = r.y + r.h / 2, hs = side / 2;
    drawBitmap(turned, D2D1::RectF(cx - hs, cy - hs, cx + hs, cy + hs), std::clamp(d.alpha, 0.f, 1.f), D2D1_INTERPOLATION_MODE_LINEAR);
    return true;
}
bool Canvas::icon(Rect r, std::wstring_view name, uint32_t c)
{
    ProfTick profTick(*this, 5);
    auto key = std::wstring(name);
    auto it = icons.find(key);
    if (it == icons.end()) {
        const auto bytes = assets::svg(key);
        if (bytes.empty()) return false;
        Microsoft::WRL::ComPtr<IStream> stream;
        Microsoft::WRL::ComPtr<ID2D1SvgDocument> svg;
        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), (UINT)bytes.size()));
        if (!stream || FAILED(target->CreateSvgDocument(stream.Get(), D2D1::SizeF(24, 24), svg.GetAddressOf()))) return false;
        it = icons.emplace(std::move(key), std::move(svg)).first;
    }
    wchar_t k[24];
    swprintf_s(k, L"|%06x", c);
    auto* svg = it->second.Get();
    if (sprite(L"icon|" + std::wstring(name) + k, r, [&](Rect at) { iconShape(at, svg, c); })) return true;
    iconShape(r, svg, c);
    return true;   // no sprite context: drawn directly
}
bool Canvas::glyph(Rect r, std::wstring_view name, uint32_t c, float vw, float vh)
{
    ProfTick profTick(*this, 5);
    if (sk() && !inSprite) {
        wchar_t k[24];
        swprintf_s(k, L"glyph|%06x|", c);
        return sprite(k + std::wstring(name), r, [&](Rect at) { glyph(at, name, c, vw, vh); });
    }   // (the Skia frame: made by Direct2D, drawn by Skia)
    if (r.w <= 0 || r.h <= 0 || vw <= 0 || vh <= 0) return false;
    const std::wstring key = L"glyph|" + std::wstring(name);
    auto* svg = glyphDocument(key, name, vw, vh);
    if (!svg) return false;
    Microsoft::WRL::ComPtr<ID2D1SvgElement> root;
    svg->GetRoot(root.GetAddressOf());
    wchar_t value[16]{};
    swprintf_s(value, L"#%06x", c);
    root->SetAttributeValue(L"stroke", D2D1_SVG_ATTRIBUTE_STRING_TYPE_SVG, value);
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    // drawn live: rasterised once per colour and the device pixels it covers, then blitted (as svg() does) - drawn as an
    // SVG every call, a front's lettering was most of its frame; inside a cached drawing it draws directly
    if (!inSprite && upright(old)) {
        const float zx = std::abs(old._11) * scale, zy = std::abs(old._22) * scale;
        const UINT W = (UINT)std::ceil(r.w * zx), H = (UINT)std::ceil(r.h * zy);
        if (auto* bmp = spriteBitmap(key + L"|" + value, W, H, [&](Rect at) {
                target->SetTransform(D2D1::Matrix3x2F::Scale(at.w / vw, at.h / vh));
                target->DrawSvgDocument(svg);
                target->SetTransform(D2D1::Matrix3x2F::Identity());
            })) {
            drawBitmap(bmp, D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), 1, D2D1_INTERPOLATION_MODE_LINEAR);
            return true;
        }
    }
    target->SetTransform(D2D1::Matrix3x2F::Scale(r.w / vw, r.h / vh) * D2D1::Matrix3x2F::Translation(r.x, r.y) * old);
    target->DrawSvgDocument(svg);
    target->SetTransform(old);
    return true;
}
// glyph's document: the built-in SVG `name`, parsed once under key (none - no such SVG, or not parsed - kept as null).
ID2D1SvgDocument* Canvas::glyphDocument(const std::wstring& key, std::wstring_view name, float vw, float vh)
{
    auto it = icons.find(key);
    if (it != icons.end()) return it->second.Get();
    const auto bytes = assets::svg(name);
    if (bytes.empty()) {
        icons.emplace(key, nullptr);
        return nullptr;
    }
    Microsoft::WRL::ComPtr<IStream> stream;
    Microsoft::WRL::ComPtr<ID2D1SvgDocument> svg;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(bytes.data()), (UINT)bytes.size()));
    if (!stream || FAILED(target->CreateSvgDocument(stream.Get(), D2D1::SizeF(vw, vh), svg.GetAddressOf()))) svg.Reset();
    return icons.emplace(key, std::move(svg)).first->second.Get();
}
// The sprite font. A glyph's cell spans x -kPad..advance+kPad and y kTop..kBottom (units), room for overshoot,
// accents and descenders.
namespace { constexpr float kPad = 12, kTop = -40, kBottom = 135; }
void Canvas::addFont(const std::wstring& name, SvgFont font)
{
    svgFonts[name] = LoadedFont{ std::move(font), {} };
    const std::wstring prefix = L"font|" + name + L"|";
    for (auto it = sprites.begin(); it != sprites.end();) it = it->first.compare(0, prefix.size(), prefix) == 0 ? sprites.erase(it) : std::next(it);
}
float Canvas::fontTextWidth(std::wstring_view text, const std::wstring& font, float cap, float tracking) const
{
    auto f = svgFonts.find(font);
    if (f == svgFonts.end() || text.empty()) return 0;
    const float s = cap / 100;
    float w = 0;
    for (wchar_t ch : text) {
        auto g = f->second.font.glyphs.find(ch);
        w += ((g != f->second.font.glyphs.end() ? g->second.advance : 60) + tracking) * s;
    }
    return w - tracking * s;
}
// fontText's run through its stages: what it draws in which font, and where
struct Canvas::FontRun {
    std::wstring_view text;
    const std::wstring& font;
    float cap;
    uint32_t c;
    float tracking, hscale;
    float baseline;
    float k = 0;   // (device pixels a unit, when the baseline is snapped to a row; else 0)
    float s = 0, sx = 0, width = 0, pen = 0;   // (s: font units to layout units, sx: across; pen: where its first glyph starts)
};
float Canvas::fontText(float x, float baseline, std::wstring_view text, const std::wstring& font, float cap, uint32_t c, char align, float tracking, bool cached, float hscale, bool snap)
{
    ProfTick profTick(*this, 5);
    auto f = svgFonts.find(font);
    if (f == svgFonts.end() || cap <= 0) return 0;
    FontRun run{ text, font, cap, c, tracking, hscale, baseline };
    if (snap && target) run.baseline = rowBaseline(baseline, run.k);   // (the baseline on a whole device pixel row, before the sprite's box is reckoned from it)
    run.s = cap / 100;
    run.sx = run.s * hscale;   // (sx: across)
    run.width = fontTextWidth(text, font, cap, tracking) * hscale;
    run.pen = align == 'c' ? x - run.width / 2 : align == 'r' ? x - run.width : x;
    if (cached && fontLabel(run)) return run.width;
    fontGlyphs(f->second, run, cached);
    return run.width;
}
// fontText's stages. The baseline on a whole device pixel row, under an upright view - k its device pixels a unit (left as
// it is, 0, in a turned or skewed view: it has no rows).
float Canvas::rowBaseline(float baseline, float& k) const
{
    D2D1_MATRIX_3X2_F view;
    target->GetTransform(&view);
    float dpx = 96, dpy = 96;
    target->GetDpi(&dpx, &dpy);
    if (!(upright(view) && view._22 > 0)) return baseline;
    k = view._22 * dpy / 96;
    const float oy = view._32 * dpy / 96;   // (oy: the view's offset in device pixels)
    return (std::round(baseline * k + oy) - oy) / k;
}
// The whole label one sprite (one blit a frame - a glyph each was most of a front's frame; inside another's painting: the
// one the frame shows, if made); false: not drawn so - its glyphs then.
bool Canvas::fontLabel(const FontRun& run)
{
    wchar_t lk[96];
    swprintf_s(lk, L"|%06x|%.2f|%.2f|%.3f|", run.c, run.cap, run.tracking, run.hscale);
    // (snapped: the box reaches up a whole number of device pixels to the baseline, never fewer - the sprite's own rows
    // then put the baseline on a row, and nothing is clipped)
    const float up = (100 - kTop) * run.s, upSnapped = run.k > 0 ? std::ceil(up * run.k - 1e-3f) / run.k : up;
    const Rect box{ run.pen - kPad * run.sx, run.baseline - upSnapped, run.width + 2 * kPad * run.sx, (kBottom - kTop) * run.s + (upSnapped - up) };
    const float px0 = run.pen;
    return sprite(L"label|" + run.font + lk + std::wstring(run.text) + (run.k > 0 ? L"|snap" + std::to_wstring(upSnapped) : std::wstring()), box,
                  [&](Rect at) { fontText(at.x + (px0 - box.x), at.y + (run.baseline - box.y), run.text, run.font, run.cap, run.c, 'l', run.tracking, false, run.hscale); });
}
// Its glyphs, one by one: each a sprite a colour and size when cached, else vectors where it falls; a character the font
// lacks in the UI font.
void Canvas::fontGlyphs(LoadedFont& lf, const FontRun& run, bool cached)
{
    wchar_t colourKey[16];
    swprintf_s(colourKey, L"|%06x", run.c);
    float pen = run.pen;
    for (wchar_t ch : run.text) {
        auto g = lf.font.glyphs.find(ch);
        if (g == lf.font.glyphs.end()) {
            text({ pen, run.baseline - run.cap * 1.2f, 60 * run.s, run.cap * 1.6f }, std::wstring(1, ch), run.cap * 1.3f, run.c, true, true);
            pen += (60 + run.tracking) * run.sx;
            continue;
        }
        const float adv = g->second.advance;
        if (ID2D1SvgDocument* svg = fontGlyphDocument(lf, ch, g->second)) {
            const Rect cell{ pen - kPad * run.sx, run.baseline + (kTop - 100) * run.s, (adv + 2 * kPad) * run.sx, (kBottom - kTop) * run.s };
            auto paint = [&](Rect at) { paintGlyph(svg, at, run.c, adv); };
            if (!cached || !sprite(L"font|" + run.font + L"|" + std::wstring(1, ch) + colourKey, cell, paint)) paint(cell);
        }
        pen += (adv + run.tracking) * run.sx;
    }
}
// A glyph's outline as an SVG document in its cell's units, made once (null: it has no outline, or it was not made).
ID2D1SvgDocument* Canvas::fontGlyphDocument(LoadedFont& lf, wchar_t ch, const SvgFont::Glyph& g)
{
    if (g.path.empty()) return nullptr;
    auto& doc = lf.docs[ch];
    if (!doc) {
        const float adv = g.advance;
        char head[160];
        snprintf(head, sizeof head, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"%g %g %g %g\"><path d=\"", -kPad, kTop, adv + 2 * kPad, kBottom - kTop);
        const std::string svg = std::string(head) + g.path + "\"/></svg>";
        Microsoft::WRL::ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(svg.data()), (UINT)svg.size()));
        if (stream) target->CreateSvgDocument(stream.Get(), D2D1::SizeF(adv + 2 * kPad, kBottom - kTop), doc.GetAddressOf());
    }
    return doc.Get();
}
// A glyph's document painted into its cell, at (filled in colour c; adv: its advance, in font units).
void Canvas::paintGlyph(ID2D1SvgDocument* svg, Rect at, uint32_t c, float adv)
{
    Microsoft::WRL::ComPtr<ID2D1SvgElement> root;
    svg->GetRoot(root.GetAddressOf());
    wchar_t value[16]{};
    swprintf_s(value, L"#%06x", c);
    root->SetAttributeValue(L"fill", D2D1_SVG_ATTRIBUTE_STRING_TYPE_SVG, value);
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    target->SetTransform(D2D1::Matrix3x2F::Scale(at.w / (adv + 2 * kPad), at.h / (kBottom - kTop)) * D2D1::Matrix3x2F::Translation(at.x, at.y) * old);
    target->DrawSvgDocument(svg);
    target->SetTransform(old);
}
void Canvas::iconShape(Rect r, ID2D1SvgDocument* svg, uint32_t c)
{
    Microsoft::WRL::ComPtr<ID2D1SvgElement> root;
    svg->GetRoot(root.GetAddressOf());
    wchar_t value[16]{};
    swprintf_s(value, L"#%06x", c);
    root->SetAttributeValue(L"stroke", D2D1_SVG_ATTRIBUTE_STRING_TYPE_SVG, value);
    // (its square on whole device pixels, size and corner, through the view's own zoom and offset: the same icon drawn
    // alike wherever it lands; a turned view as it falls)
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    const bool straight = std::abs(old._12) < 1e-4f && std::abs(old._21) < 1e-4f && old._11 > 0 && old._22 > 0;
    const float zx = straight ? old._11 * scale : 1, zy = straight ? old._22 * scale : 1, z = std::min(zx, zy);
    const float size = straight ? std::max(1.f, std::round(std::min(r.w, r.h) * z)) / z : std::min(r.w, r.h);
    const auto whole = [&](float v, float k, float off) { return straight ? (std::round(v * k + off * scale) - off * scale) / k : v; };
    target->SetTransform(D2D1::Matrix3x2F::Scale(size / 24, size / 24) * D2D1::Matrix3x2F::Translation(whole(r.x + (r.w - size) / 2, zx, old._31), whole(r.y + (r.h - size) / 2, zy, old._32)) * old);
    target->DrawSvgDocument(svg);
    target->SetTransform(old);
}
namespace {
// (an encoded image - JPEG, PNG - opened by WIC and converted to premultiplied BGRA: its objects kept while a picture is
// made from it)
// COM, for the thread that decodes: WIC's CoCreateInstance fails (CO_E_NOTINITIALIZED) on a thread that has not
// initialised it, and nothing else does for a library's caller - a program's own thread, a test's. A thread that
// initialised it another way (RPC_E_CHANGED_MODE) has COM all the same.
struct ComForThisThread {
    const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~ComForThisThread()
    {
        if (SUCCEEDED(result)) CoUninitialize();
    }
};
struct WicDecode {
    Microsoft::WRL::ComPtr<IWICImagingFactory> wic;
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
    Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
    Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
    bool open(const std::vector<unsigned char>& bytes)
    {
        thread_local const ComForThisThread com;
        return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && SUCCEEDED(wic->CreateStream(&stream)) &&
               SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), (DWORD)bytes.size())) &&
               SUCCEEDED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) && SUCCEEDED(decoder->GetFrame(0, &frame)) &&
               SUCCEEDED(wic->CreateFormatConverter(&converter)) &&
               SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeMedianCut));
    }
};
}
std::optional<DecodedImage> decodedImage(const std::vector<unsigned char>& bytes)
{
    WicDecode d;
    UINT w = 0, h = 0;
    if (bytes.empty() || !d.open(bytes) || FAILED(d.converter->GetSize(&w, &h)) || !w || !h) return std::nullopt;
    // (its stride and size in 64 bits: CopyPixels takes them as UINT - more than that is no image to copy at once)
    const uint64_t stride = uint64_t(w) * 4;
    if (stride > UINT32_MAX / h) return std::nullopt;
    const uint64_t size = stride * h;
    DecodedImage image{ w, h, std::vector<uint32_t>((size_t)w * h) };
    if (FAILED(d.converter->CopyPixels(nullptr, (UINT)stride, (UINT)size, reinterpret_cast<BYTE*>(image.pixels.data())))) return std::nullopt;
    return image;
}
bool Canvas::image(Rect r, const std::wstring& key, const std::vector<unsigned char>& bytes, float alpha, float radius)
{
    ProfTick profTick(*this, 7);
    if (bytes.empty() || r.w <= 0 || r.h <= 0) return false;
    auto it = images.find(key);
    if (it == images.end()) {
        const Microsoft::WRL::ComPtr<ID2D1Bitmap1> result = coverBitmap(bytes);
        if (images.size() >= 256) images.clear();   // bounded: covers scrolled past are decoded again when they show
        it = images.emplace(key, result).first;   // failures cached as null
    }
    if (!it->second) return false;
    // Centre-crop to the target's aspect (square covers stay undistorted).
    auto size = it->second->GetPixelSize();
    float W = (float)size.width, H = (float)size.height;
    float ta = r.w / r.h, sa = W / H;
    D2D1_RECT_F src = sa > ta ? D2D1::RectF((W - H * ta) / 2, 0, (W + H * ta) / 2, H) : D2D1::RectF(0, (H - W / ta) / 2, W, (H + W / ta) / 2);
    if (radius > 0 && roundedImage(it->second.Get(), src, r, alpha, radius)) return true;
    drawBitmap(it->second.Get(), native(r), alpha, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, &src);
    return true;
}
// image's stages. Its picture, decoded (null: not decoded) - covers are drawn at <= ~80 px: big artwork downscaled once
// at decode (WIC Fant) instead of high-quality-resampling megapixels every frame.
Microsoft::WRL::ComPtr<ID2D1Bitmap1> Canvas::coverBitmap(const std::vector<unsigned char>& bytes)
{
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> result;
    WicDecode d;
    if (!d.open(bytes)) return result;
    UINT w = 0, h = 0;
    d.converter->GetSize(&w, &h);
    constexpr UINT maxSide = 192;
    Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
    if (std::max(w, h) > maxSide && SUCCEEDED(d.wic->CreateBitmapScaler(&scaler)) &&
        SUCCEEDED(scaler->Initialize(d.converter.Get(), std::max(1u, w * maxSide / std::max(w, h)), std::max(1u, h * maxSide / std::max(w, h)), WICBitmapInterpolationModeFant)))
        target->CreateBitmapFromWicBitmap(scaler.Get(), nullptr, &result);
    else target->CreateBitmapFromWicBitmap(d.converter.Get(), nullptr, &result);
    return result;
}
// Its corners rounded: the picture, cropped to src, through a bitmap brush (no clip layer: layers are expensive per frame);
// false: no brush.
bool Canvas::roundedImage(ID2D1Bitmap1* bitmap, const D2D1_RECT_F& src, Rect r, float alpha, float radius)
{
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush1> b;
    if (FAILED(target->CreateBitmapBrush(bitmap, D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC), D2D1::BrushProperties(alpha),
                                         b.GetAddressOf())))
        return false;
    // Bitmap DIPs -> the destination rect, through the crop.
    float dpiX = 96, dpiY = 96;
    bitmap->GetDpi(&dpiX, &dpiY);
    float sx = r.w / ((src.right - src.left) * 96 / dpiX), sy = r.h / ((src.bottom - src.top) * 96 / dpiY);
    b->SetTransform(D2D1::Matrix3x2F::Translation(-src.left * 96 / dpiX, -src.top * 96 / dpiY) * D2D1::Matrix3x2F::Scale(sx, sy) * D2D1::Matrix3x2F::Translation(r.x, r.y));
    target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), radius, radius), b.Get());
    return true;
}
// (picture's bitmap of its bytes, k its key: decoded once and kept - a failure kept as none)
ID2D1Bitmap1* Canvas::decodedPicture(const std::wstring& k, const std::vector<unsigned char>& bytes)
{
    auto it = images.find(k);
    if (it == images.end()) {
        // (over this frame's budget: a later frame's, and the kept picture it would be in made again then)
        if (newPicturesThisFrame >= newPictureBudget) {
            picturesLeftNow = true;
            spriteLacksPicture |= inSprite;
            return nullptr;
        }
        ++newPicturesThisFrame;
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> result;
        if (WicDecode d; d.open(bytes)) target->CreateBitmapFromWicBitmap(d.converter.Get(), nullptr, &result);
        it = images.emplace(k, result).first;   // failures cached as null
    }
    return it->second.Get();
}
bool Canvas::pictureSize(const std::wstring& key, const std::vector<unsigned char>& bytes, float& w, float& h)
{
    ID2D1Bitmap1* b = bytes.empty() ? nullptr : decodedPicture(L"picture|" + key, bytes);
    if (!b) return false;
    const D2D1_SIZE_U s = b->GetPixelSize();
    w = (float)s.width;
    h = (float)s.height;
    return true;
}
bool Canvas::picture(Rect r, const std::wstring& key, const std::vector<unsigned char>& bytes, float alpha, int frame, int frames)
{
    ProfTick profTick(*this, 7);
    if (bytes.empty() || r.w <= 0 || r.h <= 0) return false;
    const std::wstring k = L"picture|" + key;
    ID2D1Bitmap1* whole = decodedPicture(k, bytes);
    if (!whole) return false;
    if (frames > 1) {   // (one frame of the strip: its rows alone, copied into a picture of its own so its smoothing never reaches a neighbour's)
        ID2D1Bitmap1* one = stripFrame(k, whole, frame, frames);
        if (!one) return false;
        drawBitmap(one, native(r), alpha, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
        return true;
    }
    drawBitmap(whole, native(r), alpha, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    return true;
}
// picture's frame of a filmstrip (frames of it stacked top to bottom, k its key): made once, kept with the pictures (null:
// not made).
ID2D1Bitmap1* Canvas::stripFrame(const std::wstring& k, ID2D1Bitmap1* strip, int frame, int frames)
{
    const int f = std::clamp(frame, 0, frames - 1);
    const std::wstring fk = k + L"|frame|" + std::to_wstring(f) + L"/" + std::to_wstring(frames);
    auto ft = images.find(fk);
    if (ft == images.end()) {
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> one;
        const D2D1_SIZE_U s = strip->GetPixelSize();
        const UINT fh = std::max<UINT>(1, s.height / (UINT)frames);
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, strip->GetPixelFormat());
        float dx, dy;
        strip->GetDpi(&dx, &dy);
        bp.dpiX = dx;
        bp.dpiY = dy;
        if (SUCCEEDED(target->CreateBitmap(D2D1::SizeU(s.width, fh), nullptr, 0, bp, &one))) {
            const D2D1_RECT_U src = D2D1::RectU(0, (UINT)f * fh, s.width, (UINT)f * fh + fh);
            const D2D1_POINT_2U at = D2D1::Point2U(0, 0);
            if (FAILED(one->CopyFromBitmap(&at, strip, &src))) one.Reset();
        }
        ft = images.emplace(fk, one).first;
    }
    return ft->second.Get();
}
bool Canvas::deviceRect(Rect r, Rect& out) const
{
    if (!target) return false;
    D2D1_MATRIX_3X2_F m;
    target->GetTransform(&m);
    if (std::fabs(m._12) > 1e-6f || std::fabs(m._21) > 1e-6f) return false;
    out = { (r.x * m._11 + m._31) * scale, (r.y * m._22 + m._32) * scale, r.w * m._11 * scale, r.h * m._22 * scale };
    return out.w > 0 && out.h > 0;
}
void Canvas::devicePixels(int x, int y, int w, int h, const std::wstring& key, const uint32_t* px)
{
    ProfTick profTick(*this, 7);
    if (!target || w <= 0 || h <= 0 || !px) return;
    if (sk()) {
        skf::devicePixels(skFrame, x, y, w, h, px);
        return;
    }
    const std::wstring k = L"device|" + key;
    auto it = images.find(k);
    if (it != images.end() && it->second) {
        const auto sz = it->second->GetPixelSize();
        if ((int)sz.width != w || (int)sz.height != h) {
            images.erase(it);
            it = images.end();
        }
    }
    if (it == images.end()) {
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> b;
        target->CreateBitmap(D2D1::SizeU((UINT32)w, (UINT32)h), px, (UINT32)w * 4,
                             D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * scale, 96 * scale), &b);
        it = images.emplace(k, b).first;
    } else if (it->second) it->second->CopyFromMemory(nullptr, px, (UINT32)w * 4);
    if (!it->second) return;
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    target->SetTransform(D2D1::Matrix3x2F::Identity());   // (device pixels: no transform but the scale)
    drawBitmap(it->second.Get(), D2D1::RectF(x / scale, y / scale, (x + w) / scale, (y + h) / scale), 1.f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    target->SetTransform(old);
}
void Canvas::texture(Rect r, const std::wstring& key, int w, int h, const std::vector<uint32_t>& pixels, float alpha)
{
    ProfTick profTick(*this, 7);
    if (r.w <= 0 || r.h <= 0 || w <= 0 || h <= 0 || pixels.size() < (size_t)w * (size_t)h) return;
    auto it = images.find(key);
    if (it == images.end()) {
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> b;
        target->CreateBitmap(D2D1::SizeU((UINT32)w, (UINT32)h), pixels.data(), (UINT32)w * 4,
                             D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), &b);
        if (images.size() >= 256) images.clear();
        it = images.emplace(key, b).first;
    }
    if (!it->second) return;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush1> b;
    if (FAILED(target->CreateBitmapBrush(it->second.Get(), D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR),
                                         D2D1::BrushProperties(alpha), b.GetAddressOf())))
        return;
    float dx = 96, dy = 96;
    target->GetDpi(&dx, &dy);   // (a texel a device pixel: the grain as fine as the screen, whatever its scale)
    b->SetTransform(D2D1::Matrix3x2F::Scale(96 / dx, 96 / dy) * D2D1::Matrix3x2F::Translation(r.x, r.y));
    target->FillRectangle(native(r), b.Get());
}
// The knob: its body (disc, rims, rings) never changes with the value, so it is one cached sprite a size; what moves (the
// value arc around it, the indicator dot and its glow) is drawn live on top.
// Body, fitted by image diff to the original knob art (mean error 1.6 / 255; designed at radius 45.4 and scaled): plum
// disc with a vertical gradient, thin dark outer edge, lavender rim with a 61-degree gap at the bottom, a faint lighter
// inner ring fading downwards, and a cream indicator dot with a dark outline in a soft glow.
void Canvas::knob(Rect r, float v, uint32_t c, bool bipolar)
{
    ProfTick profTick(*this, 16);
    if (!sprite(L"knob", r, [&](Rect at) { knobBody(at); })) knobBody(r);
    const float x = r.x + r.w / 2, y = r.y + r.h / 2, rad = std::min(r.w, r.h) / 2 - 3, R = rad - 2, k = R / 45.375f;
    const float start = bipolar ? 0.f : -2.35619449f, end = std::clamp(v, -1.f, 1.f) * 2.35619449f;
    {   // value arc around the body: one smooth 1 px stroke
        const float lo = std::min(start, end) * 57.2957795f, hi = std::max(start, end) * 57.2957795f;
        if (hi - lo > .5f) knobArc(x, y, lo, hi, rad, c, 1);
    }
    const float d = 31 * k, dx = x + d * std::sin(end), dy = y - d * std::cos(end);
    clipRounded({ x - R, y - R, 2 * R, 2 * R }, R);   // the glow stays on the disc
    const Rect glow{ dx - 27 * k, dy - 27 * k, 54 * k, 54 * k };
    if (!sprite(L"knobglow", glow, [&](Rect at) { knobGlow(at); })) knobGlow(glow);
    unclip();
    circle(dx, dy, 6 * k, 0x000000, .825f);
    circle(dx, dy, 4.06f * k, 0xeae1cb);
}
uint32_t Canvas::ringColour(float t)
{
    // purple -> pink -> amber
    static constexpr uint32_t stops[3] = { 0xb07ce8, 0xe58fb5, 0xf2b04a };
    t = std::clamp(t, 0.f, 1.f);
    const float f = t * 2;
    const int i = std::min(1, (int)f);
    const float u = f - i;
    auto ch = [&](int s) {
        const float a = (float)((stops[i] >> s) & 255), b = (float)((stops[i + 1] >> s) & 255);
        return (uint32_t)std::lround(a + (b - a) * u) << s;
    };
    return ch(16) | ch(8) | ch(0);
}
void Canvas::ringKnob(Rect r, float v, float glow, uint32_t solid, float ring)
{
    ProfTick profTick(*this, 16);
    v = std::clamp(v, 0.f, 1.f);
    const float x = r.x + r.w / 2, y = r.y + r.h / 2, ringW = std::max(1.5f, r.w * .11f * ring), rad = std::min(r.w, r.h) / 2 - ringW / 2 - .5f;
    constexpr float from = -135.f, sweep = 270.f;
    knobArc(x, y, from, from + sweep, rad, 0x34313b, ringW);   // the track
    if (v > 0.002f) {   // the value: short segments, each its own colour along the sweep (no conic gradients in Direct2D)
        const int n = std::max(2, (int)std::ceil(48 * v));
        const float a = .85f + .15f * glow;
        for (int k = 0; k < n; ++k) {
            const float t0 = v * k / n, t1 = v * (k + 1) / n, overlap = k + 1 < n ? .6f : 0.f;   // a hair of overlap: no seams between them
            Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
            Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) break;
            auto pt = [&](float deg) {
                const float t = deg * std::numbers::pi_v<float> / 180;
                return D2D1::Point2F(x + rad * std::sin(t), y - rad * std::cos(t));
            };
            sink->BeginFigure(pt(from + sweep * t0), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(pt(from + sweep * t1 + overlap), D2D1::SizeF(rad, rad), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            colour(solid ? solid : ringColour((t0 + t1) / 2), a);
            target->DrawGeometry(path.Get(), brush.Get(), ringW);
        }
        auto end = [&](float t) {
            const float d = (from + sweep * t) * std::numbers::pi_v<float> / 180;
            circle(x + rad * std::sin(d), y - rad * std::cos(d), ringW / 2, solid ? solid : ringColour(t), a);
        };   // round ends
        end(0);
        end(v);
    }
    // the body: dark, a faint lift at the top, a dark edge
    const float R = rad - ringW / 2 - 1.5f;
    circle(x, y, R + .75f, 0x000000, .45f);
    {
        D2D1_GRADIENT_STOP stops[] = { { 0, D2D1::ColorF(0x2c2932) }, { 1, D2D1::ColorF(0x1c1a20) } };
        if (auto* g = linear(stops, 2, D2D1::Point2F(x, y - R), D2D1::Point2F(x, y + R))) target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), R, R), g);
    }
    colour(0xffffff, .06f);
    target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), R - .5f, R - .5f), brush.Get(), 1);
    // the pointer: from half way out to near the edge, in the arc's colour where it has got to
    const float d = (from + sweep * v) * std::numbers::pi_v<float> / 180, s = std::sin(d), c = -std::cos(d);
    line(x + s * R * .45f, y + c * R * .45f, x + s * R * .82f, y + c * R * .82f, v > 0.002f ? (solid ? solid : ringColour(v)) : 0x6d6a76, std::max(1.5f, R * .16f));
}
void Canvas::knobArc(float x, float y, float fromDeg, float toDeg, float radius, uint32_t col, float width)
{
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
    auto pt = [&](float deg) {
        const float t = deg * std::numbers::pi_v<float> / 180;
        return D2D1::Point2F(x + radius * std::sin(t), y - radius * std::cos(t));
    };
    sink->BeginFigure(pt(fromDeg), D2D1_FIGURE_BEGIN_HOLLOW);
    const float sweep = std::fmod(toDeg - fromDeg + 720.f, 360.f);
    sink->AddArc(D2D1::ArcSegment(pt(toDeg), D2D1::SizeF(radius, radius), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, sweep > 180 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    colour(col);
    target->DrawGeometry(path.Get(), brush.Get(), width);
}
void Canvas::knobBody(Rect r)
{
    const float x = r.x + r.w / 2, y = r.y + r.h / 2, rad = std::min(r.w, r.h) / 2 - 3, R = rad - 2, k = R / 45.375f;
    circle(x, y, rad + 1, 0x000000, .35f);
    {
        D2D1_GRADIENT_STOP stops[] = { { 0, D2D1::ColorF(0x221d26) }, { 1, D2D1::ColorF(0x343037) } };
        if (auto* g = linear(stops, 2, D2D1::Point2F(x, y - R), D2D1::Point2F(x, y + R))) target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), R, R), g);
    }
    colour(0x110e1d);
    target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), R - .25f * k, R - .25f * k), brush.Get(), .5f * k);   // dark outer edge
    knobArc(x, y, 210.5f, 149.5f, R - (.5f + .875f) * k, 0x63606e, 1.75f * k);   // lavender rim
    {   // faint inner ring, strongest at the top
        D2D1_GRADIENT_STOP stops[] = { { 0, D2D1::ColorF(0x3a3442, .7f) }, { 1, D2D1::ColorF(0x3a3442, 0) } };
        if (auto* g = linear(stops, 2, D2D1::Point2F(x, y - R), D2D1::Point2F(x, y + R))) target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), R - 2.54f * k, R - 2.54f * k), g, .575f * k);
    }
}
void Canvas::knobGlow(Rect r)
{
    const float cx = r.x + r.w / 2, cy = r.y + r.h / 2, rr = r.w / 2;
    D2D1_GRADIENT_STOP stops[] = {
        { 0, D2D1::ColorF(0xe8e2d3, .145f) }, { .18f, D2D1::ColorF(0xe8e2d3, .136f) }, { .5f, D2D1::ColorF(0xe8e2d3, .078f) }, { .77f, D2D1::ColorF(0xe8e2d3, .025f) }, { 1, D2D1::ColorF(0xe8e2d3, 0) }
    };
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> collection;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> g;
    if (SUCCEEDED(target->CreateGradientStopCollection(stops, 5, collection.GetAddressOf())) &&
        SUCCEEDED(target->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), rr, rr), collection.Get(), g.GetAddressOf())))
        target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rr, rr), g.Get());
}
void Canvas::clip(Rect r)
{
    if (sk()) {
        skSync();
        const auto s = snapped(r);
        skf::clipRect(skFrame, s.left, s.top, s.right - s.left, s.bottom - s.top, false);
        clipLayers.push_back(true);
        return;
    }
    target->PushAxisAlignedClip(snapped(r), D2D1_ANTIALIAS_MODE_ALIASED);
    clipLayers.push_back(false);
}
void Canvas::clipRounded(Rect r, float radius)
{
    ProfTick profTick(*this, 17);
    if (sk()) {
        skSync();
        const auto s = snapped(r);
        skf::clipRounded(skFrame, s.left, s.top, s.right - s.left, s.bottom - s.top, radius);
        clipLayers.push_back(true);
        return;
    }
    Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> shape;
    if (FAILED(factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(snapped(r), radius, radius), &shape))) {
        clip(r);
        return;
    }
    target->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), shape.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE), nullptr);
    clipLayers.push_back(true);
}
void Canvas::clipPath(const std::vector<float>& xy)
{
    ProfTick profTick(*this, 17);
    if (sk()) {
        skSync();
        skf::clipPath(skFrame, xy);
        clipLayers.push_back(true);
        return;
    }
    auto p = pathOf(factory.Get(), xy, true);
    if (!p) {
        clip(Rect{ 0, 0, 0, 0 });
        return;
    }   // (still one on the stack: unclip() pops it)
    target->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), p.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE), nullptr);
    clipLayers.push_back(true);
}
namespace {
// The dissolve's noise: value noise on a hashed lattice, smoothly interpolated; fbm of 3 octaves (0..1); and its curl
// (a divergence-free wind: grains swirl in eddies, never bunch up or thin out).
float hash2(int x, int y)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h ^ (h >> 16)) & 0xffffff) / 16777215.f;
}
float vnoise(float x, float y)
{
    const int xi = (int)std::floor(x), yi = (int)std::floor(y);
    const float fx = x - xi, fy = y - yi;
    const float u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
    const float a = hash2(xi, yi), b = hash2(xi + 1, yi), c = hash2(xi, yi + 1), d = hash2(xi + 1, yi + 1);
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}
float fbm(float x, float y) { return .5f * vnoise(x, y) + .3f * vnoise(2.03f * x + 17.1f, 2.03f * y - 9.3f) + .2f * vnoise(4.07f * x - 3.7f, 4.07f * y + 21.9f); }
void curl(float x, float y, float& cx, float& cy)
{
    constexpr float e = .05f;
    cx = (fbm(x, y + e) - fbm(x, y - e)) / (2 * e);
    cy = -(fbm(x + e, y) - fbm(x - e, y)) / (2 * e);
}
uint32_t hueColour(float h, float sat)
{   // a rainbow: hsv at full value
    const float k = (h - std::floor(h)) * 6;
    const int i = (int)k;
    const float f = k - i, p = 1 - sat, q = 1 - sat * f, t = 1 - sat * (1 - f);
    float r, g, b;
    switch (i % 6) {
    case 0:
        r = 1;
        g = t;
        b = p;
        break;
    case 1:
        r = q;
        g = 1;
        b = p;
        break;
    case 2:
        r = p;
        g = 1;
        b = t;
        break;
    case 3:
        r = p;
        g = q;
        b = 1;
        break;
    case 4:
        r = t;
        g = p;
        b = 1;
        break;
    default:
        r = 1;
        g = p;
        b = q;
    }
    return ((uint32_t)(r * 255) << 16) | ((uint32_t)(g * 255) << 8) | (uint32_t)(b * 255);
}
// (the dust's maths in double, rounded once to float: the same floats from every OS's maths library - its steps add up
// over a second, and a float exp a last bit apart put grains a pixel aside of where they are on another OS)
float dustExp(float x) { return (float)std::exp((double)x); }
float dustSin(float x) { return (float)std::sin((double)x); }
float dustCos(float x) { return (float)std::cos((double)x); }
constexpr float kSweepSec = .62f, kHeatSec = .05f, kFadeSec = .24f;   // (landed grains go soon: the floor stays clear)
}
void Canvas::dissolveStart(Rect r, float floorY, float cell)
{
    dust.clear();
    if (!kept || cell <= 0) return;
    float dpx = 96, dpy = 96;
    kept->GetDpi(&dpx, &dpy);
    const float s = dpx / 96;
    const D2D1_SIZE_U size = kept->GetPixelSize();
    const int cols = (int)std::ceil(r.w / cell), rows = (int)std::ceil(r.h / cell);
    dust.reserve((size_t)cols * rows);
    dustRect = r;
    dustFloor = floorY;
    dustCell = cell;
    dustLast = 0;
    // the frame's pixels, read once: how much a grain is content (text, icons, the button) rather than the dark background
    // - content flies as dust, background just burns away
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpu;
    D2D1_MAPPED_RECT mapped{};
    bool readable = false;
    {
        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), dpx, dpy);
        readable = SUCCEEDED(target->CreateBitmap(size, nullptr, 0, props, cpu.GetAddressOf())) && SUCCEEDED(cpu->CopyFromBitmap(nullptr, kept.Get(), nullptr)) &&
                   SUCCEEDED(cpu->Map(D2D1_MAP_OPTIONS_READ, &mapped));
    }
    auto inkAt = [&](const D2D1_RECT_U& q) {
        if (!readable) return 1.f;
        float most = 0;
        for (UINT y = q.top; y < q.bottom; ++y)
            for (UINT x = q.left; x < q.right; ++x) {
                const uint32_t c = *reinterpret_cast<const uint32_t*>(mapped.bits + (size_t)y * mapped.pitch + (size_t)x * 4);
                most = std::max(most, (float)std::max({ (c >> 16) & 255u, (c >> 8) & 255u, c & 255u }) / 255.f);
            }
        return std::clamp((most - .17f) / .28f, 0.f, 1.f);
    };
    for (int j = 0; j < rows; ++j)
        for (int i = 0; i < cols; ++i) {
            Grain g{};
            g.x = r.x + i * cell;
            g.y = r.y + j * cell;
            auto px = [&](float v, UINT max) { return (UINT)std::clamp((long)std::lround(v * s), 0L, (long)max); };
            g.src = { px(g.x, size.width), px(g.y, size.height), px(g.x + cell, size.width), px(g.y + cell, size.height) };
            if (g.src.right <= g.src.left || g.src.bottom <= g.src.top) continue;
            const float u = (g.x - r.x) / r.w, v = (g.y - r.y) / r.h;
            // the burning edge: a sweep left to right, ragged by the noise (tongues of fire running ahead and lagging), grains
            // of the same place a few ms apart
            const float t = .66f * u + .26f * fbm(g.x * .014f, g.y * .014f) + .04f * v + .04f * hash2(i, j + 7919);
            g.release = t * kSweepSec;
            g.hue = u * .55f + .35f * fbm(g.x * .006f + 40, g.y * .006f);
            g.bounces = -1;
            g.landed = -1;
            g.ink = inkAt(g.src);
            dust.push_back(g);
        }
    if (readable) cpu->Unmap();
}
bool Canvas::dissolve(double sec)
{
    if (!kept || dust.empty()) return false;
    if (!grainBatch && FAILED(target->CreateSpriteBatch(&grainBatch))) return false;
    if (!glowBatch && FAILED(target->CreateSpriteBatch(&glowBatch))) return false;
    if (!glowDot) {   // a soft round dot (premultiplied white), the glows' and embers' shape
        constexpr UINT N = 32;
        std::vector<uint32_t> px(N * N);
        for (UINT y = 0; y < N; ++y)
            for (UINT x = 0; x < N; ++x) {
                const float dx = (x + .5f) / N * 2 - 1, dy = (y + .5f) / N * 2 - 1, d = std::min(1.f, dx * dx + dy * dy), a = (1 - d) * (1 - d);
                const uint32_t c = (uint32_t)std::lround(a * 255);
                px[y * N + x] = (c << 24) | (c << 16) | (c << 8) | c;
            }
        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(target->CreateBitmap(D2D1::SizeU(N, N), px.data(), N * 4, props, glowDot.GetAddressOf()))) return false;
    }
    bool alive = runDust(dust, kept.Get(), dustRect, dustFloor, dustCell, dustLast, sec, 1);
    if (!oldDust.empty()) {   // the one before, still falling: on its own clock, fading out in a blink
        const float f = std::exp(-(float)sec / .05f);
        if (f < .02f || !runDust(oldDust, oldKept.Get(), oldRect, oldFloor, oldCell, oldLast, oldOffset + sec, f)) {
            oldDust.clear();
            oldKept.Reset();
        } else alive = true;
    }
    return alive;
}
// runDust's stages: the grains' motion, then the frame's sprites made of them - every grain (still or flying) from the kept
// frame, and an additive glow for the hot ones
struct Canvas::DustRun {
    float floor, cell;
    Rect rect;   // (the dissolving area: no grain flies past its sides)
    std::vector<D2D1_RECT_F> gd, wd;   // (the grains' places and their glows')
    std::vector<D2D1_RECT_U> gs;   // (the grains' pixels in the kept frame)
    std::vector<D2D1_COLOR_F> gc, wc;
    std::vector<D2D1_MATRIX_3X2_F> gt;   // (the grains' turns)
    // the simulation: fixed small steps (the same motion at any frame rate), from last up to sec
    void step(std::vector<Grain>& grains, double& last, double sec) const
    {
        double t = last;
        const double to = std::max(sec, last);
        while (t < to) {
            const float dt = (float)std::min(1.0 / 240, to - t);
            t += dt;
            for (auto& g : grains) {
                if (t < g.release || (g.landed >= 0 && t - g.landed > kFadeSec)) continue;
                const float age = (float)(t - g.release);
                if (g.bounces < 0) release(g);
                if (g.landed < 0) fly(g, t, dt, age);
                else slide(g, dt);
            }
        }
        last = to;
    }
    // let go: a kick from the wind where it was, a little up and on along the sweep
    static void release(Grain& g)
    {
        float cx, cy;
        curl(g.x * .011f, g.y * .011f, cx, cy);
        const float r1 = hash2((int)g.x * 7 + 1, (int)g.y * 13), r2 = hash2((int)g.y * 5 + 3, (int)g.x * 11);
        g.vx = cx * 70 + 40 + 60 * r1;
        g.vy = cy * 70 - 60 - 110 * r2;
        g.spin = (r1 - .5f) * 720;
        g.bounces = 0;
    }
    // ash first (the wind carries it, gravity barely), then it falls as dust does: each grain its own weight, gravity
    // against the air's drag (heavier ones faster), still swayed a little by the eddies on the way down
    void fly(Grain& g, double t, float dt, float age) const
    {
        const float mass = hash2((int)g.src.left * 3 + 11, (int)g.src.top * 7 + 5);
        const float lift = std::clamp(age / .30f, 0.f, 1.f), grav = (1300 + 650 * mass) * lift * lift * (3 - 2 * lift);
        float cx, cy;
        curl(g.x * .009f, g.y * .009f - (float)t * .7f, cx, cy);
        const float wind = 260 * (1 - lift) + 38 * lift;
        g.vx += (cx * wind) * dt;
        g.vy += (cy * wind + grav) * dt;
        const float drag = dustExp(-(1.8f - .8f * mass) * dt);
        g.vx *= drag;
        g.vy *= drag;
        g.x += g.vx * dt;
        g.y += g.vy * dt;
        g.rot += g.spin * dt;
        if (g.y + cell >= floor && g.vy > 0) bounce(g, t);
        g.x = std::clamp(g.x, rect.x - cell, rect.x + rect.w);
    }
    // the floor: the grain splashes off it, each its own way (a fan: left, right, up), and after a few bounces lies there
    void bounce(Grain& g, double t) const
    {
        g.y = floor - cell;
        ++g.bounces;
        const float r1 = hash2((int)g.src.left + g.bounces * 31, (int)g.src.top * 5), r2 = hash2((int)g.src.top + g.bounces * 17, (int)g.src.left * 9);
        const float sp = g.vy * (g.bounces == 1 ? 1.f : .5f),
                    a = std::numbers::pi_v<float> * (1.08f + .84f * r1);   // (the angle: just above flat on one side to just above flat on the other)
        g.vx = g.vx * .25f + dustCos(a) * sp * (.3f + .45f * r2);
        g.vy = dustSin(a) * sp * (.12f + .3f * r2 * r2);
        g.spin = (r1 - .5f) * 900;
        if (g.bounces >= 3 || std::abs(g.vy) < 30) {
            g.vy = 0;
            g.landed = (float)t;
        }
    }
    // landed: sliding to a stop
    static void slide(Grain& g, float dt)
    {
        const float f = dustExp(-4.5f * dt);
        g.vx *= f;
        g.x += g.vx * dt;
        g.spin *= f;
        g.rot += g.spin * dt;
    }
    // a grain's look at sec: its opacity and its heat (its glow); false: faded away
    static bool look(const Grain& g, double sec, float& alpha, float& heat)
    {
        if (sec < g.release) {
            heat = std::max(0.f, 1 - (float)(g.release - sec) / kHeatSec);   // the edge coming: it glows first
            return true;
        }
        const float age = (float)(sec - g.release);
        heat = dustExp(-age / .07f);   // (sparks: white-hot as they let go, cooling in a blink)
        alpha = std::max(g.ink, dustExp(-age / .12f));   // background grains burn away; content flies on
        if (g.landed < 0) return true;
        const float k = (float)(sec - g.landed) / kFadeSec;
        if (k >= 1) return false;
        alpha *= 1 - k * k;
        if (g.hue * 1000 - std::floor(g.hue * 1000) < .22f) heat = std::max(heat, .5f * (1 - k) * (.55f + .45f * dustSin((float)sec * 31 + g.hue * 97)));   // some of them embers, cooling, flickering
        return true;
    }
    // the frame's sprites, fade the whole dissolve's opacity; false: no grain left to draw
    bool sprites(const std::vector<Grain>& grains, double sec, float fade)
    {
        gd.reserve(grains.size());
        gs.reserve(grains.size());
        gc.reserve(grains.size());
        gt.reserve(grains.size());
        bool alive = false;
        for (auto& g : grains) {
            float alpha = 1, heat = 0;
            if (!look(g, sec, alpha, heat)) continue;
            alive = true;
            alpha *= fade;
            heat *= fade;
            const float cx = g.x + cell / 2, cy = g.y + cell / 2;
            gd.push_back({ g.x, g.y, g.x + cell, g.y + cell });
            gs.push_back(g.src);
            gc.push_back({ 1, 1, 1, alpha * (1 - .35f * heat * (sec >= g.release)) });   // (hot grains give their light to the glow)
            gt.push_back(g.rot != 0 ? D2D1::Matrix3x2F::Rotation(g.rot, { cx, cy }) : D2D1::Matrix3x2F::Identity());
            if (heat > .02f) {
                const float rad = cell * (.9f + 1.7f * heat);
                const uint32_t c = hueColour(g.hue, .62f * (1 - .55f * heat));   // white-hot at the edge, its rainbow as it cools
                wd.push_back({ cx - rad, cy - rad, cx + rad, cy + rad });
                wc.push_back({ ((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, .11f * heat * alpha });   // (thousands add up: each a little)
            }
        }
        return alive;
    }
};
bool Canvas::runDust(std::vector<Grain>& dust, ID2D1Bitmap1* bmp, Rect dustRect, float floor, float cell, double& dustLast, double sec, float fade)
{
    DustRun run{ floor, cell, dustRect };
    run.step(dust, dustLast, sec);
    if (!run.sprites(dust, sec, fade)) return false;
    drawDust(run, bmp);
    return true;
}
// runDust's sprites drawn: the grains from the kept frame (bmp), then their glows - light adding up.
void Canvas::drawDust(const DustRun& run, ID2D1Bitmap1* bmp)
{
    const auto aa = target->GetAntialiasMode();
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);   // (sprite batches want it)
    grainBatch->Clear();
    grainBatch->AddSprites((UINT32)run.gd.size(), run.gd.data(), run.gs.data(), run.gc.data(), run.gt.data(), sizeof(D2D1_RECT_F), sizeof(D2D1_RECT_U), sizeof(D2D1_COLOR_F),
                           sizeof(D2D1_MATRIX_3X2_F));
    target->DrawSpriteBatch(grainBatch.Get(), bmp, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1_SPRITE_OPTIONS_NONE);
    if (!run.wd.empty()) {
        glowBatch->Clear();
        glowBatch->AddSprites((UINT32)run.wd.size(), run.wd.data(), nullptr, run.wc.data(), nullptr, sizeof(D2D1_RECT_F), 0, sizeof(D2D1_COLOR_F), 0);
        target->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_ADD);   // light adds up: the edge burns brighter where grains crowd
        target->DrawSpriteBatch(glowBatch.Get(), glowDot.Get(), D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1_SPRITE_OPTIONS_NONE);
        target->SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND_SOURCE_OVER);
    }
    target->SetAntialiasMode(aa);
}
void Canvas::fade(Rect r, float opacity)
{
    if (sk()) {
        skSync();
        const auto s = snapped(r);
        const float b[4] = { s.left, s.top, s.right - s.left, s.bottom - s.top };
        skf::layer(skFrame, opacity, b);
        clipLayers.push_back(true);
        return;
    }
    target->PushLayer(D2D1::LayerParameters1(snapped(r), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), std::clamp(opacity, 0.f, 1.f)), nullptr);
    clipLayers.push_back(true);
}
bool Canvas::maskPattern(Rect r, const std::wstring& key, int size, const std::function<void(uint32_t*, int)>& make)
{
    if (!target || r.w <= 0 || r.h <= 0 || size <= 0) return false;
    auto it = patterns.find(key);
    if (it == patterns.end()) {
        std::vector<uint32_t> px((size_t)size * size, 0);
        make(px.data(), size);
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bmp;
        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        if (FAILED(target->CreateBitmap(D2D1::SizeU((UINT)size, (UINT)size), px.data(), (UINT)size * 4, props, bmp.GetAddressOf()))) return false;
        it = patterns.emplace(key, std::move(bmp)).first;
    }
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush1> br;
    if (FAILED(target->CreateBitmapBrush(it->second.Get(), D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_INTERPOLATION_MODE_LINEAR), br.GetAddressOf())))
        return false;
    br->SetTransform(D2D1::Matrix3x2F::Translation(std::round(r.x), std::round(r.y)));   // (anchored to the rect)
    target->PushLayer(D2D1::LayerParameters1(snapped(r), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), 1.f, br.Get()), nullptr);
    clipLayers.push_back(true);
    return true;
}
void Canvas::unclip()
{
    if (clipLayers.empty()) {   // none pushed: popping would break the frame
        if (!strayPops++) strayFrom = (unsigned)((uintptr_t)_ReturnAddress() - (uintptr_t)GetModuleHandleW(nullptr));
        return;
    }
    const bool layer = clipLayers.back();
    clipLayers.pop_back();
    if (sk()) {
        skf::pop(skFrame);
        return;
    }
    if (layer) target->PopLayer();
    else target->PopAxisAlignedClip();
}
void Canvas::clipNative(const D2D1_RECT_F& r)
{
    if (sk()) {
        skSync();
        skf::clipRect(skFrame, r.left, r.top, r.right - r.left, r.bottom - r.top, false);
        clipLayers.push_back(true);
        return;
    }
    target->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED);
    clipLayers.push_back(false);
}

// --- Procedural hardware: arcs, ellipses, gradients, rotation, textures made in code ------------------------------
void Canvas::arc(float x, float y, float radius, float fromDeg, float toDeg, uint32_t c, float width, float alpha, bool roundCaps)
{
    if (radius <= 0 || toDeg == fromDeg) return;
    if (sk()) {
        skSync();
        skf::arc(skFrame, x, y, radius, fromDeg, toDeg, c, alpha, width, roundCaps);
        return;
    }
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(factory->CreatePathGeometry(&path)) || FAILED(path->Open(&sink))) return;
    if (toDeg < fromDeg) std::swap(fromDeg, toDeg);
    auto pt = [&](float deg) {
        const float t = deg * std::numbers::pi_v<float> / 180;
        return D2D1::Point2F(x + radius * std::sin(t), y - radius * std::cos(t));
    };
    sink->BeginFigure(pt(fromDeg), D2D1_FIGURE_BEGIN_HOLLOW);
    float a = fromDeg;
    while (toDeg - a > 179.f) {
        a += 179.f;
        sink->AddArc(D2D1::ArcSegment(pt(a), D2D1::SizeF(radius, radius), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    }
    sink->AddArc(D2D1::ArcSegment(pt(toDeg), D2D1::SizeF(radius, radius), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    if (roundCaps && !roundStroke) {
        D2D1_STROKE_STYLE_PROPERTIES1 p = D2D1::StrokeStyleProperties1(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
        Microsoft::WRL::ComPtr<ID2D1StrokeStyle1> s;
        if (SUCCEEDED(factory->CreateStrokeStyle(p, nullptr, 0, s.GetAddressOf()))) roundStroke = s;
    }
    colour(c, alpha);
    target->DrawGeometry(path.Get(), brush.Get(), width, roundCaps ? roundStroke.Get() : nullptr);
}
void Canvas::ellipse(float cx, float cy, float rx, float ry, uint32_t c, float a)
{
    if (sk()) {
        skSync();
        skf::ellipse(skFrame, cx, cy, rx, ry, c, a);
        return;
    }
    colour(c, a);
    target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush.Get());
}
void Canvas::ellipseOutline(float cx, float cy, float rx, float ry, uint32_t c, float w, float a)
{
    if (sk()) {
        skSync();
        skf::strokeEllipse(skFrame, cx, cy, rx, ry, c, a, w);
        return;
    }
    colour(c, a);
    target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush.Get(), w);
}
void Canvas::radial(float cx, float cy, float rx, float ry, float fx, float fy, const std::vector<Stop>& st)
{
    if (rx <= 0 || ry <= 0 || st.empty()) return;
    if (sk()) {
        skSync();
        std::vector<skf::Stop> s;
        for (auto& t : st) s.push_back({ t.pos, t.rgb, t.alpha });
        skf::radial(skFrame, cx, cy, rx, ry, fx, fy, s);
        return;
    }
    std::vector<D2D1_GRADIENT_STOP> stops;
    for (auto& s : st) stops.push_back({ s.pos, D2D1::ColorF(s.rgb, s.alpha) });
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> col;
    Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> g;
    if (FAILED(target->CreateGradientStopCollection(stops.data(), (UINT32)stops.size(), col.GetAddressOf()))) return;
    if (FAILED(target->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(fx - cx, fy - cy), rx, ry), col.Get(), g.GetAddressOf()))) return;
    target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), g.Get());
}
void Canvas::linearFill(Rect r, float x0, float y0, float x1, float y1, const std::vector<Stop>& st, float radius)
{
    if (r.w <= 0 || r.h <= 0 || st.empty()) return;
    if (sk()) {
        skSync();
        std::vector<skf::Stop> s;
        for (auto& t : st) s.push_back({ t.pos, t.rgb, t.alpha });
        skf::linear(skFrame, r.x, r.y, r.w, r.h, x0, y0, x1, y1, s, radius);
        return;
    }
    std::vector<D2D1_GRADIENT_STOP> stops;
    for (auto& s : st) stops.push_back({ s.pos, D2D1::ColorF(s.rgb, s.alpha) });
    auto* g = linear(stops.data(), (int)stops.size(), D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1));
    if (!g) return;
    if (radius > 0) target->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), radius, radius), g);
    else target->FillRectangle(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), g);
}
void Canvas::pushRotation(float deg, float cx, float cy)
{
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    transforms.push_back(old);
    target->SetTransform(D2D1::Matrix3x2F::Rotation(deg, D2D1::Point2F(cx, cy)) * old);
}
void Canvas::pushView(float zoom, float ox, float oy)
{
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    transforms.push_back(old);
    target->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom) * D2D1::Matrix3x2F::Translation(ox, oy) * old);
}
void Canvas::pushView(float zoomX, float zoomY, float ox, float oy)
{
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    transforms.push_back(old);
    target->SetTransform(D2D1::Matrix3x2F::Scale(zoomX, zoomY) * D2D1::Matrix3x2F::Translation(ox, oy) * old);
}
void Canvas::pushAffine(float m11, float m12, float m21, float m22, float dx, float dy)
{
    D2D1_MATRIX_3X2_F old;
    target->GetTransform(&old);
    transforms.push_back(old);
    target->SetTransform(D2D1::Matrix3x2F(m11, m12, m21, m22, dx, dy) * old);
}
bool Canvas::flatLayer(const std::wstring& key, Rect r, float res, const std::function<void(Rect)>& paint, float alpha)
{
    if (sk()) return false;   // (the Skia frame: drawn directly by the caller)
    if (!target || !spriteContext || r.w <= 0 || r.h <= 0 || inSprite) return false;
    const float z = res * scale;
    const UINT W = (UINT)std::ceil(r.w * z), H = (UINT)std::ceil(r.h * z);
    if (unmakeable(W, H)) return false;
    wchar_t sz[32];
    swprintf_s(sz, L"|%ux%u", W, H);
    const std::wstring id = L"flat|" + key + sz;
    auto& sp = sprites[id];
    sp.frame = frameNo;
    if (!sp.bitmap && (FAILED(spriteContext->CreateBitmap(D2D1::SizeU(W, H), nullptr, 0, premultiplied(D2D1_BITMAP_OPTIONS_TARGET, 96 * z, 96 * z), sp.bitmap.GetAddressOf())) ||
                       FAILED(paintFlat(sp.bitmap.Get(), r, z, paint)))) {
        sprites.erase(id);
        return false;
    }
    drawBitmap(sp.bitmap.Get(), D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), std::clamp(alpha, 0.f, 1.f), D2D1_INTERPOLATION_MODE_LINEAR);
    return true;
}
// flatLayer's picture painted into bitmap, z of its pixels a unit, by the sprite context; the painting's EndDraw back.
HRESULT Canvas::paintFlat(ID2D1Bitmap1* bitmap, Rect r, float z, const std::function<void(Rect)>& paint)
{
    std::swap(target, spriteContext);
    target->SetTarget(bitmap);
    target->SetDpi(96 * z, 96 * z);
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Translation(-r.x, -r.y));
    target->Clear(D2D1::ColorF(0, 0, 0, 0));
    const size_t depth = clipLayers.size();
    const float oldScale = scale;
    scale = z;   // (the drawing's own caches sized for this bitmap's pixels)
    inSprite = true;
    paint(r);
    inSprite = false;   // (cached drawings inside it: drawn into it directly)
    scale = oldScale;
    unclipTo(depth);
    const HRESULT hr = target->EndDraw();
    target->SetTarget(nullptr);
    std::swap(target, spriteContext);
    return hr;
}
Rect Canvas::snapToPixels(Rect r) const
{
    if (!target) return r;
    D2D1_MATRIX_3X2_F m;
    target->GetTransform(&m);
    const float zx = m._11 * scale, zy = m._22 * scale, tx = m._31 * scale, ty = m._32 * scale;   // (DIPs to device pixels)
    if (std::abs(m._12) > 1e-4f || std::abs(m._21) > 1e-4f || zx <= 0 || zy <= 0) return r;
    const float x0 = std::floor(r.x * zx + tx), y0 = std::floor(r.y * zy + ty), x1 = std::ceil((r.x + r.w) * zx + tx), y1 = std::ceil((r.y + r.h) * zy + ty);
    return { (x0 - tx) / zx, (y0 - ty) / zy, (x1 - x0) / zx, (y1 - y0) / zy };
}
float Canvas::zoomNow() const
{
    if (!target) return 1;
    D2D1_MATRIX_3X2_F m;
    target->GetTransform(&m);
    return std::sqrt(m._11 * m._11 + m._12 * m._12);
}
void Canvas::popTransform()
{
    if (transforms.empty()) return;
    target->SetTransform(transforms.back());
    transforms.pop_back();
}
bool Canvas::texture(Rect r, const std::wstring& key, unsigned w, unsigned h, const std::function<void(uint32_t*)>& make, float alpha)
{
    if (r.w <= 0 || r.h <= 0 || !w || !h) return false;
    auto it = textures.find(key);
    if (it == textures.end()) {
        std::vector<uint32_t> px((size_t)w * h, 0);
        make(px.data());
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> bmp;
        const D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(target->CreateBitmap(D2D1::SizeU(w, h), px.data(), w * 4, &props, bmp.GetAddressOf()))) return false;
        if (textures.size() > 256) textures.clear();
        it = textures.emplace(key, bmp).first;
    }
    drawBitmap(it->second.Get(), D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), alpha, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    return true;
}
}

// ---- the GPU pass behind relit and shapeShadow: the renderer's that registered one, else none
namespace ooidget_ui {
bool Canvas::relit(const std::wstring& key, Rect r, const std::function<const bake::GBuffer*(int, int)>& geometry, const ooidget::render3d::Rig& rig, float angle, float alpha)
{
    const auto pass = relightPass();
    if (!pass || !target || !gpu) return false;
    GpuTarget t{ target.Get(), gpu.Get(), frameNo, gpuPassState };
    return pass->relit(t, key, r, geometry, rig, angle, alpha);
}
bool Canvas::shapeShadow(const std::wstring& key, Rect r, Rect area, const std::function<const bake::GBuffer*(int, int)>& geometry, float lx, float ly, float rise, float soft, float alpha, float blur)
{
    const auto pass = relightPass();
    if (!pass || !target || !gpu) return false;
    GpuTarget t{ target.Get(), gpu.Get(), frameNo, gpuPassState };
    return pass->shapeShadow(t, key, r, area, geometry, lx, ly, rise, soft, alpha, blur);
}
}
