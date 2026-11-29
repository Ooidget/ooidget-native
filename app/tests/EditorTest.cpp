// The app's chapter text (markdown_area) drawn as a window draws it, offscreen: headless windows, nothing shown.
// - Clicked into, it is edited where it is: the focused frame is the unfocused one but for the caret - one copy of the
//   text, its lines where they were (the area once drew a one-line edit band over a second, wrapped copy, and when the
//   core's input wrapped too, both copies showed, at two line heights).
// - A chapter taller than the GPU's largest picture (4096 px) is drawn on the graphics card as on the CPU (the area once
//   drew the whole chapter as one wrapped text, a picture as tall as the chapter, which the card's path dropped: a blank
//   chapter). Linux only, and skipped without a GPU.
// - The wheel scrolls the chapter, by the height the core writes back.
// - Focused by the keyboard (Tab), the text shows a focus ring round its column; clicked into, none.
// - Its Markdown is decorated (markdown_decorate.js, run by the core: no script error, a heading's line higher),
//   and edited it stays the source: typed into, copied to the clipboard - a fake one - and written to the state as it is.
// - Lines made to be slow are decorated within the core's budget for a call.
// - A fence typed at a chapter's top turns every line below into code, carried down over frames, as a chapter opened
//   with it; taken out again, they are as before.
// The window's messages (SendMessageW, WM_*, MAKELPARAM, GetDpiForWindow, VK_TAB) are Win32's - <windows.h> on Windows,
// ooidget-native's compat layer (through App.h) on Linux and macOS -, so this builds wherever ooidget_app does.
#include "App.h"
#include "ooidget_app.h"
#if defined(__linux__)
#include "../compat/d2dshim_gl.h"
#include "OffscreenWindow.h"   // (ooidget-native's tests: a window with no display, its frames drawn on the card)
#endif
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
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

std::string readText(const char* path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// paragraphs of prose, each wrapping to a few lines in the area's 720-unit column, a blank line between them
std::string chapter(int paragraphs)
{
    std::string text;
    for (int p = 0; p < paragraphs; ++p) {
        if (p) text += "\n\n";
        text += "Paragraph " + std::to_string(p + 1) + ": ";
        for (int s = 0; s < 4; ++s) text += "The member initializer list runs before the constructor body, so use it rather than assigning. ";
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

constexpr int kChapterW = 940, kChapterH = 680;   // (its design size)

// where the chapter's design place x, y is in a window of its design size: the host fits a root with no minSize inside
// the frame, a twentieth of it left on each side
constexpr float kFit = .9f;
float windowX(float x) { return kChapterW * (1 - kFit) / 2 + kFit * x; }
float windowY(float y) { return kChapterH * (1 - kFit) / 2 + kFit * y; }

// a press and release at x, y in the window, as the window system sends them (pixels at the window's scale)
void click(OoWindow* window, float x, float y)
{
    const float s = GetDpiForWindow(window->hwnd) / 96.f;
    const LPARAM at = MAKELPARAM((int)(x * s + .5f), (int)(y * s + .5f));
    for (const UINT m : { (UINT)WM_MOUSEMOVE, (UINT)WM_LBUTTONDOWN, (UINT)WM_LBUTTONUP }) SendMessageW(window->hwnd, m, 0, at);
}

// a chapter (chapter_editor: its heading over its text, the area, kAreaTop down) of text, untitled
constexpr float kAreaTop = 104;
OoWindow* chapterOf(OoApp* app, const std::string& bundle, int w, int h, const std::string& text)
{
    OoWindow* window = oo_window_new_headless(app, w, h, bundle.c_str(), "chapter_editor");
    check(window != nullptr, "a headless chapter");
    if (window) check(oo_window_set_state(window, nlohmann::json{ { "text", text } }.dump().c_str()), "the chapter's text");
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
    constexpr int kW = kChapterW, kH = kChapterH;
    OoWindow* window = chapterOf(app, bundle, kW, kH, chapter(6));
    if (!window) return;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kW, kH, 96)) return check(false, "an offscreen canvas");
    const Frame before = drawn(window, canvas);
    constexpr float kPitch = 28.5f, kColumnX = 147, kLineTop = kAreaTop + 8 + kPitch;   // (the column's left at this width; its second line)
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

// Tab to the text (its heading's title field comes after it): a ring round the column - a change across most of the
// area, not a caret's mark.
void keyboardFocusRing(OoApp* app, const std::string& bundle)
{
    OoWindow* window = chapterOf(app, bundle, kChapterW, kChapterH, chapter(6));
    if (!window) return;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kChapterW, kChapterH, 96)) return check(false, "an offscreen canvas");
    const Frame unfocused = drawn(window, canvas);
    window->host.key(VK_TAB, false, false);
    const Changes ring = changesBetween(unfocused, drawn(window, canvas));
    std::printf("focused by Tab: %zu pixels changed, within x %u..%u, y %u..%u\n", ring.count, ring.x0, ring.x1, ring.y0, ring.y1);
    check(ring.count > 0 && ring.x1 - ring.x0 > kChapterW / 2 && ring.y1 - ring.y0 > kChapterH / 2, "focused by Tab, a ring round the text");
    oo_window_close(window);
}

