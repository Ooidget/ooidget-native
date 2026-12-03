// "Reveal in the file manager" (Reveal.h) without a window: a request parsed or refused, a path that is not there, a
// responder's text made an answer, who answers (responder, else "unavailable" while nothing is shown) - and, on Linux, the
// chain to the file manager against a bus of its own whose services this test plays: FileManager1's ShowItems and
// ShowFolders, the portal's OpenDirectory (the file descriptor it is given is the item's), and the opener program (a
// script that writes its argument down). The bus has no service files, so nothing real is ever started or opened.
#include "Reveal.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#if defined(__linux__)
#include <dbus/dbus.h>
#include <atomic>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#endif

using json = nlohmann::json;
using namespace ooidget_app;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(cond)                                                                                                                                                                                    \
    do {                                                                                                                                                                                               \
        if (!(cond)) {                                                                                                                                                                                 \
            std::fprintf(stderr, "FAILED: %s (line %d)\n", #cond, __LINE__);                                                                                                                           \
            ++failures;                                                                                                                                                                                \
        }                                                                                                                                                                                              \
    } while (0)

namespace {
fs::path scratch;   // (a folder of this test's, made at the start, removed at the end)

bool refused(const json& request)
{
    try {
        parseRevealRequest(request);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void requests()
{
    const RevealRequest plain = parseRevealRequest(json{ { "path", "/tmp/a/../b.png" } });
    CHECK(plain.path == "/tmp/b.png" && plain.select);
    CHECK(!parseRevealRequest(json{ { "path", "/tmp" }, { "select", false } }).select);
    CHECK(parseRevealRequest(json{ { "path", "/tmp" }, { "select", nullptr } }).select);
    CHECK(refused(json::array()));
    CHECK(refused(json::object()));
    CHECK(refused(json{ { "path", "" } }));
    CHECK(refused(json{ { "path", 3 } }));
    CHECK(refused(json{ { "path", "relative/file.png" } }));
    CHECK(refused(json{ { "path", "-rf" } }));
    CHECK(refused(json{ { "path", std::string("/tmp/a\0b", 8) } }));
    CHECK(refused(json{ { "path", "/tmp" }, { "select", "yes" } }));
}

void helpers()
{
    CHECK(fileUri("/home/a b/ü#1.png") == "file:///home/a%20b/%C3%BC%231.png");
    CHECK(fileUri("/a-b_c.d~e") == "file:///a-b_c.d~e");
    CHECK(folderOf(scratch.string()) == scratch.string());
    CHECK(folderOf((scratch / "nothing.txt").string()) == scratch.string());
}

void answers()
{
    CHECK(revealAnswer(R"({"status":"shown"})")["status"] == "shown");
    const json missing = revealAnswer(R"({"status":"missing","reason":"gone"})");
    CHECK(missing["status"] == "missing" && missing["reason"] == "gone");
    CHECK(revealAnswer(R"({"status":"unavailable"})")["status"] == "unavailable");
    for (const char* bad : { "", "null", "not json", "{}", R"({"status":"chosen"})", R"({"status":3})", "[]" }) {
        const json answer = revealAnswer(bad);
        CHECK(answer["status"] == "unavailable" && answer.contains("reason"));
    }
}

void who()
{
    const fs::path file = scratch / "there.txt";
    std::ofstream(file) << "x";
    const json request = { { "path", file.string() } };
    Reveals reveals;
    CHECK(reveals.run(request, false)["status"] == "unavailable");   // (nothing shown, no responder: no file manager)
    CHECK(reveals.run(json{ { "path", (scratch / "gone.txt").string() } }, false)["status"] == "missing");
    CHECK(reveals.run(json{ { "path", "relative" } }, false)["status"] == "unavailable");   // (told, never thrown)
    std::string heard;
    reveals.setResponder([&](const std::string& r) {
        heard = r;
        return std::string(R"({"status":"shown"})");
    });
    CHECK(reveals.run(request, false)["status"] == "shown");   // (the responder answers headless too)
    CHECK(json::parse(heard)["path"] == file.string() && json::parse(heard)["select"] == true);
    heard.clear();
    CHECK(reveals.run(json{ { "path", (scratch / "gone.txt").string() } }, false)["status"] == "missing" && heard.empty());   // (never asked about what is not there)
    reveals.setResponder([](const std::string&) { return std::string(); });
    CHECK(reveals.run(request, true)["status"] == "unavailable");
    reveals.setResponder(nullptr);
    CHECK(reveals.run(request, false)["status"] == "unavailable");
}

#if defined(__linux__)
// What a service heard: the member called and its text arguments or, for a descriptor, where it points.
struct Heard {
    std::atomic<int> calls{ 0 };
    std::string member, uri, startup, fdTarget;
};

struct Service {
    const char* name;
    const char* reply;   // "": a normal reply; else the error name to answer with
    Heard heard;
    std::atomic<bool> ready{ false }, stop{ false };
    std::thread thread;
};

void listen(Service& s)
{
    DBusError error;
    dbus_error_init(&error);
    DBusConnection* bus = dbus_bus_get_private(DBUS_BUS_SESSION, &error);
    if (!bus) return;
    // (a name just let go of by the last service may take the daemon a moment to free)
    for (int tries = 0; tries < 200 && !s.ready; ++tries) {
        if (dbus_bus_request_name(bus, s.name, DBUS_NAME_FLAG_DO_NOT_QUEUE, &error) == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) s.ready = true;
        else usleep(10000);
    }
    while (!s.stop) {
        dbus_connection_read_write(bus, 20);
        while (DBusMessage* m = dbus_connection_pop_message(bus)) {
            if (dbus_message_get_type(m) == DBUS_MESSAGE_TYPE_METHOD_CALL && dbus_message_has_destination(m, s.name)) {
                s.heard.member = dbus_message_get_member(m);
                DBusMessageIter args;
                dbus_message_iter_init(m, &args);
                if (dbus_message_iter_get_arg_type(&args) == DBUS_TYPE_ARRAY) {   // (ShowItems / ShowFolders: as, s)
                    DBusMessageIter list;
                    dbus_message_iter_recurse(&args, &list);
                    const char* uri = "";
                    dbus_message_iter_get_basic(&list, &uri);
                    s.heard.uri = uri;
                    dbus_message_iter_next(&args);
                    const char* startup = "?";
                    dbus_message_iter_get_basic(&args, &startup);
                    s.heard.startup = startup;
                } else {   // (OpenDirectory: s, h, a{sv})
                    dbus_message_iter_next(&args);
                    int fd = -1;
                    dbus_message_iter_get_basic(&args, &fd);
                    char target[512] = {};
                    const ssize_t n = readlink(("/proc/self/fd/" + std::to_string(fd)).c_str(), target, sizeof target - 1);
                    s.heard.fdTarget = n > 0 ? std::string(target, (size_t)n) : "";
                    close(fd);
                }
                DBusMessage* reply = *s.reply ? dbus_message_new_error(m, s.reply, "refused") : dbus_message_new_method_return(m);
                if (!*s.reply && s.heard.member == "OpenDirectory") {
                    const char* handle = "/org/freedesktop/portal/desktop/request/1";
                    dbus_message_append_args(reply, DBUS_TYPE_OBJECT_PATH, &handle, DBUS_TYPE_INVALID);
                }
                ++s.heard.calls;   // (before the reply: the caller may count as soon as it has it)
                dbus_connection_send(bus, reply, nullptr);
                dbus_connection_flush(bus);
                dbus_message_unref(reply);
            }
            dbus_message_unref(m);
        }
    }
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
}

// a service that has the bus's name before the test goes on
void start(Service& s)
{
    s.thread = std::thread(listen, std::ref(s));
    for (int i = 0; i < 300 && !s.ready; ++i) usleep(10000);
    CHECK(s.ready);
}
void finish(Service& s)
{
    s.stop = true;
    s.thread.join();
}

std::string readAll(const fs::path& file)
{
    std::ifstream in(file);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

// an opener that writes the folder it was given down (and fails when it is told to)
std::string openerScript(const std::string& name, int exitCode)
{
    const fs::path script = scratch / name;
    std::ofstream(script) << "#!/bin/sh\nprintf %s \"$1\" > " << (scratch / (name + ".out")).string() << "\nexit " << exitCode << "\n";
    chmod(script.c_str(), 0755);
    return script.string();
}

void fileManagerThenPortalThenOpener(const fs::path& file)
{
    const RevealRequest item{ file.string(), true }, folder{ file.string(), false };
    const std::string opener = openerScript("opener.sh", 0);
    // 1. nothing on the bus: the opener, with the folder
    CHECK(showInFileManager(item, opener.c_str())["status"] == "shown");
    CHECK(readAll(scratch / "opener.sh.out") == scratch.string());
    CHECK(showInFileManager(item, openerScript("failing.sh", 3).c_str())["status"] == "unavailable");
    CHECK(showInFileManager(item, nullptr)["status"] == "unavailable");
    CHECK(showInFileManager(item, "/nonexistent/opener")["status"] == "unavailable");
    // 2. only the portal: OpenDirectory, with a descriptor of the item (or, for "select": false, of the folder)
    Service portal{ "org.freedesktop.portal.Desktop", "" };
    start(portal);
    CHECK(showInFileManager(item, nullptr)["status"] == "shown");
    CHECK(portal.heard.member == "OpenDirectory" && portal.heard.fdTarget == file.string());
    CHECK(showInFileManager(folder, nullptr)["status"] == "shown" && portal.heard.fdTarget == scratch.string());
    // 3. the file manager too: it is asked first, the portal not at all
    Service manager{ "org.freedesktop.FileManager1", "" };
    start(manager);
    const int portalCalls = portal.heard.calls;
    CHECK(showInFileManager(item, nullptr)["status"] == "shown");
    CHECK(manager.heard.member == "ShowItems" && manager.heard.uri == fileUri(file.string()) && manager.heard.startup.empty());
    CHECK(showInFileManager(folder, nullptr)["status"] == "shown");
    CHECK(manager.heard.member == "ShowFolders" && manager.heard.uri == fileUri(scratch.string()));
    CHECK(portal.heard.calls == portalCalls);
    finish(manager);
    // 4. a file manager that answers with an error: the portal is asked; both failing: told, and the opener is not run
    Service broken{ "org.freedesktop.FileManager1", "org.freedesktop.DBus.Error.Failed" };
    start(broken);
    CHECK(showInFileManager(item, nullptr)["status"] == "shown" && portal.heard.calls == portalCalls + 1);
    finish(portal);
    fs::remove(scratch / "opener.sh.out");
    const json both = showInFileManager(item, opener.c_str());
    CHECK(both["status"] == "unavailable" && both["reason"] == "refused" && !fs::exists(scratch / "opener.sh.out"));
    finish(broken);
}

// the bus: dbus-daemon with a configuration of its own - no service files, so no name can start anything on its own
struct Bus {
    pid_t pid = 0;
    FILE* out = nullptr;
};
Bus startBus(const fs::path& config)
{
    std::ofstream(config) << R"(<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen><auth>EXTERNAL</auth>
        <policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>)";
    const std::string command = "dbus-daemon --config-file=" + config.string() + " --nofork --print-address=1 --print-pid=1 </dev/null 2>/dev/null";
    FILE* out = popen(command.c_str(), "r");
    char address[512] = {}, pid[64] = {};
    if (!out || !std::fgets(address, sizeof address, out) || !std::fgets(pid, sizeof pid, out)) return {};
    std::string where = address;
    while (!where.empty() && (where.back() == '\n' || where.back() == ' ')) where.pop_back();
    setenv("DBUS_SESSION_BUS_ADDRESS", where.c_str(), 1);
    return { (pid_t)std::atoi(pid), out };
}

void chain(const fs::path& file)
{
    const Bus bus = startBus(scratch / "bus.conf");
    if (bus.pid <= 0) {
        std::printf("reveal: no dbus-daemon here: the file manager's chain was not run\n");
        return;
    }
    fileManagerThenPortalThenOpener(file);
    kill(bus.pid, SIGTERM);
    pclose(bus.out);
}

// no session bus to be had: told at once. In a process of its own - libdbus keeps the first address it was given.
void noBus(const fs::path& file)
{
    const pid_t child = fork();
    if (child == 0) {
        setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/bus", 1);
        _exit(showInFileManager(RevealRequest{ file.string(), true }, nullptr)["status"] == "unavailable" ? 0 : 1);
    }
    int wstatus = 0;
    waitpid(child, &wstatus, 0);
    CHECK(WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0);
}
#endif
}

int main()
{
    scratch = fs::temp_directory_path() / ("ooidget-reveal-test-" + std::to_string(getpid()));
    fs::create_directories(scratch);
    const fs::path file = scratch / "item.txt";
    std::ofstream(file) << "x";
    requests();
    helpers();
    answers();
    who();
#if defined(__linux__)
    noBus(file);
    chain(file);
#endif
    fs::remove_all(scratch);
    if (!failures) std::printf("reveal: all passed\n");
    return failures ? 1 : 0;
}
