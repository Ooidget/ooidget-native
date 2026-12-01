// A decorated multi-line input (the fixtures' area) drawn as a window draws it, offscreen: headless windows, nothing shown.
// - Clicked into, it is edited where it is: the focused frame is the unfocused one but for the caret - one copy of the
//   text, its lines where they were.
// - A text taller than the GPU's largest picture (4096 px) is drawn on the graphics card as on the CPU. Linux only, and
//   skipped without a GPU.
// - The wheel scrolls the text, by the height the core writes back.
// - Focused by the keyboard (Tab), the text shows a focus ring round its column; clicked into, none.
// - It is decorated (decorate.js, run by the core: no script error, a heading's line higher), and edited it stays the
//   source: typed into, copied to the clipboard - a fake one - and written to the state as it is.
// - A fence typed at the top turns every line below into code, carried down over frames, as a text opened with it; taken
//   out again, they are as before.
// - A drawing the host gives (a state patch's "#boxes") is drawn in its span's place, kept out of the window's state,
//   until the host removes it.
// The window's messages (SendMessageW, WM_*, MAKELPARAM, GetDpiForWindow, VK_TAB) are Win32's - <windows.h> on Windows,
// ooidget-native's compat layer (through App.h) on Linux and macOS -, so this builds wherever ooidget_app does.
#include "App.h"
#include "Fixtures.h"
#include "ooidget_app.h"
#if defined(__linux__)
#include "../compat/d2dshim_gl.h"
#include "OffscreenWindow.h"   // (the library's tests: a window with no display, its frames drawn on the card)
#endif
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s - %s\n", what, oo_app_last_error());
        ++failures;
    }
}

// paragraphs of prose, each wrapping to a few lines in the area's 720-unit column, a blank line between them
std::string prose(int paragraphs)
{
    std::string text;
    for (int p = 0; p < paragraphs; ++p) {
        if (p) text += "\n\n";
        text += "Paragraph " + std::to_string(p + 1) + ": ";
        for (int s = 0; s < 4; ++s) text += "The boats came in slowly over the grey water, and the nets were hung along the wall to dry. ";
    }
    return text;
}

struct Frame {
    std::vector<uint32_t> px;
    unsigned w = 0, h = 0;
};

// the window's root drawn on canvas twice (laid out and measured, then settled, as a window's first frames are); the second
Frame drawn(OoWindow* window, ooidget_ui::Canvas& canvas)
{
    for (int pass = 0; pass < 2; ++pass) {
        canvas.captureNext = pass == 1;
        canvas.begin();
        window->host.draw(canvas, window->document.widget(), window->area(), window->document.resolver());
        canvas.end();
    }
    return { canvas.captured, canvas.capturedW, canvas.capturedH };
}

constexpr int kW = 940, kH = 680;   // (its design size)

// where the area's design place x, y is in a window of its design size: the host fits a root with no minSize inside
// the frame, a twentieth of it left on each side
constexpr float kFit = .9f;
float windowX(float x) { return kW * (1 - kFit) / 2 + kFit * x; }
float windowY(float y) { return kH * (1 - kFit) / 2 + kFit * y; }

// a press and release at x, y in the window, as the window system sends them (pixels at the window's scale)
void click(OoWindow* window, float x, float y)
{
    const float s = GetDpiForWindow(window->hwnd) / 96.f;
    const LPARAM at = MAKELPARAM((int)(x * s + .5f), (int)(y * s + .5f));
    for (const UINT m : { (UINT)WM_MOUSEMOVE, (UINT)WM_LBUTTONDOWN, (UINT)WM_LBUTTONUP }) SendMessageW(window->hwnd, m, 0, at);
}

constexpr float kColumnX = 110, kTop = 8;   // (the column's left at the design width, and the text's top: area.json)
OoWindow* areaOf(OoApp* app, const std::string& bundle, int w, int h, const std::string& text)
{
    OoWindow* window = oo_window_new_headless(app, w, h, bundle.c_str(), "area");
    check(window != nullptr, "a headless area");
    if (window) check(oo_window_set_state(window, nlohmann::json{ { "text", text } }.dump().c_str()), "the area's text");
    return window;
}

// the changed pixels' count and bounds, a box left out (x0, y0, x1, y1: in pixels, inclusive; none: an empty box)
struct Changes {
    size_t count = 0;
    unsigned x0 = ~0u, y0 = ~0u, x1 = 0, y1 = 0;
};
Changes changesBetween(const Frame& a, const Frame& b, const unsigned (&out)[4] = { 1, 1, 0, 0 })
{
    Changes c;
    for (unsigned y = 0; y < a.h; ++y)
        for (unsigned x = 0; x < a.w; ++x) {
            const bool masked = x >= out[0] && x <= out[2] && y >= out[1] && y <= out[3];
            if (masked || a.px[(size_t)y * a.w + x] == b.px[(size_t)y * a.w + x]) continue;
            ++c.count;
            c.x0 = std::min(c.x0, x), c.x1 = std::max(c.x1, x), c.y0 = std::min(c.y0, y), c.y1 = std::max(c.y1, y);
        }
    return c;
}

