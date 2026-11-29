// The tests' bundle and states, from tests/fixtures (OOIDGET_APP_FIXTURES): each <name>.json a component, the <name>.js
// beside it its code module, a .js with no component a module of its own; <name>.state.json a root's state.
#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fixtures {

inline std::string readText(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

inline std::string state(const char* name) { return readText(std::filesystem::path(OOIDGET_APP_FIXTURES) / (std::string(name) + ".state.json")); }

inline std::string bundle()
{
    nlohmann::json components = nlohmann::json::object();
    for (const auto& entry : std::filesystem::directory_iterator(OOIDGET_APP_FIXTURES)) {
        const auto file = entry.path();
        const std::string name = file.stem().string();
        if (file.extension() == ".js") components[name]["module"] = readText(file);
        else if (file.extension() == ".json" && !name.ends_with(".state")) components[name].update(nlohmann::json::parse(readText(file)));
    }
    return nlohmann::json{ { "components", components } }.dump();
}

}
