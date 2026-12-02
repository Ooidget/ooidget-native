// The file dialogs' requests and answers (FileDialogs.h) without a window: a request parsed or refused, a responder's
// text made an answer, who answers (responder, else "unavailable" while nothing is shown), one dialog at a time - and, on
// Linux, that a missing desktop portal is told, not hung on.
#include "FileDialogs.h"
#include <cstdio>
#include <cstdlib>

using json = nlohmann::json;
using namespace ooidget_app;

static int failures = 0;
#define CHECK(cond)                                                                                                                                                                                    \
    do {                                                                                                                                                                                               \
        if (!(cond)) {                                                                                                                                                                                 \
            std::fprintf(stderr, "FAILED: %s (line %d)\n", #cond, __LINE__);                                                                                                                           \
            ++failures;                                                                                                                                                                                \
        }                                                                                                                                                                                              \
    } while (0)

namespace {
bool refused(const json& request)
{
    try {
        parseFileDialogRequest(request);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void requests()
{
    const auto r = parseFileDialogRequest(json::parse(R"({"kind":"save","title":"Export","name":"a.png","directory":"/tmp",
        "filters":[{"name":"Images","patterns":["*.png","*.jpg"]}],"multiple":true})"));
    CHECK(r.kind == FileDialogKind::save && r.title == "Export" && r.name == "a.png" && r.directory == "/tmp" && r.multiple);
    CHECK(r.filters.size() == 1 && r.filters[0].name == "Images" && r.filters[0].patterns.size() == 2);
    CHECK(parseFileDialogRequest(json{ { "kind", "folder" } }).kind == FileDialogKind::folder);
    CHECK(refused(json::array()));
    CHECK(refused(json{ { "kind", "delete" } }));
    CHECK(refused(json{ { "title", "no kind" } }));
    CHECK(refused(json{ { "kind", "open" }, { "title", 3 } }));
    CHECK(refused(json{ { "kind", "open" }, { "filters", json::array({ "*.png" }) } }));
    CHECK(refused(json{ { "kind", "open" }, { "filters", json::array({ json{ { "patterns", json::array({ 1 }) } } }) } }));
}

void answers()
{
    CHECK(fileDialogAnswer("")["status"] == "cancelled");
    CHECK(fileDialogAnswer("null")["status"] == "cancelled");
    CHECK(fileDialogAnswer("not json")["status"] == "cancelled" && fileDialogAnswer("not json").contains("reason"));
    CHECK(fileDialogAnswer(R"({"paths":[]})")["status"] == "cancelled");
    const json one = fileDialogAnswer(R"({"paths":["/a/b.png"],"filter":1})");
    CHECK(one["status"] == "chosen" && one["paths"][0] == "/a/b.png" && one["filter"] == 1);
    CHECK(fileDialogAnswer(R"({"status":"unavailable","reason":"none"})")["reason"] == "none");
    CHECK(fileDialogAnswer(R"({"status":"cancelled"})")["status"] == "cancelled");
}

void who()
{
    FileDialogs dialogs;
    const json request = { { "kind", "open" } };
    // nothing shown, no responder: unavailable, and no panel
    CHECK(dialogs.run(request, false)["status"] == "unavailable");
    std::string heard;
    dialogs.setResponder([&](const std::string& r) {
        heard = r;
        return std::string(R"({"paths":["/x"]})");
    });
    CHECK(dialogs.run(request, false)["status"] == "chosen");   // (the responder answers headless too)
    CHECK(json::parse(heard)["kind"] == "open");
    CHECK(dialogs.run(json{ { "kind", "bogus" } }, false)["status"] == "cancelled");   // (a bad request: told, never thrown)
    // a dialog opened while one is: cancelled
    dialogs.setResponder([&](const std::string&) { return dialogs.run(request, false).dump(); });
    const json outer = dialogs.run(request, false);
    CHECK(outer["status"] == "cancelled" && outer["reason"] == "another file dialog is open");
    dialogs.setResponder(nullptr);
    CHECK(dialogs.run(request, false)["status"] == "unavailable");
}

void portal()
{
#if defined(__linux__)
    setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent/bus", 1);
    CHECK(!fileChooserAvailable());   // (no bus: said so at once)
#endif
}
}

int main()
{
    requests();
    answers();
    who();
    portal();
    if (!failures) std::printf("file dialogs: all passed\n");
    return failures ? 1 : 0;
}
