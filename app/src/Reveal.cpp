#include "Reveal.h"
#include <cctype>
#include <filesystem>
#include <stdexcept>
#if defined(__linux__)
#include <dbus/dbus.h>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;
#endif

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace ooidget_app {
namespace {
json status(const char* what, const std::string& reason = {})
{
    json answer = { { "status", what } };
    if (!reason.empty()) answer["reason"] = reason;
    return answer;
}

// (a UTF-8 path as the platform's own: Linux and macOS take the bytes)
fs::path nativePath(const std::string& utf8) { return fs::path(utf8); }

bool isFolder(const std::string& path)
{
    std::error_code ignored;
    return fs::is_directory(nativePath(path), ignored);
}

// (a link counts as there even when its target is not: it is the link that is shown)
bool isThere(const std::string& path)
{
    std::error_code ignored;
    return fs::exists(fs::symlink_status(nativePath(path), ignored));
}

#if defined(__linux__)
enum class Call { done, absent, failed };   // absent: nothing there to ask (so the next way is tried)
struct Outcome {
    Call call = Call::done;
    std::string reason;
};
constexpr int kReplyMs = 10000;   // (a file manager that is not running is started by the bus first)
constexpr int kOpenerWaitMs = 1000;

Outcome sent(DBusConnection* bus, DBusMessage* message)
{
    if (!message) return { Call::failed, "out of memory" };
    DBusError error;
    dbus_error_init(&error);
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, message, kReplyMs, &error);
    dbus_message_unref(message);
    if (reply) {
        dbus_message_unref(reply);
        return {};
    }
    const std::string name = error.name ? error.name : "", text = error.message ? error.message : "no reply";
    dbus_error_free(&error);
    const bool absent = name == DBUS_ERROR_SERVICE_UNKNOWN || name == DBUS_ERROR_NAME_HAS_NO_OWNER || name == DBUS_ERROR_UNKNOWN_METHOD || name == DBUS_ERROR_UNKNOWN_OBJECT;
    return { absent ? Call::absent : Call::failed, text };
}

DBusConnection* openBus()
{
    DBusError error;
    dbus_error_init(&error);
    DBusConnection* bus = dbus_bus_get_private(DBUS_BUS_SESSION, &error);
    dbus_error_free(&error);
    if (bus) dbus_connection_set_exit_on_disconnect(bus, FALSE);
    return bus;
}

void closeBus(DBusConnection* bus)
{
    if (!bus) return;
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
}

// ShowItems(as uris, s startup_id) chooses the item in its folder; ShowFolders(as, s) opens the folder
Outcome viaFileManager(DBusConnection* bus, const RevealRequest& r)
{
    DBusMessage* m = dbus_message_new_method_call("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", r.select ? "ShowItems" : "ShowFolders");
    if (!m) return { Call::failed, "out of memory" };
    const std::string uri = fileUri(r.select ? r.path : folderOf(r.path));
    const char* uris = uri.c_str();
    const char* startupId = "";
    DBusMessageIter args, list;
    dbus_message_iter_init_append(m, &args);
    dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "s", &list);
    dbus_message_iter_append_basic(&list, DBUS_TYPE_STRING, &uris);
    dbus_message_iter_close_container(&args, &list);
    dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &startupId);
    return sent(bus, m);
}

// OpenDirectory(s parent_window, h fd, a{sv} options): the file manager with the item chosen, whatever "select" says
Outcome viaPortal(DBusConnection* bus, const RevealRequest& r)
{
    const std::string target = r.select ? r.path : folderOf(r.path);
    const int fd = open(target.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);   // (non-blocking: a FIFO would wait for a writer)
    if (fd < 0) return { Call::failed, std::string("cannot open ") + target + ": " + std::strerror(errno) };
    DBusMessage* m = dbus_message_new_method_call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.OpenURI", "OpenDirectory");
    Outcome outcome{ Call::failed, "out of memory" };
    if (m) {
        const char* noWindow = "";
        DBusMessageIter args, options;
        dbus_message_iter_init_append(m, &args);
        dbus_message_iter_append_basic(&args, DBUS_TYPE_STRING, &noWindow);
        dbus_message_iter_append_basic(&args, DBUS_TYPE_UNIX_FD, &fd);   // (libdbus keeps its own copy)
        dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "{sv}", &options);
        dbus_message_iter_close_container(&args, &options);
        outcome = sent(bus, m);
    }
    close(fd);
    return outcome;
}