// The wheel over a chapter longer than the window scrolls it (the core writes the text's height, which bounds the
// scroll), and back again to where it was.
void wheelScrolls(OoApp* app, const std::string& bundle)
{
    OoWindow* window = chapterOf(app, bundle, kChapterW, kChapterH, chapter(40));
    if (!window) return;
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kChapterW, kChapterH, 96)) return check(false, "an offscreen canvas");
    const Frame top = drawn(window, canvas);
    const float x = 110 + 200, y = kAreaTop + 200;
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

// the height the area (markdown_area, its root here) gives text, as the core writes it back; the core's error, none
float heightOf(OoApp* app, const std::string& bundle, const std::string& text)
{
    OoWindow* window = oo_window_new_headless(app, kChapterW, kChapterH, bundle.c_str(), "markdown_area");
    if (!window) return check(false, "a headless area"), 0.f;
    check(oo_window_set_state(window, nlohmann::json{ { "text", text } }.dump().c_str()), "the area's text");
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kChapterW, kChapterH, 96)) return check(false, "an offscreen canvas"), 0.f;
    drawn(window, canvas);
    if (!window->host.error.empty()) std::fprintf(stderr, "the core: %s\n", window->host.error.c_str());
    check(window->host.error.empty(), "the decorator runs without an error");
    const nlohmann::json height = member(window, "textHeight");
    oo_window_close(window);
    return height.is_number() ? height.get<float>() : 0.f;
}

void decoratedSource(OoApp* app, const std::string& bundle)
{
    const std::string text = "# Title\n\nSome *old*, **bold** and `code` with a [link](https://x.org).\n\n```cpp\nint a;\n```\n\n"
                             "- one\n- two\n\n> said\n\n![A map](map.png)\n\n| a | b |";
    const float styled = heightOf(app, bundle, "# Title"), plain = heightOf(app, bundle, "Title");
    std::printf("decorated: a heading %.1f high, a line %.1f\n", styled, plain);
    check(plain > 0 && styled > plain * 1.2f, "a heading's line is higher than a line of text");
    heightOf(app, bundle, text);

    OoWindow* window = chapterOf(app, bundle, kChapterW, kChapterH, text);
    if (!window) return;
    std::string clip;
    window->clipboard = { [&] { return clip; },
                          [&](const std::string& t) {
                              clip = t;
                              return true;
                          } };   // (never the desktop's)
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialiseOffscreen(kChapterW, kChapterH, 96)) return check(false, "an offscreen canvas");
    drawn(window, canvas);
    click(window, windowX(147 + 20), windowY(kAreaTop + 8 + 20));   // (into the heading)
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

// Lines of 2000 units made to be slow, or dense in spans (four times the longest line of the books at hand): decorated
// within the core's budget for a call (some 50 ms in its engine; past it, "script budget exceeded") and its other limits.
void longLinesWithinBudget(OoApp* app, const std::string& bundle)
{
    for (const std::string unit : { "*a ", "[a](", "`", "> ", "- ", "**a** ", "![a", "<a:b> ", "word " }) {
        std::string line;
        while (line.size() < 2000) line += unit;
        std::printf("a slow line of %-8s: ", ("\"" + unit + "\"").c_str());
        std::printf("%.0f high\n", heightOf(app, bundle, line));
    }
}

