// A bundle's code modules called by the app (oo_app_call), from any thread, one call at a time: the core's ModuleCalls,
// which says how they run.
#pragma once
#include "ModuleCalls.h"
#include <mutex>
#include <string>

namespace ooidget_app {

class Modules {
public:
    explicit Modules(const char* bundleJson);
    // module's export fn called with the argument (JSON text): its result as JSON text. Thrown as ModuleCalls::call
    // throws.
    std::string call(const std::string& module, const std::string& fn, const char* argumentJson);

private:
    std::mutex lock;   // (one call at a time)
    ooidget::ModuleCalls calls;
};

}
