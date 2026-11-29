// The app and its windows behind ooidget_app.h.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "Canvas.h"
#include "Document.h"
#include "OoidgetHost.h"
#include "PostQueue.h"
#include "RenderValues.h"
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

using ooidget::Rect;

namespace ooidget_app {
void setError(const std::string& what);
inline constexpr const wchar_t* kWindowClass = L"OoidgetAppWindow";
}

struct OoApp;

struct OoWindow {
    using json = nlohmann::json;
    OoApp* app = nullptr;
    HWND hwnd = nullptr;
    ooidget_app::Document document;
    ooidget_ui::Canvas canvas;
    ooidget_ui::OoidgetHost host;
    bool ready = false;
    UINT timerMs = 0;
    json seen = json::object();   // (the root's state as the app last heard it)
    void (*onCommand)(void*, const char*, const char*) = nullptr;
    void* onCommandContext = nullptr;
    void (*onChange)(void*, const char*) = nullptr;
    void* onChangeContext = nullptr;
    void (*onResize)(void*, float, float) = nullptr;
    void* onResizeContext = nullptr;
    void (*onClose)(void*) = nullptr;
    void* onCloseContext = nullptr;
    bool measures = false;   // (its canvas measures text: a shown window's, or a headless one's text-only canvas)

    OoWindow(OoApp* owner, ooidget_app::Document doc) : app(owner), document(std::move(doc)) {}
    static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp);
    Rect area() const;   // (the client, in DIPs)
    void command(const json& cmd);
    void afterInput(bool changed);

private:
    LRESULT message(UINT m, WPARAM wp, LPARAM lp);
    void destroyed();   // (WM_DESTROY: the app told, then no callback reaches it again)
    LRESULT frameMessage(UINT m, WPARAM wp, LPARAM lp);
    void paint();
    void reportChanges();
    bool pointer(UINT m, LPARAM lp);
    bool keyboard(UINT m, WPARAM wp);
    bool input(UINT m, WPARAM wp, LPARAM lp);   // (a pointer, wheel, key or focus message handled; false: not one)
    bool wheel(WPARAM wp, LPARAM lp);
};

struct OoApp {
    static OoApp* current;   // (the process's one: the canvas's assets read its UI face)
    std::string name, uiFont;   // (uiFont: the face's bytes)
    std::vector<std::wstring> fontFiles;
    std::filesystem::path imageRoot;
    nlohmann::json environment;   // (the system's, with the app's overrides: each host's env)
    std::vector<OoWindow*> windows;   // (shown, the UI thread's; postsLock guards it against post)

    OoApp(std::string appName, std::string font);
    void prepare(ooidget_ui::Canvas& canvas) const;   // (the app's faces on a new canvas)
    void addFontFile(std::wstring path);
    void addFontFace(const std::string& family, const std::string& path);
    ooidget_ui::Canvas& textCanvas();   // (text measured with the app's faces, no window: made on first use and after a face is added)
    void opened(OoWindow* window);
    void closed(OoWindow* window);
    // a destroyed window (WM_NCDESTROY), freed by sweep: not at once, as code still on the stack (a click that closed
    // it) may touch it after DestroyWindow returns
    void bury(OoWindow* window);
    void sweep();   // (where no window's procedure is running: the run loop between messages, the app's end)
    bool post(std::function<void()> work);   // (any thread)
    void runPosted();

private:
    std::mutex postsLock;   // (guards windows against post)
    ooidget_app::PostQueue posted;
    std::vector<std::pair<std::wstring, std::string>> fontAliases;
    std::vector<std::unique_ptr<OoWindow>> graveyard;
    std::unique_ptr<ooidget_ui::Canvas> measuring;
};

namespace ooidget_app {
// a face (a CSS font list, UTF-8) set on a canvas for a scope, put back however the scope ends, so a throw from the
// canvas cannot leave the next measure in this face; null or "" leaves the canvas's face as it is
struct FaceScope {
    ooidget_ui::Canvas& canvas;
    const bool set;
    FaceScope(ooidget_ui::Canvas& c, const char* face) : canvas(c), set(face && *face)
    {
        if (set) canvas.face(ooidget::render::wide(face));
    }
    ~FaceScope()
    {
        if (set) canvas.face({});
    }
    FaceScope(const FaceScope&) = delete;
    FaceScope& operator=(const FaceScope&) = delete;
};

// a component script's measure(text, size, family) on canvas c, as ooidget-core's Core gives it to scripts (Core.cpp, the
// Script's measure, over OoidgetHost's CanvasMeasure): the family set, each character's advance summed in order, the family put back
float scriptMeasure(ooidget_ui::Canvas& c, const char* family, float size, const char* text);
}
