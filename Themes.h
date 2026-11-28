#pragma once
// Colour themes an app can offer (its Settings > Appearance): the interface (its accent and ambient glow) and the meters.
// The first of each is the original look, the default. An app adds its own beside them (in this namespace, its file).
#include "Canvas.h"
#include <algorithm>
#include <array>
#include <string>

namespace themes {

struct Interface {
    const wchar_t* name;
    uint32_t accent, haze;
};
inline constexpr Interface kInterface[] = {
    { L"Amber", 0xf4b43c, 0x6b3fa0 },   // the original
    { L"Violet", 0xb98cff, 0x3d2a7a }, { L"Ocean", 0x4fc3ff, 0x1f4a78 }, { L"Mint", 0x3fe0b0, 0x1d5a4f }, { L"Rose", 0xff7ab2, 0x6e2a52 },
};

struct Meters {
    const wchar_t* name;
    std::array<ooidget_ui::theme::MeterStop, 6> stops;
};
inline constexpr Meters kMeters[] = {
    { L"Spectrum", { { { 0, 0x2fd4c0 }, { .45f, 0x6f8cff }, { .72f, 0xc77dff }, { .86f, 0xff8fb8 }, { .94f, 0xffb547 }, { 1, 0xff4d5e } } } },   // the original
    { L"Classic", { { { 0, 0x2fbf71 }, { .6f, 0x3fcf6f }, { .8f, 0x8fdc5a }, { .9f, 0xe8d44a }, { .96f, 0xf09a3a }, { 1, 0xe5484d } } } },
    { L"Ice", { { { 0, 0x1f5fd8 }, { .45f, 0x3f9fff }, { .72f, 0x7fd0ff }, { .88f, 0xc8ecff }, { .95f, 0xffffff }, { 1, 0xff4d5e } } } },
    { L"Fire", { { { 0, 0x8a2a1f }, { .45f, 0xe0502f }, { .72f, 0xff8a2f }, { .86f, 0xffb84f }, { .94f, 0xffe08a }, { 1, 0xffffff } } } },
    { L"Mint", { { { 0, 0x1f9e7e }, { .45f, 0x2fd4a8 }, { .72f, 0x7ff0c0 }, { .86f, 0xc8ff8f }, { .94f, 0xffd24f }, { 1, 0xff4d5e } } } },
};

template <class T, size_t N> constexpr int count(const T (&)[N]) { return (int)N; }

// The chosen themes (indices into the lists above), applied to the colours everything is drawn with.
inline void applyInterface(int ui)
{
    const auto& i = kInterface[std::clamp(ui, 0, count(kInterface) - 1)];
    ooidget_ui::theme::accent = i.accent;
    ooidget_ui::theme::haze = i.haze;
}
inline void applyMeters(int meters)
{
    const auto& m = kMeters[std::clamp(meters, 0, count(kMeters) - 1)];
    for (int k = 0; k < 6; ++k) ooidget_ui::theme::meter[k] = m.stops[(size_t)k];
}

}   // namespace themes
