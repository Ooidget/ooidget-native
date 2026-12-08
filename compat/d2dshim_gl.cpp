// d2dshim_gl.h on OpenGL ES 3 through EGL and NanoVG (compat/nanovg: its tessellation and anti-aliasing, its GL backend),
// as d2dshim_gpu.mm is on Metal. A frame is drawn into a framebuffer of its own (the frame), a layer into one of its own
// (composited through its mask as it is popped); every framebuffer is drawn with its rows top first (NVG_FLIP_Y), as the
// canvas's bitmaps are, so its texture is drawn from and read back (UI tests) as it is. Presenting, the frame is compared
// with the one shown last (16 px tiles, on the card) - the tiles that changed are the surface's damage, none: no frame -
// and copied, turned upright, to the window's EGL surface (wayland-egl: the window layer's wl_egl_window), the swap
// committing it. Gradients of any number of stops are ramps (a 256 x 1 texture, sampled along the gradient or by the
// distance from its centre); the canvas's bitmaps are textures, uploaded once a version.
//
// One EGL display and context for the program (the UI thread's): current with no surface between frames (frames are drawn
// into framebuffers), with a window's surface while that window's frame is presented. No Wayland display (a test's
// window): Mesa's surfaceless platform, the frames drawn and read back but never shown.
#include "Trace.h"
#include "d2dshim_gl.h"
#include "SmokeShader.h"
#include "SceneGles.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#define NANOVG_GLES3 1   // (nanovg_gl.h's declarations for GLES 3; its implementation is nanovg_gles3.c)
#include "nanovg/nanovg.h"
#include "nanovg/nanovg_gl.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string_view>
#include <unordered_map>
#include <utility>

extern double d2dshim_presentMs, d2dshim_endMs;   // (the last frame's end and present, ms: an app's frame log - d2dshim_cairo.cpp's)

namespace d2dshim::gpu {
static int gForcedMaxImageSide = 0;   // (forceMaxImageSideForTests's; 0: none)
void forceMaxImageSideForTests(int side) { gForcedMaxImageSide = side; }

bool sceneSelected()
{
    static const bool selected = [] {
        const char* value = std::getenv("OOIDGET_UI_RENDERER");
        return value && std::string_view(value) == "scene";
    }();
    return selected;
}

namespace {
struct GlyphHash {
    size_t operator()(const GlyphKey& key) const
    { return std::hash<uint64_t>{}(key.font) ^ (size_t(key.glyph) * 2654435761u) ^ (size_t(key.scaleBits) * 2246822519u) ^ (key.xPhase + 4u * key.yPhase); }
};
// ---- the program's EGL display and context ----------------------------------------------------------------------------
bool listed(const char* list, std::string_view name)   // (an extension in a space-separated list)
{
    for (std::string_view l = list ? list : ""; !l.empty();) {
        const size_t end = std::min(l.find(' '), l.size());
        if (l.substr(0, end) == name) return true;
        l.remove_prefix(std::min(end + 1, l.size()));
    }
    return false;
}
void say(const char* why)   // (once a program: why its windows' frames are drawn on the CPU)
{
    static bool said = false;
    if (said) return;
    said = true;
    std::fprintf(stderr, "ooidget-ui: window frames on the CPU - %s\n", why);
}
void sayFailedSwap(EGLint error)   // (at once, then at most every 10 s: a resize can fail one a frame)
{
    using Clock = std::chrono::steady_clock;
    static Clock::time_point next;
    const auto now = Clock::now();
    if (now < next) return;
    next = now + std::chrono::seconds(10);
    std::fprintf(stderr, "ooidget-ui: a frame's swap failed (EGL error 0x%04x), drawn again\n", (unsigned)error);
}
// OOIDGET_UI_GPU: 0 never, 1 always (a software renderer too), else when the card is a GPU
int mode()
{
    static const int m = [] {
        const char* v = std::getenv("OOIDGET_UI_GPU");
        return v && v[0] == '0' ? 0 : v && v[0] == '1' ? 1 : -1;
    }();
    return m;
}
bool software(const char* renderer)   // (renderers on the CPU: Mesa's llvmpipe and softpipe, Windows' WARP under Mesa's d3d12)
{
    const std::string_view r = renderer ? renderer : "";
    return r.find("llvmpipe") != r.npos || r.find("softpipe") != r.npos || r.find("Basic Render") != r.npos;
}
// a config of 8-bit RGB with this alpha exactly (8: a translucent window's frames; 0: an opaque one's)
EGLConfig configWith(EGLDisplay d, EGLint alpha, bool window)
{
    const EGLint want[] = { EGL_SURFACE_TYPE, window ? EGL_WINDOW_BIT : 0, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, alpha,
                            EGL_NONE };
    EGLConfig all[64];
    EGLint n = 0;
    if (!eglChooseConfig(d, want, all, 64, &n)) return nullptr;
    for (EGLint i = 0; i < n; ++i) {
        EGLint a = -1, r = -1;
        eglGetConfigAttrib(d, all[i], EGL_ALPHA_SIZE, &a);
        eglGetConfigAttrib(d, all[i], EGL_RED_SIZE, &r);
        if (a == alpha && r == 8) return all[i];
    }
    return nullptr;
}
class GlTarget;
struct Device {
    GlTarget* active = nullptr;
    EGLDisplay dpy = EGL_NO_DISPLAY;
    EGLContext ctx = EGL_NO_CONTEXT;
    EGLConfig alpha = nullptr, opaque = nullptr;   // (a window surface's: its frames' alpha kept, or not - opaque is alpha's without no-config contexts)
    void* native = nullptr;   // (the Wayland display it is on; null: none, surfaceless)
    PFNEGLCREATEPLATFORMWINDOWSURFACEEXTPROC windowSurface = nullptr;
    PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC swapWithDamage = nullptr;
    SceneGles scene;
    std::unordered_map<GlyphKey, GlyphTile, GlyphHash> glyphs;
    int atlasX = 0, atlasY = 0, atlasRow = 0;
    bool atlasFull = false;
    GLint maxTexture = 0;   // (GL_MAX_TEXTURE_SIZE: the largest texture's side - GLES 3.0 guarantees 2048)
    GLuint diff = 0;   // (the tile comparison's program)
    GLint diffA = -1, diffB = -1, diffSize = -1;
    GLuint smoke = 0;   // (a window's frame turned to smoke: SmokeShader.h; not made again once it failed)
    GLint smokeSize = -1, smokeScale = -1, smokeAmount = -1;
    bool smokeFailed = false;
    void use(EGLSurface s) const { eglMakeCurrent(dpy, s, s, ctx); }
    bool open(void* wl, const char*& why);
    bool context(const char*& why);
    bool usable(const char* ext, const char*& why);
};
bool Device::open(void* wl, const char*& why)
{
    const char* client = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    auto platformDisplay = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    windowSurface = (PFNEGLCREATEPLATFORMWINDOWSURFACEEXTPROC)eglGetProcAddress("eglCreatePlatformWindowSurfaceEXT");
    const bool platform = wl ? listed(client, "EGL_EXT_platform_wayland") || listed(client, "EGL_KHR_platform_wayland") : listed(client, "EGL_MESA_platform_surfaceless");
    if (!platformDisplay || !windowSurface || !platform) {
        why = wl ? "EGL has no Wayland platform" : "EGL has no surfaceless platform";
        return false;
    }
    dpy = platformDisplay(wl ? EGL_PLATFORM_WAYLAND_EXT : EGL_PLATFORM_SURFACELESS_MESA, wl ? wl : EGL_DEFAULT_DISPLAY, nullptr);
    EGLint major = 0, minor = 0;
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API)) {
        why = "EGL does not start (no driver?)";
        return false;
    }
    native = wl;
    return context(why);
}
// the context: OpenGL ES 3, any config's (each window surface its own), current with no surface
bool Device::context(const char*& why)
{
    const char* ext = eglQueryString(dpy, EGL_EXTENSIONS);
    if (!listed(ext, "EGL_KHR_surfaceless_context")) {
        why = "EGL has no surfaceless contexts";
        return false;
    }
    const bool noConfig = listed(ext, "EGL_KHR_no_config_context") || listed(ext, "EGL_MESA_configless_context");
    alpha = configWith(dpy, 8, native != nullptr);
    opaque = noConfig ? configWith(dpy, 0, native != nullptr) : alpha;
    if (native && (!alpha || !opaque)) {
        why = "EGL has no 8-bit window config for OpenGL ES 3";
        return false;
    }
    const EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE };
    ctx = eglCreateContext(dpy, noConfig ? EGL_NO_CONFIG_KHR : alpha, EGL_NO_CONTEXT, attrs);
    if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
        why = "no OpenGL ES 3 context";
        return false;
    }
    return usable(ext, why);
}
// what the context draws with: EGL's swap with damage, if it has one, and the renderer (a software one: the frames on the
// CPU rather, unless asked)
bool Device::usable(const char* ext, const char*& why)
{
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
    if (maxTexture <= 0) {   // (no target is made without it: maxImageSide is the card's answer, never a guess)
        why = "OpenGL ES gives no GL_MAX_TEXTURE_SIZE";
        return false;
    }
    if (listed(ext, "EGL_KHR_swap_buffers_with_damage")) swapWithDamage = (PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC)eglGetProcAddress("eglSwapBuffersWithDamageKHR");
    else if (listed(ext, "EGL_EXT_swap_buffers_with_damage")) swapWithDamage = (PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC)eglGetProcAddress("eglSwapBuffersWithDamageEXT");
    const char* renderer = (const char*)glGetString(GL_RENDERER);
    if (software(renderer) && mode() != 1) {
        why = "OpenGL ES is a software renderer here (OOIDGET_UI_GPU=1: drawn by it anyway)";
        return false;
    }
    if (std::getenv("OOIDGET_UI_GPU_LOG")) std::fprintf(stderr, "ooidget-ui: frames on the GPU - OpenGL ES on %s%s\n", renderer, swapWithDamage ? ", damage swapped" : "");
    return true;
}
// The program ending: EGL's display finished (Mesa's own exit handler, registered as it was made), so the GL objects of a
// canvas destroyed after it (a static one) are left to the process's end - none deleted then
bool gExiting = false;
// the program's device: made at the first window target, for its display (a window on another: on the CPU)
Device* device(void* wl)
{
    static Device* d = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        auto* made = new Device;
        const char* why = nullptr;
        if (made->open(wl, why)) {
            d = made;
            std::atexit([] { gExiting = true; });   // (after EGL's: run before it)
        } else {
            say(why);
            if (made->dpy != EGL_NO_DISPLAY) eglTerminate(made->dpy);
            delete made;
        }
    }
    return d && d->native == wl ? d : nullptr;
}