// The opener, run without a shell: one argument, the folder (absolute, so never read as an option). Waits a moment for a
// quick failure; one still running then is the file manager itself (some openers exec it) and is left to run, reaped by a
// thread that only waits.
Outcome viaOpener(const char* opener, const RevealRequest& r)
{
    if (!opener) return { Call::absent, "no file manager is on the session bus and there is no opener program" };
    const std::string folder = folderOf(r.path);
    char* argv[] = { const_cast<char*>(opener), const_cast<char*>(folder.c_str()), nullptr };
    posix_spawn_file_actions_t quiet;
    posix_spawn_file_actions_init(&quiet);
    posix_spawn_file_actions_addopen(&quiet, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&quiet, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&quiet, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    const int started = posix_spawnp(&pid, opener, &quiet, nullptr, argv, environ);
    posix_spawn_file_actions_destroy(&quiet);
    if (started != 0) return { Call::failed, std::string("cannot start ") + opener + ": " + std::strerror(started) };
    for (int waited = 0; waited < kOpenerWaitMs; waited += 10) {
        int wstatus = 0;
        if (waitpid(pid, &wstatus, WNOHANG) == pid) return WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0 ? Outcome{} : Outcome{ Call::failed, std::string(opener) + " did not open the folder" };
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::thread([pid] { waitpid(pid, nullptr, 0); }).detach();
    return {};
}
#endif
}

RevealRequest parseRevealRequest(const json& request)
{
    if (!request.is_object()) throw std::invalid_argument("a reveal's request is an object");
    const auto path = request.find("path");
    if (path == request.end() || !path->is_string() || path->get<std::string>().empty()) throw std::invalid_argument("a reveal's \"path\" is the file's absolute path, as text");
    RevealRequest out;
    out.path = path->get<std::string>();
    if (out.path.find('\0') != std::string::npos) throw std::invalid_argument("a reveal's \"path\" has a NUL in it");
    if (!nativePath(out.path).is_absolute()) throw std::invalid_argument("a reveal's \"path\" is absolute: " + out.path);
    out.path = nativePath(out.path).lexically_normal().string();
    if (const auto select = request.find("select"); select != request.end() && !select->is_null()) {
        if (!select->is_boolean()) throw std::invalid_argument("a reveal's \"select\" is true or false");
        out.select = select->get<bool>();
    }
    return out;
}

json revealAnswer(const std::string& responded)
{
    const json said = responded.empty() ? json() : json::parse(responded, nullptr, false);
    if (said.is_discarded()) return status("unavailable", "the responder's answer is not JSON");
    const std::string given = said.is_object() && said.value("status", json()).is_string() ? said["status"].get<std::string>() : "";
    if (given == "shown" || given == "missing" || given == "unavailable") return status(given.c_str(), said.value("reason", std::string()));
    return status("unavailable", "the responder gave no status");
}

std::string fileUri(const std::string& path)
{
    static const char* digits = "0123456789ABCDEF";
    std::string uri = "file://";
    for (const unsigned char c : path) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || c == '/') {
            uri += (char)c;
        } else {
            uri += '%';
            uri += digits[c >> 4];
            uri += digits[c & 15];
        }
    }
    return uri;
}

std::string folderOf(const std::string& path)
{
    if (isFolder(path)) return path;
    return nativePath(path).parent_path().string();
}

json showInFileManager(const RevealRequest& request, const char* opener)
{
#if defined(__linux__)
    DBusConnection* bus = openBus();
    const Outcome noBus{ Call::absent, "there is no session bus" };
    const Outcome manager = bus ? viaFileManager(bus, request) : noBus;
    const Outcome portal = !bus || manager.call == Call::done ? noBus : viaPortal(bus, request);
    closeBus(bus);
    if (manager.call == Call::done || portal.call == Call::done) return status("shown");
    if (manager.call == Call::absent && portal.call == Call::absent) {
        const Outcome last = viaOpener(opener, request);
        return last.call == Call::done ? status("shown") : status("unavailable", last.reason);
    }
    return status("unavailable", portal.call == Call::failed ? portal.reason : manager.reason);
#else
    (void)request;
    (void)opener;
    return status("unavailable", "showing a file in the file manager is not wired on this platform yet");
#endif
}

json Reveals::run(const json& request, bool shown)
{
    try {
        const RevealRequest parsed = parseRevealRequest(request);
        if (!isThere(parsed.path)) return status("missing", "there is nothing at " + parsed.path);
        if (responder_) return revealAnswer(responder_(json{ { "path", parsed.path }, { "select", parsed.select } }.dump()));
        if (!shown) return status("unavailable", "the app has no window on screen: a headless app opens no file manager");
        return showInFileManager(parsed, "xdg-open");
    } catch (const std::exception& e) {
        return status("unavailable", e.what());
    }
}

}
