// win32ui.h on Linux, all but the windows (those: win32ui_wayland.cpp): kernel32's environment, settings files, files,
// processes, pipes (Unix sockets), time and text encodings; the shell's command line, memory handles, file lists,
// known folders and file dialogs (their panel: win32ui_portal.cpp); the program's built-in resources. As win32ui_mac.mm
// has them, on POSIX and /proc.
#include "win32ui_linux.h"
#include "win32/psapi.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <spawn.h>
#include <sstream>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char** environ;

namespace win32ui {
std::string utf8(std::wstring_view w)
{
    std::string s;
    s.reserve(w.size());
    for (wchar_t c : w) {
        const auto u = (uint32_t)c;
        if (u < 0x80) s += (char)u;
        else if (u < 0x800) s += { (char)(0xc0 | (u >> 6)), (char)(0x80 | (u & 63)) };
        else if (u < 0x10000) s += { (char)(0xe0 | (u >> 12)), (char)(0x80 | ((u >> 6) & 63)), (char)(0x80 | (u & 63)) };
        else s += { (char)(0xf0 | (u >> 18)), (char)(0x80 | ((u >> 12) & 63)), (char)(0x80 | ((u >> 6) & 63)), (char)(0x80 | (u & 63)) };
    }
    return s;
}
std::wstring fromUtf8(std::string_view s)
{
    std::wstring w;
    w.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const auto b = (unsigned char)s[i];
        const int n = b < 0x80 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
        uint32_t c = n == 1 ? b : b & (0x7f >> n);
        for (int k = 1; k < n && i + k < s.size(); ++k) c = (c << 6) | ((unsigned char)s[i + k] & 63);
        w += (wchar_t)c;
        i += (size_t)n;
    }
    return w;
}
}

using win32ui::fromUtf8;
using win32ui::Global;
using win32ui::utf8;

namespace {
DWORD gLastError = 0;
std::wstring envOr(const char* name, const std::string& otherwise)   // (an environment variable, else a default under $HOME)
{
    if (const char* v = std::getenv(name); v && *v) return fromUtf8(v);
    const char* home = std::getenv("HOME");
    return fromUtf8(std::string(home ? home : "") + otherwise);
}
// the folders as the XDG base directories put them: settings (Windows' APPDATA), data (LOCALAPPDATA), temporary files
std::wstring configDir() { return envOr("XDG_CONFIG_HOME", "/.config"); }
std::wstring dataDir() { return envOr("XDG_DATA_HOME", "/.local/share"); }
std::wstring tempDir()
{
    std::wstring t = fromUtf8(std::getenv("TMPDIR") ? std::getenv("TMPDIR") : "/tmp");
    while (t.size() > 1 && t.back() == L'/') t.pop_back();
    return t;
}
// a user folder as xdg-user-dirs names it (~/.config/user-dirs.dirs: XDG_DOCUMENTS_DIR="$HOME/Documents"), else ~/<name>
std::wstring userDir(const char* key, const char* name)
{
    const char* home = std::getenv("HOME");
    const std::string h = home ? home : "";
    std::ifstream in(utf8(configDir()) + "/user-dirs.dirs");
    for (std::string line; std::getline(in, line);) {
        if (line.rfind(std::string(key) + "=", 0) != 0) continue;
        std::string v = line.substr(std::strlen(key) + 1);
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        if (v.rfind("$HOME", 0) == 0) v = h + v.substr(5);
        return fromUtf8(v);
    }
    return fromUtf8(h + "/" + name);
}
void copyOut(const std::wstring& w, LPWSTR out, DWORD max, DWORD* n)   // (w into out, if it fits; its length in n)
{
    if (out && w.size() + 1 <= max) std::wmemcpy(out, w.c_str(), w.size() + 1);
    if (n) *n = (DWORD)w.size();
}
}

