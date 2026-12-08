// ooidget-ui's Direct2D / DirectWrite / DXGI / WIC, off Windows: the subset Canvas.cpp and Potion3D.cpp use, with the same
// names and semantics, drawn by CoreGraphics / CoreText / ImageIO / Accelerate on macOS (d2dshim_cg.cpp) and by Cairo /
// FreeType / HarfBuzz / fontconfig on Linux (d2dshim_cairo.cpp). The canvas's code is the same file on every platform.
//
// Only what the canvas calls is here, and only as it calls it (no QueryInterface by IID: ComPtr::As is a cast).
// A window is an HWND__ the app makes (its view: pixels, scale, present); tests use an offscreen one.
#pragma once
#ifdef _WIN32
#error "d2dshim is for platforms without Direct2D: on Windows the real headers are used"
#endif
#include <atomic>
#include <chrono>
#include <cfloat>
#include <type_traits>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// ---- Win32 basics ------------------------------------------------------------------------------------------------
typedef int32_t HRESULT;
typedef uint32_t UINT, UINT32, DWORD, ULONG;
typedef int32_t INT, WINBOOL;
typedef long LONG;
#ifndef __OBJC__   // (Objective-C has a BOOL of its own: the shim's declarations use WINBOOL, the same as Win32's)
typedef WINBOOL BOOL;
#endif
typedef uint8_t BYTE;
typedef uint64_t UINT64, ULONGLONG;
typedef int64_t LONGLONG;
typedef float FLOAT;
typedef const wchar_t* PCWSTR;
#define TRUE 1
#define FALSE 0
#define S_OK ((HRESULT)0)
#define S_FALSE ((HRESULT)1)
#define E_FAIL ((HRESULT)0x80004005)
#define E_INVALIDARG ((HRESULT)0x80070057)
#define E_NOT_SUFFICIENT_BUFFER ((HRESULT)0x8007007A)
#define E_NOTIMPL ((HRESULT)0x80004001)
#define DXGI_ERROR_DEVICE_HUNG ((HRESULT)0x887A0006)
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#define WINAPI
#define __uuidof(x) 0
#define IID_PPV_ARGS(pp) (pp)
struct RECT { LONG left = 0, top = 0, right = 0, bottom = 0; };
struct POINT { LONG x = 0, y = 0; };
union LARGE_INTEGER {
    struct {
        uint32_t LowPart;
        int32_t HighPart;
    };
    LONGLONG QuadPart;
};
union ULARGE_INTEGER {
    struct {
        uint32_t LowPart;
        uint32_t HighPart;
    };
    ULONGLONG QuadPart;
};

