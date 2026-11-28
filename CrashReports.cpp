#include "CrashReports.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#else
#include <csignal>
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace ooidget_ui::crash {
namespace fs = std::filesystem;
namespace {
#ifdef _WIN32
constexpr const char* kExtension = ".dmp";
#else
constexpr const char* kExtension = ".crash";
#endif
// (what a crash reads: set once, nothing allocated then)
fs::path::value_type gFolder[1024]{};
char gProduct[128]{}, gVersion[64]{};

void copyTo(char* to, size_t size, const std::string& from) { std::snprintf(to, size, "%s", from.c_str()); }

#ifdef _WIN32
LONG WINAPI write(EXCEPTION_POINTERS* info)
{
    static std::atomic<bool> once{ false };
    if (once.exchange(true) || !*gFolder) return EXCEPTION_CONTINUE_SEARCH;
    SYSTEMTIME st;
    GetLocalTime(&st);
    char name[256];
    std::snprintf(name, sizeof name, "%s-%s-%04d%02d%02d-%02d%02d%02d.dmp", gProduct, gVersion, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    wchar_t path[1400];
    swprintf_s(path, L"%s\\%hs", gFolder, name);
    const HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mi{ GetCurrentThreadId(), info, FALSE };
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, (MINIDUMP_TYPE)(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory), info ? &mi : nullptr,
                          nullptr, nullptr);
        CloseHandle(f);
    }
    return EXCEPTION_CONTINUE_SEARCH;   // then Windows' own handling (its error reporting)
}
[[noreturn]] void fatal()
{
    write(nullptr);
    std::abort();
}   // std::terminate, a pure virtual call, a bad CRT argument
void hook()
{
    SetUnhandledExceptionFilter(write);
    std::set_terminate([] { fatal(); });
    _set_purecall_handler([] { fatal(); });
    _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) { fatal(); });
}
#else
void write(int sig)
{
    static std::atomic<bool> once{ false };
    if (once.exchange(true) || !*gFolder) return;
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char path[1400];
    std::snprintf(path, sizeof path, "%s/%s-%s-%04d%02d%02d-%02d%02d%02d.crash", gFolder, gProduct, gVersion, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    if (const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644); fd >= 0) {
        char head[256];
        const int n = std::snprintf(head, sizeof head, "%s %s: signal %d\n", gProduct, gVersion, sig);
        if (n > 0) (void)!::write(fd, head, (size_t)n);
        void* frames[128];
        backtrace_symbols_fd(frames, backtrace(frames, 128), fd);
        ::close(fd);
    }
}
[[noreturn]] void fatal()
{
    write(0);
    std::abort();
}
void hook()
{
    for (int sig : { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP }) {
        struct sigaction a{};
        a.sa_handler = [](int s) {
            write(s);
            ::signal(s, SIG_DFL);
            ::raise(s);
        };   // (then the system's own: its crash reporter)
        a.sa_flags = SA_RESETHAND;
        sigaction(sig, &a, nullptr);
    }
    std::set_terminate([] { fatal(); });
}
#endif
}

std::string reportName(const std::string& product, const std::string& version, int year, int month, int day, int hour, int minute, int second)
{
    char when[32];
    std::snprintf(when, sizeof when, "%04d%02d%02d-%02d%02d%02d", year, month, day, hour, minute, second);
    return product + "-" + version + "-" + when + kExtension;
}

std::vector<fs::path> reports(const fs::path& folder)
{
    std::vector<fs::path> out;
    std::error_code e;
    for (fs::directory_iterator it(folder, e), end; !e && it != end; it.increment(e))
        if (it->path().extension() == kExtension) out.push_back(it->path());
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) {
        std::error_code x, y;
        return fs::last_write_time(a, x) > fs::last_write_time(b, y);
    });
    return out;
}

void prune(const fs::path& folder, size_t keep)
{
    const auto all = reports(folder);
    std::error_code e;
    for (size_t i = keep; i < all.size(); ++i) fs::remove(all[i], e);
}

void install(const fs::path& folder, const std::string& product, const std::string& version)
{
    std::error_code e;
    fs::create_directories(folder, e);
    const auto& native = folder.native();
    if (native.size() >= sizeof gFolder / sizeof gFolder[0]) return;   // (no room: no reports, no harm)
    std::copy(native.begin(), native.end(), gFolder);
    gFolder[native.size()] = 0;
    copyTo(gProduct, sizeof gProduct, product);
    copyTo(gVersion, sizeof gVersion, version);
    prune(folder);
    hook();
}

}
