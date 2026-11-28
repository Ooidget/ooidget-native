// Linux's file dialogs (compat/win32ui_portal.cpp) against a stand-in for the desktop's file chooser: an
// org.freedesktop.portal.FileChooser of the test's own on the session bus, which notes what it was asked and answers
// as it is told. Run on a session bus of the test's own (dbus-run-session -- ooidget_ui_tests "[filechooser]"); with
// none, or one whose portal is the desktop's, skipped.
#include <catch2/catch_test_macros.hpp>
#include "win32ui.h"
#include <atomic>
#include <cstdlib>
#include <dbus/dbus.h>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
// what the stand-in was asked: its method, title and options
struct Asked {
    std::string method, title, name, folder;
    bool multiple = false;
    std::vector<std::string> filters;   // (their names)
};
// what it answers: the Response's code, its files (URIs) and the type chosen
struct Answer {
    dbus_uint32_t code = 0;
    std::vector<std::string> uris;
    std::string filter;
};

void readOption(DBusMessageIter* entry, Asked& asked, std::string& token)
{
    const char* key = nullptr;
    DBusMessageIter v, inner;
    dbus_message_iter_get_basic(entry, &key);
    dbus_message_iter_next(entry);
    dbus_message_iter_recurse(entry, &v);
    const std::string k = key;
    const char* s = nullptr;
    if (k == "handle_token" || k == "current_name") {
        dbus_message_iter_get_basic(&v, &s);
        (k == "handle_token" ? token : asked.name) = s;
    } else if (k == "multiple") {
        dbus_bool_t b = FALSE;
        dbus_message_iter_get_basic(&v, &b);
        asked.multiple = b;
    } else if (k == "current_folder") {
        const char* bytes = nullptr;
        int n = 0;
        dbus_message_iter_recurse(&v, &inner);
        dbus_message_iter_get_fixed_array(&inner, &bytes, &n);
        asked.folder.assign(bytes, n > 0 ? n - 1 : 0);   // (its NUL left out)
    } else if (k == "filters") {
        for (dbus_message_iter_recurse(&v, &inner); dbus_message_iter_get_arg_type(&inner) == DBUS_TYPE_STRUCT; dbus_message_iter_next(&inner)) {
            DBusMessageIter filter;
            dbus_message_iter_recurse(&inner, &filter);
            dbus_message_iter_get_basic(&filter, &s);
            asked.filters.push_back(s);
        }
    }
}

// one a{sv} entry of the Response's results, its variant of `type` written by `value`
template <class F> void result(DBusMessageIter* dict, const char* key, const char* type, F value)
{
    DBusMessageIter e, v;
    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &e);
    dbus_message_iter_append_basic(&e, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&e, DBUS_TYPE_VARIANT, type, &v);
    value(&v);
    dbus_message_iter_close_container(&e, &v);
    dbus_message_iter_close_container(dict, &e);
}