// ---- framebuffers -------------------------------------------------------------------------------------------------------
struct Fb {
    GLuint fbo = 0, stencil = 0;
    int image = 0;   // (its texture, as NanoVG's image)
    int w = 0, h = 0;
    explicit operator bool() const { return fbo != 0; }
};
GLuint textureOf(NVGcontext* vg, const Fb& f) { return nvglImageHandleGLES3(vg, f.image); }
void drop(NVGcontext* vg, Fb& f)
{
    if (f.fbo) glDeleteFramebuffers(1, &f.fbo);
    if (f.stencil) glDeleteRenderbuffers(1, &f.stencil);
    if (f.image && vg) nvgDeleteImage(vg, f.image);
    f = {};
}
// a framebuffer of a texture of NanoVG's (premultiplied RGBA), with a stencil buffer for NanoVG's fills unless it is only
// copied into; the one bound before kept bound (one made in the middle of a frame: its draws still go there)
Fb makeFb(NVGcontext* vg, int w, int h, bool stencil = true)
{
    OOIDGET_UI_TRACE("gl.framebuffer");
    Fb f;
    f.w = w;
    f.h = h;
    f.image = nvgCreateImageRGBA(vg, w, h, NVG_IMAGE_PREMULTIPLIED, nullptr);
    if (!f.image) return {};
    GLint was = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was);
    glGenFramebuffers(1, &f.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, f.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textureOf(vg, f), 0);
    if (stencil) {
        glGenRenderbuffers(1, &f.stencil);
        glBindRenderbuffer(GL_RENDERBUFFER, f.stencil);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, f.stencil);
    }
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)was);
    if (!complete) drop(vg, f);
    return f;
}

// ---- damage: the frame against the one shown, a 16 px tile at a time, on the card ---------------------------------------
constexpr int kTile = 16;
const char* const kDiffVertex = "#version 300 es\n"
                                "void main() { gl_Position = vec4(float((gl_VertexID & 1) << 2) - 1.0, float((gl_VertexID & 2) << 1) - 1.0, 0.0, 1.0); }\n";
const char* const kDiffFragment = "#version 300 es\n"
                                  "precision highp float;\n"
                                  "precision highp int;\n"
                                  "uniform highp sampler2D a, b;\n"
                                  "uniform ivec2 size;\n"
                                  "out vec4 o;\n"
                                  "void main() {\n"
                                  "  ivec2 t = ivec2(gl_FragCoord.xy) * 16;\n"
                                  "  for (int y = 0; y < 16; ++y)\n"
                                  "    for (int x = 0; x < 16; ++x) {\n"
                                  "      ivec2 p = t + ivec2(x, y);\n"
                                  "      if (p.x < size.x && p.y < size.y && texelFetch(a, p, 0) != texelFetch(b, p, 0)) { o = vec4(1.0); return; }\n"
                                  "    }\n"
                                  "  o = vec4(0.0);\n"
                                  "}\n";
GLuint compiled(GLenum kind, const char* source)
{
    const GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &source, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    return ok ? s : (glDeleteShader(s), 0u);
}
GLuint linked(const char* vertex, const char* fragment)   // (0: not on this card)
{
    const GLuint v = compiled(GL_VERTEX_SHADER, vertex), f = compiled(GL_FRAGMENT_SHADER, fragment);
    GLuint p = 0;
    if (v && f) {
        p = glCreateProgram();
        glAttachShader(p, v);
        glAttachShader(p, f);
        glLinkProgram(p);
        GLint ok = 0;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            glDeleteProgram(p);
            p = 0;
        }
    }
    if (v) glDeleteShader(v);
    if (f) glDeleteShader(f);
    return p;
}
bool smokeProgram(Device& d)
{
    if (d.smoke || d.smokeFailed) return d.smoke != 0;
    d.smoke = linked(kDiffVertex, smoke::kFragment);
    d.smokeFailed = !d.smoke;
    if (d.smoke) {
        d.smokeSize = glGetUniformLocation(d.smoke, "size");
        d.smokeScale = glGetUniformLocation(d.smoke, "scale");
        d.smokeAmount = glGetUniformLocation(d.smoke, "amount");
    }
    return d.smoke != 0;
}
bool diffProgram(Device& d)   // (made once: the program's)
{
    if (d.diff) return true;
    d.diff = linked(kDiffVertex, kDiffFragment);
    if (d.diff) {
        d.diffA = glGetUniformLocation(d.diff, "a");
        d.diffB = glGetUniformLocation(d.diff, "b");
        d.diffSize = glGetUniformLocation(d.diff, "size");
    }
    return d.diff != 0;
}
// the changed tiles as rectangles (a run of rows changed over the same columns, one): EGL's, from the bottom left
std::vector<EGLint> damageRects(const std::vector<uint8_t>& tiles, int tw, int th, int w, int h)
{
    std::vector<EGLint> out;
    int runFrom = -1, runL = 0, runR = 0;
    auto close = [&](int to) {
        if (runFrom < 0) return;
        const int x = runL * kTile, y = runFrom * kTile, rw = std::min(w, (runR + 1) * kTile) - x, rh = std::min(h, to * kTile) - y;
        out.insert(out.end(), { x, h - (y + rh), rw, rh });
        runFrom = -1;
    };
    for (int ty = 0; ty < th; ++ty) {
        int l = tw, r = -1;
        for (int tx = 0; tx < tw; ++tx)
            if (tiles[((size_t)ty * tw + tx) * 4]) {
                l = std::min(l, tx);
                r = tx;
            }
        if (r < 0 || runFrom < 0 || l != runL || r != runR) close(ty);
        if (r >= 0 && runFrom < 0) {
            runFrom = ty;
            runL = l;
            runR = r;
        }
    }
    close(th);
    if (out.size() > 4 * 32) out = { 0, 0, w, h };   // (scattered: all of it)
    return out;
}

