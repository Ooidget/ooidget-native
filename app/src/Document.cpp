#include "Document.h"
#include "JsonDepth.h"
#include "Kit.h"
#include <stdexcept>

namespace ooidget_app {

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
}

Document::Document(const char* bundleJson, const char* rootName) : root(rootName ? rootName : "")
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

ooidget_ui::OoidgetHost::Resolve Document::resolver() const
{
    return [b = bundle](const std::string& name) { return b->widget(name); };
}

void Document::adopt(ooidget_ui::OoidgetHost& host) const
{
    host.styles = bundle->styles;
    host.tokens = bundle->tokensFor(themes, json::object());
    host.behaviourOf = bundle->behaviourOf();
}

}