// ---- memory handles, file lists ---------------------------------------------------------------------------------------
HGLOBAL GlobalAlloc(UINT, size_t n)
{
    auto* g = new Global;
    g->bytes.assign(n, 0);
    return g;
}
void* GlobalLock(HGLOBAL g) { return g ? ((Global*)g)->bytes.data() : nullptr; }
WINBOOL GlobalUnlock(HGLOBAL) { return TRUE; }
HGLOBAL GlobalFree(HGLOBAL g)
{
    delete (Global*)g;
    return nullptr;
}
size_t GlobalSize(HGLOBAL g) { return g ? ((Global*)g)->bytes.size() : 0; }
UINT DragQueryFileW(HDROP d, UINT i, LPWSTR out, UINT max)
{
    if (!d) return 0;
    if (i == 0xFFFFFFFF) return (UINT)d->files.size();
    if (i >= d->files.size()) return 0;
    const auto& f = d->files[i];
    if (!out) return (UINT)f.size();
    const UINT n = std::min<UINT>((UINT)f.size(), max ? max - 1 : 0);
    std::wmemcpy(out, f.data(), n);
    if (max) out[n] = 0;
    return n;
}
void DragFinish(HDROP d) { delete d; }
void ReleaseStgMedium(STGMEDIUM* m)
{
    if (m && m->tymed == TYMED_HGLOBAL && m->hGlobal) {
        delete (HDROP)m->hGlobal;
        m->hGlobal = nullptr;
    }
}
void CoTaskMemFree(void* p) { std::free(p); }
HLOCAL LocalFree(HLOCAL p)
{
    std::free(p);
    return nullptr;
}

// ---- the command line, the shell ------------------------------------------------------------------------------------
namespace {
std::vector<std::wstring> gArgs;
std::wstring gCommandLine;
}
void win32ui_setArgs(int argc, char** argv)
{
    gArgs.clear();
    gCommandLine.clear();
    for (int i = 0; i < argc; ++i) {
        gArgs.push_back(fromUtf8(argv[i]));
        if (!gCommandLine.empty()) gCommandLine += L' ';
        gCommandLine += L'"' + gArgs.back() + L'"';
    }
}
LPCWSTR GetCommandLineW() { return gCommandLine.c_str(); }
LPWSTR* CommandLineToArgvW(LPCWSTR, int* argc)   // (main()'s own arguments, as given: no re-parsing of the line)
{
    *argc = (int)gArgs.size();
    size_t bytes = sizeof(LPWSTR) * (gArgs.size() + 1);
    for (auto& a : gArgs) bytes += (a.size() + 1) * sizeof(wchar_t);
    auto* block = (BYTE*)std::calloc(1, bytes);
    auto** argv = (LPWSTR*)block;
    auto* at = (wchar_t*)(block + sizeof(LPWSTR) * (gArgs.size() + 1));
    for (size_t i = 0; i < gArgs.size(); ++i) {
        argv[i] = at;
        std::wmemcpy(at, gArgs[i].c_str(), gArgs[i].size() + 1);
        at += gArgs[i].size() + 1;
    }
    return argv;
}
HINSTANCE ShellExecuteW(HWND, LPCWSTR, LPCWSTR file, LPCWSTR params, LPCWSTR, int)   // (a file or URL opened by the desktop's handler: xdg-open)
{
    if (!file) return nullptr;
    std::string target = utf8(file);
    if (params && *params && target.find("://") != std::string::npos) target += " " + utf8(params);
    char prog[] = "xdg-open";
    char* argv[] = { prog, target.data(), nullptr };
    pid_t pid = 0;
    if (posix_spawnp(&pid, prog, nullptr, nullptr, argv, environ) != 0) return nullptr;
    std::thread([pid] { waitpid(pid, nullptr, 0); }).detach();   // (reaped when it ends)
    return (HINSTANCE)42;   // (> 32: done)
}