// The stand-in portal: on a thread of its own, its own connection, the portal's name; each request answered at once
class FakePortal {
public:
    explicit FakePortal(Answer answer) : answer_(std::move(answer))
    {
        conn_ = dbus_bus_get_private(DBUS_BUS_SESSION, nullptr);
        named_ = conn_ && dbus_bus_request_name(conn_, "org.freedesktop.portal.Desktop", DBUS_NAME_FLAG_DO_NOT_QUEUE, nullptr) == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER;
        if (named_) thread_ = std::thread([this] { run(); });
    }
    ~FakePortal()
    {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
        if (conn_) {
            dbus_connection_close(conn_);
            dbus_connection_unref(conn_);
        }
    }
    bool ready() const { return named_; }
    Asked asked() const
    {
        std::lock_guard g(lock_);
        return asked_;
    }

private:
    void run()
    {
        while (!stop_ && dbus_connection_read_write(conn_, 20))
            while (DBusMessage* m = dbus_connection_pop_message(conn_)) {
                if (dbus_message_is_method_call(m, kChooser, "OpenFile") || dbus_message_is_method_call(m, kChooser, "SaveFile")) respond(m);
                dbus_message_unref(m);
            }
    }
    // the request noted, its handle replied, then its Response sent - on the Request's path, as the portal's are
    void respond(DBusMessage* call)
    {
        std::string token;
        {
            std::lock_guard g(lock_);
            DBusMessageIter args, dict;
            const char* s = nullptr;
            asked_.method = dbus_message_get_member(call);
            dbus_message_iter_init(call, &args);
            dbus_message_iter_next(&args);   // (the parent window: none)
            dbus_message_iter_get_basic(&args, &s);
            asked_.title = s;
            dbus_message_iter_next(&args);
            for (dbus_message_iter_recurse(&args, &dict); dbus_message_iter_get_arg_type(&dict) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&dict)) {
                DBusMessageIter entry;
                dbus_message_iter_recurse(&dict, &entry);
                readOption(&entry, asked_, token);
            }
        }
        std::string sender = dbus_message_get_sender(call) + 1;   // (":1.5" -> "1_5")
        for (char& c : sender)
            if (c == '.') c = '_';
        const std::string path = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
        const char* handle = path.c_str();
        DBusMessage* reply = dbus_message_new_method_return(call);
        dbus_message_append_args(reply, DBUS_TYPE_OBJECT_PATH, &handle, DBUS_TYPE_INVALID);
        dbus_connection_send(conn_, reply, nullptr);
        dbus_message_unref(reply);
        sendResponse(path);
    }
    void sendResponse(const std::string& path)
    {
        DBusMessage* m = dbus_message_new_signal(path.c_str(), "org.freedesktop.portal.Request", "Response");
        DBusMessageIter args, dict;
        dbus_message_iter_init_append(m, &args);
        dbus_message_iter_append_basic(&args, DBUS_TYPE_UINT32, &answer_.code);
        dbus_message_iter_open_container(&args, DBUS_TYPE_ARRAY, "{sv}", &dict);
        result(&dict, "uris", "as", [&](DBusMessageIter* v) {
            DBusMessageIter list;
            dbus_message_iter_open_container(v, DBUS_TYPE_ARRAY, "s", &list);
            for (const auto& u : answer_.uris) {
                const char* p = u.c_str();
                dbus_message_iter_append_basic(&list, DBUS_TYPE_STRING, &p);
            }
            dbus_message_iter_close_container(v, &list);
        });
        result(&dict, "current_filter", "(sa(us))", [&](DBusMessageIter* v) {
            DBusMessageIter filter, globs;
            const char* name = answer_.filter.c_str();
            dbus_message_iter_open_container(v, DBUS_TYPE_STRUCT, nullptr, &filter);
            dbus_message_iter_append_basic(&filter, DBUS_TYPE_STRING, &name);
            dbus_message_iter_open_container(&filter, DBUS_TYPE_ARRAY, "(us)", &globs);
            dbus_message_iter_close_container(&filter, &globs);
            dbus_message_iter_close_container(v, &filter);
        });
        dbus_message_iter_close_container(&args, &dict);
        dbus_connection_send(conn_, m, nullptr);
        dbus_connection_flush(conn_);
        dbus_message_unref(m);
    }
    static constexpr const char* kChooser = "org.freedesktop.portal.FileChooser";
    const Answer answer_;
    DBusConnection* conn_ = nullptr;
    bool named_ = false;
    std::atomic<bool> stop_{ false };
    std::thread thread_;
    mutable std::mutex lock_;
    Asked asked_;
};

// a COM object of win32ui's, released when done with
template <class T> struct Com {
    T* p = nullptr;
    Com() = default;
    explicit Com(T* x) : p(x) {}
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com()
    {
        if (p) p->Release();
    }
    T* operator->() const { return p; }
};
Com<IFileDialog> dialog(bool save)
{
    IFileDialog* d = nullptr;
    CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, &d);
    return Com<IFileDialog>(d);
}
// the test skipped where the stand-in can't be the bus's portal
void needPortal(const FakePortal& portal)
{
    if (!std::getenv("DBUS_SESSION_BUS_ADDRESS")) SKIP("no session bus");
    if (!portal.ready()) SKIP("the session bus has a portal of its own");
}
}

