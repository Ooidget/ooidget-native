// SPDX-FileCopyrightText: 2026 The OoidOS Contributors
// SPDX-License-Identifier: Apache-2.0

// The kit's tests: the few Lucide icons Chrome.cpp and Widgets.cpp draw by name (minus, x, check), as an app's assets
// give them - so the immediate-mode drawing the kit is held to has its icons - and Inter, read from kit/fonts.
#include "Assets.h"
#include <cstdio>
#include <string>

namespace assets {
static constexpr const char* kHead =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">";
std::string_view svg(std::wstring_view name)
{
    static const std::string minus = std::string(kHead) + "<path d=\"M5 12h14\" /></svg>";
    static const std::string x = std::string(kHead) + "<path d=\"M18 6 6 18\" /><path d=\"m6 6 12 12\" /></svg>";
    static const std::string check = std::string(kHead) + "<path d=\"M20 6 9 17l-5-5\" /></svg>";
    if (name == L"minus") return minus;
    if (name == L"x") return x;
    if (name == L"check") return check;
    return {};
}
namespace {
// The harness also supplies production apps' assets. An unavailable optional
// face falls back to the system collection, as the original UI font did.
std::string readFont(const char* path)
{
    std::string bytes;
    if (FILE* file = std::fopen(path, "rb")) {
        char buffer[65536];
        size_t count;
        while ((count = std::fread(buffer, 1, sizeof buffer, file)) > 0) bytes.append(buffer, count);
        std::fclose(file);
    }
    return bytes;
}
}

std::string_view font()
{
    static const std::string bytes = readFont(OOIDGET_KIT_FONT);
    return bytes;
}
std::string_view labelFont()
{
#ifdef OOIDGET_KIT_LABEL_FONT
    static const std::string bytes = readFont(OOIDGET_KIT_LABEL_FONT);
    return bytes;
#else
    return {};
#endif
}
std::string_view displayFont()
{
#ifdef OOIDGET_KIT_DISPLAY_FONT
    static const std::string bytes = readFont(OOIDGET_KIT_DISPLAY_FONT);
    return bytes;
#else
    return {};
#endif
}
std::string_view image(std::wstring_view) { return {}; }
}
