#include "Modules.h"
#include "Document.h"

namespace ooidget_app {

Modules::Modules(const char* bundleJson) : bundle(parsed(bundleJson))
{
    if (!bundle.is_object()) throw std::invalid_argument("a bundle is a JSON object");
}

// the module's runtime, made at its first call; none kept for a name the bundle has no module of (its call says so)
Modules::Own& Modules::own(const std::string& module)
{
    const std::lock_guard<std::mutex> hold(lock);
    const auto components = bundle.find("components");
    const bool known = components != bundle.end() && components->is_object() && components->contains(module);
    auto& found = runtimes[known ? module : std::string()];
    if (!found) found = std::make_unique<Own>(bundle);
    return *found;
}

std::string Modules::call(const std::string& module, const std::string& fn, const char* argumentJson)
{
    const std::string argument = argumentJson;
    Own& runtime = own(module);
    const std::lock_guard<std::mutex> hold(runtime.lock);
    return runtime.calls.call(module, fn, argument);
}

}
