// win32ui.h's file dialogs on Linux (IFileDialog::Show): the desktop's own file chooser, xdg-desktop-portal's
// org.freedesktop.portal.FileChooser on the session bus (libdbus) - the panel GNOME, KDE or ooidget-os draws, as
// macOS's NSOpenPanel is the system's. Show asks for one (OpenFile, SaveFile) and waits for its answer (the request's
// Response signal), the program's windows painting and ticking meanwhile but taking no input, as Windows' dialog
// disables its owner. No portal on the bus (none running, no session bus): it ends as the user's Cancel would, and says
// so on stderr. The rest of the dialog (its types, options, results) is win32ui_linux.cpp's.
#include "win32ui_linux.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <dbus/dbus.h>
#include <optional>
#include <poll.h>
#include <sstream>
#include <string>
#include <strings.h>
#include <unistd.h>

namespace {
constexpr const char* kPortal = "org.freedesktop.portal.Desktop";
constexpr const char* kPortalPath = "/org/freedesktop/portal/desktop";
constexpr const char* kChooser = "org.freedesktop.portal.FileChooser";
constexpr const char* kRequest = "org.freedesktop.portal.Request";
constexpr HRESULT kCancelled = (HRESULT)0x800704C7;   // (HRESULT_FROM_WIN32(ERROR_CANCELLED))
constexpr int kPollMs = 10;   // (how often the windows are served while the panel is open)

using win32ui::fromUtf8;
using win32ui::utf8;

// a Win32 type's spec, "*.mp3;*.wav", as the portal's globs ("*.*", Windows' anything, as "*")
std::vector<std::string> patternsOf(const std::wstring& spec)
{
    std::vector<std::string> out;
    std::wstringstream s(spec);
    for (std::wstring part; std::getline(s, part, L';');) {
        while (!part.empty() && part.front() == L' ') part.erase(0, 1);
        if (!part.empty()) out.push_back(utf8(part == L"*.*" ? L"*" : part));
    }
    return out;
}
std::string patternExtension(const std::string& pattern) { return pattern.rfind("*.", 0) == 0 ? pattern.substr(2) : std::string(); }   // ("*.mp3": mp3; "*": none)

// ---- the request: OpenFile / SaveFile (s parent_window, s title, a{sv} options) -----------------------------------------
// one a{sv} entry: its key, then its value as a variant of `type`, written by `value` into the variant
template <class F> void entry(DBusMessageIter* dict, const char* key, const char* type, F value)
{
    DBusMessageIter e, v;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &e);
    dbus_message_iter_append_basic(&e, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&e, DBUS_TYPE_VARIANT, type, &v);
    value(&v);
    dbus_message_iter_close_container(&e, &v);
    dbus_message_iter_close_container(dict, &e);
}
void putString(DBusMessageIter* v, const std::string& s)
{
    const char* p = s.c_str();
    dbus_message_iter_append_basic(v, DBUS_TYPE_STRING, &p);
}
void putBool(DBusMessageIter* v, bool b)
{
    const dbus_bool_t x = b;
    dbus_message_iter_append_basic(v, DBUS_TYPE_BOOLEAN, &x);
}
void putPath(DBusMessageIter* v, const std::string& path)   // (ay: the bytes and their NUL, as the portal takes paths)
{
    DBusMessageIter a;
    dbus_message_iter_open_container(v, DBUS_TYPE_ARRAY, "y", &a);
    const char* p = path.c_str();
    dbus_message_iter_append_fixed_array(&a, DBUS_TYPE_BYTE, &p, (int)path.size() + 1);
    dbus_message_iter_close_container(v, &a);
}
void putFilter(DBusMessageIter* v, const std::pair<std::wstring, std::wstring>& type)   // (sa(us): a name, its globs - kind 0)
{
    DBusMessageIter s, a;
    dbus_message_iter_open_container(v, DBUS_TYPE_STRUCT, nullptr, &s);
    putString(&s, utf8(type.first));
    dbus_message_iter_open_container(&s, DBUS_TYPE_ARRAY, "(us)", &a);
    for (const auto& pattern : patternsOf(type.second)) {
        DBusMessageIter g;
        const dbus_uint32_t glob = 0;
        dbus_message_iter_open_container(&a, DBUS_TYPE_STRUCT, nullptr, &g);
        dbus_message_iter_append_basic(&g, DBUS_TYPE_UINT32, &glob);
        putString(&g, pattern);
        dbus_message_iter_close_container(&a, &g);
    }
    dbus_message_iter_close_container(&s, &a);
    dbus_message_iter_close_container(v, &s);
}

