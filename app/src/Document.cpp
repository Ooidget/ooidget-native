#include "Document.h"
#include "ImageCache.h"
#include "JsonDepth.h"
#include "Kit.h"
#include "SchemaCheck.h"
#include <stdexcept>

namespace ooidget_app {

void giveEnvironment(ooidget_ui::OoidgetHost& host, json env)
{
    const auto less = env.find("reducedMotion");
    host.reducedMotion = less != env.end() && less->is_boolean() && less->get<bool>();
    if (env != host.hostEnv) host.hostEnv = std::move(env);
}

json parsed(const char* text)
{
    if (!text) return json();
    if (ooidget::jsonDeeperThan(text, ooidget::kJsonDepthLimit)) throw std::invalid_argument("JSON nested too deeply");
    return json::parse(text);
}

namespace {
json withKit(json bundle)
{
    if (!bundle.is_object()) throw std::invalid_argument("a bundle is a JSON object");
    json& components = bundle["components"];
    if (!components.is_object()) components = json::object();
    for (const auto& [name, component] : ooidget_ui::kit::bundle()["components"].items())
        if (!components.contains(name)) components[name] = component;
    return bundle;
}

void adoptImages(ooidget_ui::OoidgetHost& host, const std::filesystem::path& root)
{
    if (host.asset || root.empty()) return;
    // One cache a host (so a window): repaints and theme changes read the same bytes until the file changes.
    // Contract: the returned bytes are valid only until the next asset() call (the host decodes them within the call).
    // The cache relies on it: a later call may evict the entry, and nothing may keep the pointer.
    host.asset = [images = std::make_shared<ImageCache>(root)](const std::string& name) {
        // (an unavailable image has no pixels, but keeps its layout and caption)
        return images->find(pathFromUtf8(name));
    };
}
}

Document::Document(const char* bundleJson, const char* rootName, std::filesystem::path images) : root(rootName ? rootName : ""), imageRoot(std::move(images))
{
    const std::string text = bundleJson ? bundleJson : "";
    bundle = std::make_shared<ooidget::Bundle>(withKit(parsed(text.c_str())), text);
    widget();
}

const json& Document::widget() const
{
    const json* w = bundle->widget(root);
    if (!w) throw std::invalid_argument("the bundle has no component " + root);
    return *w;
}

const json& Document::component(const std::string& name) const
{
    static const json none;
    const auto found = bundle->components.find(name);
    return found != bundle->components.end() ? *found : none;
}

json Document::activeThemes() const
{
    if (!themes.empty()) return themes;
    const json::json_pointer own("/$metadata/activeThemes");
    return bundle->tokenFile.is_object() ? bundle->tokenFile.value(own, json::array()) : json::array();
}

ooidget_ui::OoidgetHost::Resolve Document::resolver() const
{
    return [b = bundle](const std::string& name) { return b->widget(name); };
}

void Document::adopt(ooidget_ui::OoidgetHost& host) const
{
    host.styles = bundle->styles;
    host.tokens = bundle->tokensFor(themes, json::object());
    host.behaviourOf = bundle->behaviourOf();
    adoptImages(host, imageRoot);
}

void Document::mergeState(ooidget_ui::OoidgetHost& host, const std::string& rootName, json& into, const json& patch, json* seen) const
{
    const auto errors = ooidget::schema::patchErrors(component(rootName), patch);
    if (!errors.empty()) {
        std::string why = "the state does not fit the root's props";
        for (const auto& error : errors) why += "; " + error;
        throw std::invalid_argument(why);
    }
    for (const auto& [key, value] : patch.items()) {
        if (key == "#boxes") {   // (the host's drawings: the window's own, no root's state, kept across roots)
            host.setBoxes(value);
            continue;
        }
        into[key] = value;
        if (seen) (*seen)[key] = value;
    }
}

}
