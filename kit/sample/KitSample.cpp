// A small frameless window made of the chrome kit: its header with the caption buttons, a toolbar of icon buttons in two
// groups (a separator between, a hatched spacer after - it drags the window), a stepper, the status bar. The window
// is the app's composition of kit components (one widget, its children); the host does what they ask: drag regions
// and edges by kit::hitTest, window.* by kit::apply, a button's cmd shown in the status bar.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include "Kit.h"

using namespace ooidget_ui;
using json = nlohmann::json;

namespace {
// Lucide's undo-2, redo-2, play, square, rotate-ccw (24 units)
json kApp = json::parse(R"({
  "sample": { "widget": {
    "size": [720, 420], "fit": true, "layers": [],
    "state": { "message": "Ready", "preset": "Init" },
    "children": [
      { "use": "chrome_window", "frame": { "l": 0, "t": 0, "r": 0, "b": 0 } },
      { "use": "chrome_header", "frame": { "l": 0, "t": 0, "r": 0, "h": 48 } },
      { "use": "kit_button", "x": 8, "y": 8, "props": { "icon": "M9 14 4 9l5-5M4 9h10.5a5.5 5.5 0 0 1 0 11H11", "cmd": "undo" } },
      { "use": "kit_button", "x": 46, "y": 8, "props": { "icon": "m15 14 5-5-5-5M20 9H9.5a5.5 5.5 0 0 0 0 11H13", "cmd": "redo" } },
      { "use": "chrome_separator", "x": 86, "y": 0 },
      { "use": "kit_button", "x": 96, "y": 8, "props": { "icon": "M6 3l14 9-14 9V3z", "cmd": "play" } },
      { "use": "kit_button", "x": 134, "y": 8, "props": { "icon": "M5 5h14v14H5z", "cmd": "stop" } },
      { "use": "kit_button", "x": 172, "y": 8, "props": { "icon": "M3 12a9 9 0 1 0 9-9 9.75 9.75 0 0 0-6.74 2.74L3 8M3 3v5h5", "cmd": "reset" } },
      { "use": "chrome_separator", "x": 212, "y": 0 },
      { "use": "kit_stepper", "frame": { "l": 224, "t": 12, "w": 160, "h": 24 }, "bind": { "name": "preset" } },
      { "use": "chrome_hatch", "frame": { "l": 392, "t": 0, "r": 146, "h": 48 } },
      { "use": "chrome_status", "frame": { "l": 0, "b": 0, "r": 0, "h": 30 }, "bind": { "message": "message" }, "props": { "load": 0.35 } }
    ]
  } }
})");

Canvas canvas;
OoidgetHost host;
bool ready = false;
float scale(HWND w) { return GetDpiForWindow(w) / 96.f; }
POINT client(HWND w, LPARAM lp, bool screen)
{
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    if (screen) ScreenToClient(w, &p);
    return p;
}

void redrawIf(HWND w, bool changed)   // (the host's answer to a pointer event: true, it looks different)
{
    if (changed) InvalidateRect(w, nullptr, FALSE);
}
void fitZoomed(HWND w, LPARAM lp)   // (maximised: the client kept inside the monitor's work area)
{
    if (!IsZoomed(w)) return;
    auto* p = (NCCALCSIZE_PARAMS*)lp;
    MONITORINFO mi{ sizeof mi };
    GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi);
    p->rgrc[0] = mi.rcWork;
}
LRESULT hitTest(HWND w, LPARAM lp)
{
    const POINT p = client(w, lp, true);
    RECT rc;
    GetClientRect(w, &rc);
    const float s = scale(w);
    return kit::hitTest(host, p.x / s, p.y / s, rc.right / s, rc.bottom / s, IsZoomed(w));
}
void paint(HWND w)   // (the window's composition, its chrome told whether it is maximised)
{
    PAINTSTRUCT ps;
    BeginPaint(w, &ps);
    if (ready) {
        RECT rc;
        GetClientRect(w, &rc);
        const float s = scale(w);
        json& def = kApp["sample"]["widget"];
        def["children"][1]["props"] = { { "zoomed", (bool)IsZoomed(w) }, { "edge", !IsZoomed(w) } };
        def["children"][11]["props"]["edge"] = !IsZoomed(w);
        def["children"][0]["props"] = { { "edge", !IsZoomed(w) } };
        canvas.begin();
        host.draw(canvas, def, { 0, 0, rc.right / s, rc.bottom / s }, kit::resolver(&kApp));
        canvas.end();
    }
    EndPaint(w, &ps);
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_NCCALCSIZE:   // (no frame: the client is the whole window)
        if (wp) fitZoomed(w, lp);
        return wp ? 0 : DefWindowProcW(w, m, wp, lp);
    case WM_NCHITTEST: return hitTest(w, lp);
    case WM_SIZE:
        if (ready) canvas.resize(LOWORD(lp), HIWORD(lp));
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_PAINT: paint(w); return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, w, 0 };
        TrackMouseEvent(&t);
        const float s = scale(w);
        redrawIf(w, host.mouseMove(GET_X_LPARAM(lp) / s, GET_Y_LPARAM(lp) / s));
        return 0;
    }
    case WM_NCMOUSEMOVE:
    case WM_MOUSELEAVE: redrawIf(w, host.mouseMove(-1e6f, -1e6f)); return m == WM_NCMOUSEMOVE ? DefWindowProcW(w, m, wp, lp) : 0;
    case WM_LBUTTONDOWN: {
        SetCapture(w);
        const float s = scale(w);
        redrawIf(w, host.mouseDown(GET_X_LPARAM(lp) / s, GET_Y_LPARAM(lp) / s));
        return 0;
    }
    case WM_LBUTTONUP: {
        ReleaseCapture();
        const float s = scale(w);
        redrawIf(w, host.mouseUp(GET_X_LPARAM(lp) / s, GET_Y_LPARAM(lp) / s));
        return 0;
    }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"OoidgetKitSample";
    RegisterClassW(&wc);
    const HWND w = CreateWindowExW(0, wc.lpszClassName, L"Ooidget kit", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 720, 420, nullptr, nullptr, inst, nullptr);
    host.fillArea = true;
    host.onCommand = [w](const json& cmd) {
        if (kit::apply(w, cmd)) return;
        std::string what = cmd.value("method", std::string());
        if (what == "button") what = cmd["params"].value("cmd", std::string());
        host.state["message"] = "Pressed: " + what;
        InvalidateRect(w, nullptr, FALSE);
    };
    ready = canvas.initialise(w);
    SetWindowPos(w, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(w, show);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

#ifndef _WIN32
int main() { return wWinMain(nullptr, nullptr, nullptr, SW_SHOW); }   // (macOS: win32ui's windows - no WinMain there)
#endif
