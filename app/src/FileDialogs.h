// oo_app_file_dialog's dialogs: an open, folder or save panel asked for as JSON and answered as JSON, on the UI thread.
// What answers is, in order: the app's responder (a test's: no panel is ever shown), else the system's panel - on Linux
// xdg-desktop-portal's FileChooser, as ooidget-native's own dialogs - but only while a window is shown, else "unavailable":
// a headless app never opens one.
//
// The request: { "kind": "open" | "folder" | "save", "title"?, "name"? (the suggested file name), "directory"? (where it
// starts), "filters"? [{ "name", "patterns": ["*.png", "*.jpg"] }], "multiple"? (open only) }.
// The answer: { "status": "chosen", "paths": [UTF-8], "filter"?: index of the filter picked }, { "status": "cancelled" }
// or { "status": "unavailable", "reason" } - cancelled may carry a "reason" too, where the dialog failed.
#pragma once
#include <nlohmann/json.hpp>
#include <functional>
#include <string>
#include <vector>

namespace ooidget_app {

enum class FileDialogKind { open, folder, save };

struct FileFilter {
    std::string name;
    std::vector<std::string> patterns;
};

struct FileDialogRequest {
    FileDialogKind kind = FileDialogKind::open;
    std::string title, name, directory;
    std::vector<FileFilter> filters;
    bool multiple = false;
};

// the request a JSON object says; throws std::invalid_argument, saying what is wrong
FileDialogRequest parseFileDialogRequest(const nlohmann::json& request);

// an answer, normalised: a responder's text as the answer JSON - empty, "null" or no paths: cancelled; text that is not an
// answer: cancelled, with the reason
nlohmann::json fileDialogAnswer(const std::string& responded);

// Linux: whether the desktop's portal can be reached (its name on the session bus, started if it can be); elsewhere true
bool fileChooserAvailable();

class FileDialogs {
public:
    // the text a responder answers a request (as JSON) with, in the answer's form; "" or "null" cancels. nullptr: none
    using Responder = std::function<std::string(const std::string& requestJson)>;
    void setResponder(Responder responder) { responder_ = std::move(responder); }
    // the request answered (UI thread). shown: whether the app has a window on screen for a panel to belong to. Never
    // throws; a second request while one is open is cancelled, saying so.
    nlohmann::json run(const nlohmann::json& request, bool shown);

private:
    nlohmann::json ask(const nlohmann::json& request, bool shown);
    Responder responder_;
    bool open_ = false;
};

}
