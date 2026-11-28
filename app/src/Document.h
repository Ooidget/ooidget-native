// A window's (or a snapshot's) document: the app's bundle with the kit's components beside it, and a host made ready to
// draw its root - the part a window and a headless snapshot share.
#pragma once
#include "Bundle.h"
#include "OoidgetHost.h"
#include <memory>
#include <string>
#include <vector>

namespace ooidget_app {
using json = nlohmann::json;

// an app's JSON argument: thrown when it can't be read or nests too deeply (no call lets it out: the C API catches)
json parsed(const char* text);

struct Document {
    std::shared_ptr<ooidget::Bundle> bundle;
    std::string root;
    std::vector<std::string> themes;

    // the bundle's text: its components, the kit's under them (an app's own of the same name wins)
    Document(const char* bundleJson, const char* rootName);
    const json& widget() const;   // the root's (thrown when the bundle has none of that name)
    ooidget_ui::OoidgetHost::Resolve resolver() const;
    void adopt(ooidget_ui::OoidgetHost& host) const;   // styles, the tokens of the themes on, its interactions' sources
};

}
