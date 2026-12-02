#include "FileDialogs.h"
#include "RenderValues.h"
#include <stdexcept>
#if !defined(_WIN32)
#include <shobjidl.h>
#include <windows.h>
#endif
#if defined(__linux__)
#include <dbus/dbus.h>
#endif

using json = nlohmann::json;

namespace ooidget_app {
namespace {
json status(const char* what, const std::string& reason = {})
{
    json answer = { { "status", what } };
    if (!reason.empty()) answer["reason"] = reason;
    return answer;
}

std::string text(const json& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end() || it->is_null()) return {};
    if (!it->is_string()) throw std::invalid_argument(std::string("a file dialog's \"") + key + "\" is text");
    return it->get<std::string>();
}

FileFilter parseFilter(const json& filter)
{
    if (!filter.is_object() || !filter.contains("patterns") || !filter["patterns"].is_array()) throw std::invalid_argument("a file dialog's filter is { name, patterns: [...] }");
    FileFilter out{ text(filter, "name"), {} };
    for (const json& pattern : filter["patterns"]) {
        if (!pattern.is_string()) throw std::invalid_argument("a filter's patterns are text, as \"*.png\"");
        out.patterns.push_back(pattern.get<std::string>());
    }
    return out;
}

FileDialogKind parseKind(const json& request)
{
    const std::string kind = text(request, "kind");
    if (kind == "open") return FileDialogKind::open;
    if (kind == "folder") return FileDialogKind::folder;
    if (kind == "save") return FileDialogKind::save;
    throw std::invalid_argument("a file dialog's kind is \"open\", \"folder\" or \"save\"");
}

json answerOf(const json& said)
{
    if (!said.is_object()) return status("cancelled", "the answer is not an object");
    const std::string given = text(said, "status");
    if (given == "unavailable" || given == "cancelled") return status(given.c_str(), text(said, "reason"));
    if (!said.contains("paths") || !said["paths"].is_array() || said["paths"].empty()) return status("cancelled");
    json answer = { { "status", "chosen" }, { "paths", said["paths"] } };
    if (said.contains("filter") && said["filter"].is_number_integer()) answer["filter"] = said["filter"];
    return answer;
}

#if defined(_WIN32)
// (Windows' own COM dialog is not wired here: callers degrade)
json showPanel(const FileDialogRequest&) { return status("unavailable", "file dialogs are not available on Windows yet"); }
#else
std::wstring spec(const FileFilter& filter)   // ("*.png;*.jpg", as IFileDialog has a type's globs)
{
    std::string joined;
    for (const std::string& pattern : filter.patterns) joined += (joined.empty() ? "" : ";") + pattern;
    return ooidget::render::wide(joined);
}

// the panel's types, kept alive while it is shown (COMDLG_FILTERSPEC points into them)
struct Types {
    std::vector<std::wstring> names, specs;
    std::vector<COMDLG_FILTERSPEC> list;
    explicit Types(const std::vector<FileFilter>& filters)
    {
        for (const FileFilter& f : filters) {
            names.push_back(ooidget::render::wide(f.name));
            specs.push_back(spec(f));
        }
        for (size_t i = 0; i < names.size(); ++i) list.push_back({ names[i].c_str(), specs[i].c_str() });
    }
};

void prepare(IFileDialog& dialog, const FileDialogRequest& r, const Types& types)
{
    DWORD options = 0;
    dialog.GetOptions(&options);
    if (r.kind == FileDialogKind::folder) options |= FOS_PICKFOLDERS;
    if (r.multiple && r.kind != FileDialogKind::save) options |= FOS_ALLOWMULTISELECT;
    dialog.SetOptions(options);
    if (!r.title.empty()) dialog.SetTitle(ooidget::render::wide(r.title).c_str());
    if (!r.name.empty()) dialog.SetFileName(ooidget::render::wide(r.name).c_str());
    if (!types.list.empty() && r.kind != FileDialogKind::folder) dialog.SetFileTypes((UINT)types.list.size(), types.list.data());
    if (IShellItem* folder = nullptr; !r.directory.empty() && SUCCEEDED(SHCreateItemFromParsingName(ooidget::render::wide(r.directory).c_str(), nullptr, &folder))) {
        dialog.SetFolder(folder);
        folder->Release();
    }
}

json chosen(IFileDialog& dialog, const FileDialogRequest& r)
{
    json paths = json::array();
    for (const std::wstring& p : dialog.picked) paths.push_back(ooidget::render::narrow(p));
    json answer = { { "status", "chosen" }, { "paths", paths } };
    UINT index = 0;
    if (!r.filters.empty() && SUCCEEDED(dialog.GetFileTypeIndex(&index)) && index >= 1) answer["filter"] = index - 1;
    return answer;
}

json showPanel(const FileDialogRequest& r)
{
    if (!fileChooserAvailable()) return status("unavailable", "no file chooser (xdg-desktop-portal) is running");
    IFileDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(r.kind == FileDialogKind::save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, &dialog)))
        return status("unavailable", "the file dialog could not be made");
    const Types types(r.filters);
    prepare(*dialog, r, types);
    const json answer = SUCCEEDED(dialog->Show(nullptr)) && !dialog->picked.empty() ? chosen(*dialog, r) : status("cancelled");
    dialog->Release();
    return answer;
}
#endif
}

FileDialogRequest parseFileDialogRequest(const json& request)
{
    if (!request.is_object()) throw std::invalid_argument("a file dialog's request is an object");
    FileDialogRequest out;
    out.kind = parseKind(request);
    out.title = text(request, "title");
    out.name = text(request, "name");
    out.directory = text(request, "directory");
    out.multiple = request.value("multiple", false);
    if (const auto it = request.find("filters"); it != request.end() && !it->is_null()) {
        if (!it->is_array()) throw std::invalid_argument("a file dialog's filters are an array");
        for (const json& filter : *it) out.filters.push_back(parseFilter(filter));
    }
    return out;
}

json fileDialogAnswer(const std::string& responded)
{
    if (responded.empty()) return status("cancelled");
    const json said = json::parse(responded, nullptr, false);
    if (said.is_discarded()) return status("cancelled", "the responder's answer is not JSON");
    if (said.is_null()) return status("cancelled");
    return answerOf(said);
}

bool fileChooserAvailable()
{
#if defined(__linux__)
    DBusError error;
    dbus_error_init(&error);
    DBusConnection* bus = dbus_bus_get_private(DBUS_BUS_SESSION, &error);
    if (!bus) {
        dbus_error_free(&error);
        return false;
    }
    dbus_connection_set_exit_on_disconnect(bus, FALSE);
    dbus_uint32_t reply = 0;
    const bool up = dbus_bus_start_service_by_name(bus, "org.freedesktop.portal.Desktop", 0, &reply, &error) != FALSE;   // (also true when it already runs)
    dbus_error_free(&error);
    dbus_connection_close(bus);
    dbus_connection_unref(bus);
    return up;
#else
    return true;
#endif
}

json FileDialogs::ask(const json& request, bool shown)
{
    const FileDialogRequest parsed = parseFileDialogRequest(request);
    if (responder_) return fileDialogAnswer(responder_(request.dump()));
    if (!shown) return status("unavailable", "the app has no window on screen: a headless app opens no dialog");
    return showPanel(parsed);
}

json FileDialogs::run(const json& request, bool shown)
{
    if (open_) return status("cancelled", "another file dialog is open");
    open_ = true;
    json answer;
    try {
        answer = ask(request, shown);
    } catch (const std::exception& e) {
        answer = status("cancelled", e.what());
    }
    open_ = false;
    return answer;
}

}