// the extension a saved file gets when its name has none: the type shown's, else the default one (as macOS's panel)
std::wstring saveExtension(const IFileDialog& d)
{
    if (d.typeIndex >= 1 && d.typeIndex <= d.types.size())
        for (const auto& p : patternsOf(d.types[d.typeIndex - 1].second))
            if (auto e = patternExtension(p); !e.empty()) return fromUtf8(e);
    return d.defExt;
}
std::wstring extensionOf(const std::wstring& name)   // (a file's: after the last dot of its last part)
{
    const size_t dot = name.find_last_of(L'.'), slash = name.find_last_of(L'/');
    return dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash) ? std::wstring() : name.substr(dot + 1);
}
std::wstring withExtension(const std::wstring& name, const std::wstring& ext) { return ext.empty() || name.empty() || !extensionOf(name).empty() ? name : name + L"." + ext; }

void putOptions(DBusMessageIter* args, const IFileDialog& d, const std::string& token)
{
    DBusMessageIter dict;
    dbus_message_iter_open_container(args, DBUS_TYPE_ARRAY, "{sv}", &dict);
    entry(&dict, "handle_token", "s", [&](DBusMessageIter* v) { putString(v, token); });
    entry(&dict, "modal", "b", [](DBusMessageIter* v) { putBool(v, true); });
    if (!d.save) {
        entry(&dict, "multiple", "b", [&](DBusMessageIter* v) { putBool(v, (d.options & FOS_ALLOWMULTISELECT) != 0); });
        entry(&dict, "directory", "b", [&](DBusMessageIter* v) { putBool(v, (d.options & FOS_PICKFOLDERS) != 0); });
    }
    if (!d.types.empty()) {
        entry(&dict, "filters", "a(sa(us))", [&](DBusMessageIter* v) {
            DBusMessageIter a;
            dbus_message_iter_open_container(v, DBUS_TYPE_ARRAY, "(sa(us))", &a);
            for (const auto& t : d.types) putFilter(&a, t);
            dbus_message_iter_close_container(v, &a);
        });
        const size_t shown = d.typeIndex >= 1 && d.typeIndex <= d.types.size() ? d.typeIndex - 1 : 0;
        entry(&dict, "current_filter", "(sa(us))", [&](DBusMessageIter* v) { putFilter(v, d.types[shown]); });
    }
    if (!d.folder.empty()) entry(&dict, "current_folder", "ay", [&](DBusMessageIter* v) { putPath(v, utf8(d.folder)); });
    if (d.save && !d.name.empty()) entry(&dict, "current_name", "s", [&](DBusMessageIter* v) { putString(v, utf8(withExtension(d.name, saveExtension(d)))); });
    dbus_message_iter_close_container(args, &dict);
}

DBusMessage* request(const IFileDialog& d, const std::string& token)
{
    DBusMessage* m = dbus_message_new_method_call(kPortal, kPortalPath, kChooser, d.save ? "SaveFile" : "OpenFile");
    const std::string parent;   // (none: a Wayland window is named by xdg-foreign's handle, which win32ui doesn't export)
    const std::string title = utf8(!d.title.empty() ? d.title : d.save ? L"Save" : L"Open");
    DBusMessageIter args;
    dbus_message_iter_init_append(m, &args);
    putString(&args, parent);
    putString(&args, title);
    putOptions(&args, d, token);
    return m;
}

