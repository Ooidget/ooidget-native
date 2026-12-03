// oo_app_reveal's work: a file or folder shown in the desktop's file manager, asked for as JSON and answered as JSON, on the
// UI thread. What answers is, in order: the app's responder (a test's: nothing is ever opened), else - only while a window is
// shown - the desktop's file manager, else "unavailable": a headless app never opens one. A path that is not there is
// answered "missing" before any of that, so a test's responder only ever hears of things that exist.
//
// The request: { "path": absolute UTF-8 path, "select"?: true (default) - the item chosen in its folder; false - its folder
// opened (the folder itself, when the path is one) }.
// The answer: { "status": "shown" }, { "status": "missing", "reason" } or { "status": "unavailable", "reason" }.
//
// Linux, in order (the first that answers): org.freedesktop.FileManager1 ShowItems / ShowFolders on the session bus (what
// Files, Dolphin, Nemo, Thunar and the like serve); the desktop portal's org.freedesktop.portal.OpenURI.OpenDirectory (the
// item in its folder, whatever "select" says); and only where neither is on the bus, the opener program (xdg-open) given the
// folder as its one argument, started without a shell. Elsewhere: "unavailable".
#pragma once
#include <nlohmann/json.hpp>
#include <functional>
#include <string>

namespace ooidget_app {

struct RevealRequest {
    std::string path;   // absolute, as given (lexically cleaned)
    bool select = true;
};

// the request a JSON object says; throws std::invalid_argument, saying what is wrong
RevealRequest parseRevealRequest(const nlohmann::json& request);

// a responder's text as the answer JSON: a status it knows ("shown", "missing", "unavailable") passes; anything else, "" and
// "null" too, is "unavailable" with the reason
nlohmann::json revealAnswer(const std::string& responded);

// the path as a file: URI (every byte but letters, digits and -._~/ percent-encoded)
std::string fileUri(const std::string& path);

// the folder to open for a path: the path itself when it is a folder, else the folder it lies in
std::string folderOf(const std::string& path);

// Shown in the file manager through the chain above; opener is the last resort's program (looked up on PATH; nullptr: none).
// Never throws.
nlohmann::json showInFileManager(const RevealRequest& request, const char* opener);

class Reveals {
public:
    // the text a responder answers a request (as JSON) with; nullptr: none
    using Responder = std::function<std::string(const std::string& requestJson)>;
    void setResponder(Responder responder) { responder_ = std::move(responder); }
    // the request answered (UI thread). shown: whether the app has a window on screen. Never throws.
    nlohmann::json run(const nlohmann::json& request, bool shown);

private:
    Responder responder_;
};

}
