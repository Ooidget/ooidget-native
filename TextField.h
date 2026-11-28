// ooidget_ui::TextField - a one-line text box, immediate-mode as ooidget-ui's widgets: the app keeps the
// value, hands it its keys and clicks, and draws it each frame. Plus the platform's text clipboard.
#pragma once
#include "Canvas.h"
#include "Widgets.h"
#include <functional>
#include <string>
#include <string_view>

namespace ooidget_ui {

std::wstring clipboardText(void* owner);   // (owner: the window, HWND)
void setClipboardText(void* owner, const std::wstring& text);   // (empty: leaves the clipboard alone)

struct TextClipboard {   // what Ctrl+C, X and V reach: the platform's, or a test's
    std::function<std::wstring()> get;
    std::function<void(const std::wstring&)> set;
};

struct TextFieldLook {
    float size = 12, pad = 10, radius = 6;
    uint32_t fill = palette::flatField, focusEdge = palette::blue, edge = 0xffffff;
    uint32_t selection = palette::blue, text = theme::text, placeholder = theme::dim;
};

struct TextField {
    std::wstring text;
    int caret = 0, anchor = 0;
    bool focus = false, selecting = false;

    std::wstring selection() const;
    void replace(const std::wstring& with);   // the selection, by this
    bool typed(wchar_t ch, const TextClipboard& clipboard);   // a WM_CHAR. True when the text changed
    bool key(unsigned virtualKey, bool ctrl, bool shift);   // a WM_KEYDOWN. True when the text changed
    int indexAt(Canvas&, Rect r, float x, const TextFieldLook& = {}) const;   // the caret position nearest x

private:
    void moveCaret(int to, bool shift);   // (clamped to the text; shift: extends the selection)
    int wordEdge(int dir) const;   // the next word boundary from the caret, back (dir < 0) or on
    void arrow(int dir, bool ctrl, bool shift);   // Left (-1) or Right (1): collapses a selection, or moves by a character or word
};

// rightPad: room kept for a button in the field. caretOn: this frame of the blink
void paintTextField(Canvas&, Rect r, const TextField&, std::wstring_view placeholder, bool caretOn, float rightPad = 0, const TextFieldLook& = {});

}
