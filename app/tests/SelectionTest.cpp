// The reader's text selected and copied through a window, as the window system delivers the input: a drag across two
// paragraphs selects from one into the other and Ctrl+C puts their text on the window's clipboard - here a fake one, so
// the desktop's clipboard is never touched -; a plain click and a drag on the page turn no page; the I-beam over the
// words, the arrow in the margin; a listing's Copy button sends copyCode, and oo_window_copy_text reaches the same
// clipboard; oo_window_selection and oo_window_select read and clear it. A headless window: nothing shown.
#include "App.h"
#include "ooidget_app.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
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

struct Heard {
    std::vector<std::string> commands;   // (method and params, as told)
    bool inHost = false;   // (the test inside a call into the host)
    bool reentered = false;   // (a command told while it was)
};
void command(void* ctx, const char* method, const char* params)
{
    auto& heard = *static_cast<Heard*>(ctx);
    heard.commands.push_back(std::string(method) + " " + params);
    if (heard.inHost && heard.commands.back().rfind("clipboardFailed ", 0) == 0) heard.reentered = true;
}

// a frame of the window's root, offscreen: laid out, so the pointer finds what is under it
void layOut(OoApp* app, OoWindow* window)
{
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    const Rect a = window->area();
    if (!canvas.initialiseOffscreen((unsigned)a.w, (unsigned)a.h, 96)) return check(false, "an offscreen canvas");
    for (int pass = 0; pass < 2; ++pass) {
        canvas.begin();
        window->host.draw(canvas, window->document.widget(), a, window->document.resolver());
        canvas.end();
    }
}

LPARAM at(OoWindow* window, float x, float y)
{
    const float s = GetDpiForWindow(window->hwnd) / 96.f;
    return MAKELPARAM((int)std::lround(x * s), (int)std::lround(y * s));
}
void send(OoWindow* window, UINT m, float x, float y) { SendMessageW(window->hwnd, m, 0, at(window, x, y)); }
void drag(OoWindow* window, float x0, float y0, float x1, float y1)
{
    send(window, WM_MOUSEMOVE, x0, y0);
    send(window, WM_LBUTTONDOWN, x0, y0);
    send(window, WM_MOUSEMOVE, (x0 + x1) / 2, (y0 + y1) / 2);
    send(window, WM_MOUSEMOVE, x1, y1);
    send(window, WM_LBUTTONUP, x1, y1);
}

// a page block's box in the window: its page_text child's (the reader's second child: "1.<block>")
struct Box {
    float x = 0, y = 0, w = 0, h = 0;
};
Box blockBox(OoWindow* window, int block)
{
    const auto boxes = window->host.boxes();
    const auto it = boxes.find("1." + std::to_string(block));
    if (it == boxes.end()) return {};
    return { (*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>(), (*it)[3].get<float>() };
}
bool turned(const Heard& heard)
{
    for (const auto& c : heard.commands)
        if (c.rfind("next ", 0) == 0 || c.rfind("prev ", 0) == 0 || c.rfind("page ", 0) == 0) return true;
    return false;
}
}

