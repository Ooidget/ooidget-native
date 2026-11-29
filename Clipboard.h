#pragma once
// The platform's text clipboard as UTF-8, owned by a window: Windows' own, or win32ui's stand-in for it off Windows -
// Wayland's wl_data_device selection (compat/win32ui_wayland.cpp), macOS's general pasteboard (compat/win32ui_mac.mm).
// Off Windows a program calling these links ooidget_ui_win32ui (an app with windows does; an embedded view need not).
// Linux: Wayland only (win32ui_wayland.cpp) - no X11 clipboard; the apps on this layer are Wayland clients.
#include <windows.h>
#include <algorithm>
#include <limits>
#include <string>

namespace ooidget_ui::clipboard {
inline std::string text(HWND owner)
{
    std::string result;
    if (!OpenClipboard(owner)) return result;
    if (HANDLE memory = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* data = static_cast<const wchar_t*>(GlobalLock(memory))) {
            const size_t count = GlobalSize(memory) / sizeof(wchar_t);
            const auto* end = std::find(data, data + count, L'\0');
            if (end - data <= std::numeric_limits<int>::max()) {
                const int length = static_cast<int>(end - data);
                const int bytes = WideCharToMultiByte(CP_UTF8, 0, data, length, nullptr, 0, nullptr, nullptr);
                if (bytes > 0) {
                    result.resize(static_cast<size_t>(bytes));
                    WideCharToMultiByte(CP_UTF8, 0, data, length, result.data(), bytes, nullptr, nullptr);
                }
            }
            GlobalUnlock(memory);
        }
    }
    CloseClipboard();
    return result;
}

// text onto the clipboard: false when it is not there - no owner (Windows takes the clipboard only for a window), text
// not UTF-8 or too long, no memory, or the clipboard not to be had (another program holds it; no Wayland data device)
inline bool setText(HWND owner, const std::string& text)
{
    if (!owner || text.size() > static_cast<size_t>(std::numeric_limits<int>::max())) return false;
    const int length = static_cast<int>(text.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
    if (length && count <= 0) return false;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (static_cast<size_t>(count) + 1) * sizeof(wchar_t));
    if (!memory) return false;
    auto* data = static_cast<wchar_t*>(GlobalLock(memory));
    if (!data) {
        GlobalFree(memory);
        return false;
    }
    if (count) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, data, count);
    data[count] = 0;
    GlobalUnlock(memory);
    if (!OpenClipboard(owner)) {
        GlobalFree(memory);
        return false;
    }
    const bool set = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
    if (!set) GlobalFree(memory);
    CloseClipboard();
    return set;
}
}
