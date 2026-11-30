// A bundle's code modules called by the app (oo_app_call), from any thread: the core's ModuleCalls, which says how they
// run. Each module called has a runtime of its own, its calls one at a time: a long one - a worker thread's - holds up
// no other module's, and a failed one's runtime is the only one lost.
#pragma once
#include "ModuleCalls.h"
#include <nlohmann/json.hpp>
#include <map>
#include <memory>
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
    struct Own {
        explicit Own(const nlohmann::json& bundle) : calls(bundle) {}
        std::mutex lock;   // (one call of a module at a time)
        ooidget::ModuleCalls calls;
    };
    Own& own(const std::string& module);
    const nlohmann::json bundle;
    std::mutex lock;   // (the runtimes' list)
    std::map<std::string, std::unique_ptr<Own>> runtimes;
};

}
