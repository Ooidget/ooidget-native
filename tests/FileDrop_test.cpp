// What a drop of files holds, as the system hands it over (HDROP: a DROPFILES header, then the paths, each ended by a 0).
#include <catch2/catch_test_macros.hpp>
#include "FileDrop.h"
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <cstring>

TEST_CASE("a drop of files: every path, whole, in order", "[filedrop]")
{
    const std::wstring list = std::wstring(L"C:\\music\\a track.flac") + L'\0' + L"D:\\\u00e9t\u00e9\\b.wav" + L'\0' + L'\0';
    const size_t bytes = sizeof(DROPFILES) + list.size() * sizeof(wchar_t);
    const HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes);
    REQUIRE(g);
    auto* d = (DROPFILES*)GlobalLock(g);
    *d = {};
    d->pFiles = sizeof(DROPFILES);
    d->fWide = TRUE;
    std::memcpy((char*)d + sizeof(DROPFILES), list.data(), list.size() * sizeof(wchar_t));
    GlobalUnlock(g);
    const auto got = ooidget_ui::FileDrop::paths(g);
    GlobalFree(g);
    REQUIRE(got.size() == 2);
    CHECK(got[0] == L"C:\\music\\a track.flac");
    CHECK(got[1] == L"D:\\\u00e9t\u00e9\\b.wav");
}
#endif

TEST_CASE("a file drop can be made and let go with no window", "[filedrop]")
{
    ooidget_ui::FileDrop drop;
    bool told = false;
    drop.onHover = [&](bool) { told = true; };
    CHECK_FALSE(told);
}

TEST_CASE("a file drop says when it can't take a window", "[filedrop]")
{
    ooidget_ui::FileDrop drop;
    CHECK_FALSE(drop.attach(nullptr));
}
