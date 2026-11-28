// The installed fonts followed while the app runs (Linux: compat/d2dshim_cairo.cpp's fontconfig, Canvas::followInstalledFonts):
// a font installed is found by its name and for the characters it alone has, one turned off stops being chosen, the
// fonts are checked at most about once a second, and each change makes the canvas's text formats again - once - with
// text in the fonts that did not change measured as before. The same fonts loaded again keep a format's fallback fonts
// and their files, and a font folder dated ahead of the clock reloads nothing while a real change in it is still seen. The fonts are fontconfig's of a folder of the test's own
// (FONTCONFIG_FILE, set before anything asks fontconfig): Source Sans 3 the sans serif, Tektur installed and turned off.
#include <catch2/catch_test_macros.hpp>
#include "Canvas.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>

using namespace ooidget_ui;
namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kBitcoin[] = { 0x20bf, 0 };   // (U+20BF, the bitcoin sign: Tektur has it, Source Sans 3 has not)
constexpr const wchar_t* kSample = L"Hamburgefonstiv";

// The test's fontconfig: the sans serif's folder, the person's (made when the first font is installed), a conf.d for
// the fonts turned off and a cache of its own. Set up before main - before any fontconfig call - and removed after.
struct Fonts {
    fs::path root, base, user, confd, tektur;
    Fonts()
    {
        std::string dir = (fs::temp_directory_path() / "ooidget-font-reload-XXXXXX").string();
        root = mkdtemp(dir.data());
        base = root / "base";
        user = root / "user";
        confd = root / "conf.d";
        tektur = user / "Tektur.ttf";
        fs::create_directories(base);
        fs::create_directories(confd);
        fs::copy_file(fs::path(OOIDGET_TEST_FONTS) / "SourceSans3.ttf", base / "SourceSans3.ttf");
        std::ofstream(root / "fonts.conf") << "<?xml version=\"1.0\"?>\n<fontconfig>\n<dir>" << base.string() << "</dir>\n<dir>" << user.string() << "</dir>\n<cachedir>" << (root / "cache").string()
                                           << "</cachedir>\n<include ignore_missing=\"yes\">" << confd.string()
                                           << "</include>\n<alias><family>sans-serif</family><prefer><family>Source Sans 3</family></prefer></alias>\n</fontconfig>\n";
        setenv("FONTCONFIG_FILE", (root / "fonts.conf").c_str(), 1);
    }
    ~Fonts()
    {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
    void install() const
    {
        fs::create_directories(user);
        fs::copy_file(fs::path(OOIDGET_TEST_FONTS) / "Tektur.ttf", tektur, fs::copy_options::overwrite_existing);
    }
    // Tektur turned off as the Fonts app turns a font off: a rejectfont of its file, by path
    void turnOff() const
    {
        std::ofstream(confd / "90-disabled-fonts.conf") << "<?xml version=\"1.0\"?>\n<fontconfig><selectfont><rejectfont><pattern><patelt name=\"file\"><string>" << tektur.string()
                                                        << "</string></patelt></pattern></rejectfont></selectfont></fontconfig>\n";
    }
    void turnOn() const { fs::remove(confd / "90-disabled-fonts.conf"); }
    void touchBase() const { utimensat(AT_FDCWD, base.c_str(), nullptr, 0); }   // (a change with the same fonts)
    void dateBaseAhead() const   // (the sans serif's folder dated an hour ahead: a clock set back, an archive's dates)
    {
        timespec times[2];
        clock_gettime(CLOCK_REALTIME, &times[0]);
        times[0].tv_sec += 3600;
        times[1] = times[0];
        utimensat(AT_FDCWD, base.c_str(), times, 0);
    }
    // a copy of Tektur in the sans serif's folder: not the file turned off - Tektur found again
    void copyIntoBase() const { fs::copy_file(fs::path(OOIDGET_TEST_FONTS) / "Tektur.ttf", base / "TekturCopy.ttf"); }
};
const Fonts fonts;

// past the shim's once-a-second check: the next lookup checks the fonts
void nextCheck() { std::this_thread::sleep_for(std::chrono::milliseconds(1100)); }
// (the shim's calls below assert nothing: the lookup threads use them too - Catch's assertions are the main thread's)
IDWriteFactory* factory()
{
    static IDWriteFactory* f = [] {
        IDWriteFactory* made = nullptr;
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, 0, reinterpret_cast<IUnknown**>(&made));
        return made;
    }();
    return f;
}
bool installed(const wchar_t* family)   // (fontconfig's families, as DirectWrite's system collection answers)
{
    ComPtr<IDWriteFontCollection> sys;
    UINT32 at = 0;
    WINBOOL has = FALSE;
    return SUCCEEDED(factory()->GetSystemFontCollection(&sys)) && SUCCEEDED(sys->FindFamilyName(family, &at, &has)) && has;
}
// a text format of the system's fonts, kept across changes: its font finds its fallbacks again after one (-1: no width)
struct Format {
    ComPtr<IDWriteTextFormat> format;
    explicit Format(const wchar_t* family) { factory()->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 20, L"en-us", &format); }
    float width(const wchar_t* s) const
    {
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS m;
        if (!format || FAILED(factory()->CreateTextLayout(s, (UINT32)std::wcslen(s), format.Get(), 1000, 100, &layout)) || FAILED(layout->GetMetrics(&m))) return -1;
        return m.widthIncludingTrailingWhitespace;
    }
};
float widthIn(Canvas& c, const std::wstring& family, const wchar_t* s)
{
    c.face(family);
    return c.textWidth(s, 20);
}
}