int main()
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    const std::string bundle = readText(OOIDGET_APP_BUNDLE), sample = readText(OOIDGET_APP_READER_SAMPLE);
    OoWindow* window = oo_window_new_headless(app, 1000, 900, bundle.c_str(), "reader");
    check(window != nullptr, "a headless reader");
    if (!window) return 1;
    std::string clip;
    bool takes = true;   // (the fake clipboard takes what it is given; false: it refuses, as a held one does)
    window->clipboard = { [&] { return clip; }, [&](const std::string& t) {
                             if (takes) clip = t;
                             return takes;
                         } };   // (never the desktop's)
    check(oo_window_set_state(window, sample.c_str()), "the reader's sample page");
    Heard heard;
    oo_window_on_command(window, command, &heard);
    layOut(app, window);

    // (block 0 and block 2 are paragraphs, 1 a heading between them; 10 a listing)
    const Box first = blockBox(window, 0), second = blockBox(window, 2), listing = blockBox(window, 10);
    check(first.w > 0 && second.w > 0 && listing.w > 0, "the page's text blocks laid out as children");
    send(window, WM_MOUSEMOVE, first.x + 30, first.y + first.h / 2);
    check(ooidget_app::cursorFor(window->host.cursor()) == IDC_IBEAM, "the I-beam over a paragraph's words");
    send(window, WM_MOUSEMOVE, 20, first.y + first.h / 2);
    check(ooidget_app::cursorFor(window->host.cursor()) == IDC_ARROW, "the arrow in the margin");

    // (to the middle of the second block's first line - the first block is one line high; the second is two, its own middle
    //  the boundary between them - and well past "Matei kept", wherever the face at hand ends those words)
    drag(window, first.x + 20, first.y + first.h / 2, second.x + 120, second.y + first.h / 2);
    layOut(app, window);
    const std::string selection = oo_window_selection(window);
    check(selection.find("\"anchor\"") != std::string::npos, "a drag across two paragraphs selects");
    check(!turned(heard), "a drag on the page turns no page");
    check(window->host.key('C', false, true, false), "Ctrl+C taken");
    check(clip.find("nobody argued with that.\n\nWhat the drovers carried\n\nMatei kept") != std::string::npos,
          "the copy: the first paragraph's end, the heading, the second's start - a blank line between blocks");
    std::printf("selection: copied %zu bytes: %.90s...\n", clip.size(), clip.c_str());

    check(oo_window_select(window, "null"), "the selection cleared");
    check(std::string(oo_window_selection(window)) == "null", "nothing selected once cleared");
    send(window, WM_MOUSEMOVE, first.x + 40, first.y + 5);
    send(window, WM_LBUTTONDOWN, first.x + 40, first.y + 5);
    send(window, WM_LBUTTONUP, first.x + 40, first.y + 5);
    check(!turned(heard), "a click on the page turns no page");

    // (the listing's Copy button: 6 in from its panel's top right, 24 square)
    const float bx = listing.x + listing.w - 6 - 12, by = listing.y + 6 + 12;
    heard.commands.clear();
    send(window, WM_MOUSEMOVE, bx, by);
    layOut(app, window);
    send(window, WM_LBUTTONDOWN, bx, by);
    send(window, WM_LBUTTONUP, bx, by);
    check(heard.commands.size() == 1 && heard.commands[0] == "copyCode {\"index\":10}", "the Copy button sends copyCode for its listing");
    check(!turned(heard), "the Copy button turns no page");
    check(oo_window_copy_text(window, "int main() {}\n"), "a command's copy");
    check(clip == "int main() {}\n", "oo_window_copy_text reaches the window's clipboard");

    // (a clipboard that refuses: the command's copy fails, and a selection's Ctrl+C is told to the app)
    takes = false;
    check(!oo_window_copy_text(window, "lost"), "a refused copy reported");
    heard.commands.clear();
    check(oo_window_select(window, R"({"anchor":{"path":"1.0","layer":0,"offset":0},"focus":{"path":"1.0","layer":0,"offset":6}})"), "a selection set");
    layOut(app, window);
    heard.inHost = true;
    window->host.key('C', false, true, false);
    heard.inHost = false;
    check(!heard.reentered && heard.commands.empty(), "a refused Ctrl+C not told from inside the host");
    app->runPosted();   // (the run loop's turn: what the window's posted message runs)
    check(heard.commands.size() == 1 && heard.commands[0].rfind("clipboardFailed ", 0) == 0, "a refused Ctrl+C told as clipboardFailed, from the loop");

    // (the contents opening: the page's blocks slide beside them over a motion, and rest there)
    layOut(app, window);
    const Box shut = blockBox(window, 0);
    check(oo_window_set_state(window, R"({"tocOpen":true})"), "the contents opened");
    layOut(app, window);
    std::this_thread::sleep_for(std::chrono::milliseconds(90));
    layOut(app, window);
    const Box sliding = blockBox(window, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    layOut(app, window);
    const Box open = blockBox(window, 0);
    check(shut.x < sliding.x && sliding.x < open.x, "the page slides as the contents open");
    check(open.x >= 300, "the page beside the contents, not under them");
    std::printf("contents: block x %.0f, %.0f, %.0f\n", shut.x, sliding.x, open.x);

    oo_window_close(window);
    oo_app_free(app);
    if (!failures) std::printf("selection: all passed\n");
    return failures ? 1 : 0;
}