// ---- the targets --------------------------------------------------------------------------------------------------------
struct Image {
    int id = 0;
    uint64_t version = ~0ull;
    UINT w = 0, h = 0;
};
struct Ramp { int linear = 0, radial = 0; };
struct Layer {
    Fb fb;
    std::vector<Op> maskOps;   // (its mask, in the frame's pixels: none when empty)
    std::vector<double> maskPts;
    bool bounded = false;
    Rect bounds;
    float opacity = 1;
    int x = 0, y = 0, w = 1, h = 1;
};   // (x, y, w, h: the part of the frame it covers - its texture as big)
struct Clip {
    Rect r;
    float radius;
};
auto& gTargets = *new std::set<GlTarget*>;   // (the window targets - never destroyed: a static canvas's bitmaps go at exit, after it would be)
Xf then(const Xf& p, const Xf& q)   // (p, then q)
{ return { p.a * q.a + p.b * q.c, p.a * q.b + p.b * q.d, p.c * q.a + p.d * q.c, p.c * q.b + p.d * q.d, p.tx * q.a + p.ty * q.c + q.tx, p.tx * q.b + p.ty * q.d + q.ty }; }
void toFloats(const Xf& m, float* out)
{
    out[0] = m.a;
    out[1] = m.b;
    out[2] = m.c;
    out[3] = m.d;
    out[4] = m.tx;
    out[5] = m.ty;
}
Rect intersection(const Rect& a, const Rect& b)
{
    const float l = std::max(a.x, b.x), t = std::max(a.y, b.y), r = std::min(a.x + a.w, b.x + b.w), btm = std::min(a.y + a.h, b.y + b.h);
    return r > l && btm > t ? Rect{ l, t, r - l, btm - t } : Rect{};
}
size_t pointsOf(const Path& p)   // (how many points its ops take)
{
    size_t n = 0;
    for (size_t i = 0; i < p.count; ++i) n += p.ops[i] == Op::Curve ? 3 : p.ops[i] == Op::Close ? 0 : 1;
    return n;
}
Rect boxOf(const Path& p)   // (its points' bounds: control points too)
{
    float l = 1e30f, t = 1e30f, r = -1e30f, b = -1e30f;
    const size_t n = pointsOf(p);
    for (size_t i = 0; i < n; ++i) {
        l = std::min(l, (float)p.pts[2 * i]);
        r = std::max(r, (float)p.pts[2 * i]);
        t = std::min(t, (float)p.pts[2 * i + 1]);
        b = std::max(b, (float)p.pts[2 * i + 1]);
    }
    return r > l && b > t ? Rect{ l, t, r - l, b - t } : Rect{};
}
// a path as NanoVG's current one (one figure, filled: solid - its anti-aliased fringe outward, whichever way it was drawn)
void addPath(NVGcontext* vg, const Path& p, bool forFill)
{
    nvgBeginPath(vg);
    const bool one = forFill && std::count(p.ops, p.ops + p.count, Op::Move) == 1;
    const double* q = p.pts;
    for (size_t i = 0; i < p.count; ++i) switch (p.ops[i]) {
        case Op::Move:
            nvgMoveTo(vg, (float)q[0], (float)q[1]);
            if (one) nvgPathWinding(vg, NVG_SOLID);
            q += 2;
            break;
        case Op::Line:
            nvgLineTo(vg, (float)q[0], (float)q[1]);
            q += 2;
            break;
        case Op::Curve:
            nvgBezierTo(vg, (float)q[0], (float)q[1], (float)q[2], (float)q[3], (float)q[4], (float)q[5]);
            q += 6;
            break;
        case Op::Close: nvgClosePath(vg); break;
        }
}
void shape(NVGcontext* vg, const Shape& s, bool forFill)
{
    nvgBeginPath(vg);
    switch (s.kind) {
    case Shape::Rect: nvgRect(vg, s.x, s.y, s.w, s.h); break;
    case Shape::RoundedRect: nvgRoundedRect(vg, s.x, s.y, s.w, s.h, s.r); break;
    case Shape::Ellipse: nvgEllipse(vg, s.x + s.w / 2, s.y + s.h / 2, s.w / 2, s.h / 2); break;
    case Shape::Line:
        nvgMoveTo(vg, s.x, s.y);
        nvgLineTo(vg, s.w, s.h);
        break;
    }
    if (forFill) nvgPathWinding(vg, NVG_SOLID);
}
void strokeStyle(NVGcontext* vg, const Stroke& st)
{
    nvgStrokeWidth(vg, st.width);
    nvgMiterLimit(vg, st.miter);
    nvgLineCap(vg, st.cap == Stroke::Cap::Round ? NVG_ROUND : st.cap == Stroke::Cap::Square ? NVG_SQUARE : NVG_BUTT);
    nvgLineJoin(vg, st.join == Stroke::Join::Round ? NVG_ROUND : st.join == Stroke::Join::Bevel ? NVG_BEVEL : NVG_MITER);
}
// a gradient's ramp: its stops at 256 places, premultiplied (interpolated as Direct2D does: straight colours, then premultiplied)
void rampPixels(const ID2D1GradientStopCollection& s, uint32_t* px)
{
    const auto& st = s.stops;
    for (int i = 0; i < 256; ++i) {
        const float u = i / 255.f;
        D2D1_COLOR_F c = st.front().color;
        if (u >= st.back().position) c = st.back().color;
        else
            for (size_t k = 0; k + 1 < st.size(); ++k)
                if (u >= st[k].position && u <= st[k + 1].position) {
                    const float span = st[k + 1].position - st[k].position, f = span > 0 ? (u - st[k].position) / span : 0;
                    const auto& a = st[k].color;
                    const auto& b = st[k + 1].color;
                    c = { a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, a.a + (b.a - a.a) * f };
                    break;
                }
        auto q = [](float v) { return (uint32_t)std::lround(std::clamp(v, 0.f, 1.f) * 255); };
        px[i] = (q(c.a) << 24) | (q(c.r * c.a) << 16) | (q(c.g * c.a) << 8) | q(c.b * c.a);
    }
}