// the Request object the portal will answer on: /org/freedesktop/portal/desktop/request/<our name, ':' gone and '.'
// as '_'>/<token> - its signal listened for before asking, so no answer is missed
std::string requestPath(DBusConnection* c, const std::string& token)
{
    std::string sender = dbus_bus_get_unique_name(c);
    if (!sender.empty() && sender[0] == ':') sender.erase(0, 1);
    for (char& ch : sender)
        if (ch == '.') ch = '_';
    return std::string(kPortalPath) + "/request/" + sender + "/" + token;
}
void listen(DBusConnection* c, const std::string& path)
{
    const std::string rule = "type='signal',interface='" + std::string(kRequest) + "',member='Response',path='" + path + "'";
    dbus_bus_add_match(c, rule.c_str(), nullptr);
}

// ---- the answer: Response (u code, a{sv} results) -----------------------------------------------------------------
struct Answer {
    dbus_uint32_t code = 2;   // (0 chosen, 1 cancelled, 2 ended otherwise)
    std::vector<std::wstring> paths;
    std::string filter;   // (the type chosen: its name)
};
std::wstring pathOfUri(const std::string& uri)   // file:///a%20b -> /a b (others: none)
{
    if (uri.rfind("file://", 0) != 0) return {};
    std::string p;
    for (size_t i = 7; i < uri.size(); ++i) {
        if (uri[i] == '%' && i + 2 < uri.size() && std::isxdigit((unsigned char)uri[i + 1]) && std::isxdigit((unsigned char)uri[i + 2])) {
            p += (char)std::strtol(uri.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else p += uri[i];
    }
    if (const size_t slash = p.find('/'); slash != 0) p.erase(0, slash);   // (file://host/path: the host gone)
    return fromUtf8(p);
}
void readUris(DBusMessageIter* v, Answer& a)   // (as)
{
    DBusMessageIter list;
    dbus_message_iter_recurse(v, &list);
    for (; dbus_message_iter_get_arg_type(&list) == DBUS_TYPE_STRING; dbus_message_iter_next(&list)) {
        const char* uri = nullptr;
        dbus_message_iter_get_basic(&list, &uri);
        if (auto p = pathOfUri(uri); !p.empty()) a.paths.push_back(p);
    }
}
void readFilter(DBusMessageIter* v, Answer& a)   // ((sa(us)): its name only)
{
    DBusMessageIter s;
    dbus_message_iter_recurse(v, &s);
    if (dbus_message_iter_get_arg_type(&s) != DBUS_TYPE_STRING) return;
    const char* name = nullptr;
    dbus_message_iter_get_basic(&s, &name);
    a.filter = name;
}
Answer readAnswer(DBusMessage* m)
{
    Answer a;
    DBusMessageIter args, dict;
    if (!dbus_message_iter_init(m, &args) || dbus_message_iter_get_arg_type(&args) != DBUS_TYPE_UINT32) return a;
    dbus_message_iter_get_basic(&args, &a.code);
    if (!dbus_message_iter_next(&args) || dbus_message_iter_get_arg_type(&args) != DBUS_TYPE_ARRAY) return a;
    for (dbus_message_iter_recurse(&args, &dict); dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&dict)) {
        DBusMessageIter e, v;
        const char* key = nullptr;
        dbus_message_iter_recurse(&dict, &e);
        dbus_message_iter_get_basic(&e, &key);
        dbus_message_iter_next(&e);
        dbus_message_iter_recurse(&e, &v);
        if (std::string(key) == "uris") readUris(&v, a);
        else if (std::string(key) == "current_filter") readFilter(&v, a);
    }
    return a;
}

// ---- waiting: the windows served, their input dropped, until the Response comes ------------------------------------------
bool isInput(UINT m) { return (m >= WM_KEYFIRST && m <= WM_KEYLAST) || (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || (m >= WM_NCMOUSEMOVE && m <= WM_NCMOUSEMOVE + 0xD); }
void serveWindows(std::optional<int>& quit)   // (a WM_QUIT kept, to post again once the panel is gone)
{
    for (MSG msg; PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE);) {
        if (msg.message == WM_QUIT) quit = (int)msg.wParam;
        else if (!isInput(msg.message)) DispatchMessageW(&msg);
    }
}
std::optional<Answer> waitForAnswer(DBusConnection* c, const std::string& path)
{
    int fd = -1;
    dbus_connection_get_unix_fd(c, &fd);
    std::optional<int> quit;
    std::optional<Answer> answer;
    while (!answer && dbus_connection_get_is_connected(c)) {
        serveWindows(quit);
        pollfd p{ fd, POLLIN, 0 };
        poll(&p, 1, kPollMs);
        dbus_connection_read_write(c, 0);
        while (DBusMessage* m = dbus_connection_pop_message(c)) {
            if (const char* at = dbus_message_get_path(m); dbus_message_is_signal(m, kRequest, "Response") && at && path == at) answer = readAnswer(m);
            dbus_message_unref(m);
        }
    }
    if (quit) PostQuitMessage(*quit);
    return answer;
}

// the request sent: the Request's path the portal answers on (its own, should it differ), or none - no portal
std::optional<std::string> ask(DBusConnection* c, const IFileDialog& d)
{
    static int count = 0;
    const std::string token = "win32ui" + std::to_string(getpid()) + "_" + std::to_string(++count);
    std::string path = requestPath(c, token);
    listen(c, path);
    DBusMessage* m = request(d, token);
    DBusError e;
    dbus_error_init(&e);
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(c, m, DBUS_TIMEOUT_USE_DEFAULT, &e);
    dbus_message_unref(m);
    if (!reply) {
        std::fprintf(stderr, "win32ui: no file chooser (xdg-desktop-portal: %s) - \"%s\" cancelled\n", e.message, utf8(d.title).c_str());
        dbus_error_free(&e);
        return std::nullopt;
    }
    const char* handle = nullptr;
    if (dbus_message_get_args(reply, nullptr, DBUS_TYPE_OBJECT_PATH, &handle, DBUS_TYPE_INVALID) && path != handle) {
        path = handle;   // (an older portal's own path)
        listen(c, path);
    }
    dbus_message_unref(reply);
    return path;
}

// what was chosen, as IFileDialog has it: the files and the type (1-based) - a saved file's by its name's extension,
// given the chosen type's when it had none (as macOS's panel)
void take(IFileDialog& d, const Answer& a)
{
    d.picked = a.paths;
    for (UINT i = 0; i < d.types.size(); ++i)
        if (utf8(d.types[i].first) == a.filter) d.typeIndex = i + 1;
    if (!d.save) return;
    d.picked[0] = withExtension(d.picked[0], saveExtension(d));
    const std::string ext = utf8(extensionOf(d.picked[0]));
    if (ext.empty()) return;
    for (UINT i = 0; i < d.types.size(); ++i)
        for (const auto& p : patternsOf(d.types[i].second))
            if (strcasecmp(patternExtension(p).c_str(), ext.c_str()) == 0) d.typeIndex = i + 1;
}
}

HRESULT IFileDialog::Show(HWND)
{
    DBusError e;
    dbus_error_init(&e);
    DBusConnection* c = dbus_bus_get_private(DBUS_BUS_SESSION, &e);   // (its own: the menu bar's shared one runs on the window loop)
    if (!c) {
        std::fprintf(stderr, "win32ui: no session bus (%s) - \"%s\" cancelled\n", e.message, utf8(title).c_str());
        dbus_error_free(&e);
        return kCancelled;
    }
    dbus_connection_set_exit_on_disconnect(c, FALSE);
    picked.clear();
    std::optional<Answer> answer;
    if (const auto path = ask(c, *this)) answer = waitForAnswer(c, *path);
    dbus_connection_close(c);
    dbus_connection_unref(c);
    if (!answer || answer->code != 0 || answer->paths.empty()) return kCancelled;
    take(*this, *answer);
    return S_OK;
}
