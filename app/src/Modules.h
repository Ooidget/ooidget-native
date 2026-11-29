// A bundle's code modules called by the app (oo_app_call): the UI's script run for the app's own use - one grammar for a
// component and the code behind it - as ECMAScript modules in a QuickJS of its own, without a component's globals
// (measure, token) and with limits for whole documents.
#pragma once
#include <map>
#include <memory>
#include <mutex>
#include <string>

namespace ooidget_app {

class Modules {
public:
    explicit Modules(const char* bundleJson);
    ~Modules();
    // module's export fn called with the argument (JSON text): its result as JSON text. Thrown: no such module or
    // function, an argument that is not JSON, or a call that failed (the script's error, its memory or time spent).
    // Any thread, one call at a time.
    std::string call(const std::string& module, const std::string& fn, const char* argumentJson);

private:
    struct Runtime;
    std::map<std::string, std::string> sources;   // (module name -> source; unchanged after construction)
    std::mutex lock;   // (guards runtime)
    std::unique_ptr<Runtime> runtime;   // (made by the first call)
};

}
