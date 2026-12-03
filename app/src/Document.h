// A window's (or a snapshot's) document: the app's bundle with the kit's components beside it, and a host made ready to
// draw its root - the part a window and a headless snapshot share.
#pragma once
#include "Bundle.h"
#include "OoidgetHost.h"
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ooidget_app {
using json = nlohmann::json;

// a host given its environment: env as its components read it, and its motion as env.reducedMotion says - the core's
// own switch, which env alone does not turn
void giveEnvironment(ooidget_ui::OoidgetHost& host, nlohmann::json env);

// an app's JSON argument: thrown when it can't be read or nests too deeply (no call lets it out: the C API catches)
json parsed(const char* text);

inline std::filesystem::path pathFromUtf8(std::string_view name) { return std::u8string(name.begin(), name.end()); }

struct Document {
    std::shared_ptr<ooidget::Bundle> bundle;
    std::string root;
    std::vector<std::string> themes;

    // the bundle's text: its components, the kit's under them (an app's own of the same name wins)
    Document(const char* bundleJson, const char* rootName, std::filesystem::path images = {});
    const json& widget() const;   // the root's (thrown when the bundle has none of that name)
    const json& component(const std::string& name) const;   // (the bundle's component of that name; null: none)
    json activeThemes() const;   // (env.themes: the themes put on; none named, the document's own active ones)
    ooidget_ui::OoidgetHost::Resolve resolver() const;
    void adopt(ooidget_ui::OoidgetHost& host) const;   // styles, the tokens of the themes on, its interactions' sources
    // patch's members into `into`, a state of rootName's, checked against its props first: all of them or none (throws,
    // saying why). "#boxes" are the host's drawings, no root's state. `seen`, when given, takes them as the app's own.
    void mergeState(ooidget_ui::OoidgetHost& host, const std::string& rootName, json& into, const json& patch, json* seen) const;

private:
    std::filesystem::path imageRoot;
};

}
