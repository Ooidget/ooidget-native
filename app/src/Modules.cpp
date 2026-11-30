#include "Modules.h"
#include "Document.h"

namespace ooidget_app {

Modules::Modules(const char* bundleJson) : calls(parsed(bundleJson)) {}

std::string Modules::call(const std::string& module, const std::string& fn, const char* argumentJson)
{
    const std::string argument = argumentJson;
    const std::lock_guard<std::mutex> hold(lock);
    return calls.call(module, fn, argument);
}

}
