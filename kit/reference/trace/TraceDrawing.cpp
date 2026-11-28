// SPDX-License-Identifier: MIT
// Opt-in tracing inside the owned WinUI reference process. No remote injection.
#include <windows.h>
#include <d2d1_1.h>
#include <dwrite_3.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <cstdio>
#include <cctype>
#include <cwchar>
#include <mutex>
#include <unordered_map>

using Microsoft::WRL::ComPtr;
namespace {
std::mutex hooksMutex, logMutex;
std::unordered_map<void**, void*> originals;
FILE* output = nullptr;
unsigned eventCount = 0;
constexpr unsigned MaxEvents = 100000;
// Slots are the published COM ABI in d2d1.h/d2d1_1.h, including IUnknown.
enum Slot : size_t {
    FactoryRounded = 6,
    FactoryPath = 10,
    FactoryWic = 13,
    FactoryDevice = 17,
    DeviceContext = 4,
    PathOpen = 17,
    SinkBegin = 5,
    SinkLines = 6,
    SinkBeziers = 7,
    SinkLine = 10,
    SinkBezier = 11,
    SinkArc = 14,
    FillGeometry = 23,
    DrawGlyphRun = 29,
    PushLayer = 40,
    PushClip = 45
};

void Event(const char* kind, const char* details)
{
    const std::lock_guard<std::mutex> lock(logMutex);
    if (output && eventCount++ < MaxEvents) std::fprintf(output, "{\"event\":\"%s\",\"thread\":%lu,%s}\n", kind, GetCurrentThreadId(), details);
}

template <class Function> Function Original(void* self, size_t slot)
{
    const std::lock_guard<std::mutex> lock(hooksMutex);
    auto address = &(*static_cast<void***>(self))[slot];
    return reinterpret_cast<Function>(originals.at(address));
}

template <class Function> void Patch(void* self, size_t slot, Function replacement)
{
    const std::lock_guard<std::mutex> lock(hooksMutex);
    auto address = &(*static_cast<void***>(self))[slot];
    if (originals.count(address)) return;
    DWORD protection;
    if (!VirtualProtect(address, sizeof(void*), PAGE_READWRITE, &protection)) {
        Event("hook-error", "\"reason\":\"VirtualProtect failed\"");
        return;
    }
    originals.emplace(address, *address);
    InterlockedExchangePointer(address, reinterpret_cast<void*>(replacement));
    DWORD ignored;
    VirtualProtect(address, sizeof(void*), protection, &ignored);
}

void PointEvent(const char* kind, float x, float y)
{
    char fields[128];
    std::snprintf(fields, sizeof fields, "\"point\":[%.9g,%.9g]", x, y);
    Event(kind, fields);
}

void BezierEvent(const D2D1_BEZIER_SEGMENT& curve)
{
    char fields[256];
    std::snprintf(fields, sizeof fields, "\"points\":[%.9g,%.9g,%.9g,%.9g,%.9g,%.9g]", curve.point1.x, curve.point1.y, curve.point2.x, curve.point2.y, curve.point3.x, curve.point3.y);
    Event("bezier", fields);
}

void STDMETHODCALLTYPE Begin(ID2D1GeometrySink* self, D2D1_POINT_2F point, D2D1_FIGURE_BEGIN mode)
{
    PointEvent("begin-figure", point.x, point.y);
    Original<decltype(&Begin)>(self, SinkBegin)(self, point, mode);
}
void STDMETHODCALLTYPE Lines(ID2D1GeometrySink* self, const D2D1_POINT_2F* points, UINT32 count)
{
    for (UINT32 i = 0; i < count; ++i) PointEvent("line", points[i].x, points[i].y);
    Original<decltype(&Lines)>(self, SinkLines)(self, points, count);
}
void STDMETHODCALLTYPE Beziers(ID2D1GeometrySink* self, const D2D1_BEZIER_SEGMENT* curves, UINT32 count)
{
    for (UINT32 i = 0; i < count; ++i) BezierEvent(curves[i]);
    Original<decltype(&Beziers)>(self, SinkBeziers)(self, curves, count);
}
void STDMETHODCALLTYPE Line(ID2D1GeometrySink* self, D2D1_POINT_2F point)
{
    PointEvent("line", point.x, point.y);
    Original<decltype(&Line)>(self, SinkLine)(self, point);
}
void STDMETHODCALLTYPE Bezier(ID2D1GeometrySink* self, const D2D1_BEZIER_SEGMENT* curve)
{
    BezierEvent(*curve);
    Original<decltype(&Bezier)>(self, SinkBezier)(self, curve);
}
void STDMETHODCALLTYPE Arc(ID2D1GeometrySink* self, const D2D1_ARC_SEGMENT* arc)
{
    char fields[256];
    std::snprintf(fields, sizeof fields, "\"end\":[%.9g,%.9g],\"radii\":[%.9g,%.9g],\"rotation\":%.9g,\"sweep\":%u,\"large\":%u", arc->point.x, arc->point.y, arc->size.width, arc->size.height,
                  arc->rotationAngle, arc->sweepDirection, arc->arcSize);
    Event("arc", fields);
    Original<decltype(&Arc)>(self, SinkArc)(self, arc);
}
HRESULT STDMETHODCALLTYPE Open(ID2D1PathGeometry* self, ID2D1GeometrySink** sink)
{
    auto result = Original<decltype(&Open)>(self, PathOpen)(self, sink);
    if (SUCCEEDED(result)) {
        Patch(*sink, SinkBegin, Begin);
        Patch(*sink, SinkLines, Lines);
        Patch(*sink, SinkBeziers, Beziers);
        Patch(*sink, SinkLine, Line);
        Patch(*sink, SinkBezier, Bezier);
        Patch(*sink, SinkArc, Arc);
    }
    return result;
}
HRESULT STDMETHODCALLTYPE Path(ID2D1Factory* self, ID2D1PathGeometry** geometry)
{
    auto result = Original<decltype(&Path)>(self, FactoryPath)(self, geometry);
    if (SUCCEEDED(result)) Patch(*geometry, PathOpen, Open);
    return result;
}
HRESULT STDMETHODCALLTYPE Rounded(ID2D1Factory* self, const D2D1_ROUNDED_RECT* rect, ID2D1RoundedRectangleGeometry** geometry)
{
    char fields[256];
    std::snprintf(fields, sizeof fields, "\"bounds\":[%.9g,%.9g,%.9g,%.9g],\"radii\":[%.9g,%.9g]", rect->rect.left, rect->rect.top, rect->rect.right, rect->rect.bottom, rect->radiusX, rect->radiusY);
    Event("rounded-rectangle", fields);
    return Original<decltype(&Rounded)>(self, FactoryRounded)(self, rect, geometry);
}

void STDMETHODCALLTYPE Fill(ID2D1RenderTarget* self, ID2D1Geometry* geometry, ID2D1Brush* brush, ID2D1Brush* opacity)
{
    D2D1_RECT_F bounds{};
    geometry->GetBounds(nullptr, &bounds);
    D2D1_MATRIX_3X2_F transform;
    self->GetTransform(&transform);
    char fields[384];
    std::snprintf(fields, sizeof fields, "\"bounds\":[%.9g,%.9g,%.9g,%.9g],\"antialias\":%u,\"transform\":[%.9g,%.9g,%.9g,%.9g,%.9g,%.9g]", bounds.left, bounds.top, bounds.right, bounds.bottom,
                  self->GetAntialiasMode(), transform._11, transform._12, transform._21, transform._22, transform._31, transform._32);
    Event("fill-geometry", fields);
    Original<decltype(&Fill)>(self, FillGeometry)(self, geometry, brush, opacity);
}
void GlyphMetrics(ID2D1RenderTarget* target, const DWRITE_GLYPH_RUN* run)
{
    D2D1_MATRIX_3X2_F transform;
    target->GetTransform(&transform);
    float dpiX, dpiY;
    target->GetDpi(&dpiX, &dpiY);
    char fields[384];
    std::snprintf(fields, sizeof fields, "\"dpi\":[%.9g,%.9g],\"transform\":[%.9g,%.9g,%.9g,%.9g,%.9g,%.9g]", dpiX, dpiY, transform._11, transform._12, transform._21, transform._22, transform._31,
                  transform._32);
    Event("glyph-target", fields);
    ComPtr<IDWriteFontFace5> face;
    if (SUCCEEDED(run->fontFace->QueryInterface(IID_PPV_ARGS(&face)))) {
        DWRITE_FONT_AXIS_VALUE axes[32];
        const UINT32 count = face->GetFontAxisValueCount();
        if (count <= 32 && SUCCEEDED(face->GetFontAxisValues(axes, count)))
            for (UINT32 i = 0; i < count; ++i) {
                std::snprintf(fields, sizeof fields, "\"tag\":%u,\"value\":%.9g", axes[i].axisTag, axes[i].value);
                Event("font-axis", fields);
            }
    }
    for (UINT32 i = 0; i < run->glyphCount && i < 32; ++i) {
        const auto offset = run->glyphOffsets ? run->glyphOffsets[i] : DWRITE_GLYPH_OFFSET{};
        std::snprintf(fields, sizeof fields, "\"index\":%u,\"advance\":%.9g,\"offset\":[%.9g,%.9g]", run->glyphIndices[i], run->glyphAdvances ? run->glyphAdvances[i] : 0.f, offset.advanceOffset,
                      offset.ascenderOffset);
        Event("glyph-metrics", fields);
    }
}
void STDMETHODCALLTYPE Glyphs(ID2D1RenderTarget* self, D2D1_POINT_2F baseline, const DWRITE_GLYPH_RUN* run, ID2D1Brush* brush, DWRITE_MEASURING_MODE mode)
{
    char fields[256];
    std::snprintf(fields, sizeof fields, "\"baseline\":[%.9g,%.9g],\"emSize\":%.9g,\"glyphCount\":%u,\"textAntialias\":%u,\"measuringMode\":%u", baseline.x, baseline.y, run->fontEmSize,
                  run->glyphCount, self->GetTextAntialiasMode(), mode);
    Event("glyph-run", fields);
    GlyphMetrics(self, run);
    Original<decltype(&Glyphs)>(self, DrawGlyphRun)(self, baseline, run, brush, mode);
}
void STDMETHODCALLTYPE Layer(ID2D1RenderTarget* self, const D2D1_LAYER_PARAMETERS* layer, ID2D1Layer* resource)
{
    char fields[128];
    std::snprintf(fields, sizeof fields, "\"maskAntialias\":%u,\"geometricMask\":%s", layer->maskAntialiasMode, layer->geometricMask ? "true" : "false");
    Event("push-layer", fields);
    Original<decltype(&Layer)>(self, PushLayer)(self, layer, resource);
}
void STDMETHODCALLTYPE Clip(ID2D1RenderTarget* self, const D2D1_RECT_F* rect, D2D1_ANTIALIAS_MODE mode)
{
    char fields[256];
    std::snprintf(fields, sizeof fields, "\"bounds\":[%.9g,%.9g,%.9g,%.9g],\"antialias\":%u", rect->left, rect->top, rect->right, rect->bottom, mode);
    Event("push-clip", fields);
    Original<decltype(&Clip)>(self, PushClip)(self, rect, mode);
}
void HookTarget(ID2D1RenderTarget* target)
{
    Patch(target, FillGeometry, Fill);
    Patch(target, DrawGlyphRun, Glyphs);
    Patch(target, PushLayer, Layer);
    Patch(target, PushClip, Clip);
}
HRESULT STDMETHODCALLTYPE Context(ID2D1Device* self, D2D1_DEVICE_CONTEXT_OPTIONS options, ID2D1DeviceContext** context)
{
    auto result = Original<decltype(&Context)>(self, DeviceContext)(self, options, context);
    if (SUCCEEDED(result)) HookTarget(*context);
    return result;
}
HRESULT STDMETHODCALLTYPE Device(ID2D1Factory1* self, IDXGIDevice* dxgi, ID2D1Device** device)
{
    auto result = Original<decltype(&Device)>(self, FactoryDevice)(self, dxgi, device);
    if (SUCCEEDED(result)) Patch(*device, DeviceContext, Context);
    return result;
}
HRESULT STDMETHODCALLTYPE Wic(ID2D1Factory* self, IWICBitmap* bitmap, const D2D1_RENDER_TARGET_PROPERTIES* properties, ID2D1RenderTarget** target)
{
    auto result = Original<decltype(&Wic)>(self, FactoryWic)(self, bitmap, properties, target);
    if (SUCCEEDED(result)) HookTarget(*target);
    return result;
}

HRESULT PrepareHooks()
{
    ComPtr<ID2D1Factory1> factory;
    HRESULT result = D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, IID_PPV_ARGS(&factory));
    if (FAILED(result)) return result;
    Patch(factory.Get(), FactoryRounded, Rounded);
    Patch(factory.Get(), FactoryPath, Path);
    Patch(factory.Get(), FactoryDevice, Device);
    Patch(factory.Get(), FactoryWic, Wic);
    ComPtr<ID3D11Device> d3d;
    result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, nullptr);
    if (FAILED(result)) return result;
    ComPtr<IDXGIDevice> dxgi;
    result = d3d.As(&dxgi);
    if (FAILED(result)) return result;
    ComPtr<ID2D1Device> device;
    result = factory->CreateDevice(dxgi.Get(), &device);
    if (FAILED(result)) return result;
    ComPtr<ID2D1DeviceContext> context;
    return device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context);
}
}

