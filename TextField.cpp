#include "TextField.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include "compat/win32/win32ui.h"
#endif

namespace ooidget_ui {

std::wstring clipboardText(void* owner)
{
    std::wstring t;
    if (!OpenClipboard((HWND)owner)) return t;
    if (HANDLE g = GetClipboardData(CF_UNICODETEXT))
        if (auto* p = (const wchar_t*)GlobalLock(g)) {
            t = p;
            GlobalUnlock(g);
        }
    CloseClipboard();
    return t;
}

void setClipboardText(void* owner, const std::wstring& text)
{
    if (text.empty() || !OpenClipboard((HWND)owner)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        memcpy(GlobalLock(g), text.c_str(), bytes);
        GlobalUnlock(g);
        SetClipboardData(CF_UNICODETEXT, g);
    }
    CloseClipboard();
}

std::wstring TextField::selection() const
{
    const int a = std::min(caret, anchor), b = std::max(caret, anchor);
    return text.substr((size_t)a, (size_t)(b - a));
}

void TextField::replace(const std::wstring& with)
{
    const int a = std::min(caret, anchor), b = std::max(caret, anchor);
    text.replace((size_t)a, (size_t)(b - a), with);
    caret = anchor = a + (int)with.size();
}

bool TextField::typed(wchar_t ch, const TextClipboard& clipboard)
{
    const std::wstring before = text;
    if (ch == 1) {
        anchor = 0;
        caret = (int)text.size();
    }   // Ctrl+A
    else if (ch == 3)
        clipboard.set(selection());   // Ctrl+C
    else if (ch == 24) {
        clipboard.set(selection());
        replace(L"");
    }   // Ctrl+X
    else if (ch == 22) {   // Ctrl+V: one line, so breaks and tabs as spaces
        std::wstring pasted = clipboard.get();
        for (auto& c : pasted)
            if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        replace(pasted);
    } else if (ch == 8) {
        if (caret == anchor && caret > 0) anchor = caret - 1;
        replace(L"");
    } else if (ch >= 32 && ch != 127) replace(std::wstring(1, ch));
    return text != before;
}

void TextField::moveCaret(int to, bool shift)
{
    caret = std::clamp(to, 0, (int)text.size());
    if (!shift) anchor = caret;
}

int TextField::wordEdge(int dir) const
{
    const int size = (int)text.size();
    int i = caret;
    if (dir < 0) {
        while (i > 0 && text[(size_t)i - 1] == ' ') --i;
        while (i > 0 && text[(size_t)i - 1] != ' ') --i;
    } else {
        while (i < size && text[(size_t)i] != ' ') ++i;
        while (i < size && text[(size_t)i] == ' ') ++i;
    }
    return i;
}

void TextField::arrow(int dir, bool ctrl, bool shift)
{
    if (!shift && caret != anchor && !ctrl) moveCaret(dir < 0 ? std::min(caret, anchor) : std::max(caret, anchor), shift);
    else moveCaret(ctrl ? wordEdge(dir) : caret + dir, shift);
}

bool TextField::key(unsigned virtualKey, bool ctrl, bool shift)
{
    enum : unsigned { Return = 0x0D, Escape = 0x1B, End = 0x23, Home = 0x24, Left = 0x25, Right = 0x27, Delete = 0x2E };
    const std::wstring before = text;
    const int size = (int)text.size();
    if (virtualKey == Left) arrow(-1, ctrl, shift);
    else if (virtualKey == Right) arrow(1, ctrl, shift);
    else if (virtualKey == Home) moveCaret(0, shift);
    else if (virtualKey == End) moveCaret(size, shift);
    else if (virtualKey == Delete) {
        if (caret == anchor && caret < size) anchor = caret + 1;
        replace(L"");
    } else if (virtualKey == Escape) {
        if (!text.empty()) {
            text.clear();
            caret = anchor = 0;
        } else focus = false;
    } else if (virtualKey == Return) focus = false;
    return text != before;
}

int TextField::indexAt(Canvas& canvas, Rect r, float x, const TextFieldLook& look) const
{
    const float rel = x - (r.x + look.pad);
    int best = 0;
    float bestD = std::abs(rel);
    for (int i = 1; i <= (int)text.size(); ++i) {
        const float d = std::abs(rel - canvas.textWidth(std::wstring_view(text).substr(0, (size_t)i), look.size, false));
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

void paintTextField(Canvas& canvas, Rect r, const TextField& f, std::wstring_view placeholder, bool caretOn, float rightPad, const TextFieldLook& look)
{
    canvas.fill(r, look.fill, 1, look.radius);
    canvas.outline(r, f.focus ? look.focusEdge : look.edge, f.focus ? 1.5f : 1, look.radius, f.focus ? 1.f : .10f);
    const Rect in{ r.x + look.pad, r.y, r.w - 2 * look.pad, r.h };
    canvas.clip({ r.x + 2, r.y + 2, r.w - 4 - rightPad, r.h - 4 });
    auto at = [&](int i) { return in.x + canvas.textWidth(std::wstring_view(f.text).substr(0, (size_t)i), look.size, false); };
    const float lineH = std::round(look.size * 1.35f), ly = r.y + (r.h - lineH) / 2;
    if (f.focus && f.caret != f.anchor) {
        const float a = at(std::min(f.caret, f.anchor)), b = at(std::max(f.caret, f.anchor));
        canvas.fill({ a, ly, b - a, lineH }, look.selection, .30f, 2);
    }
    if (f.text.empty()) {
        if (!f.focus) canvas.text(in, placeholder, look.size, look.placeholder);
    } else canvas.text({ in.x, in.y, 10000, in.h }, f.text, look.size, look.text);
    if (f.focus && caretOn) {
        const float cx = std::round(at(f.caret)) + .5f;
        canvas.line(cx, ly, cx, ly + lineH, look.text, 1);
    }
    canvas.unclip();
}

}