class GlTarget final : public Target {
public:
    GlTarget(Device& d, HWND w, NVGcontext* context, GlTarget* p) : dev(d), window(w), vg(context), parent(p) {}
    ~GlTarget() override;
    Target* createSub(unsigned width, unsigned height) override;
    bool isSub() const override { return parent != nullptr; }
    bool live() const override { return vg != nullptr; }
    void resize(unsigned width, unsigned height) override;
    void beginFrame() override;
    void endFrame() override;
    bool present() override;
    void read(uint32_t* out) override;
    void clear(const D2D1_COLOR_F& c) override;
    void fill(const Shape& s, const Brush& b, Xf xf, bool aa, int blend) override;
    void stroke(const Shape& s, const Stroke& st, const Brush& b, Xf xf, bool aa, int blend) override;
    void fill(const Path& p, const Brush& b, Xf xf, bool aa, int blend) override;
    void stroke(const Path& p, const Stroke& st, const Brush& b, Xf xf, bool aa, int blend) override;
    void image(ID2D1Bitmap1* bmp, Rect dest, const Rect* src, float opacity, bool nearest, Xf xf, int blend) override;
    void sprites(ID2D1Bitmap1* bmp, const std::vector<Sprite>& s, bool nearest, int blend) override;
    int maxImageSide() const override { return gForcedMaxImageSide > 0 ? gForcedMaxImageSide : dev.maxTexture; }
    bool sceneReady() const override { return sceneSelected() && inFrame && layers.empty() && !roundClipped() && dev.scene.ready(); }
    bool primitives(std::span<const ooidget_ui::prim::Primitive>, Xf) override;
    const GlyphTile* glyph(const GlyphKey&) const override;
    const GlyphTile* addGlyph(const GlyphKey&, int, int, int, int, int, const unsigned char*) override;
    void pushClip(Rect r, float radius) override { clips.push_back({ r, radius }); }
    bool roundClipped() const override
    {
        return std::ranges::any_of(clips, [](const Clip& c) { return c.radius > 0; });
    }
    void popClip() override
    {
        if (!clips.empty()) clips.pop_back();
    }
    void pushLayer(const Path* mask, const Rect* bounds, float opacity) override;
    void popLayer() override;
    Rect clipBounds() const override;
    void bitmapGone(ID2D1Bitmap1* b);
    void rampGone(const ID2D1GradientStopCollection* s);
    void cutLoose();
    bool make(unsigned width, unsigned height);

private:
    GlTarget* root() { return parent ? parent : this; }
    Fb& current() { return layers.empty() ? frame : layers.back().fb; }
    void flush();
    void flushScene();
    void segment();
    void handBack();
    void setup(Xf xf, bool aa, int blend);
    int imageOf(ID2D1Bitmap1* b, int flags);
    void upload(Image& im, const ID2D1Bitmap1& b, int flags);
    int rampOf(ID2D1GradientStopCollection* s, bool radial);
    bool paintOf(const Brush& b, NVGpaint& p);
    void paintPath(const Brush& b, const NVGpaint& paint, bool fill);
    void composite(const Layer& l);
    void readPixels(const Fb& f, int w, int h, std::vector<uint8_t>& into);
    void cutCorners(float radius);
    bool surfaceFor(unsigned serial, void* win, bool alpha);
    void dropSurface();
    std::vector<EGLint> damage();
    void keepShown();
    void swap(const std::vector<EGLint>& rects, bool forceOpaque, float smoked);
    void smokeTo(float amount);
    void dropAll();

    Device& dev;
    HWND window;   // (a window target's: where its frames go)
    NVGcontext* vg;
    GlTarget* parent;   // (a bitmap target's: the window it draws in - its context, images and ramps theirs)
    Fb frame, shown;   // (shown: the frame presented last, for the damage)
    Fb tiles;   // (the damage's: a pixel a tile)
    float smokeShown = 0;   // (the smoke of the frame shown last)
    unsigned w = 0, h = 0;
    int ss = 1;   // (supersampling: a bitmap target's texture this many times its size - see createSub)
    std::vector<Clip> clips;
    std::vector<Layer> layers;
    std::unordered_map<uint64_t, std::vector<Fb>> pool;   // (layers' framebuffers, by their size)
    bool inFrame = false;
    GlTarget* resumes = nullptr;   // (the target whose frame this one's began in the middle of: drawn on again at its end)
    int queued = 0;
    std::vector<SceneInstance> instances;
    size_t scenePrimitives = 0, sceneDraws = 0, sceneOps = 0, legacyOps = 0;
    std::vector<int> dead;   // (textures of bitmaps gone: deleted once the calls queued with them are drawn - NanoVG flushes at a frame's end)
    std::vector<Fb> deadFbs;   // (bitmap targets' framebuffers gone, likewise)
    std::unordered_map<uint64_t, Image> images;   // (a bitmap's, by its address and the flags it is sampled with)
    std::unordered_map<const ID2D1GradientStopCollection*, Ramp> ramps;
    std::set<GlTarget*> subs;   // (a window's bitmap targets: cut loose when it goes)
    // its window's surface
    EGLSurface surface = EGL_NO_SURFACE;
    unsigned surfaceOn = 0;   // (the wl_egl_window it was made on: its serial)
    bool surfaceAlpha = false, fresh = true;   // (fresh: nothing shown at this size yet - all of it damaged)
};
bool gSurfaceFailed = false;   // (a window's EGL surface could not be made: every window's frames on the CPU from then on)

bool GlTarget::make(unsigned width, unsigned height)
{
    resize(width, height);
    return (bool)frame;
}
GlTarget::~GlTarget()
{
    if (gExiting) return;   // (the program ending: its GL objects go with it)
    // A frame begun inside this one's, still open: at its end it resumes the one this frame would have (spliced out of the
    // chain of open frames - its end would otherwise read this one, freed).
    for (GlTarget* open = dev.active; open; open = open->resumes)
        if (open->resumes == this) open->resumes = resumes;
    if (dev.active == this) {   // (the one drawing: what it queued, drawn into its framebuffer - still there - then handed back)
        if (inFrame && vg) flush();
        handBack();
    }
    if (parent) {   // a bitmap target: its framebuffers go once what was queued with them is drawn
        std::vector<Fb> fbs{ frame };
        for (auto& [k, v] : pool) fbs.insert(fbs.end(), v.begin(), v.end());
        for (auto& l : layers) fbs.push_back(l.fb);
        for (auto& f : fbs) {
            if (parent->inFrame) parent->deadFbs.push_back(f);
            else drop(vg, f);
        }
        parent->subs.erase(this);
        return;
    }
    if (!vg) return;   // (one cut loose from its window: nothing of its own)
    for (GlTarget* s : subs) s->cutLoose();
    dropAll();
    dropSurface();
    nvgDeleteGLES3(vg);
    gTargets.erase(this);
}
void GlTarget::dropAll()   // (its framebuffers, all of them)
{
    for (auto& [k, v] : pool)
        for (auto& f : v) drop(vg, f);
    pool.clear();
    for (auto& l : layers) drop(vg, l.fb);
    layers.clear();
    for (Fb* f : { &frame, &shown, &tiles }) drop(vg, *f);
}
void GlTarget::cutLoose()   // (its window target going: its framebuffers with the context, then nothing of its own)
{
    dropAll();
    parent = nullptr;
    vg = nullptr;
}
void GlTarget::resize(unsigned width, unsigned height)
{
    if (!vg || !width || !height || (width == w && height == h && frame)) return;
    dropAll();
    w = width;
    h = height;
    frame = makeFb(vg, (int)w * ss, (int)h * ss);
    fresh = true;
}
Target* GlTarget::createSub(unsigned width, unsigned height)
{
    if (!vg || parent || !width || !height) return nullptr;
    // Drawn at twice its size, then drawn from with the texture's filter (2x2 samples a pixel): NanoVG's anti-aliasing is a
    // fringe along each edge, and on a waveform's thousands of spikes the fringes overlapped into a haze between them -
    // supersampled, its coverage is close to Direct2D's (and Cairo's) exact one.
    auto* t = new GlTarget(dev, nullptr, vg, this);
    t->ss = 2;
    if (!t->make(width, height)) {
        t->parent = nullptr;
        t->vg = nullptr;
        delete t;
        return nullptr;
    }
    subs.insert(t);
    return t;
}

