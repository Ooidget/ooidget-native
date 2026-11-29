#pragma once
// The platform's text clipboard as UTF-8, owned by a window: Windows' own, or win32ui's stand-in for it off Windows -
// Wayland's wl_data_device selection (compat/win32ui_wayland.cpp), macOS's general pasteboard (compat/win32ui_mac.mm).
// Off Windows a program calling these links ooidget_ui_win32ui (an app with windows does; an embedded view need not).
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

// (Windows takes the clipboard only for a window - one opened for none loses what is set -, so no owner sets nothing)
inline void setText(HWND owner, const std::string& text)
{
    if (!owner || text.size() > static_cast<size_t>(std::numeric_limits<int>::max())) return;
    const int length = static_cast<int>(text.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
    if (length && count <= 0) return;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (static_cast<size_t>(count) + 1) * sizeof(wchar_t));
    if (!memory) return;
    auto* data = static_cast<wchar_t*>(GlobalLock(memory));
    if (!data) {
        GlobalFree(memory);
        return;
    }
    if (count) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, data, count);
    data[count] = 0;
    GlobalUnlock(memory);
    if (!OpenClipboard(owner)) {
        GlobalFree(memory);
        return;
    }
    if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory)) GlobalFree(memory);
    CloseClipboard();
}
}