// The area clicked into: edited, and drawn as before but for the caret. The caret's place - the clicked line, near the
// click - is left out of the comparison, so the check holds whether the caret is in its blink's shown phase or not.
void editedInPlace(OoApp* app, const std::string& bundle)
{
    OoWindow* window = areaOf(app, bundle, kW, kH, prose(6));
    if (!window) return;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kW, kH, 96)) return check(false, "an offscreen canvas");
    const Frame before = drawn(window, canvas);
    constexpr float kPitch = 28.5f, kLineTop = kTop + kPitch;   // (the second line)
    const float x = windowX(kColumnX + 200);
    click(window, x, windowY(kLineTop + kPitch / 2));
    const Frame after = drawn(window, canvas);
    check(window->host.editing(), "a click edits the text");
    check(before.w == kW && after.w == kW && before.px.size() == after.px.size(), "the frames drawn");
    constexpr float kReach = 10;   // (the caret goes to the nearest place between characters: within a glyph of the click)
    const unsigned caret[4] = { (unsigned)(x - kReach), (unsigned)windowY(kLineTop), (unsigned)(x + kReach), (unsigned)windowY(kLineTop + kPitch) };
    const Changes elsewhere = changesBetween(before, after, caret), all = changesBetween(before, after);
    std::printf("edited in place: %zu pixels changed, %zu of them outside the caret's place\n", all.count, elsewhere.count);
    check(elsewhere.count == 0, "focused by a click, only the caret drawn anew: one copy of the text, where it was, and no ring");
    oo_window_close(window);
}

// Tab to the text: a ring round the column - a change across most of the
// area, not a caret's mark.
void keyboardFocusRing(OoApp* app, const std::string& bundle)
{
    OoWindow* window = areaOf(app, bundle, kW, kH, prose(6));
    if (!window) return;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kW, kH, 96)) return check(false, "an offscreen canvas");
    const Frame unfocused = drawn(window, canvas);
    window->host.key(VK_TAB, false, false);
    const Changes ring = changesBetween(unfocused, drawn(window, canvas));
    std::printf("focused by Tab: %zu pixels changed, within x %u..%u, y %u..%u\n", ring.count, ring.x0, ring.x1, ring.y0, ring.y1);
    check(ring.count > 0 && ring.x1 - ring.x0 > kW / 2 && ring.y1 - ring.y0 > kH / 2, "focused by Tab, a ring round the text");
    oo_window_close(window);
}

// The wheel over a text longer than the window scrolls it (the core writes the text's height, which bounds the
// scroll), and back again to where it was.
void wheelScrolls(OoApp* app, const std::string& bundle)
{
    OoWindow* window = areaOf(app, bundle, kW, kH, prose(40));
    if (!window) return;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kW, kH, 96)) return check(false, "an offscreen canvas");
    const Frame top = drawn(window, canvas);
    const float x = kColumnX + 200, y = 200;
    window->host.wheel(x, y, -1);
    const Frame down = drawn(window, canvas);
    window->host.wheel(x, y, 1);
    const Frame back = drawn(window, canvas);
    check(down.px != top.px, "the wheel scrolls the text");
    check(back.px == top.px, "and scrolls it back");
    oo_window_close(window);
}

// a state member of the window's root
nlohmann::json member(OoWindow* window, const char* key)
{
    const nlohmann::json state = nlohmann::json::parse(oo_window_state(window), nullptr, false);
    return state.is_object() && state.contains(key) ? state[key] : nlohmann::json();
}

// the height the area gives text, as the core writes it back; the core's error, none
float heightOf(OoApp* app, const std::string& bundle, const std::string& text)
{
    OoWindow* window = areaOf(app, bundle, kW, kH, text);
    if (!window) return 0.f;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kW, kH, 96)) return check(false, "an offscreen canvas"), 0.f;
    drawn(window, canvas);
    if (!window->host.error.empty()) std::fprintf(stderr, "the core: %s\n", window->host.error.c_str());
    check(window->host.error.empty(), "the decorator runs without an error");
    const nlohmann::json height = member(window, "textHeight");
    oo_window_close(window);
    return height.is_number() ? height.get<float>() : 0.f;
}