// what is queued, drawn (into the framebuffer bound); then the textures no call can use any more
void GlTarget::flush()
{
    nvgEndFrame(vg);
    flushScene();
    for (int id : dead) nvgDeleteImage(vg, id);
    dead.clear();
    for (auto& f : deadFbs) drop(vg, f);
    deadFbs.clear();
}
void GlTarget::segment()   // drawing into the current framebuffer from here (a frame of NanoVG's)
{
    dev.active = this;
    const Fb& f = current();
    glBindFramebuffer(GL_FRAMEBUFFER, f.fbo);
    glViewport(0, 0, f.w, f.h);
    nvgBeginFrame(vg, (float)f.w, (float)f.h, 1);   // (its texture's pixels: setup scales the target's into them)
    queued = 0;
}
Rect GlTarget::clipBounds() const
{
    Rect r{ 0, 0, (float)w, (float)h };
    for (auto& c : clips) r = intersection(r, c.r);
    return r;
}
// the state for a call: its clip (a scissor, in the frame's pixels), then its transform, its antialiasing and blending
void GlTarget::setup(Xf xf, bool aa, int blend)
{
    // The next NanoVG call is ordered after every pending scene instance.
    flushScene();
    nvgResetTransform(vg);
    nvgResetScissor(vg);
    const float ox = layers.empty() ? 0.f : (float)layers.back().x, oy = layers.empty() ? 0.f : (float)layers.back().y;   // (in a layer: its own texture's pixels)
    const float s = (float)ss;   // (a supersampled target: its pixels s times its texture's - the clips as well)
    if (!clips.empty()) {
        const Rect c = clipBounds();
        nvgScissor(vg, s * (c.x - ox), s * (c.y - oy), s * c.w, s * c.h);
        for (auto& k : clips)
            if (k.radius > 0) nvgScissorRound(vg, s * (k.r.x - ox), s * (k.r.y - oy), s * k.r.w, s * k.r.h, s * k.radius);
    }
    if (s != 1) nvgScale(vg, s, s);
    nvgTranslate(vg, -ox, -oy);
    nvgTransform(vg, xf.a, xf.b, xf.c, xf.d, xf.tx, xf.ty);
    nvgShapeAntiAlias(vg, aa ? 1 : 0);
    if (blend == 1) nvgGlobalCompositeBlendFunc(vg, NVG_ONE, NVG_ONE);
    else nvgGlobalCompositeOperation(vg, blend == 2 ? NVG_COPY : NVG_SOURCE_OVER);
    ++queued;
    ++legacyOps;
}
// a bitmap's texture: made, or updated when it was drawn to since
int GlTarget::imageOf(ID2D1Bitmap1* b, int flags)
{
    if (!b || !b->w || !b->h) return 0;
    if (auto* sub = static_cast<GlTarget*>((Target*)b->gpu); sub && sub->parent && sub->vg == vg && sub->frame) return sub->frame.image;   // (drawn on the card: its texture)
    auto& im = root()->images[(uint64_t)(uintptr_t)b ^ ((uint64_t)flags << 56)];
    if (im.id && im.version == b->version && im.w == b->w && im.h == b->h) return im.id;
    upload(im, *b, flags);
    return im.id;
}
// a bitmap's pixels to its texture (its alpha meaning nothing: opaque), made anew at another size
void GlTarget::upload(Image& im, const ID2D1Bitmap1& b, int flags)
{
    OOIDGET_UI_TRACE("gl.upload");
    const uint32_t* px = b.px.data();
    std::vector<uint32_t> opaque;
    if (b.alpha == D2D1_ALPHA_MODE_IGNORE) {
        opaque = b.px;
        for (auto& p : opaque) p |= 0xff000000u;
        px = opaque.data();
    }
    if (im.id && im.w == b.w && im.h == b.h) nvgUpdateImage(vg, im.id, (const unsigned char*)px);
    else {
        if (im.id) nvgDeleteImage(vg, im.id);
        im.id = nvgCreateImageRGBA(vg, (int)b.w, (int)b.h, flags | NVG_IMAGE_BGRA | NVG_IMAGE_PREMULTIPLIED, (const unsigned char*)px);
    }
    im.version = b.version;
    im.w = b.w;
    im.h = b.h;
}
int GlTarget::rampOf(ID2D1GradientStopCollection* s, bool radial)
{
    if (!s || s->stops.empty()) return 0;
    auto& r = root()->ramps[s];
    int& id = radial ? r.radial : r.linear;
    if (id) return id;
    uint32_t px[256];
    rampPixels(*s, px);
    id = nvgCreateImageRGBA(vg, 256, 1, (int)NVG_IMAGE_BGRA | NVG_IMAGE_PREMULTIPLIED | (radial ? NVG_IMAGE_RADIAL : 0), (const unsigned char*)px);
    return id;
}
// a brush as NanoVG's paint (in the units the call's transform takes: its own transform within)
bool GlTarget::paintOf(const Brush& b, NVGpaint& p)
{
    std::memset(&p, 0, sizeof p);
    const float alpha = std::clamp(b.opacity, 0.f, 1.f);
    p.innerColor = p.outerColor = nvgRGBAf(1, 1, 1, alpha);
    p.extent[0] = p.extent[1] = 1;
    if (b.kind == Brush::Linear) {   // the ramp along from -> to (its unit square: u along, v across)
        p.image = rampOf(b.stops, false);
        float dx = b.to.x - b.from.x, dy = b.to.y - b.from.y;
        if (dx == 0 && dy == 0) dx = 1e-4f;
        toFloats(then({ dx, dy, -dy, dx, b.from.x, b.from.y }, b.transform), p.xform);
    } else if (b.kind == Brush::Radial) {   // the ramp from the centre (the gradient origin's offset not taken)
        p.image = rampOf(b.stops, true);
        toFloats(then({ std::max(1e-4f, b.rx), 0, 0, std::max(1e-4f, b.ry), b.centre.x, b.centre.y }, b.transform), p.xform);
    } else if (b.kind == Brush::Bitmap) {   // the bitmap at its DIP size (its pixels over its DPI)
        p.image = imageOf(b.bitmap, (b.wrap ? NVG_IMAGE_REPEATX | NVG_IMAGE_REPEATY : 0) | (b.nearest ? NVG_IMAGE_NEAREST : 0));
        if (p.image) {
            p.extent[0] = (float)b.bitmap->w;
            p.extent[1] = (float)b.bitmap->h;
            toFloats(then({ 96.f / b.bitmap->dpiX, 0, 0, 96.f / b.bitmap->dpiY, 0, 0 }, b.transform), p.xform);
        }
    } else {
        const auto& c = b.colour;
        p.innerColor = p.outerColor = nvgRGBAf(c.r, c.g, c.b, c.a * alpha);
        p.xform[0] = p.xform[3] = 1;
        p.feather = 1;
        return true;
    }
    return p.image != 0;
}
void GlTarget::paintPath(const Brush& b, const NVGpaint& paint, bool fill)   // (the path set: filled or stroked with the paint)
{
    if (fill) {
        if (b.kind == Brush::Solid) nvgFillColor(vg, paint.innerColor);
        else nvgFillPaint(vg, paint);
        nvgFill(vg);
    } else {
        if (b.kind == Brush::Solid) nvgStrokeColor(vg, paint.innerColor);
        else nvgStrokePaint(vg, paint);
        nvgStroke(vg);
    }
}