extern "C" __declspec(dllexport) HRESULT TraceStart(const wchar_t* path)
{
    wchar_t executable[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, executable, MAX_PATH)) return E_FAIL;
    const wchar_t* name = std::wcsrchr(executable, L'\\');
    if (!name || _wcsicmp(name + 1, L"WinuiRef.exe") != 0) return E_ACCESSDENIED;
    if (_wfopen_s(&output, path, L"wb") != 0) return E_FAIL;
    auto result = PrepareHooks();
    char fields[128];
    std::snprintf(fields, sizeof fields, "\"hookStatus\":%ld,\"maxEvents\":%u,\"ownedProcess\":%lu", result, MaxEvents, GetCurrentProcessId());
    Event("trace-start", fields);
    return result;
}
extern "C" __declspec(dllexport) void TraceMark(const char* marker)
{
    // Case identifiers are restricted to ASCII letters, digits, dot, underscore, dash.
    for (const char* p = marker; *p; ++p)
        if (!(isalnum(static_cast<unsigned char>(*p)) || *p == '.' || *p == '_' || *p == '-')) return;
    char fields[512];
    std::snprintf(fields, sizeof fields, "\"case\":\"%.400s\"", marker);
    Event("case", fields);
}
extern "C" __declspec(dllexport) void TraceStop()
{
    const std::lock_guard<std::mutex> hookLock(hooksMutex);
    for (const auto& entry : originals) {
        DWORD protection;
        if (VirtualProtect(entry.first, sizeof(void*), PAGE_READWRITE, &protection)) {
            InterlockedExchangePointer(entry.first, entry.second);
            DWORD ignored;
            VirtualProtect(entry.first, sizeof(void*), protection, &ignored);
        }
    }
    const std::lock_guard<std::mutex> logLock(logMutex);
    if (output) {
        std::fprintf(output, "{\"event\":\"trace-stop\",\"attemptedEvents\":%u,\"truncated\":%s}\n", eventCount, eventCount > MaxEvents ? "true" : "false");
        std::fclose(output);
        output = nullptr;
    }
}