// frames drawn until the chapter's height stays: a state change is carried down a few paragraphs a frame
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
    e.window = oo_window_new_headless(app, kChapterW, kAreaH, bundle.c_str(), "markdown_area");
    check(e.window && oo_window_set_state(e.window, nlohmann::json{ { "text", text } }.dump().c_str()), "an area to edit");
    app->prepare(*e.canvas);
    check(e.canvas->initialiseOffscreen(kChapterW, kAreaH, 96), "an offscreen canvas");
    settledHeight(e.window, *e.canvas);
    click(e.window, windowX(147 + 20), kAreaH * (1 - kFit) / 2 + kFit * (8 + 8));   // (8 of room above the text)
    check(e.window->host.editing(), "the first line clicked into");
    e.window->host.key(VK_HOME, false, true);
    e.window->host.key(VK_END, false, false);
    e.height = settledHeight(e.window, *e.canvas);
    return e;
}

void fenceCarriedDown(OoApp* app, const std::string& bundle)
{
    std::string below;
    for (int k = 0; k < 150; ++k) below += "\n## Heading *" + std::to_string(k) + "*";   // (more than the core asks in one update)
    Edited typed = editedArea(app, bundle, below);
    const float before = typed.height;
    for (int k = 0; k < 3; ++k) typed.window->host.character(L'`');
    const float open = settledHeight(typed.window, *typed.canvas);
    Edited opened = editedArea(app, bundle, "```" + below);
    std::printf("a fence typed at the top: %.0f high before, %.0f with it, %.0f opened with it\n", before, open, opened.height);
    check(open < before * .7f, "the headings below the fence are code, smaller");
    check(open == opened.height, "carried down to the end: as the chapter opened with the fence");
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

// A chapter over 4096 px tall at a scale of 2 drawn on the card: its text there, as on the CPU.
void longChapterOnCard(OoApp* app, const std::string& bundle)
{
    if (!onCard()) return (void)std::printf("long chapter on the card: skipped (no GPU)\n");
    constexpr int kW = kChapterW, kH = kChapterH;
    constexpr float kDpi = 192;   // (a scale of 2, the desktop's where the chapter came up blank)
    const unsigned pw = (unsigned)(kW * kDpi / 96), ph = (unsigned)(kH * kDpi / 96);
    const std::string text = chapter(80);   // (about 400 lines: over 8000 units)
    OoWindow* onGpu = chapterOf(app, bundle, kW, kH, text);
    OoWindow* onCpu = chapterOf(app, bundle, kW, kH, text);
    if (!onGpu || !onCpu) return;
    offscreen::OffscreenWindow surface(pw, ph);
    ooidget_ui::Canvas gpu, cpu;
    app->prepare(gpu);
    app->prepare(cpu);
    gpu.forcedDpi = kDpi;
    if (!gpu.initialise(&surface) || !cpu.initialiseOffscreen(pw, ph, kDpi)) return check(false, "the card's canvas and the CPU's");
    const size_t card = inkPixels(drawn(onGpu, gpu)), cairo = inkPixels(drawn(onCpu, cpu));
    std::printf("long chapter on the card: %zu text pixels, %zu on the CPU\n", card, cairo);
    check(cairo > 10000, "the chapter's text drawn on the CPU");
    check(card * 10 >= cairo * 9, "and on the card");
    oo_window_close(onGpu);
    oo_window_close(onCpu);
}
#endif
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    if (!app) return 1;
    // (every face the chapter is set in, as the app adds them: a family left out is looked for among the system's at each
    //  measure, minutes in all)
    for (const auto& [family, file] : { std::pair{ "Inter", "InterVariable.ttf" },
                                        { "Source Serif 4", "SourceSerif4Variable-Roman.ttf" },
                                        { "Source Serif 4 Italic", "SourceSerif4Variable-Italic.ttf" },
                                        { "JetBrains Mono", "JetBrainsMono-Regular.ttf" },
                                        { "JetBrains Mono Italic", "JetBrainsMono-Italic.ttf" } })
        check(oo_app_add_font_face(app, family, (std::string(OOIDGET_APP_BOOK_FONTS "/") + file).c_str()), "a face of the editor's");
    const std::string bundle = readText(OOIDGET_APP_BUNDLE);
    editedInPlace(app, bundle);
    wheelScrolls(app, bundle);
    keyboardFocusRing(app, bundle);
    decoratedSource(app, bundle);
    longLinesWithinBudget(app, bundle);
    fenceCarriedDown(app, bundle);
#if defined(__linux__)
    longChapterOnCard(app, bundle);
#endif
    oo_app_free(app);
    if (!failures) std::printf("editor: all passed\n");
    return failures ? 1 : 0;
}