// ---- file dialogs ---------------------------------------------------------------------------------------------------
HRESULT IShellItem::GetDisplayName(SIGDN, LPWSTR* out)
{
    *out = (LPWSTR)std::malloc((path.size() + 1) * sizeof(wchar_t));
    std::wmemcpy(*out, path.c_str(), path.size() + 1);
    return S_OK;
}
HRESULT IShellItemArray::GetItemAt(DWORD i, IShellItem** out)
{
    if (i >= items.size()) return E_INVALIDARG;
    auto* s = new IShellItem;
    s->path = items[i];
    *out = s;
    return S_OK;
}
HRESULT IFileDialog::SetFileTypes(UINT n, const COMDLG_FILTERSPEC* specs)
{
    types.clear();
    for (UINT i = 0; i < n; ++i) types.push_back({ specs[i].pszName ? specs[i].pszName : L"", specs[i].pszSpec ? specs[i].pszSpec : L"" });
    return S_OK;
}
// (IFileDialog::Show, the desktop's file chooser: win32ui_portal.cpp)
HRESULT IFileDialog::GetResult(IShellItem** out)
{
    if (picked.empty()) return E_FAIL;
    auto* s = new IShellItem;
    s->path = picked[0];
    *out = s;
    return S_OK;
}
HRESULT IFileOpenDialog::GetResults(IShellItemArray** out)
{
    auto* a = new IShellItemArray;
    a->items = picked;
    *out = a;
    return S_OK;
}
HRESULT CoCreateInstance(CLSID_FILEDIALOG which, void*, CLSCTX, IFileDialog** out)
{
    IFileDialog* d = which == CLSID_FileSaveDialog ? new IFileDialog : static_cast<IFileDialog*>(new IFileOpenDialog);
    d->save = which == CLSID_FileSaveDialog;
    *out = d;
    return S_OK;
}
HRESULT SHCreateItemFromParsingName(LPCWSTR path, void*, IShellItem** out)
{
    if (!path) return E_INVALIDARG;
    auto* s = new IShellItem;
    s->path = path;
    *out = s;
    return S_OK;
}
HRESULT SHGetKnownFolderPath(const KNOWNFOLDERID& id, DWORD, HANDLE, PWSTR* out)
{
    std::wstring w;
    switch (id) {
    case FOLDERID_Documents: w = userDir("XDG_DOCUMENTS_DIR", "Documents"); break;
    case FOLDERID_Music: w = userDir("XDG_MUSIC_DIR", "Music"); break;
    case FOLDERID_Desktop: w = userDir("XDG_DESKTOP_DIR", "Desktop"); break;
    case FOLDERID_LocalAppData: w = dataDir(); break;
    default: w = configDir(); break;
    }
    *out = (PWSTR)std::malloc((w.size() + 1) * sizeof(wchar_t));
    std::wmemcpy(*out, w.c_str(), w.size() + 1);
    return S_OK;
}