void decoratedSource(OoApp* app, const std::string& bundle)
{
    const std::string text = "# Title\n\nSome plain words under it.\n\n```\nint a;\n```\n\nAnd more.";
    const float styled = heightOf(app, bundle, "# Title"), plain = heightOf(app, bundle, "Title");
    std::printf("decorated: a heading %.1f high, a line %.1f\n", styled, plain);
    check(plain > 0 && styled > plain * 1.2f, "a heading's line is higher than a line of text");
    heightOf(app, bundle, text);

    OoWindow* window = areaOf(app, bundle, kW, kH, text);
    if (!window) return;
    std::string clip;
    window->clipboard = { [&] { return clip; },
                          [&](const std::string& t) {
                              clip = t;
                              return true;
                          } };   // (never the desktop's)
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kW, kH, 96)) return check(false, "an offscreen canvas");
    drawn(window, canvas);
    click(window, windowX(kColumnX + 20), windowY(kTop + 20));   // (into the heading)
    drawn(window, canvas);
    check(window->host.editing(), "the heading clicked into");
    window->host.key('A', false, true, false);
    window->host.key('C', false, true, false);
    check(clip == text, "all of it copied as its source, the hidden marks too");
    window->host.key(VK_END, false, true, false);
    for (const wchar_t c : std::wstring(L" **x**")) window->host.character(c);
    drawn(window, canvas);
    check(member(window, "text") == text + " **x**", "typed into, the text is the source");
    check(window->host.error.empty(), "no error while edited");
    oo_window_close(window);
}

// frames drawn until the text's height stays: a state change is carried down a few paragraphs a frame
float settledHeight(OoWindow* window, ooidget_ui::Canvas& canvas)
{
    float height = -1;
    for (int frame = 0; frame < 40; ++frame) {
        drawn(window, canvas);
        const float now = member(window, "textHeight").get<float>();
        if (now == height) break;
        height = now;
    }
    return height;
}

constexpr int kAreaH = 600;   // (the area's design height)

// the height of text's area edited with the caret at its first line's end, the window left open
struct Edited {
    OoWindow* window = nullptr;
    std::unique_ptr<ooidget_ui::Canvas> canvas = std::make_unique<ooidget_ui::Canvas>();
    float height = 0;
};
Edited editedArea(OoApp* app, const std::string& bundle, const std::string& text)
{
    Edited e;
    e.window = areaOf(app, bundle, kW, kAreaH, text);
    app->prepare(*e.canvas);
    check(e.canvas->initialiseOffscreen(kW, kAreaH, 96), "an offscreen canvas");
    settledHeight(e.window, *e.canvas);
    click(e.window, windowX(kColumnX + 20), kAreaH * (1 - kFit) / 2 + kFit * (kTop + 8));
    check(e.window->host.editing(), "the first line clicked into");
    e.window->host.key(VK_HOME, false, true);
    e.window->host.key(VK_END, false, false);
    e.height = settledHeight(e.window, *e.canvas);
    return e;
}

void fenceCarriedDown(OoApp* app, const std::string& bundle)
{
    std::string below;
    for (int k = 0; k < 150; ++k) below += "\n## Heading " + std::to_string(k);   // (more than the core asks in one update)
    Edited typed = editedArea(app, bundle, below);
    const float before = typed.height;
    for (int k = 0; k < 3; ++k) typed.window->host.character(L'`');
    const float open = settledHeight(typed.window, *typed.canvas);
    Edited opened = editedArea(app, bundle, "```" + below);
    std::printf("a fence typed at the top: %.0f high before, %.0f with it, %.0f opened with it\n", before, open, opened.height);
    check(open < before * .7f, "the headings below the fence are code, smaller");
    check(open == opened.height, "carried down to the end: as the text opened with the fence");
    for (int k = 0; k < 3; ++k) typed.window->host.key(VK_BACK, false, false);
    check(settledHeight(typed.window, *typed.canvas) == before, "the fence taken out: the headings back as they were");
    check(typed.window->host.error.empty(), "no error while carried");
    oo_window_close(typed.window);
    oo_window_close(opened.window);
}

#if defined(__linux__)
bool onCard()   // (this machine's windows draw on the GPU)
{
    offscreen::OffscreenWindow probe(8, 8);
    return std::unique_ptr<d2dshim::gpu::Target>(d2dshim::gpu::create(&probe, 8, 8)) != nullptr;
}