TEST_CASE("an open dialog asks the desktop's file chooser and takes the files it answers", "[filechooser]")
{
    FakePortal portal({ 0, { "file:///music/a%20track.wav", "file:///music/%C3%A9t%C3%A9.mp3" }, "Everything" });
    needPortal(portal);
    auto d = dialog(false);
    const COMDLG_FILTERSPEC types[] = { { L"Audio", L"*.wav;*.mp3" }, { L"Everything", L"*.*" } };
    d->SetFileTypes(2, types);
    d->SetOptions(FOS_ALLOWMULTISELECT);
    Com<IShellItem> folder;
    SHCreateItemFromParsingName(L"/music/new mixes", nullptr, &folder.p);
    d->SetFolder(folder.p);
    d->SetTitle(L"Add tracks");
    REQUIRE(d->Show(nullptr) == S_OK);
    const Asked asked = portal.asked();
    CHECK(asked.method == "OpenFile");
    CHECK(asked.title == "Add tracks");
    CHECK(asked.multiple);
    CHECK(asked.folder == "/music/new mixes");
    CHECK(asked.filters == std::vector<std::string>{ "Audio", "Everything" });
    Com<IShellItemArray> items;
    REQUIRE(static_cast<IFileOpenDialog*>(d.p)->GetResults(&items.p) == S_OK);
    REQUIRE(items->items.size() == 2);
    CHECK(items->items[0] == L"/music/a track.wav");
    CHECK(items->items[1] == L"/music/été.mp3");
    UINT type = 0;
    d->GetFileTypeIndex(&type);
    CHECK(type == 2);   // (the type chosen in the panel, 1-based)
}

TEST_CASE("a save dialog gives a name without one the chosen type's extension", "[filechooser]")
{
    const COMDLG_FILTERSPEC types[] = { { L"WAV", L"*.wav" }, { L"FLAC", L"*.flac" } };
    SECTION("the name offered and the file answered, each given it")
    {
        FakePortal portal({ 0, { "file:///mixes/friday" }, "FLAC" });
        needPortal(portal);
        auto d = dialog(true);
        d->SetFileTypes(2, types);
        d->SetFileTypeIndex(2);
        d->SetFileName(L"mix");
        REQUIRE(d->Show(nullptr) == S_OK);
        const Asked asked = portal.asked();
        CHECK(asked.method == "SaveFile");
        CHECK(asked.title == "Save");
        CHECK(asked.name == "mix.flac");
        Com<IShellItem> item;
        REQUIRE(d->GetResult(&item.p) == S_OK);
        CHECK(item->path == L"/mixes/friday.flac");
    }
    SECTION("a name typed with an extension keeps it, and its type is that extension's")
    {
        FakePortal portal({ 0, { "file:///mixes/friday.WAV" }, "FLAC" });
        needPortal(portal);
        auto d = dialog(true);
        d->SetFileTypes(2, types);
        REQUIRE(d->Show(nullptr) == S_OK);
        Com<IShellItem> item;
        REQUIRE(d->GetResult(&item.p) == S_OK);
        CHECK(item->path == L"/mixes/friday.WAV");
        UINT type = 0;
        d->GetFileTypeIndex(&type);
        CHECK(type == 1);
    }
}

TEST_CASE("a file chooser cancelled ends the dialog as Cancel, with no file", "[filechooser]")
{
    FakePortal portal({ 1, {}, "" });
    needPortal(portal);
    auto d = dialog(false);
    CHECK(d->Show(nullptr) == (HRESULT)0x800704C7);
    Com<IShellItem> item;
    CHECK(d->GetResult(&item.p) == E_FAIL);
}
