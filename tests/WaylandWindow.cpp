// A window of Linux's window layer (compat/win32ui_wayland.cpp) to check it with, by hand or by a script driving a
// compositor: a text field (typed into; Ctrl+A, C, X, V through the clipboard) and a button counting its presses, drawn
// by the canvas - and what happens printed, a line each (stdout).
//   ooidget_ui_wayland_window              a toplevel window, its frame the compositor's
//   ooidget_ui_wayland_window --chrome     its own frame: rounded, a shadow around it (translucent), a caption to drag,
//                                          edges to resize by (WM_NCHITTEST), the compositor's frame asked away
//   ooidget_ui_wayland_window --top-bar    a layer surface along the top of the output, its height kept for itself
#include "TextField.h"
#include "win32ui_wayland.h"
#include <cstring>

using namespace ooidget_ui;

namespace {
Canvas canvas;
TextField field;
bool ready = false, chrome = false;
int presses = 0;
constexpr float kShadow = 16, kGrip = 6, kCaption = 36, kRadius = 10;   // (its own frame's: DIPs)
std::string utf8(const std::wstring& w)
{
    std::string s(w.size() * 4 + 1, '\0');
    s.resize((size_t)std::max(0, WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr)));
    return s;
}
void say(const char* what, const std::string& detail)
{
    std::printf("%s %s\n", what, detail.c_str());
    std::fflush(stdout);
}
float scale(HWND w) { return GetDpiForWindow(w) / 96.f; }
Rect client(HWND w)
{
    RECT rc;
    GetClientRect(w, &rc);
    return { 0, 0, rc.right / scale(w), rc.bottom / scale(w) };
}
float margin(HWND w) { return chrome && !IsZoomed(w) ? kShadow : 0; }
Rect frameBox(HWND w)   // (the visible frame: the client area less its shadow)
{
    const Rect c = client(w);
    const float m = margin(w);
    return { m, m, c.w - 2 * m, c.h - 2 * m };
}
Rect fieldBox(HWND w) { return { frameBox(w).x + 12, frameBox(w).y + (chrome ? kCaption + 8 : 8), 280, 28 }; }
Rect buttonBox(HWND w) { return { fieldBox(w).x + 292, fieldBox(w).y, 120, 28 }; }
bool inside(Rect r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
void frameChanged(HWND w)   // (its insets as its size and state are: none maximised)
{
    const float s = scale(w), m = margin(w) * s;
    win32ui::FrameInsets f;
    f.left = f.top = f.right = f.bottom = (int)m;
    f.grip = m > 0 ? (int)(kGrip * s) : 0;
    win32ui::setFrameInsets(w, f);
}
LRESULT hitTest(HWND w, LPARAM lp)   // (its own frame's parts: the grip around it, its caption)
{
    POINT p{ GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    ScreenToClient(w, &p);
    const float x = p.x / scale(w), y = p.y / scale(w);
    const Rect f = frameBox(w);
    const bool left = x < f.x, right = x >= f.x + f.w, top = y < f.y, bottom = y >= f.y + f.h;
    if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
    if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
    return y < f.y + kCaption ? HTCAPTION : HTCLIENT;
}
void paintFrame(HWND w)
{
    const Rect f = frameBox(w);
    const auto state = win32ui::windowState(w);
    canvas.clearTransparent();
    const float m = margin(w), r = IsZoomed(w) ? 0 : kRadius;
    for (float k = m; k > 0; k -= 2) canvas.fill({ f.x - k + 4, f.y - k + 6, f.w + 2 * k - 8, f.h + 2 * k - 8 }, 0x000000, .035f, r + k);   // (its shadow: soft, below it)
    canvas.fill(f, palette::flatBody, 1, r);
    canvas.fill({ f.x, f.y, f.w, kCaption }, state.activated ? 0x2a2930 : 0x1f1e24, 1, r);
    canvas.fill({ f.x, f.y + kCaption - r, f.w, r }, state.activated ? 0x2a2930 : 0x1f1e24);   // (the caption's lower corners square)
    canvas.text({ f.x, f.y, f.w, kCaption }, state.activated ? L"Ooidget chrome (active)" : L"Ooidget chrome", 13, state.activated ? 0xffffff : 0x9a99a0, false, true);
}

// what each message does (then the window drawn again)
void resized(HWND w, LPARAM lp)
{
    if (ready) canvas.resize(LOWORD(lp), HIWORD(lp));
    if (chrome) frameChanged(w);
    say("size", std::to_string(LOWORD(lp)) + "x" + std::to_string(HIWORD(lp)) + " at " + std::to_string(GetDpiForWindow(w)) + " dpi" + (IsZoomed(w) ? ", maximised" : ""));
}
void paint(HWND w)   // (its frame or a flat body, the field, the button)
{
    PAINTSTRUCT ps;
    BeginPaint(w, &ps);
    if (ready) {
        canvas.begin();
        if (chrome) paintFrame(w);
        else canvas.fill(client(w), palette::flatBody);
        paintTextField(canvas, fieldBox(w), field, L"Type here", field.focus);
        canvas.fill(buttonBox(w), presses ? palette::blueHot : palette::blue, 1, 6);
        canvas.text(buttonBox(w), presses ? L"Pressed " + std::to_wstring(presses) : L"Press me", 13, 0xffffff, false, true);
        canvas.end();
    }
    EndPaint(w, &ps);
}
void pressed(HWND w, LPARAM lp)   // (the field focused, or not; the button pressed)
{
    const float s = scale(w), x = GET_X_LPARAM(lp) / s, y = GET_Y_LPARAM(lp) / s;
    field.focus = inside(fieldBox(w), x, y);
    if (inside(buttonBox(w), x, y)) say("pressed", std::to_string(++presses));
}
void typed(WPARAM wp, const TextClipboard& clipboard)   // (Ctrl+C: what it copied)
{
    if (field.typed((wchar_t)wp, clipboard)) say("text", utf8(field.text));
    else if (wp == 3) say("copied", utf8(field.selection()));
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    const TextClipboard clipboard{ [w] { return clipboardText(w); }, [w](const std::wstring& t) { setClipboardText(w, t); } };
    switch (m) {
    case WM_NCHITTEST: return chrome ? hitTest(w, lp) : DefWindowProcW(w, m, wp, lp);
    case WM_SIZE:
        resized(w, lp);
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_ACTIVATE:
        say("active", wp == WA_INACTIVE ? "no" : "yes");
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_PAINT: paint(w); return 0;
    case WM_LBUTTONDOWN:
        pressed(w, lp);
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_CHAR:
        typed(wp, clipboard);
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_KEYDOWN:
        if (field.key((unsigned)wp, GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0)) say("text", utf8(field.text));
        InvalidateRect(w, nullptr, FALSE);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
}

int main(int argc, char** argv)
{
    const bool bar = argc > 1 && std::strcmp(argv[1], "--top-bar") == 0;
    chrome = argc > 1 && std::strcmp(argv[1], "--chrome") == 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW wc;
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = proc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"OoidgetWaylandWindow";
    RegisterClassExW(&wc);
    const DWORD style = chrome ? WS_POPUP | WS_THICKFRAME : WS_OVERLAPPEDWINDOW;
    const int h = bar ? 44 : chrome ? 200 + 2 * (int)kShadow : 200, wd = chrome ? 440 + 2 * (int)kShadow : 440;
    const HWND w = CreateWindowExW(0, wc.lpszClassName, L"Ooidget on Wayland", style, CW_USEDEFAULT, CW_USEDEFAULT, wd, h, nullptr, nullptr, nullptr, nullptr);
    if (!w) {
        say("error", "no window (no Wayland display?)");
        return 1;
    }
    if (bar) {
        win32ui::Layer l;
        l.anchors = win32ui::Layer::AnchorTop | win32ui::Layer::AnchorLeft | win32ui::Layer::AnchorRight;
        l.exclusiveZone = 44;
        l.keyboard = win32ui::Layer::OnDemand;
        l.name = "ooidget-bar";
        say("layer", win32ui::setLayer(w, l) ? "top bar" : "none (the compositor has no layer shell)");
    }
    field.focus = true;
    ready = canvas.initialise(w);
    ShowWindow(w, SW_SHOW);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