TEST_CASE("fonts installed and turned off while the app runs are followed, at most once a second")
{
    Canvas c;
    REQUIRE(c.initialiseText());
    Format sans(L"Source Sans 3");
    const float sansSample = widthIn(c, L"", kSample), missing = sans.width(kBitcoin);
    CHECK_FALSE(installed(L"Tektur"));
    CHECK(widthIn(c, L"Tektur", kSample) == sansSample);   // (not installed: the sans serif's)
    const unsigned gen0 = c.fontGen;

    // installed: found by its name, and for the character only it has - by a format made before too
    nextCheck();
    fonts.install();
    const auto checked = std::chrono::steady_clock::now();   // (the check is the next lookup's: no earlier than this)
    CHECK(installed(L"Tektur"));
    const float tekturSample = widthIn(c, L"Tektur", kSample);
    CHECK(tekturSample != sansSample);
    CHECK(c.fontGen == gen0 + 1);
    CHECK(sans.width(kBitcoin) == Format(L"Tektur").width(kBitcoin));
    CHECK(sans.width(kBitcoin) != missing);
    CHECK(widthIn(c, L"", kSample) == sansSample);   // (the fonts that stayed: their text as before)
    CHECK(c.fontGen == gen0 + 1);   // (once for the change)

    // turned off at once: not seen before the second since that check is out - every lookup until then answers from the
    // configuration it has (up to 900 ms after it: 100 ms short of the next check, whatever the lines above took)
    fonts.turnOff();
    const auto unseenUntil = checked + std::chrono::milliseconds(900);
    int lookups = 0;
    for (; std::chrono::steady_clock::now() < unseenUntil; ++lookups) CHECK(installed(L"Tektur"));
    CHECK(lookups > 0);
    CHECK(c.fontGen == gen0 + 1);
    nextCheck();
    CHECK_FALSE(installed(L"Tektur"));
    CHECK(widthIn(c, L"Tektur", kSample) == sansSample);
    CHECK(sans.width(kBitcoin) == missing);
    CHECK(c.fontGen == gen0 + 2);

    // a change that leaves the same fonts: the formats made again once, the text measured as before
    nextCheck();
    fonts.touchBase();
    CHECK(widthIn(c, L"", kSample) == sansSample);
    CHECK(widthIn(c, L"", kSample) == sansSample);
    CHECK(c.fontGen == gen0 + 3);
}

TEST_CASE("the fonts changing every tenth of a second are checked at most once a second, lookups going on in other threads")
{
    Canvas c;
    REQUIRE(c.initialiseText());
    widthIn(c, L"", kSample);   // (the generation as it is now: a new canvas catches up with it on its first format)
    std::atomic<bool> done{ false };
    std::vector<std::thread> lookups;
    for (int i = 0; i < 3; ++i)
        lookups.emplace_back([&done] {
            Format sans(L"Source Sans 3");
            while (!done) {
                sans.width(kBitcoin);
                installed(L"Tektur");
                Format(L"Tektur").width(kSample);
            }
        });
    const unsigned gen0 = c.fontGen;
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2500)) {
        fonts.touchBase();
        widthIn(c, L"", kSample);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    done = true;
    for (auto& t : lookups) t.join();
    const unsigned swaps = c.fontGen - gen0;
    CHECK(swaps >= 1);
    CHECK(swaps <= 3);   // (2.5 s: a check at most each second)
}

TEST_CASE("the same fonts loaded again and again: a format's fallback font and its file are kept, not made again")
{
    fonts.turnOn();
    nextCheck();
    CHECK(installed(L"Tektur"));   // (back on: the sans serif falls back to it for U+20BF)
    Format sans(L"Source Sans 3");
    const float tektur = sans.width(kBitcoin);
    CHECK(tektur == Format(L"Tektur").width(kBitcoin));
    const D2dshimFontCounts before = d2dshimFontCounts();
    const unsigned gen0 = d2dshimFontsGeneration();
    for (int i = 0; i < 3; ++i) {
        nextCheck();
        fonts.touchBase();
        CHECK(sans.width(kBitcoin) == tektur);   // (its fallback found again: the font it had)
    }
    const D2dshimFontCounts after = d2dshimFontCounts();
    CHECK(d2dshimFontsGeneration() == gen0 + 3);
    CHECK(after.fonts == before.fonts);   // (no fallback font made again: Tektur's file kept, the same bytes)
    CHECK(after.files <= before.files);   // (none read again; one no longer asked for goes)
    CHECK(after.fileBytes <= before.fileBytes);
}

TEST_CASE("a font folder dated in the future makes nothing load again; a real change in it is still seen")
{
    fonts.turnOff();
    nextCheck();
    CHECK_FALSE(installed(L"Tektur"));
    fonts.dateBaseAhead();
    nextCheck();
    CHECK_FALSE(installed(L"Tektur"));   // (the folder's date changed: seen once, by this check)
    const unsigned gen0 = d2dshimFontsGeneration();
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(3500)) {   // (three checks and more)
        installed(L"Tektur");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(d2dshimFontsGeneration() == gen0);   // (nothing changed since: its date ahead of the clock reloads nothing)
    fonts.copyIntoBase();
    nextCheck();
    CHECK(installed(L"Tektur"));   // (a font added to that folder: its date now behind the old one - a change all the same)
    CHECK(d2dshimFontsGeneration() == gen0 + 1);
}
