// An edited text layer's caret, drawn by the canvas where its text is drawn (Core::textEditMarks over the canvas' own
// line layout, CanvasMeasure::stops): headless snapshots, no window. Left and right aligned, a click at either end puts the
// caret beside the text's ink there; a wrapped field ("wrap": true) - which the canvas draws as a paragraph, its own way
// - is edited with nothing drawn over it: its focused picture is the unfocused one, whatever its alignment.
#include "Canvas.h"
#include "Fixtures.h"
#include "ooidget_app.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s - %s\n", what, oo_app_last_error());
        ++failures;
    }
}

namespace fs = std::filesystem;
constexpr int kW = 300, kH = 44;
const fs::path kDir = fs::temp_directory_path() / ("ooidget-marks-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

// (a field of "aaaa aaaa" - letters of the x-height alone, so the caret is the one column as tall as the line - in its box
// [10, 10, 280, 24], aligned and wrapped as `extra` says)
std::string bundle(const std::string& extra)
{
    return R"J({"components":{"field":{"widget":{"size":[300,44],"focusable":true,"state":{"t":"aaaa aaaa"},"layers":[)J"
           R"J({"shape":"rect","box":[0,0,300,44],"effects":[{"type":"fill","color":"#ffffff"}]},)J"
           R"J({"text":"s.t","box":[10,10,280,24],"size":16,"color":"#000000")J" +
           extra + R"J(,"input":{"text":true,"live":true,"value":"s.t","commit":"({ t: v })"}}]}}}})J";
}

struct Picture {
    unsigned w = 0, h = 0;
    std::vector<uint32_t> px;
    bool dark(unsigned x, unsigned y) const
    {
        const uint32_t p = px[(size_t)y * w + x];
        return ((p >> 16 & 255) + (p >> 8 & 255) + (p & 255)) < 3 * 128;
    }
    // (the field's rows: how many in column x are dark)
    unsigned column(unsigned x) const
    {
        unsigned n = 0;
        for (unsigned y = 10; y < 34; ++y) n += dark(x, y);   // (the field's box: its rows)
        return n == 24 ? 0 : n;   // (a column dark all down is no ink: the snapshot's own edge)
    }
};

std::optional<Picture> shot(OoApp* app, const std::string& b, const char* input, const char* name)
{
    const std::string path = (kDir / name).string();
    if (!oo_snapshot_png_input(app, b.c_str(), "field", nullptr, nullptr, kW, kH, 1, input, path.c_str())) return std::nullopt;
    std::ifstream in(path, std::ios::binary);
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), {});
    auto image = ooidget_ui::decodedImage(bytes);
    if (!image) return std::nullopt;
    return Picture{ image->width, image->height, std::move(image->pixels) };
}

// (the text's ink: its leftmost and rightmost dark columns, unfocused)
std::pair<int, int> inkOf(const Picture& p)
{
    int l = -1, r = -1;
    for (unsigned x = 0; x < p.w; ++x)
        if (p.column(x)) {
            if (l < 0) l = (int)x;
            r = (int)x;
        }
    return { l, r };
}

// (the caret: the one column at least 14 rows dark - a letter here is some 9)
int caretOf(const Picture& p)
{
    int at = -1;
    for (unsigned x = 0; x < p.w; ++x)
        if (p.column(x) >= 14) at = (int)x;
    return at;
}

void caretBesideTheText(OoApp* app, const char* align)
{
    const std::string b = bundle(std::string(R"(,"align":")") + align + "\"");
    const auto still = shot(app, b, "[]", "still.png");
    check(still.has_value(), "the field unfocused");
    if (!still) return;
    const auto [left, right] = inkOf(*still);
    check(left >= 10 && right > left, "its text drawn");
    // the edit begun by a click in the field, the caret moved to the text's end, then to its start
    const auto atEnd = shot(app, b, R"J([{"click":[150,22]},"End"])J", "end.png");
    const int caretEnd = atEnd ? caretOf(*atEnd) : -1;
    const auto atStart = shot(app, b, R"J([{"click":[150,22]},"Home"])J", "start.png");
    const int caretStart = atStart ? caretOf(*atStart) : -1;
    std::printf("%s: text ink %d..%d, caret at its end %d, at its start %d\n", align, left, right, caretEnd, caretStart);
    check(caretEnd - right >= 0 && caretEnd - right <= 3, "the caret beside the text's end");
    check(left - caretStart >= 0 && left - caretStart <= 3, "the caret beside the text's start");
}

void wrappedFieldsAreLeftAsDrawn(OoApp* app)
{
    for (const char* align : { "left", "center", "right" }) {
        const std::string b = bundle(std::string(R"(,"wrap":true,"align":")") + align + "\"");
        const auto still = shot(app, b, "[]", "wrap-still.png");
        const auto edited = shot(app, b, R"([{"click":[20,22]}])", "wrap-edited.png");
        check(still && edited, "a wrapped field, unfocused and edited");
        // (the field's rows alike: below them the host shows the focus itself)
        bool same = still && edited;
        for (unsigned y = 10; same && y < 34; ++y)
            for (unsigned x = 0; same && x < still->w; ++x) same = still->px[(size_t)y * still->w + x] == edited->px[(size_t)y * edited->w + x];
        check(same, "a wrapped field edited: its rows as unfocused, no mark over them");
    }
}
}

int main()
{
    fs::create_directories(kDir);
    OoApp* app = oo_app_new("marks tests", OOIDGET_APP_FONT);
    check(app != nullptr, "an app");
    caretBesideTheText(app, "left");
    caretBesideTheText(app, "right");
    caretBesideTheText(app, "center");
    wrappedFieldsAreLeftAsDrawn(app);
    oo_app_free(app);
    fs::remove_all(kDir);
    if (!failures) std::printf("edit marks: all passed\n");
    return failures ? 1 : 0;
}