// A window, as the platform's layer gives it to the canvas: its size in device pixels, its scale (as Windows' DPI: 96 =
// 1x) and where a finished frame goes. The app implements it on its view (an NSView's layer on macOS).
struct HWND__ {
    virtual ~HWND__() = default;
    virtual unsigned pixelWidth() const = 0;
    virtual unsigned pixelHeight() const = 0;
    virtual float dpi() const { return 96; }
    virtual void present(const uint32_t* bgraPremultiplied, unsigned width, unsigned height, size_t stride) = 0;
    virtual void* metalLayer() { return nullptr; }   // its CAMetalLayer (macOS): the frame drawn on the graphics card - else on the CPU, present()ed
    virtual bool shown() const { return true; }   // on screen now (a hidden one's frames are drawn, not presented)
#if defined(__linux__)
    // Linux: a frame drawn on the graphics card (d2dshim_gl.cpp) - the Wayland display it goes to (null: none, its frames
    // drawn but never shown), the window's wl_egl_window now (null while it has no surface; alpha: its frames' alpha kept;
    // serial: which one - each made anew, with a surface shown anew, counts on), and presenting(): such a frame of w x h
    // about to be committed by the swap, the window's surface set for it (its size, scale and frame callback) - false: not
    // to be shown now (nothing changed, or not mapped). presentFailed(): that swap failed, so nothing was committed
    virtual void* waylandDisplay() const { return nullptr; }
    virtual void* eglWindow(bool& alpha, unsigned& serial)
    {
        alpha = false;
        serial = 0;
        return nullptr;
    }
    virtual bool presenting(unsigned, unsigned, bool changed) { return changed; }
    virtual void presentFailed() {}
    // the radius (pixels) its frames' corners are cut to before they are shown (a window drawing its own frame; 0: none)
    virtual float cornerRadius() const { return 0; }
    // how far it has turned to smoke: 0 its frames as drawn, 1 nothing left (SmokeShader.h; its frames' alpha is kept)
    virtual float smoke() const { return 0; }
#endif
};
typedef HWND__* HWND;
typedef void* HMODULE;
inline WINBOOL GetClientRect(HWND h, RECT* r)
{
    if (!h || !r) return FALSE;
    r->left = r->top = 0;
    r->right = (LONG)h->pixelWidth();
    r->bottom = (LONG)h->pixelHeight();
    return TRUE;
}
inline UINT GetDpiForWindow(HWND h) { return h ? (UINT)std::lround(h->dpi()) : 96; }
WINBOOL QueryPerformanceCounter(LARGE_INTEGER* t);
inline ULONGLONG GetTickCount64() { return (ULONGLONG)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
WINBOOL QueryPerformanceFrequency(LARGE_INTEGER* f);
inline HMODULE GetModuleHandleW(const wchar_t*) { return nullptr; }
#define _ReturnAddress() __builtin_return_address(0)
// virtual-key codes (Windows' values): the platform's layer gives its keys as these
enum {
    VK_BACK = 0x08,
    VK_TAB = 0x09,
    VK_RETURN = 0x0D,
    VK_SHIFT = 0x10,
    VK_CONTROL = 0x11,
    VK_MENU = 0x12,
    VK_ESCAPE = 0x1B,
    VK_SPACE = 0x20,
    VK_PRIOR = 0x21,
    VK_NEXT = 0x22,
    VK_END = 0x23,
    VK_HOME = 0x24,
    VK_LEFT = 0x25,
    VK_UP = 0x26,
    VK_RIGHT = 0x27,
    VK_DOWN = 0x28,
    VK_DELETE = 0x2E
};
template <size_t N> int swprintf_s(wchar_t (&buf)[N], const wchar_t* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    const int n = std::vswprintf(buf, N, fmt, a);
    va_end(a);
    return n;
}
FILE* _wfopen(const wchar_t* path, const wchar_t* mode);
FILE* _wfopen(const char* path, const wchar_t* mode);   // (a std::filesystem::path's c_str() off Windows)

// ---- COM: reference counts, ComPtr ---------------------------------------------------------------------------------
// interface ids: only compared (an app's own COM object answers QueryInterface for its interfaces)
struct IID {
    uint32_t id = 0;
    bool operator==(const IID& o) const { return id == o.id; }
    bool operator!=(const IID& o) const { return id != o.id; }
};
typedef const IID& REFIID;
typedef IID CLSID;
typedef IID GUID;
inline constexpr IID IID_IUnknown{ 1 }, IID_IDropTarget{ 2 }, IID_IDataObject{ 3 };
#define STDMETHODCALLTYPE
#define E_NOINTERFACE ((HRESULT)0x80004002)
struct IUnknown {
    virtual ~IUnknown() = default;
    virtual HRESULT QueryInterface(REFIID id, void** out)
    {
        if (id == IID_IUnknown) {
            *out = this;
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    virtual ULONG AddRef() { return ++refs; }
    virtual ULONG Release()
    {
        const ULONG n = --refs;
        if (!n) delete this;
        return n;
    }

private:
    std::atomic<ULONG> refs{ 1 };
};
namespace Microsoft::WRL {
template <class T> class ComPtr;
// &p (as WRL's): an out-parameter - a T** (p released first), or the ComPtr itself (ComPtr::As)
template <class T> struct ComPtrRef {
    ComPtr<T>* p;
    operator T**() const { return p->ReleaseAndGetAddressOf(); }
    operator ComPtr<T>*() const { return p; }
    operator void**() const { return reinterpret_cast<void**>(p->ReleaseAndGetAddressOf()); }
};
template <class T> class ComPtr {
public:
    ComPtr() = default;
    ComPtr(std::nullptr_t) {}
    ComPtr(T* p) : p(p)
    {
        if (p) p->AddRef();
    }
    ComPtr(const ComPtr& o) : p(o.p)
    {
        if (p) p->AddRef();
    }
    ComPtr(ComPtr&& o) noexcept : p(o.p) { o.p = nullptr; }
    template <class U> ComPtr(const ComPtr<U>& o) : p(o.Get())
    {
        if (p) p->AddRef();
    }
    ~ComPtr() { Reset(); }
    ComPtr& operator=(const ComPtr& o)
    {
        if (o.p) o.p->AddRef();
        Reset();
        p = o.p;
        return *this;
    }
    ComPtr& operator=(ComPtr&& o) noexcept
    {
        if (this != std::addressof(o)) {
            Reset();
            p = o.p;
            o.p = nullptr;
        }
        return *this;
    }
    ComPtr& operator=(std::nullptr_t)
    {
        Reset();
        return *this;
    }
    ComPtr& operator=(T* q)
    {
        if (q) q->AddRef();
        Reset();
        p = q;
        return *this;
    }
    template <class U> ComPtr& operator=(const ComPtr<U>& o) { return *this = ComPtr(o); }
    T* Get() const { return p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
    T** GetAddressOf() { return &p; }
    T** ReleaseAndGetAddressOf()
    {
        Reset();
        return &p;
    }
    ComPtrRef<T> operator&() { return { this }; }
    void Reset()
    {
        if (p) {
            T* q = p;
            p = nullptr;
            q->Release();
        }
    }
    void Attach(T* q)
    {
        Reset();
        p = q;
    }
    T* Detach()
    {
        T* q = p;
        p = nullptr;
        return q;
    }
    template <class U> HRESULT As(ComPtr<U>* out) const
    {
        U* u = dynamic_cast<U*>(p);
        if (!u) return E_FAIL;
        *out = u;
        return S_OK;
    }
    template <class U> HRESULT As(ComPtrRef<U> out) const { return As(static_cast<ComPtr<U>*>(out)); }
    void swap(ComPtr& o) { std::swap(p, o.p); }

private:
    T* p = nullptr;
};
template <class T> void swap(ComPtr<T>& a, ComPtr<T>& b) { a.swap(b); }
template <class T> bool operator==(const ComPtr<T>& a, std::nullptr_t) { return !a.Get(); }
template <class T> bool operator!=(const ComPtr<T>& a, std::nullptr_t) { return a.Get() != nullptr; }
template <class T, class U> bool operator==(const ComPtr<T>& a, const ComPtr<U>& b) { return a.Get() == b.Get(); }
}

// An in-memory stream (SHCreateMemStream): the SVG text, the image bytes.
struct IStream : IUnknown { std::vector<BYTE> bytes; };
IStream* SHCreateMemStream(const BYTE* data, UINT size);

// ---- Direct2D: values ----------------------------------------------------------------------------------------------
struct D2D1_POINT_2F { float x = 0, y = 0; };
struct D2D1_SIZE_F { float width = 0, height = 0; };
struct D2D1_SIZE_U { UINT32 width = 0, height = 0; };
struct D2D1_RECT_F { float left = 0, top = 0, right = 0, bottom = 0; };
struct D2D1_RECT_U { UINT32 left = 0, top = 0, right = 0, bottom = 0; };
struct D2D1_POINT_2U { UINT32 x = 0, y = 0; };
struct D2D1_COLOR_F { float r = 0, g = 0, b = 0, a = 0; };
struct D2D1_VECTOR_4F { float x = 0, y = 0, z = 0, w = 0; };
struct D2D1_ELLIPSE {
    D2D1_POINT_2F point;
    float radiusX = 0, radiusY = 0;
};
struct D2D1_ROUNDED_RECT {
    D2D1_RECT_F rect;
    float radiusX = 0, radiusY = 0;
};
struct D2D1_GRADIENT_STOP {
    float position = 0;
    D2D1_COLOR_F color;
};
struct D2D1_MATRIX_3X2_F { float _11 = 1, _12 = 0, _21 = 0, _22 = 1, _31 = 0, _32 = 0; };
struct D2D1_BEZIER_SEGMENT { D2D1_POINT_2F point1, point2, point3; };
struct D2D1_QUADRATIC_BEZIER_SEGMENT { D2D1_POINT_2F point1, point2; };
enum D2D1_SWEEP_DIRECTION { D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE = 0, D2D1_SWEEP_DIRECTION_CLOCKWISE = 1 };
enum D2D1_ARC_SIZE { D2D1_ARC_SIZE_SMALL = 0, D2D1_ARC_SIZE_LARGE = 1 };
struct D2D1_ARC_SEGMENT {
    D2D1_POINT_2F point;
    D2D1_SIZE_F size;
    float rotationAngle = 0;
    D2D1_SWEEP_DIRECTION sweepDirection = D2D1_SWEEP_DIRECTION_CLOCKWISE;
    D2D1_ARC_SIZE arcSize = D2D1_ARC_SIZE_SMALL;
};
enum D2D1_FIGURE_BEGIN { D2D1_FIGURE_BEGIN_FILLED = 0, D2D1_FIGURE_BEGIN_HOLLOW = 1 };
enum D2D1_FIGURE_END { D2D1_FIGURE_END_OPEN = 0, D2D1_FIGURE_END_CLOSED = 1 };
enum D2D1_FILL_MODE { D2D1_FILL_MODE_ALTERNATE = 0, D2D1_FILL_MODE_WINDING = 1 };
enum D2D1_CAP_STYLE { D2D1_CAP_STYLE_FLAT = 0, D2D1_CAP_STYLE_SQUARE = 1, D2D1_CAP_STYLE_ROUND = 2, D2D1_CAP_STYLE_TRIANGLE = 3 };
enum D2D1_LINE_JOIN { D2D1_LINE_JOIN_MITER = 0, D2D1_LINE_JOIN_BEVEL = 1, D2D1_LINE_JOIN_ROUND = 2, D2D1_LINE_JOIN_MITER_OR_BEVEL = 3 };
enum D2D1_DASH_STYLE { D2D1_DASH_STYLE_SOLID = 0, D2D1_DASH_STYLE_DASH = 1, D2D1_DASH_STYLE_DOT = 2, D2D1_DASH_STYLE_DASH_DOT = 3, D2D1_DASH_STYLE_DASH_DOT_DOT = 4, D2D1_DASH_STYLE_CUSTOM = 5 };
enum D2D1_STROKE_TRANSFORM_TYPE { D2D1_STROKE_TRANSFORM_TYPE_NORMAL = 0 };
struct D2D1_STROKE_STYLE_PROPERTIES {
    D2D1_CAP_STYLE startCap = D2D1_CAP_STYLE_FLAT, endCap = D2D1_CAP_STYLE_FLAT, dashCap = D2D1_CAP_STYLE_FLAT;
    D2D1_LINE_JOIN lineJoin = D2D1_LINE_JOIN_MITER;
    float miterLimit = 10;
    D2D1_DASH_STYLE dashStyle = D2D1_DASH_STYLE_SOLID;
    float dashOffset = 0;
};
struct D2D1_STROKE_STYLE_PROPERTIES1 : D2D1_STROKE_STYLE_PROPERTIES { D2D1_STROKE_TRANSFORM_TYPE transformType = D2D1_STROKE_TRANSFORM_TYPE_NORMAL; };
enum D2D1_ANTIALIAS_MODE { D2D1_ANTIALIAS_MODE_PER_PRIMITIVE = 0, D2D1_ANTIALIAS_MODE_ALIASED = 1 };
enum D2D1_TEXT_ANTIALIAS_MODE { D2D1_TEXT_ANTIALIAS_MODE_DEFAULT = 0, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE = 1, D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE = 2, D2D1_TEXT_ANTIALIAS_MODE_ALIASED = 3 };
enum D2D1_PRIMITIVE_BLEND { D2D1_PRIMITIVE_BLEND_SOURCE_OVER = 0, D2D1_PRIMITIVE_BLEND_COPY = 1, D2D1_PRIMITIVE_BLEND_MIN = 2, D2D1_PRIMITIVE_BLEND_ADD = 3 };
enum D2D1_INTERPOLATION_MODE {
    D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR = 0,
    D2D1_INTERPOLATION_MODE_LINEAR = 1,
    D2D1_INTERPOLATION_MODE_CUBIC = 2,
    D2D1_INTERPOLATION_MODE_MULTI_SAMPLE_LINEAR = 3,
    D2D1_INTERPOLATION_MODE_ANISOTROPIC = 4,
    D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC = 5
};
enum D2D1_BITMAP_INTERPOLATION_MODE { D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR = 0, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR = 1 };
enum D2D1_EXTEND_MODE { D2D1_EXTEND_MODE_CLAMP = 0, D2D1_EXTEND_MODE_WRAP = 1, D2D1_EXTEND_MODE_MIRROR = 2 };
enum D2D1_ALPHA_MODE { D2D1_ALPHA_MODE_UNKNOWN = 0, D2D1_ALPHA_MODE_PREMULTIPLIED = 1, D2D1_ALPHA_MODE_STRAIGHT = 2, D2D1_ALPHA_MODE_IGNORE = 3 };
enum DXGI_FORMAT { DXGI_FORMAT_UNKNOWN = 0, DXGI_FORMAT_B8G8R8A8_UNORM = 87 };
struct D2D1_PIXEL_FORMAT {
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    D2D1_ALPHA_MODE alphaMode = D2D1_ALPHA_MODE_UNKNOWN;
};
enum D2D1_BITMAP_OPTIONS {
    D2D1_BITMAP_OPTIONS_NONE = 0,
    D2D1_BITMAP_OPTIONS_TARGET = 1,
    D2D1_BITMAP_OPTIONS_CANNOT_DRAW = 2,
    D2D1_BITMAP_OPTIONS_CPU_READ = 4,
    D2D1_BITMAP_OPTIONS_GDI_COMPATIBLE = 8
};
inline D2D1_BITMAP_OPTIONS operator|(D2D1_BITMAP_OPTIONS a, D2D1_BITMAP_OPTIONS b) { return (D2D1_BITMAP_OPTIONS)((int)a | (int)b); }
struct D2D1_BITMAP_PROPERTIES1 {
    D2D1_PIXEL_FORMAT pixelFormat;
    float dpiX = 96, dpiY = 96;
    D2D1_BITMAP_OPTIONS bitmapOptions = D2D1_BITMAP_OPTIONS_NONE;
    void* colorContext = nullptr;
};
enum D2D1_MAP_OPTIONS { D2D1_MAP_OPTIONS_NONE = 0, D2D1_MAP_OPTIONS_READ = 1 };
struct D2D1_MAPPED_RECT {
    UINT32 pitch = 0;
    BYTE* bits = nullptr;
};
struct D2D1_BRUSH_PROPERTIES {
    float opacity = 1;
    D2D1_MATRIX_3X2_F transform;
};
struct D2D1_BITMAP_BRUSH_PROPERTIES1 {
    D2D1_EXTEND_MODE extendModeX = D2D1_EXTEND_MODE_CLAMP, extendModeY = D2D1_EXTEND_MODE_CLAMP;
    D2D1_INTERPOLATION_MODE interpolationMode = D2D1_INTERPOLATION_MODE_LINEAR;
};
struct D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES { D2D1_POINT_2F startPoint, endPoint; };
struct D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES {
    D2D1_POINT_2F center, gradientOriginOffset;
    float radiusX = 0, radiusY = 0;
};
enum D2D1_LAYER_OPTIONS1 { D2D1_LAYER_OPTIONS1_NONE = 0 };
enum D2D1_DRAW_TEXT_OPTIONS { D2D1_DRAW_TEXT_OPTIONS_NONE = 0, D2D1_DRAW_TEXT_OPTIONS_NO_SNAP = 1, D2D1_DRAW_TEXT_OPTIONS_CLIP = 2 };
enum D2D1_FACTORY_TYPE { D2D1_FACTORY_TYPE_SINGLE_THREADED = 0, D2D1_FACTORY_TYPE_MULTI_THREADED = 1 };
enum D2D1_DEVICE_CONTEXT_OPTIONS { D2D1_DEVICE_CONTEXT_OPTIONS_NONE = 0 };
enum D2D1_SPRITE_OPTIONS { D2D1_SPRITE_OPTIONS_NONE = 0 };
enum D2D1_SVG_ATTRIBUTE_STRING_TYPE { D2D1_SVG_ATTRIBUTE_STRING_TYPE_SVG = 0, D2D1_SVG_ATTRIBUTE_STRING_TYPE_ID = 1 };
// effects: the two the canvas makes, by their CLSIDs; their properties by index
enum D2D1_EFFECT_ID { CLSID_D2D1GaussianBlur = 1, CLSID_D2D1Shadow = 2, CLSID_D2D1Crop = 3 };
enum D2D1_CROP_PROP { D2D1_CROP_PROP_RECT = 0, D2D1_CROP_PROP_BORDER_MODE = 1 };
typedef D2D1_EFFECT_ID CLSID_EFFECT;
enum D2D1_GAUSSIANBLUR_PROP { D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION = 0, D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION = 1, D2D1_GAUSSIANBLUR_PROP_BORDER_MODE = 2 };
enum D2D1_SHADOW_PROP { D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION = 0, D2D1_SHADOW_PROP_COLOR = 1, D2D1_SHADOW_PROP_OPTIMIZATION = 2 };
enum D2D1_GAUSSIANBLUR_OPTIMIZATION { D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED = 0, D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED = 1, D2D1_GAUSSIANBLUR_OPTIMIZATION_QUALITY = 2 };
enum D2D1_SHADOW_OPTIMIZATION { D2D1_SHADOW_OPTIMIZATION_SPEED = 0, D2D1_SHADOW_OPTIMIZATION_BALANCED = 1, D2D1_SHADOW_OPTIMIZATION_QUALITY = 2 };
enum D2D1_BORDER_MODE { D2D1_BORDER_MODE_SOFT = 0, D2D1_BORDER_MODE_HARD = 1 };

namespace D2D1 {
class ColorF : public D2D1_COLOR_F {
public:
    ColorF(UINT32 rgb, float alpha = 1)
    {
        r = ((rgb >> 16) & 255) / 255.f;
        g = ((rgb >> 8) & 255) / 255.f;
        b = (rgb & 255) / 255.f;
        a = alpha;
    }
    ColorF(float red, float green, float blue, float alpha = 1)
    {
        r = red;
        g = green;
        b = blue;
        a = alpha;
    }
};
class Matrix3x2F : public D2D1_MATRIX_3X2_F {
public:
    Matrix3x2F() = default;
    Matrix3x2F(float m11, float m12, float m21, float m22, float dx, float dy)
    {
        _11 = m11;
        _12 = m12;
        _21 = m21;
        _22 = m22;
        _31 = dx;
        _32 = dy;
    }
    Matrix3x2F(const D2D1_MATRIX_3X2_F& m) : D2D1_MATRIX_3X2_F(m) {}
    static Matrix3x2F Identity() { return {}; }
    static Matrix3x2F Translation(float x, float y) { return { 1, 0, 0, 1, x, y }; }
    static Matrix3x2F Translation(D2D1_SIZE_F s) { return Translation(s.width, s.height); }
    static Matrix3x2F Scale(float x, float y, D2D1_POINT_2F c = {}) { return { x, 0, 0, y, c.x - x * c.x, c.y - y * c.y }; }
    static Matrix3x2F Scale(D2D1_SIZE_F s, D2D1_POINT_2F c = {}) { return Scale(s.width, s.height, c); }
    static Matrix3x2F Rotation(float deg, D2D1_POINT_2F c = {})
    {
        const float t = deg * 3.14159265358979f / 180, cs = std::cos(t), sn = std::sin(t);
        return { cs, sn, -sn, cs, c.x - cs * c.x + sn * c.y, c.y - sn * c.x - cs * c.y };
    }
    static const Matrix3x2F* ReinterpretBaseType(const D2D1_MATRIX_3X2_F* m) { return static_cast<const Matrix3x2F*>(m); }
};
// row vectors (as Direct2D): p * (A * B) is p through A, then B
inline Matrix3x2F operator*(const D2D1_MATRIX_3X2_F& a, const D2D1_MATRIX_3X2_F& b)
{
    return { a._11 * b._11 + a._12 * b._21, a._11 * b._12 + a._12 * b._22,         a._21 * b._11 + a._22 * b._21,
             a._21 * b._12 + a._22 * b._22, a._31 * b._11 + a._32 * b._21 + b._31, a._31 * b._12 + a._32 * b._22 + b._32 };
}
inline D2D1_POINT_2F Point2F(float x = 0, float y = 0) { return { x, y }; }
inline D2D1_POINT_2U Point2U(UINT32 x = 0, UINT32 y = 0) { return { x, y }; }
inline D2D1_SIZE_F SizeF(float w = 0, float h = 0) { return { w, h }; }
inline D2D1_SIZE_U SizeU(UINT32 w = 0, UINT32 h = 0) { return { w, h }; }
inline D2D1_RECT_F RectF(float l = 0, float t = 0, float r = 0, float b = 0) { return { l, t, r, b }; }
inline D2D1_RECT_U RectU(UINT32 l = 0, UINT32 t = 0, UINT32 r = 0, UINT32 b = 0) { return { l, t, r, b }; }
inline D2D1_RECT_F InfiniteRect() { return { -FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX }; }
inline D2D1_ELLIPSE Ellipse(D2D1_POINT_2F c, float rx, float ry) { return { c, rx, ry }; }
inline D2D1_ROUNDED_RECT RoundedRect(D2D1_RECT_F r, float rx, float ry) { return { r, rx, ry }; }
inline D2D1_VECTOR_4F Vector4F(float x = 0, float y = 0, float z = 0, float w = 0) { return { x, y, z, w }; }
inline D2D1_MATRIX_3X2_F IdentityMatrix() { return {}; }
inline D2D1_ARC_SEGMENT ArcSegment(D2D1_POINT_2F p, D2D1_SIZE_F s, float rot, D2D1_SWEEP_DIRECTION d, D2D1_ARC_SIZE a) { return { p, s, rot, d, a }; }
inline D2D1_BEZIER_SEGMENT BezierSegment(D2D1_POINT_2F a, D2D1_POINT_2F b, D2D1_POINT_2F c) { return { a, b, c }; }
inline D2D1_QUADRATIC_BEZIER_SEGMENT QuadraticBezierSegment(D2D1_POINT_2F a, D2D1_POINT_2F b) { return { a, b }; }
inline D2D1_PIXEL_FORMAT PixelFormat(DXGI_FORMAT f = DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE a = D2D1_ALPHA_MODE_UNKNOWN) { return { f, a }; }
inline D2D1_BITMAP_PROPERTIES1 BitmapProperties1(D2D1_BITMAP_OPTIONS o = D2D1_BITMAP_OPTIONS_NONE, D2D1_PIXEL_FORMAT f = {}, float dx = 96, float dy = 96)
{
    D2D1_BITMAP_PROPERTIES1 p;
    p.pixelFormat = f;
    p.dpiX = dx;
    p.dpiY = dy;
    p.bitmapOptions = o;
    return p;
}
inline D2D1_BRUSH_PROPERTIES BrushProperties(float opacity = 1, const D2D1_MATRIX_3X2_F& t = {}) { return { opacity, t }; }
inline D2D1_BITMAP_BRUSH_PROPERTIES1 BitmapBrushProperties1(D2D1_EXTEND_MODE x = D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE y = D2D1_EXTEND_MODE_CLAMP,
                                                            D2D1_INTERPOLATION_MODE m = D2D1_INTERPOLATION_MODE_LINEAR)
{ return { x, y, m }; }
inline D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES LinearGradientBrushProperties(D2D1_POINT_2F a, D2D1_POINT_2F b) { return { a, b }; }
inline D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES RadialGradientBrushProperties(D2D1_POINT_2F c, D2D1_POINT_2F o, float rx, float ry) { return { c, o, rx, ry }; }
inline D2D1_STROKE_STYLE_PROPERTIES StrokeStyleProperties(D2D1_CAP_STYLE s = D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE e = D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE d = D2D1_CAP_STYLE_FLAT,
                                                          D2D1_LINE_JOIN j = D2D1_LINE_JOIN_MITER, float miter = 10, D2D1_DASH_STYLE ds = D2D1_DASH_STYLE_SOLID, float off = 0)
{ return { s, e, d, j, miter, ds, off }; }
inline D2D1_STROKE_STYLE_PROPERTIES1 StrokeStyleProperties1(D2D1_CAP_STYLE s = D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE e = D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE d = D2D1_CAP_STYLE_FLAT,
                                                            D2D1_LINE_JOIN j = D2D1_LINE_JOIN_MITER, float miter = 10, D2D1_DASH_STYLE ds = D2D1_DASH_STYLE_SOLID, float off = 0)
{
    D2D1_STROKE_STYLE_PROPERTIES1 p;
    static_cast<D2D1_STROKE_STYLE_PROPERTIES&>(p) = { s, e, d, j, miter, ds, off };
    return p;
}
}
struct ID2D1Geometry;
struct ID2D1Brush;
struct D2D1_LAYER_PARAMETERS1 {
    D2D1_RECT_F contentBounds;
    ID2D1Geometry* geometricMask = nullptr;
    D2D1_ANTIALIAS_MODE maskAntialiasMode = D2D1_ANTIALIAS_MODE_PER_PRIMITIVE;
    D2D1_MATRIX_3X2_F maskTransform;
    float opacity = 1;
    ID2D1Brush* opacityBrush = nullptr;
    D2D1_LAYER_OPTIONS1 layerOptions = D2D1_LAYER_OPTIONS1_NONE;
};
namespace D2D1 {
inline D2D1_LAYER_PARAMETERS1 LayerParameters1(const D2D1_RECT_F& bounds = InfiniteRect(), ID2D1Geometry* mask = nullptr, D2D1_ANTIALIAS_MODE aa = D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                               D2D1_MATRIX_3X2_F t = IdentityMatrix(), float opacity = 1, ID2D1Brush* brush = nullptr, D2D1_LAYER_OPTIONS1 o = D2D1_LAYER_OPTIONS1_NONE)
{ return { bounds, mask, aa, t, opacity, brush, o }; }
}

// ---- Direct2D: resources -------------------------------------------------------------------------------------------
namespace d2dshim {
struct Path;
struct Pixels;
struct Context;
struct Svg;
struct Op;
}
struct ID2D1Resource : IUnknown {};
struct ID2D1StrokeStyle : ID2D1Resource {
    D2D1_STROKE_STYLE_PROPERTIES props;
    std::vector<float> dashes;
};
typedef ID2D1StrokeStyle ID2D1StrokeStyle1;
struct ID2D1GeometrySink : IUnknown {
    void SetFillMode(D2D1_FILL_MODE m);
    void BeginFigure(D2D1_POINT_2F p, D2D1_FIGURE_BEGIN b);
    void AddLine(D2D1_POINT_2F p);
    void AddBezier(const D2D1_BEZIER_SEGMENT& s);
    void AddQuadraticBezier(const D2D1_QUADRATIC_BEZIER_SEGMENT& s);
    void AddArc(const D2D1_ARC_SEGMENT& s);
    void EndFigure(D2D1_FIGURE_END e);
    HRESULT Close();
    ID2D1Geometry* into = nullptr;
    D2D1_POINT_2F at;
};
struct ID2D1Geometry : ID2D1Resource {
    ~ID2D1Geometry() override;
    void* path = nullptr;   // (the platform's path - a CGMutablePathRef, a d2dshim::Path on Linux - in the geometry's own units)
    D2D1_FILL_MODE fill = D2D1_FILL_MODE_ALTERNATE;
    std::vector<bool> hollow;   // (per figure: a hollow one is stroked, never filled)
    void* filledPath = nullptr;   // (the filled figures only: the hollow ones left out; null when all are filled)
};
struct ID2D1PathGeometry : ID2D1Geometry { HRESULT Open(ID2D1GeometrySink** sink); };
struct ID2D1EllipseGeometry : ID2D1Geometry {};
struct ID2D1RoundedRectangleGeometry : ID2D1Geometry { D2D1_ROUNDED_RECT shape{}; };

struct ID2D1Image : ID2D1Resource {};
struct ID2D1Bitmap1 : ID2D1Image {
    ~ID2D1Bitmap1() override;
    D2D1_SIZE_U GetPixelSize() const { return { w, h }; }
    D2D1_SIZE_F GetSize() const { return { w * 96 / dpiX, h * 96 / dpiY }; }
    void GetDpi(float* x, float* y) const
    {
        *x = dpiX;
        *y = dpiY;
    }
    D2D1_PIXEL_FORMAT GetPixelFormat() const { return { DXGI_FORMAT_B8G8R8A8_UNORM, alpha }; }
    HRESULT CopyFromBitmap(const D2D1_POINT_2U* to, ID2D1Bitmap1* from, const D2D1_RECT_U* src);
    HRESULT CopyFromMemory(const D2D1_RECT_U* to, const void* src, UINT32 pitch);
    HRESULT Map(D2D1_MAP_OPTIONS, D2D1_MAPPED_RECT* out);
    HRESULT Unmap() { return S_OK; }
    UINT32 w = 0, h = 0;
    float dpiX = 96, dpiY = 96;
    D2D1_ALPHA_MODE alpha = D2D1_ALPHA_MODE_PREMULTIPLIED;
    D2D1_BITMAP_OPTIONS options = D2D1_BITMAP_OPTIONS_NONE;
    std::vector<uint32_t> px;   // premultiplied BGRA (0xAARRGGBB), w x h
    void* cg = nullptr;   // its drawing context - a CGBitmapContext, a cairo_t on Linux (made as it is first drawn to)
    void* image = nullptr;   // its image - a CGImage, a Cairo image surface on Linux (made as it is first drawn; dropped when it is drawn to)
    void touched();   // drawn to: the image goes (and its textures' version moves on)
    uint64_t version = 0;   // (bumped as it is drawn to: a texture of it made again)
    void* gpu = nullptr;   // a window's frame on the graphics card (d2dshim_gpu.h's Target; Linux: d2dshim_gl.h's): its pixels there, px read back on demand
    void* cgImage();   // the image, made now if needed
};
typedef ID2D1Bitmap1 ID2D1Bitmap;
struct ID2D1CommandList : ID2D1Image {
    HRESULT Close()
    {
        closed = true;
        return S_OK;
    }
    std::vector<std::shared_ptr<d2dshim::Op>> ops;
    bool closed = false;
};
struct ID2D1Effect : ID2D1Image {
    void SetInput(UINT, ID2D1Image* in) { input = in; }
    HRESULT SetValue(UINT prop, float v);
    HRESULT SetValue(UINT prop, D2D1_VECTOR_4F v);
    HRESULT SetValue(UINT prop, UINT v);
    template <class E> HRESULT SetValue(E prop, float v) { return SetValue((UINT)prop, v); }
    template <class E> HRESULT SetValue(E prop, D2D1_VECTOR_4F v) { return SetValue((UINT)prop, v); }
    template <class E, class V, class = std::enable_if_t<std::is_enum_v<V>>> HRESULT SetValue(E prop, V v) { return SetValue((UINT)prop, (UINT)v); }
    void GetOutput(ID2D1Image** out);   // (a crop: its input's pixels in the rectangle, as a bitmap of their own now; else itself)
    D2D1_EFFECT_ID kind = CLSID_D2D1GaussianBlur;
    Microsoft::WRL::ComPtr<ID2D1Image> input;
    float sigma = 3;
    D2D1_VECTOR_4F colour{ 0, 0, 0, 1 };
    UINT border = D2D1_BORDER_MODE_SOFT;
    D2D1_VECTOR_4F rect{ 0, 0, 0, 0 };   // (a crop's: left, top, right, bottom in its input's pixels)
};

struct ID2D1GradientStopCollection : ID2D1Resource {
    std::vector<D2D1_GRADIENT_STOP> stops;
    void* gradient = nullptr;
    ~ID2D1GradientStopCollection() override;
};
struct ID2D1Brush : ID2D1Resource {
    void SetOpacity(float o) { opacity = o; }
    float GetOpacity() const { return opacity; }
    void SetTransform(const D2D1_MATRIX_3X2_F& t) { transform = t; }
    void GetTransform(D2D1_MATRIX_3X2_F* t) const { *t = transform; }
    float opacity = 1;
    D2D1_MATRIX_3X2_F transform;
};
struct ID2D1SolidColorBrush : ID2D1Brush {
    void SetColor(const D2D1_COLOR_F& c) { colour = c; }
    D2D1_COLOR_F GetColor() const { return colour; }
    D2D1_COLOR_F colour;
};
struct ID2D1LinearGradientBrush : ID2D1Brush {
    void SetStartPoint(D2D1_POINT_2F p) { from = p; }
    void SetEndPoint(D2D1_POINT_2F p) { to = p; }
    D2D1_POINT_2F from, to;
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
};
struct ID2D1RadialGradientBrush : ID2D1Brush {
    D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES props;
    Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stops;
};
struct ID2D1BitmapBrush1 : ID2D1Brush {
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> bitmap;
    D2D1_BITMAP_BRUSH_PROPERTIES1 props;
};

struct ID2D1SvgElement : IUnknown {
    HRESULT SetAttributeValue(const wchar_t* name, D2D1_SVG_ATTRIBUTE_STRING_TYPE, const wchar_t* value);
    struct ID2D1SvgDocument* doc = nullptr;
};
struct ID2D1SvgDocument : ID2D1Resource {
    ~ID2D1SvgDocument() override;
    HRESULT GetRoot(ID2D1SvgElement** root);
    std::string text;
    D2D1_SIZE_F viewport;
    std::string stroke, fill;   // (the root's attributes, as set: "" = the document's own)
    d2dshim::Svg* parsed = nullptr;   // (parsed for the attributes as they are now)
};

struct ID2D1SpriteBatch : ID2D1Resource {
    struct Sprite {
        D2D1_RECT_F dest;
        D2D1_RECT_U src;
        bool hasSrc = false;
        D2D1_COLOR_F colour{ 1, 1, 1, 1 };
        D2D1_MATRIX_3X2_F transform;
    };
    HRESULT AddSprites(UINT32 n, const D2D1_RECT_F* dest, const D2D1_RECT_U* src, const D2D1_COLOR_F* colours, const D2D1_MATRIX_3X2_F* transforms, UINT32 destStride, UINT32 srcStride,
                       UINT32 colourStride, UINT32 transformStride);
    void Clear() { sprites.clear(); }
    std::vector<Sprite> sprites;
};

// ---- DirectWrite ---------------------------------------------------------------------------------------------------
enum DWRITE_FACTORY_TYPE { DWRITE_FACTORY_TYPE_SHARED = 0, DWRITE_FACTORY_TYPE_ISOLATED = 1 };
enum DWRITE_FONT_WEIGHT {
    DWRITE_FONT_WEIGHT_THIN = 100,
    DWRITE_FONT_WEIGHT_LIGHT = 300,
    DWRITE_FONT_WEIGHT_NORMAL = 400,
    DWRITE_FONT_WEIGHT_MEDIUM = 500,
    DWRITE_FONT_WEIGHT_SEMI_BOLD = 600,
    DWRITE_FONT_WEIGHT_BOLD = 700,
    DWRITE_FONT_WEIGHT_BLACK = 900
};
enum DWRITE_FONT_STYLE { DWRITE_FONT_STYLE_NORMAL = 0, DWRITE_FONT_STYLE_OBLIQUE = 1, DWRITE_FONT_STYLE_ITALIC = 2 };
enum DWRITE_FONT_STRETCH { DWRITE_FONT_STRETCH_NORMAL = 5 };
enum DWRITE_WORD_WRAPPING { DWRITE_WORD_WRAPPING_WRAP = 0, DWRITE_WORD_WRAPPING_NO_WRAP = 1 };
enum DWRITE_PARAGRAPH_ALIGNMENT { DWRITE_PARAGRAPH_ALIGNMENT_NEAR = 0, DWRITE_PARAGRAPH_ALIGNMENT_FAR = 1, DWRITE_PARAGRAPH_ALIGNMENT_CENTER = 2 };
enum DWRITE_TEXT_ALIGNMENT { DWRITE_TEXT_ALIGNMENT_LEADING = 0, DWRITE_TEXT_ALIGNMENT_TRAILING = 1, DWRITE_TEXT_ALIGNMENT_CENTER = 2 };
enum DWRITE_TRIMMING_GRANULARITY { DWRITE_TRIMMING_GRANULARITY_NONE = 0, DWRITE_TRIMMING_GRANULARITY_CHARACTER = 1, DWRITE_TRIMMING_GRANULARITY_WORD = 2 };
struct DWRITE_TRIMMING {
    DWRITE_TRIMMING_GRANULARITY granularity = DWRITE_TRIMMING_GRANULARITY_NONE;
    UINT32 delimiter = 0, delimiterCount = 0;
};
struct DWRITE_LINE_METRICS {
    UINT32 length = 0, trailingWhitespaceLength = 0, newlineLength = 0;
    float height = 0, baseline = 0;
    WINBOOL isTrimmed = FALSE;
};
struct DWRITE_OVERHANG_METRICS { float left = 0, top = 0, right = 0, bottom = 0; };
// (a cluster - characters drawn as one: a letter and its marks, a ligature, a surrogate pair -: its advance and its UTF-16
// units, in the line's order)
struct DWRITE_CLUSTER_METRICS {
    float width = 0;
    uint16_t length = 0;
    uint16_t canWrapLineAfter : 1, isWhitespace : 1, isNewline : 1, isSoftHyphen : 1, isRightToLeft : 1, padding : 11;
};
enum DWRITE_PIXEL_GEOMETRY { DWRITE_PIXEL_GEOMETRY_FLAT = 0, DWRITE_PIXEL_GEOMETRY_RGB = 1, DWRITE_PIXEL_GEOMETRY_BGR = 2 };
enum DWRITE_RENDERING_MODE { DWRITE_RENDERING_MODE_DEFAULT = 0 };
struct IDWriteRenderingParams : IUnknown {};   // (the platform's own text rendering: settings taken, nothing changed)
struct DWRITE_TEXT_METRICS {
    float left = 0, top = 0, width = 0, widthIncludingTrailingWhitespace = 0, height = 0, layoutWidth = 0, layoutHeight = 0;
    UINT32 maxBidiReorderingDepth = 1, lineCount = 0;
};

struct IDWriteFontFile : IUnknown { std::vector<BYTE> bytes; };
struct IDWriteFactory;
struct IDWriteInMemoryFontFileLoader : IUnknown { HRESULT CreateInMemoryFontFileReference(IDWriteFactory*, const void* data, UINT32 size, IUnknown* owner, IDWriteFontFile** file); };
struct IDWriteFontSet : IUnknown { std::vector<Microsoft::WRL::ComPtr<IDWriteFontFile>> files; };
struct IDWriteFontSetBuilder1 : IUnknown {
    HRESULT AddFontFile(IDWriteFontFile* f);
    HRESULT CreateFontSet(IDWriteFontSet** set);
    std::vector<Microsoft::WRL::ComPtr<IDWriteFontFile>> files;
};
struct IDWriteFontCollection : IUnknown {
    ~IDWriteFontCollection() override;
    HRESULT FindFamilyName(const wchar_t* name, UINT32* index, WINBOOL* exists);
    bool system = false;   // (the system's: any installed family, found by CoreText / fontconfig)
    std::vector<void*> faces;   // one a face: CTFontDescriptorRefs, d2dshim's faces on Linux
    std::vector<std::wstring> families;   // (each face's family name)
};
typedef IDWriteFontCollection IDWriteFontCollection1;
struct IDWriteInlineObject : IUnknown {};
struct IDWriteTextFormat : IUnknown {
    HRESULT SetWordWrapping(DWRITE_WORD_WRAPPING w)
    {
        wrapping = w;
        return S_OK;
    }
    HRESULT SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT a)
    {
        paragraph = a;
        return S_OK;
    }
    HRESULT SetTextAlignment(DWRITE_TEXT_ALIGNMENT a)
    {
        alignment = a;
        return S_OK;
    }
    HRESULT SetTrimming(const DWRITE_TRIMMING* t, IDWriteInlineObject* sign)
    {
        trimming = *t;
        ellipsis = sign != nullptr;
        return S_OK;
    }
    ~IDWriteTextFormat() override;
    std::wstring family;
    float size = 12;
    DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
    UINT32 GetFontFamilyNameLength() const { return (UINT32)family.size(); }
    HRESULT GetFontFamilyName(wchar_t* out, UINT32 n) const
    {
        if (n <= family.size()) return E_INVALIDARG;
        std::wmemcpy(out, family.c_str(), family.size() + 1);
        return S_OK;
    }
    DWRITE_WORD_WRAPPING wrapping = DWRITE_WORD_WRAPPING_WRAP;
    DWRITE_PARAGRAPH_ALIGNMENT paragraph = DWRITE_PARAGRAPH_ALIGNMENT_NEAR;
    DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING;
    DWRITE_TRIMMING trimming;
    bool ellipsis = false;
    void* font = nullptr;   // its font: a CTFont, d2dshim's font on Linux
};
struct IDWriteTextLayout : IDWriteTextFormat {
    HRESULT GetMetrics(DWRITE_TEXT_METRICS* m);
    HRESULT GetLineMetrics(DWRITE_LINE_METRICS* m, UINT32 max, UINT32* count);
    HRESULT GetOverhangMetrics(DWRITE_OVERHANG_METRICS* m);
    // (its clusters, as DirectWrite's: the Linux shim's from its shaped lines; E_NOTIMPL on macOS for now)
    HRESULT GetClusterMetrics(DWRITE_CLUSTER_METRICS* m, UINT32 max, UINT32* count);
    HRESULT SetMaxWidth(float w);
    ~IDWriteTextLayout() override;
    std::wstring text;
    float maxW = 0, maxH = 0;
    void* lines = nullptr;   // its laid-out lines (made on first use, after the settings)
    bool laidOut = false;
    DWRITE_TEXT_METRICS metrics;
    void layout();
    bool faceMetrics(float* ascent, float* descent);   // (the face's own ascent and descent, as CoreText gives them - a browser's fontBoundingBox; not DirectWrite's)
};
struct IDWriteFactory : IUnknown {
    HRESULT CreateTextFormat(const wchar_t* family, IDWriteFontCollection* from, DWRITE_FONT_WEIGHT w, DWRITE_FONT_STYLE, DWRITE_FONT_STRETCH, float size, const wchar_t* locale,
                             IDWriteTextFormat** out);
    HRESULT CreateTextLayout(const wchar_t* s, UINT32 n, IDWriteTextFormat* f, float maxW, float maxH, IDWriteTextLayout** out);
    HRESULT CreateEllipsisTrimmingSign(IDWriteTextFormat*, IDWriteInlineObject** out);
    HRESULT CreateFontSetBuilder(IDWriteFontSetBuilder1** out);
    HRESULT CreateInMemoryFontFileLoader(IDWriteInMemoryFontFileLoader** out);
    HRESULT RegisterFontFileLoader(IDWriteInMemoryFontFileLoader*) { return S_OK; }
    HRESULT CreateFontCollectionFromFontSet(IDWriteFontSet* set, IDWriteFontCollection1** out);
    HRESULT GetSystemFontCollection(IDWriteFontCollection** out, WINBOOL checkForUpdates = FALSE);
    HRESULT CreateFontFileReference(const wchar_t* path, const void* lastWrite, IDWriteFontFile** out);   // (the file's bytes, read now)
    HRESULT CreateCustomRenderingParams(float /*gamma*/, float /*contrast*/, float /*clearType*/, DWRITE_PIXEL_GEOMETRY, DWRITE_RENDERING_MODE, IDWriteRenderingParams** out)
    {
        *out = new IDWriteRenderingParams;
        return S_OK;
    }
};
typedef IDWriteFactory IDWriteFactory5;
HRESULT DWriteCreateFactory(DWRITE_FACTORY_TYPE, int, IUnknown** out);
#if defined(__linux__)
// The installed fonts' generation (fontconfig's): it moves when a font is installed, removed or turned off while the app
// runs - checked at most about once a second, on this call or a lookup -, and the text formats made before are to be made
// again (the canvas's do: Canvas::followInstalledFonts)
unsigned d2dshimFontsGeneration();
// What the text layer holds now (a test's measure of what a change of the installed fonts costs): the fonts made and not
// released, and the system font files the configuration keeps read, with their bytes
struct D2dshimFontCounts { size_t fonts = 0, files = 0, fileBytes = 0; };
D2dshimFontCounts d2dshimFontCounts();
#endif

// ---- DXGI / Direct3D (only as far as making a window's swap chain) -------------------------------------------------
enum D3D_DRIVER_TYPE { D3D_DRIVER_TYPE_UNKNOWN = 0, D3D_DRIVER_TYPE_HARDWARE = 1, D3D_DRIVER_TYPE_WARP = 5 };
enum D3D11_CREATE_DEVICE_FLAG { D3D11_CREATE_DEVICE_BGRA_SUPPORT = 0x20 };
#define D3D11_SDK_VERSION 7
enum DXGI_USAGE_ENUM { DXGI_USAGE_RENDER_TARGET_OUTPUT = 0x20 };
enum DXGI_SWAP_EFFECT { DXGI_SWAP_EFFECT_DISCARD = 0, DXGI_SWAP_EFFECT_SEQUENTIAL = 1, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL = 3, DXGI_SWAP_EFFECT_FLIP_DISCARD = 4 };
enum DXGI_SCALING { DXGI_SCALING_STRETCH = 0, DXGI_SCALING_NONE = 1 };
#define DXGI_MWA_NO_ALT_ENTER 2
struct DXGI_SAMPLE_DESC { UINT Count = 1, Quality = 0; };
struct DXGI_SWAP_CHAIN_DESC1 {
    UINT Width = 0, Height = 0;
    DXGI_FORMAT Format = DXGI_FORMAT_UNKNOWN;
    WINBOOL Stereo = FALSE;
    DXGI_SAMPLE_DESC SampleDesc;
    UINT BufferUsage = 0, BufferCount = 1;
    DXGI_SCALING Scaling = DXGI_SCALING_STRETCH;
    DXGI_SWAP_EFFECT SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    UINT AlphaMode = 0, Flags = 0;
};
struct IDXGISurface : IUnknown { Microsoft::WRL::ComPtr<ID2D1Bitmap1> pixels; };
struct IDXGISwapChain1 : IUnknown {
    HRESULT GetBuffer(UINT, IDXGISurface** out);
    HRESULT ResizeBuffers(UINT, UINT w, UINT h, DXGI_FORMAT, UINT);
    HRESULT Present(UINT sync, UINT flags);
    ~IDXGISwapChain1() override;
    HWND window = nullptr;
    Microsoft::WRL::ComPtr<IDXGISurface> buffer;
    void* gpu = nullptr;   // (its frames on the graphics card: d2dshim_gpu.h's Target; Linux: d2dshim_gl.h's)
};
struct IDXGIFactory2 : IUnknown {
    HRESULT CreateSwapChainForHwnd(IUnknown* device, HWND w, const DXGI_SWAP_CHAIN_DESC1* desc, const void*, void*, IDXGISwapChain1** out);
    HRESULT MakeWindowAssociation(HWND, UINT) { return S_OK; }
};
struct IDXGIAdapter : IUnknown { HRESULT GetParent(IDXGIFactory2** out); };
struct ID3D11Device : IUnknown { HRESULT GetAdapter(IDXGIAdapter** out); };
typedef ID3D11Device IDXGIDevice;
HRESULT D3D11CreateDevice(void* adapter, D3D_DRIVER_TYPE, void*, UINT flags, const void*, UINT, UINT, ID3D11Device** out, void* level, void* context);

// ---- WIC (image decoding) ------------------------------------------------------------------------------------------
enum WICDecodeOptions { WICDecodeMetadataCacheOnDemand = 0, WICDecodeMetadataCacheOnLoad = 1 };
enum WICBitmapEncoderCacheOption { WICBitmapEncoderNoCache = 2 };
enum WICBitmapDitherType { WICBitmapDitherTypeNone = 0 };
enum WICBitmapPaletteType { WICBitmapPaletteTypeCustom = 0, WICBitmapPaletteTypeMedianCut = 3 };
enum WICBitmapInterpolationMode { WICBitmapInterpolationModeFant = 3, WICBitmapInterpolationModeHighQualityCubic = 4 };
enum WICPixelFormat { GUID_WICPixelFormat32bppPBGRA = 1, GUID_WICPixelFormat32bppBGRA = 2 };
typedef WICPixelFormat WICPixelFormatGUID;
enum WICContainerFormat { GUID_ContainerFormatPng = 1 };
struct WICRect { INT X = 0, Y = 0, Width = 0, Height = 0; };
enum CLSID_WIC { CLSID_WICImagingFactory = 1 };
enum CLSCTX { CLSCTX_INPROC_SERVER = 1 };
struct IWICBitmapSource : IUnknown {
    HRESULT GetSize(UINT* w, UINT* h) const;
    HRESULT CopyPixels(const WICRect* r, UINT stride, UINT size, BYTE* out);   // (BGRA: straight alpha for 32bppBGRA, else premultiplied)
    bool straight = false;
    void* image = nullptr;   // its image: a CGImage, d2dshim's decoded pixels on Linux
    UINT w = 0, h = 0;   // the size it gives (a scaler's, else the image's)
    ~IWICBitmapSource() override;
};
struct IWICStream : IUnknown {
    HRESULT InitializeFromMemory(BYTE* data, DWORD n)
    {
        bytes.assign(data, data + n);
        return S_OK;
    }
    HRESULT InitializeFromFilename(const wchar_t* path, DWORD access);
    std::vector<BYTE> bytes;
    std::wstring file;
};
struct IWICBitmapFrameEncode : IUnknown {
    HRESULT Initialize(void*) { return S_OK; }
    HRESULT SetSize(UINT nw, UINT nh)
    {
        w = nw;
        h = nh;
        return S_OK;
    }
    HRESULT SetPixelFormat(WICPixelFormatGUID* f)
    {
        format = *f;
        return S_OK;
    }
    HRESULT WritePixels(UINT lines, UINT stride, UINT size, BYTE* px);
    HRESULT Commit() { return S_OK; }
    UINT w = 0, h = 0;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    std::vector<uint32_t> px;
};
struct IWICBitmapEncoder : IUnknown {
    HRESULT Initialize(IWICStream* s, WICBitmapEncoderCacheOption)
    {
        stream = s;
        return S_OK;
    }
    HRESULT CreateNewFrame(IWICBitmapFrameEncode** out, void*)
    {
        frame.Attach(new IWICBitmapFrameEncode);
        *out = frame.Get();
        frame->AddRef();
        return S_OK;
    }
    HRESULT Commit();   // (the PNG written to the stream's file)
    Microsoft::WRL::ComPtr<IWICStream> stream;
    Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> frame;
};
struct IWICBitmapFrameDecode : IWICBitmapSource {};
struct IWICBitmapDecoder : IUnknown {
    HRESULT GetFrame(UINT i, IWICBitmapFrameDecode** out);
    void* source = nullptr;
    ~IWICBitmapDecoder() override;
};
struct IWICFormatConverter : IWICBitmapSource { HRESULT Initialize(IWICBitmapSource* from, WICPixelFormat f, WICBitmapDitherType, void*, double, WICBitmapPaletteType); };
struct IWICBitmapScaler : IWICBitmapSource { HRESULT Initialize(IWICBitmapSource* from, UINT w, UINT h, WICBitmapInterpolationMode); };
struct IWICImagingFactory : IUnknown {
    HRESULT CreateStream(IWICStream** out);
    HRESULT CreateDecoderFromStream(IWICStream* s, const void*, WICDecodeOptions, IWICBitmapDecoder** out);
    HRESULT CreateDecoderFromFilename(const wchar_t* path, const void*, DWORD access, WICDecodeOptions, IWICBitmapDecoder** out);
    HRESULT CreateEncoder(WICContainerFormat, const void*, IWICBitmapEncoder** out)
    {
        *out = new IWICBitmapEncoder;
        return S_OK;
    }
    HRESULT CreateFormatConverter(IWICFormatConverter** out);
    HRESULT CreateBitmapScaler(IWICBitmapScaler** out);
};
inline HRESULT CoCreateInstance(CLSID_WIC, void*, CLSCTX, IWICImagingFactory** out)
{
    *out = new IWICImagingFactory;
    return S_OK;
}
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u

// ---- Direct2D: the factory, the device, the drawing context --------------------------------------------------------
struct ID2D1DeviceContext;
struct ID2D1Device : ID2D1Resource {
    HRESULT CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS, ID2D1DeviceContext** out);
    void* gpu = nullptr;   // (macOS, Linux: the graphics card target of a window one of its contexts draws on - its bitmap targets drawn there too)
};
struct ID2D1Factory1 : IUnknown {
    HRESULT CreatePathGeometry(ID2D1PathGeometry** out);
    HRESULT CreateEllipseGeometry(const D2D1_ELLIPSE& e, ID2D1EllipseGeometry** out);
    HRESULT CreateRoundedRectangleGeometry(const D2D1_ROUNDED_RECT& r, ID2D1RoundedRectangleGeometry** out);
    HRESULT CreateStrokeStyle(const D2D1_STROKE_STYLE_PROPERTIES& p, const float* dashes, UINT32 n, ID2D1StrokeStyle** out);
    HRESULT CreateDevice(ID3D11Device* dxgi, ID2D1Device** out);
};
HRESULT D2D1CreateFactory(D2D1_FACTORY_TYPE, ID2D1Factory1** out);

struct ID2D1DeviceContext : ID2D1Resource {
    ID2D1DeviceContext();
    ID2D1Device* device = nullptr;   // (the one it was made by)
    ~ID2D1DeviceContext() override;
    // the target, and the frame
    void SetTarget(ID2D1Image* t);
    void GetTarget(ID2D1Image** t) const;
    void BeginDraw();
    HRESULT EndDraw(void* = nullptr, void* = nullptr);
    HRESULT Flush(void* = nullptr, void* = nullptr)
    { return target ? S_OK : E_FAIL; }   // (CPU surfaces drawn per call; a card bitmap's read-back, CopyFromBitmap / Map, sends and waits for its frame itself)
    void SetDpi(float x, float y)
    {
        dpiX = x;
        dpiY = y;
    }
    void GetDpi(float* x, float* y) const
    {
        *x = dpiX;
        *y = dpiY;
    }
    void SetTransform(const D2D1_MATRIX_3X2_F& m) { transform = m; }
    void GetTransform(D2D1_MATRIX_3X2_F* m) const { *m = transform; }
    void SetAntialiasMode(D2D1_ANTIALIAS_MODE m) { aa = m; }
    D2D1_ANTIALIAS_MODE GetAntialiasMode() const { return aa; }
    void SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE m) { textAa = m; }
    D2D1_TEXT_ANTIALIAS_MODE GetTextAntialiasMode() const { return textAa; }
    void SetTextRenderingParams(IDWriteRenderingParams*) {}   // (the platform's text renders its own way)
    void GetTextRenderingParams(IDWriteRenderingParams** out) { *out = nullptr; }
    void SetPrimitiveBlend(D2D1_PRIMITIVE_BLEND b) { blend = b; }
    // resources
    HRESULT CreateBitmap(D2D1_SIZE_U size, const void* data, UINT32 pitch, const D2D1_BITMAP_PROPERTIES1& props, ID2D1Bitmap1** out);
    HRESULT CreateBitmap(D2D1_SIZE_U size, const void* data, UINT32 pitch, const D2D1_BITMAP_PROPERTIES1* props, ID2D1Bitmap1** out) { return CreateBitmap(size, data, pitch, *props, out); }
    HRESULT CreateBitmapFromDxgiSurface(IDXGISurface* s, const D2D1_BITMAP_PROPERTIES1* props, ID2D1Bitmap1** out);
    HRESULT CreateBitmapFromWicBitmap(IWICBitmapSource* s, const D2D1_BITMAP_PROPERTIES1* props, ID2D1Bitmap1** out);
    HRESULT CreateSolidColorBrush(const D2D1_COLOR_F& c, ID2D1SolidColorBrush** out);
    HRESULT CreateGradientStopCollection(const D2D1_GRADIENT_STOP* stops, UINT32 n, ID2D1GradientStopCollection** out);
    HRESULT CreateLinearGradientBrush(const D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES& p, ID2D1GradientStopCollection* stops, ID2D1LinearGradientBrush** out);
    HRESULT CreateRadialGradientBrush(const D2D1_RADIAL_GRADIENT_BRUSH_PROPERTIES& p, ID2D1GradientStopCollection* stops, ID2D1RadialGradientBrush** out);
    HRESULT CreateBitmapBrush(ID2D1Bitmap1* b, const D2D1_BITMAP_BRUSH_PROPERTIES1& p, ID2D1BitmapBrush1** out) { return CreateBitmapBrush(b, p, D2D1::BrushProperties(), out); }
    HRESULT CreateBitmapBrush(ID2D1Bitmap1* b, const D2D1_BITMAP_BRUSH_PROPERTIES1& p, const D2D1_BRUSH_PROPERTIES& bp, ID2D1BitmapBrush1** out);
    HRESULT CreateCommandList(ID2D1CommandList** out);
    HRESULT CreateEffect(D2D1_EFFECT_ID id, ID2D1Effect** out);
    HRESULT CreateSvgDocument(IStream* s, D2D1_SIZE_F viewport, ID2D1SvgDocument** out);
    HRESULT CreateSpriteBatch(ID2D1SpriteBatch** out);
    // drawing
    void Clear(const D2D1_COLOR_F& c);
    void Clear(const D2D1::ColorF& c) { Clear(static_cast<const D2D1_COLOR_F&>(c)); }
    void FillRectangle(const D2D1_RECT_F& r, ID2D1Brush* b);
    void DrawRectangle(const D2D1_RECT_F& r, ID2D1Brush* b, float w = 1, ID2D1StrokeStyle* s = nullptr);
    void FillRoundedRectangle(const D2D1_ROUNDED_RECT& r, ID2D1Brush* b);
    void DrawRoundedRectangle(const D2D1_ROUNDED_RECT& r, ID2D1Brush* b, float w = 1, ID2D1StrokeStyle* s = nullptr);
    void FillEllipse(const D2D1_ELLIPSE& e, ID2D1Brush* b);
    void DrawEllipse(const D2D1_ELLIPSE& e, ID2D1Brush* b, float w = 1, ID2D1StrokeStyle* s = nullptr);
    void DrawLine(D2D1_POINT_2F a, D2D1_POINT_2F b, ID2D1Brush* br, float w = 1, ID2D1StrokeStyle* s = nullptr);
    void FillGeometry(ID2D1Geometry* g, ID2D1Brush* b, ID2D1Brush* opacityBrush = nullptr);
    void DrawGeometry(ID2D1Geometry* g, ID2D1Brush* b, float w = 1, ID2D1StrokeStyle* s = nullptr);
    void DrawBitmap(ID2D1Bitmap1* b, const D2D1_RECT_F& dest, float opacity = 1, D2D1_INTERPOLATION_MODE m = D2D1_INTERPOLATION_MODE_LINEAR, const D2D1_RECT_F* src = nullptr,
                    const D2D1_MATRIX_3X2_F* perspective = nullptr);
    void DrawBitmap(ID2D1Bitmap1* b, const D2D1_RECT_F* dest = nullptr, float opacity = 1, D2D1_INTERPOLATION_MODE m = D2D1_INTERPOLATION_MODE_LINEAR, const D2D1_RECT_F* src = nullptr,
                    const D2D1_MATRIX_3X2_F* perspective = nullptr);
    void DrawImage(ID2D1Image* i);
    void DrawTextLayout(D2D1_POINT_2F at, IDWriteTextLayout* l, ID2D1Brush* b, D2D1_DRAW_TEXT_OPTIONS o = D2D1_DRAW_TEXT_OPTIONS_NONE);
    // (d2dshim's own, not Direct2D's: text layouts drawn as one picture - each at its point, in its colour, clipped to
    //  its box -, `version` naming what they draw from the first's whole-DIP corner: on the graphics card one patch kept
    //  by it, where each DrawTextLayout is a patch and a draw of its own - a paragraph's glyphs one by one were most of
    //  a reader's frame. Elsewhere each is drawn as DrawTextLayout draws it)
    struct TextItem {
        IDWriteTextLayout* layout;
        D2D1_POINT_2F at;
        D2D1_COLOR_F colour;
    };
    void DrawTextLayouts(const TextItem* items, UINT32 count, uint64_t version);
    bool KeepsTextPictures();   // (whether DrawTextLayouts keeps its pictures here: a target on the graphics card)
    void DrawSvgDocument(ID2D1SvgDocument* d);
    void DrawSpriteBatch(ID2D1SpriteBatch* b, ID2D1Bitmap1* bmp, D2D1_BITMAP_INTERPOLATION_MODE m = D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, D2D1_SPRITE_OPTIONS o = D2D1_SPRITE_OPTIONS_NONE);
    void PushLayer(const D2D1_LAYER_PARAMETERS1& p, void* layer);
    void PopLayer();
    void PushAxisAlignedClip(const D2D1_RECT_F& r, D2D1_ANTIALIAS_MODE m);
    void PopAxisAlignedClip();

    // (the implementation's)
    float dpiX = 96, dpiY = 96;
    D2D1_MATRIX_3X2_F transform;
    D2D1_ANTIALIAS_MODE aa = D2D1_ANTIALIAS_MODE_PER_PRIMITIVE;
    D2D1_TEXT_ANTIALIAS_MODE textAa = D2D1_TEXT_ANTIALIAS_MODE_DEFAULT;
    D2D1_PRIMITIVE_BLEND blend = D2D1_PRIMITIVE_BLEND_SOURCE_OVER;
    Microsoft::WRL::ComPtr<ID2D1Image> target;
    d2dshim::Context* impl = nullptr;
};
typedef ID2D1DeviceContext ID2D1DeviceContext5;
typedef ID2D1DeviceContext ID2D1RenderTarget;