// the page's pixels far from its colour - its heading's and its text's: the page the frame's commonest colour, and only
// the pixels within the page's bounds counted (the host may fit the root inside the frame, with a border round it)
size_t inkPixels(const Frame& f)
{
    std::unordered_map<uint32_t, size_t> counts;
    for (const uint32_t p : f.px) ++counts[p];
    const uint32_t page = std::ranges::max_element(counts, {}, &std::pair<const uint32_t, size_t>::second)->first;
    unsigned x0 = f.w, x1 = 0, y0 = f.h, y1 = 0;
    for (unsigned y = 0; y < f.h; ++y)
        for (unsigned x = 0; x < f.w; ++x)
            if (f.px[(size_t)y * f.w + x] == page) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    size_t ink = 0;
    for (unsigned y = y0; y <= y1 && y < f.h; ++y)
        for (unsigned x = x0; x <= x1; ++x) {
            const uint32_t p = f.px[(size_t)y * f.w + x];
            int d = 0;
            for (int s = 0; s < 24; s += 8) d = std::max(d, std::abs((int)((p >> s) & 255) - (int)((page >> s) & 255)));
            ink += d > 64;
        }
    return ink;
}

// A text over 4096 px tall at a scale of 2 drawn on the card: its text there, as on the CPU.
void longTextOnCard(OoApp* app, const std::string& bundle)
{
    if (!onCard()) return (void)std::printf("long text on the card: skipped (no GPU)\n");
    constexpr float kDpi = 192;   // (a scale of 2, a high-density desktop's)
    const unsigned pw = (unsigned)(kW * kDpi / 96), ph = (unsigned)(kH * kDpi / 96);
    const std::string text = prose(80);   // (some hundreds of lines: far over 4096 px)
    OoWindow* onGpu = areaOf(app, bundle, kW, kH, text);
    OoWindow* onCpu = areaOf(app, bundle, kW, kH, text);
    if (!onGpu || !onCpu) return;
    offscreen::OffscreenWindow surface(pw, ph);
    ooidget_ui::Canvas gpu, cpu;
    app->prepare(gpu);
    app->prepare(cpu);
    gpu.forcedDpi = kDpi;
    if (!gpu.initialise(&surface) || !cpu.initialiseOffscreen(pw, ph, kDpi)) return check(false, "the card's canvas and the CPU's");
    const size_t card = inkPixels(drawn(onGpu, gpu)), cairo = inkPixels(drawn(onCpu, cpu));
    std::printf("long text on the card: %zu text pixels, %zu on the CPU\n", card, cairo);
    check(cairo > 10000, "the text drawn on the CPU");
    check(card * 10 >= cairo * 9, "and on the card");
    oo_window_close(onGpu);
    oo_window_close(onCpu);
}
#endif
}

// the pixels of a frame that are the drawing's red
size_t reds(const Frame& f)
{
    return (size_t)std::count_if(f.px.begin(), f.px.end(), [](uint32_t p) { return (p & 0xffffff) == 0xff0000; });
}

// A drawing given before the window draws, then changed and removed, as an app gives a formula it typeset.
void hostDrawings(OoApp* app, const std::string& bundle)
{
    OoWindow* window = areaOf(app, bundle, kW, kH, "A [[x]] box\nand a line");
    if (!window) return;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kW, kH, 96)) return check(false, "an offscreen canvas");
    const Frame source = drawn(window, canvas);
    check(reds(source) == 0, "no drawing: the source");
    const char* box = R"({"#boxes":{"[[x]]":{"width":4,"ascent":2,"descent":0,"viewBox":[0,0,8,4],"svg":"<rect width='8' height='4' fill='#ff0000'/>"}}})";
    check(oo_window_set_state(window, box), "a drawing given");
    const Frame boxed = drawn(window, canvas);
    std::printf("host drawings: %zu pixels of the drawing\n", reds(boxed));
    check(reds(boxed) > 1000, "the drawing in its place");
    check(!nlohmann::json::parse(oo_window_state(window)).contains("#boxes"), "the drawings are no state");
    check(oo_window_set_state(window, R"({"#boxes":{"[[x]]":null}})"), "removed");
    check(drawn(window, canvas).px == source.px, "removed: the source again");
    oo_window_close(window);
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    if (!app) return 1;
    // (every face the area is set in: a family left out is looked for among the system's at each measure)
    check(oo_app_add_font_face(app, "Inter", OOIDGET_APP_FONT), "the text's face");
    check(oo_app_add_font_face(app, "Source Sans 3", OOIDGET_APP_TEST_FONTS "/SourceSans3.ttf"), "the code's face");
    const std::string bundle = fixtures::bundle();
    editedInPlace(app, bundle);
    wheelScrolls(app, bundle);
    keyboardFocusRing(app, bundle);
    decoratedSource(app, bundle);
    fenceCarriedDown(app, bundle);
    hostDrawings(app, bundle);
#if defined(__linux__)
    longTextOnCard(app, bundle);
#endif
    oo_app_free(app);
    if (!failures) std::printf("editor: all passed\n");
    return failures ? 1 : 0;
}