// ---- kernel32: the environment, settings files ------------------------------------------------------------------------
DWORD GetEnvironmentVariableW(LPCWSTR name, LPWSTR out, DWORD max)
{
    if (!name) return 0;
    const std::string n = utf8(name);
    std::wstring v;
    if (const char* e = std::getenv(n.c_str())) v = fromUtf8(e);
    else if (n == "APPDATA") v = configDir();   // (the app's folders: the XDG ones)
    else if (n == "LOCALAPPDATA") v = dataDir();
    else if (n == "USERPROFILE") v = fromUtf8(std::getenv("HOME") ? std::getenv("HOME") : "");
    else if (n == "TEMP" || n == "TMP") v = tempDir();
    if (v.empty()) {
        gLastError = 203;   // (ERROR_ENVVAR_NOT_FOUND)
        return 0;
    }
    if (!out || v.size() + 1 > max) return (DWORD)v.size() + 1;
    std::wmemcpy(out, v.c_str(), v.size() + 1);
    return (DWORD)v.size();
}
WINBOOL SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value)
{
    if (!name) return FALSE;
    if (value) setenv(utf8(name).c_str(), utf8(value).c_str(), 1);
    else unsetenv(utf8(name).c_str());
    return TRUE;
}
int _wdupenv_s(wchar_t** out, size_t* n, const wchar_t* name)
{
    *out = nullptr;
    if (n) *n = 0;
    std::wstring w;
    if (name && std::wstring(name) == L"APPDATA") w = configDir();
    else if (const char* e = name ? std::getenv(utf8(name).c_str()) : nullptr) w = fromUtf8(e);
    if (w.empty()) return 0;
    *out = (wchar_t*)std::malloc((w.size() + 1) * sizeof(wchar_t));
    std::wmemcpy(*out, w.c_str(), w.size() + 1);
    if (n) *n = w.size() + 1;
    return 0;
}
// settings: INI files, read and written whole (small; as Windows' profile functions, one call at a time)
namespace {
std::mutex gIni;
struct Ini { std::vector<std::pair<std::wstring, std::vector<std::pair<std::wstring, std::wstring>>>> sections; };
Ini readIni(LPCWSTR file)
{
    Ini ini;
    std::ifstream in(utf8(file));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
        const std::wstring w = fromUtf8(line);
        if (w.size() >= 2 && w.front() == L'[' && w.back() == L']') {
            ini.sections.push_back({ w.substr(1, w.size() - 2), {} });
            continue;
        }
        const auto eq = w.find(L'=');
        if (eq == std::wstring::npos || ini.sections.empty()) continue;
        ini.sections.back().second.push_back({ w.substr(0, eq), w.substr(eq + 1) });
    }
    return ini;
}
}
DWORD GetPrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD max, LPCWSTR file)
{
    if (!out || !max) return 0;
    std::lock_guard l(gIni);
    std::wstring v = def ? def : L"";
    const Ini ini = readIni(file);
    for (auto& [s, kv] : ini.sections)
        if (_wcsicmp(s.c_str(), section) == 0)
            for (auto& [k, x] : kv)
                if (key && _wcsicmp(k.c_str(), key) == 0) v = x;
    const DWORD n = std::min<DWORD>((DWORD)v.size(), max - 1);
    std::wmemcpy(out, v.data(), n);
    out[n] = 0;
    return n;
}
UINT GetPrivateProfileIntW(LPCWSTR section, LPCWSTR key, int def, LPCWSTR file)
{
    wchar_t b[64];
    if (!GetPrivateProfileStringW(section, key, L"", b, 64, file)) return (UINT)def;
    wchar_t* end = nullptr;
    const long v = std::wcstol(b, &end, 10);
    return end == b ? (UINT)def : (UINT)v;
}
WINBOOL WritePrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file)
{
    if (!section || !file) return FALSE;
    std::lock_guard l(gIni);
    Ini ini = readIni(file);
    auto sec = std::find_if(ini.sections.begin(), ini.sections.end(), [&](auto& s) { return _wcsicmp(s.first.c_str(), section) == 0; });
    if (!key) {
        if (sec != ini.sections.end()) ini.sections.erase(sec);
    }   // (no key: the section goes)
    else {
        if (sec == ini.sections.end()) {
            if (!value) return TRUE;
            ini.sections.push_back({ section, {} });
            sec = ini.sections.end() - 1;
        }
        auto& kv = sec->second;
        auto it = std::find_if(kv.begin(), kv.end(), [&](auto& p) { return _wcsicmp(p.first.c_str(), key) == 0; });
        if (!value) {
            if (it != kv.end()) kv.erase(it);
        } else if (it != kv.end()) it->second = value;
        else kv.push_back({ key, value });
    }
    std::error_code e;
    std::filesystem::create_directories(std::filesystem::path(utf8(file)).parent_path(), e);
    std::ofstream o(utf8(file) + ".tmp", std::ios::binary);
    for (auto& [s, kv] : ini.sections) {
        o << "[" << utf8(s) << "]\n";
        for (auto& [k, v] : kv) o << utf8(k) << "=" << utf8(v) << "\n";
    }
    o.close();
    return std::rename((utf8(file) + ".tmp").c_str(), utf8(file).c_str()) == 0;
}
DWORD GetLastError() { return gLastError; }
void SetLastError(DWORD e) { gLastError = e; }

