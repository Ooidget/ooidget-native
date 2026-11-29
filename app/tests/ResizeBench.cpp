// A window's frames through a drag's sizes: the app's reader with a state (tools/bench_resize.sh writes one), drawn by one
// host on one canvas as a window draws it after each WM_SIZE - the canvas resized, then a frame. On Linux the canvas is
// the window's own GPU path (NanoVG on OpenGL ES 3, surfaceless EGL: nothing shown) unless OOIDGET_UI_GPU=0 (Cairo).
//   ooidget_app_resize_bench <state.json> <image root> [runs, 5] [turn states...]
// With turn states (book-bench --turns), then a still window's frames and each page turn's frame, at the first size.
// A line a sweep: its ms a step (the canvas resized, then a frame) and its worst step, as median (min-max) over the runs.
// tools/bench_resize.sh runs it.
#include "App.h"
#include "ooidget_app.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;

namespace {
// a window of w x h pixels that shows nothing: the canvas's swap chain on it, its frames drawn and dropped
struct OffscreenWindow final : HWND__ {
    unsigned w, h;
    OffscreenWindow(unsigned width, unsigned height) : w(width), h(height) {}
    unsigned pixelWidth() const override { return w; }
    unsigned pixelHeight() const override { return h; }
    void present(const uint32_t*, unsigned, unsigned, size_t) override {}
};

std::string readText(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

double since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

// "median (min-max)" of the runs' values
std::string spread(std::vector<double> v)
{
    std::sort(v.begin(), v.end());
    char text[64];
    std::snprintf(text, sizeof text, "%.2f (%.2f-%.2f)", v[v.size() / 2], v.front(), v.back());
    return text;
}

// The app's faces, as BookApp registers them: the bundle's fonts by family, the interface's (Inter) first
OoApp* bookApp(const nlohmann::json& bundle, const std::filesystem::path& ui, const char* images)
{
    OoApp* app = oo_app_new("book-resize-bench", (ui / "assets/fonts/InterVariable.ttf").string().c_str());
    if (!app) return nullptr;
    for (const auto& font : bundle.value("fonts", nlohmann::json::array())) oo_app_add_font_face(app, font.value("family", "").c_str(), (ui / font.value("src", "")).string().c_str());
    oo_app_set_image_root(app, images);
    return app;
}

struct Sweep {
    const char* name;
    int fromW, toW, fromH, toH;
};
// (tools/bench_resize.sh's sweeps, ResizeBenchmark.sweeps: 40 widths from 900 to 1600, the height kept, then growing, then 40 from 500 to 790)
constexpr Sweep kSweeps[] = { { "width", 900, 1600, 900, 900 }, { "width and height", 900, 1600, 760, 1000 }, { "narrow width", 500, 790, 900, 900 } };
constexpr int kSteps = 40;

// a still window's frames (nothing changed: what each frame costs while reading), then each turn's frame - the next
// page's state, then its first frame - and the frame after it, at the first sweep's size: median (min-max) of the runs
template <class Frame>
void stillAndTurns(ooidget_ui::Canvas& canvas, OffscreenWindow& window, const Frame& frame, ooidget_ui::OoidgetHost& host,
                   const std::vector<std::string>& turns, int runs)
{
    const int w = kSweeps[0].fromW, h = kSweeps[0].fromH;
    window.w = (unsigned)w;
    window.h = (unsigned)h;
    canvas.resize((unsigned)w, (unsigned)h);
    const nlohmann::json first = host.state;
    std::vector<nlohmann::json> states;
    for (const auto& path : turns) states.push_back(nlohmann::json::parse(readText(path)));
    std::vector<double> still, turn, after;
    for (int run = 0; run < runs; ++run) {
        host.state = first;
        for (int i = 0; i < 3; ++i) frame(w, h);
        auto t = Clock::now();
        for (int i = 0; i < kSteps; ++i) frame(w, h);
        still.push_back(since(t) / kSteps);
        double turned = 0, next = 0;
        for (const auto& state : states) {
            for (const auto& [k, v] : state.items()) host.state[k] = v;
            t = Clock::now();
            frame(w, h);
            turned += since(t);
            t = Clock::now();
            frame(w, h);
            next += since(t);
        }
        turn.push_back(turned / (double)states.size());
        after.push_back(next / (double)states.size());
    }
    std::printf("still: %s ms a frame; a page turn's frame %s ms, the frame after it %s ms (%zu turns, %d runs)\n", spread(still).c_str(),
                spread(turn).c_str(), spread(after).c_str(), states.size(), runs);
}
}

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <state.json> <image root> [runs] [turn states...]\n", argv[0]);
        return 2;
    }
    const std::filesystem::path ui = std::filesystem::path(OOIDGET_APP_BUNDLE).parent_path();
    const std::string bundleText = readText(OOIDGET_APP_BUNDLE);
    OoApp* app = bookApp(nlohmann::json::parse(bundleText), ui, argv[2]);
    if (!app) return std::fprintf(stderr, "no app: %s\n", oo_app_last_error()), 1;
    ooidget_app::Document document(bundleText.c_str(), "reader", app->imageRoot);
    document.themes = { "Mode/light" };
    ooidget_ui::OoidgetHost host;
    host.fillArea = true;   // (as a window's host: the root laid out at the window's size - not its design size, scaled)
    host.hostEnv = app->environment;
    document.adopt(host);
    host.state = nlohmann::json::parse(readText(argv[1]));
    OffscreenWindow none(kSweeps[0].fromW, kSweeps[0].fromH);
    ooidget_ui::Canvas canvas;
    app->prepare(canvas);
    if (!canvas.initialise(&none)) return std::fprintf(stderr, "no canvas\n"), 1;
    const auto frame = [&](int w, int h) {
        canvas.begin();
        host.draw(canvas, document.widget(), { 0, 0, (float)w, (float)h }, document.resolver());
        canvas.end();
    };
    for (int i = 0; i < 3; ++i) frame(kSweeps[0].fromW, kSweeps[0].fromH);   // (the first frames make the caches: left out)
    // (each sweep run `runs` times: a run's ms a step - the canvas resized, then a frame - and its worst step)
    const int runs = argc > 3 ? std::max(1, std::atoi(argv[3])) : 5;
    for (const Sweep& sweep : kSweeps) {
        std::vector<double> perStep, worst;
        for (int run = 0; run < runs; ++run) {
            double total = 0, most = 0;
            for (int i = 0; i < kSteps; ++i) {
                const int w = sweep.fromW + (sweep.toW - sweep.fromW) * i / (kSteps - 1);
                const int h = sweep.fromH + (sweep.toH - sweep.fromH) * i / (kSteps - 1);
                const auto t = Clock::now();
                none.w = (unsigned)w;
                none.h = (unsigned)h;
                canvas.resize((unsigned)w, (unsigned)h);
                frame(w, h);
                const double step = since(t);
                total += step;
                most = std::max(most, step);
            }
            perStep.push_back(total / kSteps);
            worst.push_back(most);
        }
        std::printf("sweep: %s (%d steps, %d runs): %s ms a step; worst step %s ms\n", sweep.name, kSteps, runs, spread(perStep).c_str(), spread(worst).c_str());
    }
    if (argc > 4) stillAndTurns(canvas, none, frame, host, std::vector<std::string>(argv + 4, argv + argc), runs);
    oo_app_free(app);
    return 0;
}
