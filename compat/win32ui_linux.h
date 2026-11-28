// win32ui on Linux, what its two parts share (win32ui_linux.cpp: kernel32 and the shell; win32ui_wayland.cpp: windows):
// text encodings, memory handles.
#pragma once
#include "win32/win32ui.h"
#include <string_view>

namespace win32ui {
std::string utf8(std::wstring_view w);
std::wstring fromUtf8(std::string_view s);
struct Global { std::vector<BYTE> bytes; };   // (a GlobalAlloc'd block: the clipboard's and a drop's currency)
}