// ---- kernel32: processes, handles (files and sockets: a descriptor; processes: a pid) --------------------------------
DWORD GetCurrentProcessId() { return (DWORD)getpid(); }
DWORD GetCurrentThreadId() { return (DWORD)gettid(); }
namespace {
struct KHandle {
    enum Kind { Fd, Process, Self } kind = Fd;
    int fd = -1;
    bool socket = false;   // (a pipe's client end: written without SIGPIPE)
    pid_t pid = 0;
    bool child = false;
    int status = -1;
};
std::mutex gHandles;
std::set<KHandle*> gHandleSet;
KHandle* handle(KHandle::Kind k)
{
    auto* h = new KHandle;
    h->kind = k;
    std::lock_guard l(gHandles);
    gHandleSet.insert(h);
    return h;
}
KHandle* H(HANDLE h)
{
    std::lock_guard l(gHandles);
    auto* x = (KHandle*)h;
    return gHandleSet.count(x) ? x : nullptr;
}
std::wstring linkTarget(const std::string& link)   // (a /proc link: an executable's path)
{
    char path[4096];
    const ssize_t n = readlink(link.c_str(), path, sizeof path - 1);
    return n > 0 ? fromUtf8(std::string_view(path, (size_t)n)) : std::wstring();
}
}
HANDLE GetCurrentProcess()
{
    static KHandle* self = [] {
        auto* h = handle(KHandle::Self);
        h->pid = getpid();
        return h;
    }();
    return self;
}
HANDLE OpenProcess(DWORD, WINBOOL, DWORD pid)
{
    if (kill((pid_t)pid, 0) != 0 && errno != EPERM) {
        gLastError = 87;
        return nullptr;
    }
    auto* h = handle(KHandle::Process);
    h->pid = (pid_t)pid;
    return h;
}
WINBOOL QueryFullProcessImageNameW(HANDLE p, DWORD, LPWSTR out, DWORD* n)
{
    KHandle* h = H(p);
    if (!h || !n) return FALSE;
    const std::wstring w = linkTarget("/proc/" + std::to_string(h->pid) + "/exe");
    if (w.empty() || w.size() + 1 > *n) return FALSE;
    copyOut(w, out, *n, n);
    return TRUE;
}
WINBOOL GetExitCodeProcess(HANDLE p, DWORD* code)
{
    KHandle* h = H(p);
    if (!h || !code) return FALSE;
    if (h->child) {
        if (h->status < 0) {
            int st = 0;
            if (waitpid(h->pid, &st, WNOHANG) == h->pid) h->status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
        }
        *code = h->status < 0 ? STILL_ACTIVE : (DWORD)h->status;
        return TRUE;
    }
    *code = kill(h->pid, 0) == 0 || errno == EPERM ? STILL_ACTIVE : 0;
    return TRUE;
}
WINBOOL TerminateProcess(HANDLE p, UINT)
{
    KHandle* h = H(p);
    return h && kill(h->pid, SIGKILL) == 0;
}
WINBOOL GetProcessTimes(HANDLE p, FILETIME* created, FILETIME* exited, FILETIME* kernel, FILETIME* user)
{
    KHandle* h = H(p);
    if (!h || h->kind != KHandle::Self) return FALSE;
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    auto ft = [](const timeval& t) {
        const uint64_t v = ((uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_usec) * 10;
        FILETIME f;
        f.dwLowDateTime = (DWORD)v;
        f.dwHighDateTime = (DWORD)(v >> 32);
        return f;
    };
    if (created) *created = {};
    if (exited) *exited = {};
    if (kernel) *kernel = ft(u.ru_stime);
    if (user) *user = ft(u.ru_utime);
    return TRUE;
}
WINBOOL GetProcessMemoryInfo(HANDLE p, PROCESS_MEMORY_COUNTERS* pmc, DWORD cb)   // (/proc/self/status: resident, its peak, the private part)
{
    KHandle* h = H(p);
    if (!h || h->kind != KHandle::Self || !pmc || cb < sizeof(PROCESS_MEMORY_COUNTERS)) return FALSE;
    std::ifstream in("/proc/self/status");
    std::map<std::string, size_t> kb;
    for (std::string line; std::getline(in, line);)
        if (const auto colon = line.find(':'); colon != std::string::npos) kb[line.substr(0, colon)] = std::strtoull(line.c_str() + colon + 1, nullptr, 10);
    pmc->WorkingSetSize = kb["VmRSS"] * 1024;
    pmc->PeakWorkingSetSize = kb["VmHWM"] * 1024;
    pmc->PagefileUsage = kb["RssAnon"] * 1024;
    pmc->PeakPagefileUsage = pmc->PeakWorkingSetSize;
    if (cb >= sizeof(PROCESS_MEMORY_COUNTERS_EX)) ((PROCESS_MEMORY_COUNTERS_EX*)pmc)->PrivateUsage = pmc->PagefileUsage;
    return TRUE;
}
HMODULE LoadLibraryW(LPCWSTR path) { return path ? dlopen(utf8(path).c_str(), RTLD_NOW | RTLD_LOCAL) : nullptr; }
void* GetProcAddress(HMODULE m, const char* name) { return m ? dlsym(m, name) : nullptr; }
WINBOOL FreeLibrary(HMODULE m) { return m && dlclose(m) == 0; }
// a thread's priority as its nice value (Linux's per-thread one): lower ones run less; raising it needs the privilege
int GetThreadPriority(HANDLE)
{
    errno = 0;
    const int nice = getpriority(PRIO_PROCESS, (id_t)gettid());
    return nice >= 10 ? THREAD_PRIORITY_LOWEST : nice > 0 ? THREAD_PRIORITY_BELOW_NORMAL : nice < 0 ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL;
}
WINBOOL SetThreadPriority(HANDLE, int p)
{
    const int nice = p <= THREAD_PRIORITY_LOWEST ? 10 : p < 0 ? 5 : p > 0 ? -5 : 0;
    return setpriority(PRIO_PROCESS, (id_t)gettid(), nice) == 0;
}
// a command line split as Windows' would be quoted ("a b" c)
static std::vector<std::string> commandArgs(LPCWSTR cmd)
{
    std::vector<std::string> args;
    if (cmd) {
        std::wstring c = cmd, cur;
        bool quoted = false, any = false;
        for (wchar_t ch : c) {
            if (ch == L'"') {
                quoted = !quoted;
                any = true;
            } else if (ch == L' ' && !quoted) {
                if (any || !cur.empty()) args.push_back(utf8(cur));
                cur.clear();
                any = false;
            } else cur += ch;
        }
        if (any || !cur.empty()) args.push_back(utf8(cur));
    }
    return args;
}
WINBOOL CreateProcessW(LPCWSTR app, LPWSTR cmd, void*, void*, WINBOOL, DWORD, void*, LPCWSTR dir, STARTUPINFOW*, PROCESS_INFORMATION* pi)
{
    // the command line's parts; the program its first part, or app
    std::vector<std::string> args = commandArgs(cmd);
    const std::string exe = app ? utf8(app) : args.empty() ? "" : args[0];
    if (exe.empty()) return FALSE;
    if (args.empty()) args.push_back(exe);
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (dir) posix_spawn_file_actions_addchdir_np(&fa, utf8(dir).c_str());
    pid_t pid = 0;
    const int r = posix_spawn(&pid, exe.c_str(), &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (r != 0) {
        gLastError = 2;
        return FALSE;
    }
    if (pi) {
        auto* h = handle(KHandle::Process);
        h->pid = pid;
        h->child = true;
        pi->hProcess = h;
        pi->hThread = nullptr;
        pi->dwProcessId = (DWORD)pid;
        pi->dwThreadId = 0;
    }
    return TRUE;
}
DWORD WaitForSingleObject(HANDLE p, DWORD ms)
{
    KHandle* h = H(p);
    if (!h || h->kind != KHandle::Process) return WAIT_FAILED;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms == INFINITE ? 1LL << 40 : ms);
    for (;;) {
        DWORD code = 0;
        GetExitCodeProcess(h, &code);
        if (code != STILL_ACTIVE) return WAIT_OBJECT_0;
        if (std::chrono::steady_clock::now() >= until) return WAIT_TIMEOUT;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
WINBOOL CloseHandle(HANDLE p)
{
    KHandle* h = H(p);
    if (!h) return FALSE;
    if (h->kind == KHandle::Self) return TRUE;
    if (h->kind == KHandle::Fd && h->fd > 2) ::close(h->fd);
    {
        std::lock_guard l(gHandles);
        gHandleSet.erase(h);
    }
    delete h;
    return TRUE;
}
DWORD GetModuleFileNameW(HMODULE, LPWSTR out, DWORD max)
{
    const std::wstring w = linkTarget("/proc/self/exe");
    if (!out || !max || w.empty()) return 0;
    const DWORD k = std::min<DWORD>((DWORD)w.size(), max - 1);
    std::wmemcpy(out, w.c_str(), k);
    out[k] = 0;
    return k;
}
WINBOOL GetComputerNameW(LPWSTR out, DWORD* n)
{
    char host[256] = {};
    if (gethostname(host, sizeof host - 1) != 0 || !n) return FALSE;
    const std::wstring w = fromUtf8(host);
    if (w.size() + 1 > *n) return FALSE;
    copyOut(w, out, *n, n);
    return TRUE;
}
DWORD GetActiveProcessorCount(WORD) { return (DWORD)std::max(1u, std::thread::hardware_concurrency()); }
DWORD GetTickCount() { return (DWORD)GetTickCount64(); }
void GetLocalTime(SYSTEMTIME* t)
{
    timeval tv;
    gettimeofday(&tv, nullptr);
    std::tm tm{};
    const time_t s = tv.tv_sec;
    localtime_r(&s, &tm);
    t->wYear = (WORD)(tm.tm_year + 1900);
    t->wMonth = (WORD)(tm.tm_mon + 1);
    t->wDayOfWeek = (WORD)tm.tm_wday;
    t->wDay = (WORD)tm.tm_mday;
    t->wHour = (WORD)tm.tm_hour;
    t->wMinute = (WORD)tm.tm_min;
    t->wSecond = (WORD)tm.tm_sec;
    t->wMilliseconds = (WORD)(tv.tv_usec / 1000);
}
void GetSystemTimeAsFileTime(FILETIME* t)   // (100 ns since 1601)
{
    timeval tv;
    gettimeofday(&tv, nullptr);
    const uint64_t v = ((uint64_t)tv.tv_sec + 11644473600ull) * 10000000ull + (uint64_t)tv.tv_usec * 10;
    t->dwLowDateTime = (DWORD)v;
    t->dwHighDateTime = (DWORD)(v >> 32);
}
DWORD GetTempPathW(DWORD n, LPWSTR out)
{
    const std::wstring w = tempDir() + L"/";
    if (!out || w.size() + 1 > n) return (DWORD)w.size() + 1;
    std::wmemcpy(out, w.c_str(), w.size() + 1);
    return (DWORD)w.size();
}
DWORD GetFileAttributesW(LPCWSTR path)
{
    struct stat st;
    if (!path || stat(utf8(path).c_str(), &st) != 0) {
        gLastError = ERROR_FILE_NOT_FOUND;
        return INVALID_FILE_ATTRIBUTES;
    }
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}
WINBOOL CreateDirectoryW(LPCWSTR path, void*)
{
    if (!path) return FALSE;
    if (mkdir(utf8(path).c_str(), 0755) == 0) return TRUE;
    gLastError = errno == EEXIST ? ERROR_ALREADY_EXISTS : ERROR_ACCESS_DENIED;
    return FALSE;
}
std::string win32ui_pipePath(const wchar_t* pipeName)   // "\\.\pipe\app" -> <this user's runtime folder>/app.sock
{
    std::wstring n = pipeName ? pipeName : L"";
    if (auto s = n.find_last_of(L"\\/"); s != std::wstring::npos) n = n.substr(s + 1);
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    return (run && *run ? std::string(run) : utf8(tempDir())) + "/" + utf8(n) + ".sock";
}
HANDLE CreateFileW(LPCWSTR path, DWORD access, DWORD, void*, DWORD disposition, DWORD, HANDLE)
{
    if (!path) {
        gLastError = ERROR_FILE_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    const std::wstring p = path;
    if (p.rfind(L"\\\\.\\pipe\\", 0) == 0) {   // a named pipe's client end: the server's Unix socket
        const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) {
            gLastError = ERROR_ACCESS_DENIED;
            return INVALID_HANDLE_VALUE;
        }
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::strncpy(a.sun_path, win32ui_pipePath(path).c_str(), sizeof a.sun_path - 1);
        if (connect(fd, (sockaddr*)&a, sizeof a) != 0) {
            ::close(fd);
            gLastError = ERROR_FILE_NOT_FOUND;
            return INVALID_HANDLE_VALUE;
        }
        auto* h = handle(KHandle::Fd);
        h->fd = fd;
        h->socket = true;
        return h;
    }
    int flags = (access & GENERIC_WRITE) ? ((access & GENERIC_READ) ? O_RDWR : O_WRONLY) : O_RDONLY;
    switch (disposition) {
    case CREATE_ALWAYS: flags |= O_CREAT | O_TRUNC; break;
    case CREATE_NEW: flags |= O_CREAT | O_EXCL; break;
    case OPEN_ALWAYS: flags |= O_CREAT; break;
    default: break;
    }
    const int fd = ::open(utf8(p).c_str(), flags | O_CLOEXEC, 0644);
    if (fd < 0) {
        gLastError = errno == ENOENT ? ERROR_FILE_NOT_FOUND : errno == EEXIST ? ERROR_ALREADY_EXISTS : ERROR_ACCESS_DENIED;
        return INVALID_HANDLE_VALUE;
    }
    auto* h = handle(KHandle::Fd);
    h->fd = fd;
    return h;
}
WINBOOL ReadFile(HANDLE f, void* buf, DWORD n, DWORD* got, void*)
{
    KHandle* h = H(f);
    if (!h || h->kind != KHandle::Fd) return FALSE;
    ssize_t r;
    do r = ::read(h->fd, buf, n);
    while (r < 0 && errno == EINTR);
    if (got) *got = r > 0 ? (DWORD)r : 0;
    return r >= 0;
}
WINBOOL WriteFile(HANDLE f, const void* buf, DWORD n, DWORD* wrote, void*)
{
    KHandle* h = H(f);
    if (!h || h->kind != KHandle::Fd) return FALSE;
    size_t done = 0;
    while (done < n) {   // (a socket's peer gone: an error, not SIGPIPE ending the program)
        const ssize_t r = h->socket ? ::send(h->fd, (const char*)buf + done, n - done, MSG_NOSIGNAL) : ::write(h->fd, (const char*)buf + done, n - done);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;
        }
        done += (size_t)r;
    }
    if (wrote) *wrote = (DWORD)done;
    return done == n;
}
WINBOOL FlushFileBuffers(HANDLE f)
{
    KHandle* h = H(f);
    return h && h->kind == KHandle::Fd && fsync(h->fd) == 0;
}
HANDLE GetStdHandle(DWORD which)
{
    static KHandle* std3[3] = { nullptr, nullptr, nullptr };
    const int i = which == STD_INPUT_HANDLE ? 0 : which == STD_OUTPUT_HANDLE ? 1 : 2;
    if (!std3[i]) {
        std3[i] = handle(KHandle::Fd);
        std3[i]->fd = i;
    }
    return std3[i];
}
int MultiByteToWideChar(UINT, DWORD, const char* s, int n, LPWSTR out, int max)
{
    if (!s) return 0;
    std::wstring w = fromUtf8(n < 0 ? std::string_view(s) : std::string_view(s, (size_t)n));
    if (n < 0) w.push_back(0);   // (-1: its terminator counted, as Windows')
    if (!out || !max) return (int)w.size();
    const int k = std::min((int)w.size(), max);
    std::wmemcpy(out, w.data(), (size_t)k);
    return k;
}
int WideCharToMultiByte(UINT, DWORD, LPCWSTR s, int n, char* out, int max, const char*, WINBOOL*)
{
    if (!s) return 0;
    std::string u = utf8(n < 0 ? std::wstring_view(s) : std::wstring_view(s, (size_t)n));
    if (n < 0) u.push_back(0);
    if (!out || !max) return (int)u.size();
    const int k = std::min((int)u.size(), max);
    std::memcpy(out, u.data(), (size_t)k);
    return k;
}

// ---- resources: the program's, registered by its generated table (ooidget_ui_resources) ----
struct HRSRC__ {
    const void* data;
    size_t size;
};
namespace {
std::map<std::pair<int, int>, HRSRC__>& resources()
{
    static std::map<std::pair<int, int>, HRSRC__> r;
    return r;
}
}
void ooidget_ui::registerResource(int id, int type, const void* data, size_t size) { resources()[{ id, type }] = { data, size }; }
HRSRC FindResourceW(HMODULE, LPCWSTR name, LPCWSTR type)
{
    if ((uintptr_t)name > 0xffff || (uintptr_t)type > 0xffff) return nullptr;   // (by number only, as the .rc gives them)
    auto it = resources().find({ (int)(uintptr_t)name, (int)(uintptr_t)type });
    return it == resources().end() ? nullptr : &it->second;
}
const void* LockResource(HGLOBAL g) { return g ? ((HRSRC__*)g)->data : nullptr; }
DWORD SizeofResource(HMODULE, HRSRC r) { return r ? (DWORD)r->size : 0; }