// ---- frames ---------------------------------------------------------------------------------------------------------------
void GlTarget::beginFrame()
{
    if (inFrame || !vg || !frame) return;
    // Begun in the middle of another target's frame - the window's, or a bitmap target's (an icon's raster inside a group):
    // what that one queued so far, drawn first, and its frame resumed at this one's end. The one drawing, not the window:
    // resuming the window's left a group's drawing after its icon in the window's framebuffer, in the group's pixels.
    if (GlTarget* drawing = dev.active; drawing && drawing != this && drawing->inFrame) {
        drawing->flush();
        resumes = drawing;
    }
    inFrame = true;
    scenePrimitives = sceneDraws = sceneOps = legacyOps = 0;
    if (!parent && dev.atlasFull) {
        // Retire atlas references between frames. GL preserves the order
        // between previous draw commands and subsequent uploads.
        dev.glyphs.clear();
        dev.atlasX = dev.atlasY = dev.atlasRow = 0;
        dev.atlasFull = false;
    }
    clips.clear();
    segment();
}
void GlTarget::endFrame()
{
    struct Timed {
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~Timed() { ::d2dshim_endMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    } timed;
    if (!inFrame) return;
    while (!layers.empty()) popLayer();
    flush();
    inFrame = false;
    if (sceneSelected() && std::getenv("OOIDGET_UI_SCENE_LOG"))
        std::fprintf(stderr, "ooidget-ui %s scene: %zu/%zu calls, %zu primitives in %zu draws\n", parent ? "picture" : "surface", sceneOps, sceneOps + legacyOps, scenePrimitives, sceneDraws);
    handBack();
}
// its frame over (ended, or it gone): no longer the one drawing, and the target it interrupted goes on where it was - not
// the parent: a group's frame can be the one interrupted
void GlTarget::handBack()
{
    dev.active = nullptr;
    GlTarget* interrupted = std::exchange(resumes, nullptr);
    if (!interrupted || !interrupted->inFrame) return;
    const int q = interrupted->queued;
    interrupted->segment();
    interrupted->queued = q;
}
// a framebuffer's pixels (premultiplied RGBA, its rows top first - as drawn)
void GlTarget::readPixels(const Fb& f, int fw, int fh, std::vector<uint8_t>& into)
{
    into.resize((size_t)fw * fh * 4);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, f.fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, into.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, current().fbo);
}
void GlTarget::read(uint32_t* out)
{
    if (!vg || !frame || !out) return;
    // Backdrop and blended fallbacks can read the current surface before
    // EndDraw. Both queues must be visible to that read.
    if (sceneSelected() && dev.active == this) {
        const int previous = queued;
        flush();
        segment();
        queued = previous;
    }
    std::vector<uint8_t> in;
    const unsigned tw = w * ss, th = h * ss;   // (its texture's size)
    readPixels(frame, (int)tw, (int)th, in);   // (what is drawn so far: NanoVG's flushes)
    // RGBA to BGRA; supersampled, each pixel the mean of its ss x ss (premultiplied: averaged as they are)
    const unsigned k = (unsigned)ss, n = k * k;
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
            unsigned sum[4] = {};
            for (unsigned j = 0; j < k; ++j)
                for (unsigned i = 0; i < k; ++i) {
                    const uint8_t* p = &in[((size_t)(y * k + j) * tw + (x * k + i)) * 4];
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                }
            auto q = [&](int c) { return (uint32_t)((sum[c] + n / 2) / n); };
            out[(size_t)y * w + x] = (q(3) << 24) | (q(0) << 16) | (q(1) << 8) | q(2);
        }
}
// the frame's corners outside a circle of radius (its pixels) taken out: a window drawing its own frame, rounded
void GlTarget::cutCorners(float radius)
{
    const float r = std::min({ radius, w / 2.f, h / 2.f });
    if (!(r > 0)) return;
    beginFrame();
    // each corner's square painted over with a gradient round its circle's centre - nothing inside, opaque outside, a
    // pixel across the edge (cutCorners' coverage, FrameShape.h) - which takes that much of the frame out
    const float side = std::ceil(r);
    for (const bool right : { false, true })
        for (const bool bottom : { false, true }) {
            setup({}, false, 0);
            nvgGlobalCompositeOperation(vg, NVG_DESTINATION_OUT);
            nvgBeginPath(vg);
            nvgRect(vg, right ? w - side : 0.f, bottom ? h - side : 0.f, side, side);
            nvgFillPaint(vg, nvgRadialGradient(vg, right ? w - r : r, bottom ? h - r : r, r - .5f, r + .5f, nvgRGBA(0, 0, 0, 0), nvgRGBA(0, 0, 0, 255)));
            nvgFill(vg);
        }
    endFrame();
}
// the tiles changed since the frame shown last, as damage (all of it: a new surface or size)
std::vector<EGLint> GlTarget::damage()
{
    const int tw = ((int)w + kTile - 1) / kTile, th = ((int)h + kTile - 1) / kTile;
    if (!shown) shown = makeFb(vg, (int)w, (int)h, false);
    if (!tiles) tiles = makeFb(vg, tw, th, false);
    std::vector<EGLint> rects;
    if (fresh || !shown || !tiles || !diffProgram(dev)) rects = { 0, 0, (EGLint)w, (EGLint)h };
    else {
        glBindFramebuffer(GL_FRAMEBUFFER, tiles.fbo);
        glViewport(0, 0, tw, th);
        glDisable(GL_BLEND);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glUseProgram(dev.diff);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, textureOf(vg, shown));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, textureOf(vg, frame));
        glUniform1i(dev.diffA, 0);
        glUniform1i(dev.diffB, 1);
        glUniform2i(dev.diffSize, (GLint)w, (GLint)h);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glUseProgram(0);
        glBindTexture(GL_TEXTURE_2D, 0);   // (NanoVG's state as it left it: no texture bound)
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        std::vector<uint8_t> px;
        readPixels(tiles, tw, th, px);
        rects = damageRects(px, tw, th, (int)w, (int)h);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return rects;
}
void GlTarget::keepShown()   // (the frame, now the one shown: the next one's damage against it)
{
    if (!shown) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, frame.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, shown.fbo);
    glBlitFramebuffer(0, 0, (GLint)w, (GLint)h, 0, 0, (GLint)w, (GLint)h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
void GlTarget::dropSurface()
{
    if (surface == EGL_NO_SURFACE) return;
    dev.use(EGL_NO_SURFACE);
    eglDestroySurface(dev.dpy, surface);
    surface = EGL_NO_SURFACE;
    surfaceOn = 0;
}
// the window's EGL surface, made again when its wl_egl_window (a surface shown anew: its serial) or its alpha changed
bool GlTarget::surfaceFor(unsigned serial, void* win, bool alpha)
{
    if (surface != EGL_NO_SURFACE && serial == surfaceOn && alpha == surfaceAlpha) return true;
    dropSurface();
    surface = dev.windowSurface(dev.dpy, alpha ? dev.alpha : dev.opaque, win, nullptr);
    if (surface == EGL_NO_SURFACE) return false;
    dev.use(surface);
    eglSwapInterval(dev.dpy, 0);   // (never waiting in the swap: the window layer paces frames by the compositor's callbacks)
    dev.use(EGL_NO_SURFACE);
    surfaceOn = serial;
    surfaceAlpha = alpha;
    fresh = true;
    return true;
}
// the frame to the window's surface as smoke (SmokeShader.h, which turns it upright)
void GlTarget::smokeTo(float amount)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, (GLint)w, (GLint)h);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(dev.smoke);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textureOf(vg, frame));
    glUniform2f(dev.smokeSize, (float)w, (float)h);
    glUniform1f(dev.smokeScale, window->dpi() / 96.f);
    glUniform1f(dev.smokeAmount, amount);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
}
// the frame to the window's surface, turned upright (the surface's rows bottom first), and swapped with its damage;
// a swap that fails (NVIDIA's EGL_BAD_ALLOC during a fast resize) drops the surface: the next frame's is made anew, all of it new
void GlTarget::swap(const std::vector<EGLint>& rects, bool forceOpaque, float smoked)
{
    dev.use(surface);
    if (smoked > 0) smokeTo(smoked);
    else {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, frame.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(0, 0, (GLint)w, (GLint)h, 0, (GLint)h, (GLint)w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    if (forceOpaque) {   // (an opaque window on a config with alpha: its alpha 1)
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    const bool all = rects.size() == 4 && rects[0] == 0 && rects[1] == 0 && rects[2] == (EGLint)w && rects[3] == (EGLint)h;
    const EGLBoolean swapped = dev.swapWithDamage && !all ? dev.swapWithDamage(dev.dpy, surface, rects.data(), (EGLint)(rects.size() / 4)) : eglSwapBuffers(dev.dpy, surface);
    if (!swapped) sayFailedSwap(eglGetError());   // (read before the next EGL call replaces it)
    dev.use(EGL_NO_SURFACE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (swapped) keepShown();
    else {
        dropSurface();
        window->presentFailed();
    }
}
bool GlTarget::present()
{
    struct Timed {
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~Timed() { ::d2dshim_presentMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    } timed;
    if (!vg || !frame || parent) return false;
    if (!dev.native) {   // (no display: the frame complete, as a swap would leave it)
        glFinish();
        return true;
    }
    bool alpha = false;
    unsigned serial = 0;
    void* win = window->eglWindow(alpha, serial);
    if (!win) return true;   // (no surface now - hidden: nothing to show)
    if (!surfaceFor(serial, win, alpha)) {
        gSurfaceFailed = true;
        say("EGL makes no surface for the window");
        return false;
    }
    cutCorners(window->cornerRadius());
    std::vector<EGLint> rects = damage();
    // (smoke moves all of it, whatever changed in the frame under it; the first frame without it too)
    const float smoked = alpha && window->smoke() > 0 && smokeProgram(dev) ? window->smoke() : 0;   // (an opaque window is shown as it is)
    if (smoked != smokeShown || (smoked > 0 && !rects.empty())) rects = { 0, 0, (EGLint)w, (EGLint)h };
    if (!window->presenting(w, h, !rects.empty())) return true;   // (nothing new, or not to be shown now)
    smokeShown = smoked;
    fresh = false;
    swap(rects, !alpha && dev.opaque == dev.alpha, smoked);
    return true;
}
void GlTarget::clear(const D2D1_COLOR_F& c)
{
    if (!queued && instances.empty() && !sceneDraws && clips.empty()) {   // (the segment's first call: a clear of its framebuffer, premultiplied)
        ++legacyOps;
        glClearColor(c.r * c.a, c.g * c.a, c.b * c.a, c.a);
        glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        return;
    }
    setup({}, false, 2);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, (float)w, (float)h);
    nvgFillColor(vg, nvgRGBAf(c.r, c.g, c.b, c.a));
    nvgFill(vg);
}

// A scene batch and a NanoVG segment never have work pending at the same
// time. The current FBO stays bound as we switch between them.
void GlTarget::flushScene()
{
    if (instances.empty()) return;
    const auto& f = current();
    dev.scene.draw(instances, f.w, f.h);
    scenePrimitives += instances.size();
    ++sceneDraws;
    instances.clear();
}

const GlyphTile* GlTarget::glyph(const GlyphKey& key) const
{
    const auto found = dev.glyphs.find(key);
    return found == dev.glyphs.end() ? nullptr : &found->second;
}

const GlyphTile* GlTarget::addGlyph(const GlyphKey& key, int left, int top, int width, int height, int stride, const unsigned char* pixels)
{
    if (dev.glyphs.size() >= 8192) {
        dev.atlasFull = true;
        return nullptr;
    }
    if (!width || !height) return &dev.glyphs.emplace(key, GlyphTile{}).first->second;
    constexpr int size = SceneGles::atlasSize;
    if (width + 2 > size || height + 2 > size) return nullptr;
    if (dev.atlasX + width + 2 > size) {
        dev.atlasX = 0;
        dev.atlasY += dev.atlasRow;
        dev.atlasRow = 0;
    }
    if (dev.atlasY + height + 2 > size) {
        dev.atlasFull = true;
        return nullptr;
    }
    const int x = dev.atlasX + 1, y = dev.atlasY + 1;
    dev.scene.upload(x, y, width, height, stride, pixels);
    dev.atlasX += width + 2;
    dev.atlasRow = std::max(dev.atlasRow, height + 2);
    return &dev.glyphs.emplace(key, GlyphTile{ { (float)x, (float)y, (float)width, (float)height }, left, top }).first->second;
}

bool GlTarget::primitives(std::span<const ooidget_ui::prim::Primitive> data, Xf xf)
{
    using ooidget_ui::prim::Kind;
    if (!xf.positiveUniformScale() || !sceneReady()) return false;
    const Rect clip = clipBounds();
    if (clip.empty() || data.empty()) return true;
    ++sceneOps;
    if (queued) {
        flush();
        segment();
    }
    const float factor = (float)ss, scale = factor * xf.a;
    for (const auto& p : data) {
        if (p.color[3] <= 0) continue;
        auto radii = p.radii;
        for (float& radius : radii) radius *= scale;
        instances.push_back({ { (p.box.x * xf.a + xf.tx) * factor, (p.box.y * xf.d + xf.ty) * factor, p.box.w * scale, p.box.h * scale },
                              { clip.x * factor, clip.y * factor, clip.w * factor, clip.h * factor },
                              radii,
                              p.color,
                              p.source,
                              { p.outer * scale, p.inner * scale, p.sigma * scale, p.border ? 3.f : (float)p.kind } });
        if (instances.size() >= 1024) flushScene();
    }
    return true;
}

bool solidQuad(const Shape& s, const Brush& b, Xf xf, bool aa, int blend, GlTarget& target, const Stroke* stroke = nullptr)
{
    if (!sceneSelected() || !aa || blend || b.kind != Brush::Solid || (s.kind != Shape::Rect && s.kind != Shape::RoundedRect)) return false;
    // The default mitered square stroke has square outer corners.
    if (!(s.w > 0 && s.h > 0)) return false;
    if (stroke && (s.kind == Shape::Rect || stroke->width >= s.r * 2)) return false;
    ooidget_ui::prim::Primitive p;
    p.box = { s.x, s.y, s.w, s.h };
    p.radii.fill(std::clamp(s.r, 0.f, std::min(s.w, s.h) / 2));
    const float alpha = std::clamp(b.colour.a * b.opacity, 0.f, 1.f);
    p.color = { b.colour.r * alpha, b.colour.g * alpha, b.colour.b * alpha, alpha };
    if (stroke) {
        p.border = true;
        p.outer = stroke->width / 2;
        p.inner = -p.outer;
    }
    return target.primitives(std::span(&p, 1), xf);
}

// ---- drawing --------------------------------------------------------------------------------------------------------------
void GlTarget::fill(const Shape& s, const Brush& b, Xf xf, bool aa, int blend)
{
    if (solidQuad(s, b, xf, aa, blend, *this)) return;
    NVGpaint paint;
    if (!paintOf(b, paint)) return;
    setup(xf, aa, blend);
    shape(vg, s, true);
    paintPath(b, paint, true);
}
void GlTarget::stroke(const Shape& s, const Stroke& st, const Brush& b, Xf xf, bool aa, int blend)
{
    if (solidQuad(s, b, xf, aa, blend, *this, &st)) return;
    NVGpaint paint;
    if (!paintOf(b, paint)) return;
    setup(xf, aa, blend);
    shape(vg, s, false);
    strokeStyle(vg, st);
    paintPath(b, paint, false);
}
void GlTarget::fill(const Path& p, const Brush& b, Xf xf, bool aa, int blend)
{
    NVGpaint paint;
    if (!paintOf(b, paint)) return;
    setup(xf, aa, blend);
    addPath(vg, p, true);
    paintPath(b, paint, true);
}
void GlTarget::stroke(const Path& p, const Stroke& st, const Brush& b, Xf xf, bool aa, int blend)
{
    NVGpaint paint;
    if (!paintOf(b, paint)) return;
    setup(xf, aa, blend);
    addPath(vg, p, false);
    strokeStyle(vg, st);
    paintPath(b, paint, false);
}
void GlTarget::image(ID2D1Bitmap1* bmp, Rect dest, const Rect* src, float opacity, bool nearest, Xf xf, int blend)
{
    const int id = imageOf(bmp, nearest ? NVG_IMAGE_NEAREST : 0);
    if (!id) return;
    const Rect s = src ? *src : Rect{ 0, 0, (float)bmp->w, (float)bmp->h };
    if (s.empty() || dest.empty()) return;
    setup(xf, true, blend);
    NVGpaint p;
    std::memset(&p, 0, sizeof p);
    const float kx = dest.w / s.w, ky = dest.h / s.h;
    p.xform[0] = kx;
    p.xform[3] = ky;
    p.xform[4] = dest.x - s.x * kx;
    p.xform[5] = dest.y - s.y * ky;
    p.extent[0] = (float)bmp->w;
    p.extent[1] = (float)bmp->h;
    p.image = id;
    p.innerColor = p.outerColor = nvgRGBAf(1, 1, 1, std::clamp(opacity, 0.f, 1.f));
    nvgBeginPath(vg);
    nvgRect(vg, dest.x, dest.y, dest.w, dest.h);
    nvgFillPaint(vg, p);
    nvgFill(vg);
}
void GlTarget::sprites(ID2D1Bitmap1* bmp, const std::vector<Sprite>& s, bool nearest, int blend)
{
    if (s.empty()) return;
    const int id = imageOf(bmp, nearest ? NVG_IMAGE_NEAREST : 0);
    if (!id) return;
    setup({}, false, blend);
    std::vector<NVGvertex> v;
    v.reserve(s.size() * 6);
    std::vector<float> c;
    c.reserve(s.size() * 24);
    const float iw = 1.f / (float)bmp->w, ih = 1.f / (float)bmp->h;
    for (auto& k : s) {
        if (k.colour.a <= 0) continue;
        const float x0 = k.dest.x, y0 = k.dest.y, x1 = x0 + k.dest.w, y1 = y0 + k.dest.h;
        const float u0 = k.src.x * iw, v0 = k.src.y * ih, u1 = (k.src.x + k.src.w) * iw, v1 = (k.src.y + k.src.h) * ih;
        // (each corner on a pixel's edge by Direct2D's rule - a pixel is the sprite's when its centre is inside: its batches are
        //  aliased, and a supersampled target would otherwise give the grains soft edges, a pixel wider than on Windows)
        auto edge = [](float p) { return std::ceil(p - .5f); };
        auto at = [&](float x, float y, float u, float vv) {
            v.push_back({ edge(k.xf.a * x + k.xf.c * y + k.xf.tx), edge(k.xf.b * x + k.xf.d * y + k.xf.ty), u, vv });
            c.insert(c.end(), { k.colour.r * k.colour.a, k.colour.g * k.colour.a, k.colour.b * k.colour.a, k.colour.a });
        };
        at(x0, y0, u0, v0);
        at(x1, y0, u1, v0);
        at(x1, y1, u1, v1);
        at(x0, y0, u0, v0);
        at(x1, y1, u1, v1);
        at(x0, y1, u0, v1);
    }
    nvgSprites(vg, id, v.data(), c.data(), (int)v.size());
}

// ---- layers -----------------------------------------------------------------------------------------------------------------
void GlTarget::pushLayer(const Path* mask, const Rect* bounds, float opacity)
{
    flush();   // (what was drawn so far, into the target below)
    Layer l;
    Rect area = clipBounds();   // (its texture as big as what it can show: the clips, the mask's and the bounds' boxes)
    if (mask && mask->count) {   // (the mask kept: the caller's path goes before the layer is popped)
        l.maskOps.assign(mask->ops, mask->ops + mask->count);
        l.maskPts.assign(mask->pts, mask->pts + 2 * pointsOf(*mask));
        area = intersection(area, boxOf(*mask));
    }
    l.bounded = bounds != nullptr;
    if (bounds) l.bounds = *bounds;
    l.opacity = std::clamp(opacity, 0.f, 1.f);
    if (bounds) area = intersection(area, *bounds);
    const int x0 = (int)std::floor(area.x), y0 = (int)std::floor(area.y), x1 = (int)std::ceil(area.x + area.w), y1 = (int)std::ceil(area.y + area.h);
    l.x = area.empty() ? 0 : x0;
    l.y = area.empty() ? 0 : y0;
    l.w = area.empty() ? 1 : std::max(1, x1 - x0);
    l.h = area.empty() ? 1 : std::max(1, y1 - y0);
    auto& free = pool[((uint64_t)l.w << 32) | (uint64_t)l.h];
    if (!free.empty()) {
        l.fb = free.back();
        free.pop_back();
    } else l.fb = makeFb(vg, l.w * ss, l.h * ss);   // (supersampled with its target)
    layers.push_back(std::move(l));
    segment();
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}
// a layer onto the one below: through its mask (anti-aliased), within its bounds and the clips, at its opacity
void GlTarget::composite(const Layer& l)
{
    setup({}, true, 0);
    NVGpaint p = nvgImagePattern(vg, (float)l.x, (float)l.y, (float)l.w, (float)l.h, 0, l.fb.image, l.opacity);
    if (l.bounded) nvgIntersectScissor(vg, l.bounds.x, l.bounds.y, l.bounds.w, l.bounds.h);
    if (!l.maskOps.empty()) addPath(vg, { l.maskOps.data(), l.maskOps.size(), l.maskPts.data() }, true);
    else {
        nvgBeginPath(vg);
        nvgRect(vg, (float)l.x, (float)l.y, (float)l.w, (float)l.h);
    }
    nvgFillPaint(vg, p);
    nvgFill(vg);
}
void GlTarget::popLayer()
{
    if (layers.empty()) return;
    flush();
    Layer l = std::move(layers.back());
    layers.pop_back();
    segment();
    composite(l);
    flush();   // (its framebuffer back to the pool once this is drawn: flushed now)
    segment();
    pool[((uint64_t)l.w << 32) | (uint64_t)l.h].push_back(l.fb);
}

void GlTarget::bitmapGone(ID2D1Bitmap1* b)   // (its key: its address in the low 56 bits - a user-space one fits - the flags above)
{
    for (auto it = images.begin(); it != images.end();)
        if ((it->first & 0x00ffffffffffffffull) == (uint64_t)(uintptr_t)b) {
            if (inFrame) dead.push_back(it->second.id);
            else nvgDeleteImage(vg, it->second.id);
            it = images.erase(it);
        } else ++it;
}
void GlTarget::rampGone(const ID2D1GradientStopCollection* s)
{
    const auto it = ramps.find(s);
    if (it == ramps.end()) return;
    for (int id : { it->second.linear, it->second.radial })
        if (id) {
            if (inFrame) dead.push_back(id);
            else nvgDeleteImage(vg, id);
        }
    ramps.erase(it);
}
}

Target* create(HWND window, unsigned width, unsigned height)
{
    if (!mode() || !window || gSurfaceFailed) return nullptr;
    Device* d = device(window->waylandDisplay());
    if (!d) return nullptr;
    NVGcontext* vg = nvgCreateGLES3(NVG_ANTIALIAS | NVG_FLIP_Y);
    if (!vg) {
        say("NanoVG's OpenGL ES 3 renderer does not start");
        return nullptr;
    }
    auto* t = new GlTarget(*d, window, vg, nullptr);
    gTargets.insert(t);
    if (!t->make(width, height)) {
        say("no framebuffer for the frame");
        delete t;
        return nullptr;
    }
    return t;
}
bool alive(Target* t) { return t && gTargets.count(static_cast<GlTarget*>(t)) > 0; }
void bitmapGone(ID2D1Bitmap1* b)
{
    if (gExiting) return;
    if (auto* sub = static_cast<GlTarget*>((Target*)b->gpu); sub && (sub->isSub() || !sub->live()) && !gTargets.count(sub)) {
        delete sub;
        b->gpu = nullptr;
    }   // (a bitmap target's own)
    for (GlTarget* t : gTargets) t->bitmapGone(b);
}
void rampGone(const ID2D1GradientStopCollection* s)
{
    if (gExiting) return;
    for (GlTarget* t : gTargets) t->rampGone(s);
}
}
