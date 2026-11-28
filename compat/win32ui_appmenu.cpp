// win32ui_appmenu.h: the program's menu as a com.canonical.dbusmenu object on the session bus (libdbus), on the window
// layer's poll loop. The menu is read through Win32's own calls (GetMenuItemCount / GetMenuItemInfoW) into a flat list
// as it is shown: each item's dbusmenu id its place in the list (0 the root), its command the WM_COMMAND id a click
// posts. An item's text is Win32's - "&Copy\tCtrl+C": its label (& the mnemonic, dbusmenu's _) and its shortcut.
#include "win32ui_appmenu.h"
#include "win32ui_linux.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dbus/dbus.h>
#include <iterator>

namespace win32ui::appmenu {
namespace {
constexpr const char* kPath = "/MenuBar";
constexpr const char* kMenu = "com.canonical.dbusmenu";
constexpr const char* kRegistrar = "org.ooidget.AppMenu";
constexpr const char* kRegistrarPath = "/org/ooidget/AppMenu";
constexpr const char* kIntrospection = R"xml(<node>
 <interface name="com.canonical.dbusmenu">
  <method name="GetLayout"><arg type="i" direction="in"/><arg type="i" direction="in"/><arg type="as" direction="in"/><arg type="u" direction="out"/><arg type="(ia{sv}av)" direction="out"/></method>
  <method name="GetGroupProperties"><arg type="ai" direction="in"/><arg type="as" direction="in"/><arg type="a(ia{sv})" direction="out"/></method>
  <method name="GetProperty"><arg type="i" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
  <method name="Event"><arg type="i" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="in"/><arg type="u" direction="in"/></method>
  <method name="EventGroup"><arg type="a(isvu)" direction="in"/><arg type="ai" direction="out"/></method>
  <method name="AboutToShow"><arg type="i" direction="in"/><arg type="b" direction="out"/></method>
  <method name="AboutToShowGroup"><arg type="ai" direction="in"/><arg type="ai" direction="out"/><arg type="ai" direction="out"/></method>
  <signal name="LayoutUpdated"><arg type="u"/><arg type="i"/></signal>
  <signal name="ItemsPropertiesUpdated"><arg type="a(ia{sv})"/><arg type="a(ias)"/></signal>
  <property name="Version" type="u" access="read"/>
  <property name="TextDirection" type="s" access="read"/>
  <property name="Status" type="s" access="read"/>
  <property name="IconThemePath" type="as" access="read"/>
 </interface>
 <interface name="org.freedesktop.DBus.Properties">
  <method name="Get"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
  <method name="GetAll"><arg type="s" direction="in"/><arg type="a{sv}" direction="out"/></method>
 </interface>
 <interface name="org.freedesktop.DBus.Introspectable">
  <method name="Introspect"><arg type="s" direction="out"/></method>
 </interface>
</node>)xml";

struct Item {
    UINT command = 0;   // (its WM_COMMAND id)
    std::string label;   // (dbusmenu's: _ before the mnemonic)
    std::vector<std::string> shortcut;   // (one chord: its modifiers, then its key - "Control", "c")
    bool popup = false, enabled = true, checked = false, separator = false;
    std::vector<int> children;
};

struct Bus {
    DBusConnection* conn = nullptr;
    bool tried = false;
    std::vector<DBusWatch*> watches;
    HWND window = nullptr;
    std::string appId;
    std::vector<Item> items = { Item{} };   // (the root first)
    uint32_t revision = 0;
} gBus;

// ---- the menu, read ---------------------------------------------------------------------------------------------------
// Win32's "&Save\tCtrl+S": the label with dbusmenu's mnemonic, and the shortcut's keys
void parseText(const std::string& text, Item& item)
{
    const size_t tab = text.find('\t');
    const std::string label = text.substr(0, tab);
    for (size_t i = 0; i < label.size(); ++i) {
        if (label[i] == '&') {
            if (i + 1 < label.size() && label[i + 1] == '&') item.label += label[++i];
            else item.label += '_';
        } else if (label[i] == '_') item.label += "__";
        else item.label += label[i];
    }
    if (tab == std::string::npos) return;
    const std::string keys = text.substr(tab + 1);
    for (size_t start = 0; start < keys.size();) {
        size_t end = keys.find('+', start + 1);   // (from start + 1: in "Ctrl++" the second + is the key)
        if (end == std::string::npos) end = keys.size();
        std::string key = keys.substr(start, end - start);
        if (key == "Ctrl") key = "Control";
        else if (key == "Win" || key == "Meta") key = "Super";
        else if (key.size() == 1 && key[0] >= 'A' && key[0] <= 'Z') key[0] = (char)(key[0] - 'A' + 'a');   // (a letter: its keysym)
        item.shortcut.push_back(key);
        start = end + 1;
    }
}

void addChildren(HMENU menu, int parent)   // (the menu's items appended to the list, depth first, as parent's children)
{
    const int count = GetMenuItemCount(menu);
    for (int i = 0; i < count; ++i) {
        wchar_t text[256];
        MENUITEMINFOW mi{};
        mi.cbSize = sizeof mi;
        mi.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING;
        mi.dwTypeData = text;
        mi.cch = (UINT)std::size(text);
        if (!GetMenuItemInfoW(menu, (UINT)i, TRUE, &mi)) continue;
        Item item;
        item.command = mi.wID;
        item.separator = mi.fType & MFT_SEPARATOR;
        item.enabled = !(mi.fState & MFS_DISABLED);
        item.checked = mi.fState & MFS_CHECKED;
        item.popup = mi.hSubMenu != nullptr;
        if (!item.separator) parseText(utf8(std::wstring_view(text, mi.cch)), item);
        const int id = (int)gBus.items.size();
        gBus.items.push_back(std::move(item));
        gBus.items[(size_t)parent].children.push_back(id);
        if (mi.hSubMenu) addChildren(mi.hSubMenu, id);
    }
}

const Item* itemOf(int id) { return id >= 0 && (size_t)id < gBus.items.size() ? &gBus.items[(size_t)id] : nullptr; }

// ---- the replies' values ----------------------------------------------------------------------------------------------
void appendVariant(DBusMessageIter* it, int type, const void* value)
{
    const char signature[2] = { (char)type, 0 };
    DBusMessageIter v;
    dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, signature, &v);
    dbus_message_iter_append_basic(&v, type, value);
    dbus_message_iter_close_container(it, &v);
}
// an item's properties, those the spec names that it has (a default value left out, as the spec allows)
constexpr const char* kProperties[] = { "type", "label", "enabled", "toggle-type", "toggle-state", "shortcut", "children-display" };
bool has(const Item& item, bool root, std::string_view name)
{
    if (name == "children-display") return root || item.popup;
    if (name == "type") return item.separator;
    if (root || item.separator) return false;
    if (name == "label") return true;
    if (name == "enabled") return !item.enabled;
    if (name == "toggle-type" || name == "toggle-state") return item.checked;
    return name == "shortcut" && !item.shortcut.empty();
}
void appendValue(DBusMessageIter* it, const Item& item, std::string_view name)   // (one of has()'s: a variant)
{
    if (name == "shortcut") {
        DBusMessageIter v, chords, chord;
        dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, "aas", &v);
        dbus_message_iter_open_container(&v, DBUS_TYPE_ARRAY, "as", &chords);
        dbus_message_iter_open_container(&chords, DBUS_TYPE_ARRAY, "s", &chord);
        for (const auto& k : item.shortcut) {
            const char* s = k.c_str();
            dbus_message_iter_append_basic(&chord, DBUS_TYPE_STRING, &s);
        }
        dbus_message_iter_close_container(&chords, &chord);
        dbus_message_iter_close_container(&v, &chords);
        dbus_message_iter_close_container(it, &v);
    } else if (name == "enabled") {
        const dbus_bool_t no = FALSE;
        appendVariant(it, DBUS_TYPE_BOOLEAN, &no);
    } else if (name == "toggle-state") {
        const int32_t on = 1;
        appendVariant(it, DBUS_TYPE_INT32, &on);
    } else {
        const char* s = name == "label" ? item.label.c_str() : name == "type" ? "separator" : name == "toggle-type" ? "checkmark" : "submenu";
        appendVariant(it, DBUS_TYPE_STRING, &s);
    }
}
// an item's properties (a{sv}): those of names (none: all)
void appendProperties(DBusMessageIter* it, const Item& item, bool root, const std::vector<std::string>& names)
{
    DBusMessageIter dict;
    dbus_message_iter_open_container(it, DBUS_TYPE_ARRAY, "{sv}", &dict);
    for (const char* name : kProperties) {
        if (!has(item, root, name) || (!names.empty() && std::find(names.begin(), names.end(), name) == names.end())) continue;
        DBusMessageIter e;
        dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &e);
        dbus_message_iter_append_basic(&e, DBUS_TYPE_STRING, &name);
        appendValue(&e, item, name);
        dbus_message_iter_close_container(&dict, &e);
    }
    dbus_message_iter_close_container(it, &dict);
}
// an item and, depth levels down (-1: all), its children: (ia{sv}av)
void appendLayout(DBusMessageIter* it, int id, int depth, const std::vector<std::string>& names)
{
    const Item& item = gBus.items[(size_t)id];
    DBusMessageIter s, children;
    dbus_message_iter_open_container(it, DBUS_TYPE_STRUCT, nullptr, &s);
    const int32_t id32 = id;
    dbus_message_iter_append_basic(&s, DBUS_TYPE_INT32, &id32);
    appendProperties(&s, item, id == 0, names);
    dbus_message_iter_open_container(&s, DBUS_TYPE_ARRAY, "v", &children);
    if (depth != 0)
        for (int child : item.children) {
            DBusMessageIter v;
            dbus_message_iter_open_container(&children, DBUS_TYPE_VARIANT, "(ia{sv}av)", &v);
            appendLayout(&v, child, depth - 1, names);
            dbus_message_iter_close_container(&children, &v);
        }
    dbus_message_iter_close_container(&s, &children);
    dbus_message_iter_close_container(it, &s);
}

// ---- the requests' values -------------------------------------------------------------------------------------------
std::vector<std::string> readStrings(DBusMessageIter* it)   // (as: then past it)
{
    std::vector<std::string> out;
    if (dbus_message_iter_get_arg_type(it) != DBUS_TYPE_ARRAY) return out;
    DBusMessageIter a;
    dbus_message_iter_recurse(it, &a);
    for (; dbus_message_iter_get_arg_type(&a) == DBUS_TYPE_STRING; dbus_message_iter_next(&a)) {
        const char* s;
        dbus_message_iter_get_basic(&a, &s);
        out.emplace_back(s);
    }
    dbus_message_iter_next(it);
    return out;
}
std::vector<int> readInts(DBusMessageIter* it)   // (ai: then past it)
{
    std::vector<int> out;
    if (dbus_message_iter_get_arg_type(it) != DBUS_TYPE_ARRAY) return out;
    DBusMessageIter a;
    dbus_message_iter_recurse(it, &a);
    for (; dbus_message_iter_get_arg_type(&a) == DBUS_TYPE_INT32; dbus_message_iter_next(&a)) {
        int32_t i;
        dbus_message_iter_get_basic(&a, &i);
        out.push_back(i);
    }
    dbus_message_iter_next(it);
    return out;
}
void appendInts(DBusMessageIter* it, const std::vector<int>& ints)
{
    DBusMessageIter a;
    dbus_message_iter_open_container(it, DBUS_TYPE_ARRAY, "i", &a);
    for (int i : ints) {
        const int32_t v = i;
        dbus_message_iter_append_basic(&a, DBUS_TYPE_INT32, &v);
    }
    dbus_message_iter_close_container(it, &a);
}

// ---- the object ---------------------------------------------------------------------------------------------------
bool clicked(int id, const char* event)   // (an Event: a click posts the item's command; false: no such item)
{
    const Item* item = itemOf(id);
    if (!item || id == 0) return false;
    if (std::strcmp(event, "clicked") == 0 && !item->popup && !item->separator && item->enabled && gBus.window) PostMessageW(gBus.window, WM_COMMAND, MAKEWPARAM(item->command, 0), 0);
    return true;
}
void appendBusProperty(DBusMessageIter* it, const char* name)   // (the object's own, as a variant; unknown: an empty string)
{
    if (std::strcmp(name, "Version") == 0) {
        const uint32_t v = 3;
        appendVariant(it, DBUS_TYPE_UINT32, &v);
    } else if (std::strcmp(name, "IconThemePath") == 0) {
        DBusMessageIter v, a;
        dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, "as", &v);
        dbus_message_iter_open_container(&v, DBUS_TYPE_ARRAY, "s", &a);
        dbus_message_iter_close_container(&v, &a);
        dbus_message_iter_close_container(it, &v);
    } else {
        const char* s = std::strcmp(name, "TextDirection") == 0 ? "ltr" : std::strcmp(name, "Status") == 0 ? "normal" : "";
        appendVariant(it, DBUS_TYPE_STRING, &s);
    }
}

// A method call being answered: its arguments read in order, its reply written (an error in its place on a failure)
struct Call {
    DBusMessage* msg;
    DBusMessage* reply;
    DBusMessageIter in, out;
    int readInt()   // (i: then past it; not one: -1)
    {
        int32_t i = -1;
        if (dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_INT32) dbus_message_iter_get_basic(&in, &i);
        dbus_message_iter_next(&in);
        return (int)i;
    }
    std::string readString()   // (s: then past it; not one: "")
    {
        const char* s = "";
        if (dbus_message_iter_get_arg_type(&in) == DBUS_TYPE_STRING) dbus_message_iter_get_basic(&in, &s);
        dbus_message_iter_next(&in);
        return std::string(s);
    }
    void fail(const char* text)   // (the reply an invalid-arguments error instead)
    {
        dbus_message_unref(reply);
        reply = dbus_message_new_error(msg, DBUS_ERROR_INVALID_ARGS, text);
    }
};

// ---- the methods' answers -------------------------------------------------------------------------------------------
void getLayout(Call& c)
{
    const int parent = c.readInt(), depth = c.readInt();
    const auto names = readStrings(&c.in);
    if (!itemOf(parent)) c.fail("no such item");
    else {
        dbus_message_iter_append_basic(&c.out, DBUS_TYPE_UINT32, &gBus.revision);
        appendLayout(&c.out, parent, depth, names);
    }
}
void getGroupProperties(Call& c)
{
    const auto ids = readInts(&c.in);
    const auto names = readStrings(&c.in);
    DBusMessageIter a;
    dbus_message_iter_open_container(&c.out, DBUS_TYPE_ARRAY, "(ia{sv})", &a);
    for (int id : ids)
        if (const Item* item = itemOf(id)) {
            DBusMessageIter s;
            const int32_t id32 = id;
            dbus_message_iter_open_container(&a, DBUS_TYPE_STRUCT, nullptr, &s);
            dbus_message_iter_append_basic(&s, DBUS_TYPE_INT32, &id32);
            appendProperties(&s, *item, id == 0, names);
            dbus_message_iter_close_container(&a, &s);
        }
    dbus_message_iter_close_container(&c.out, &a);
}
void getProperty(Call& c)
{
    const int id = c.readInt();
    const std::string name = c.readString();
    const Item* item = itemOf(id);
    if (!item) c.fail("no such item");
    else if (!has(*item, id == 0, name)) c.fail("no such property");
    else appendValue(&c.out, *item, name);
}
void event(Call& c)
{
    const int id = c.readInt();
    if (!clicked(id, c.readString().c_str())) c.fail("no such item");
}
void eventGroup(Call& c)   // (a(isvu): the ids of those not items)
{
    std::vector<int> errors;
    if (dbus_message_iter_get_arg_type(&c.in) == DBUS_TYPE_ARRAY) {
        DBusMessageIter a;
        dbus_message_iter_recurse(&c.in, &a);
        for (; dbus_message_iter_get_arg_type(&a) == DBUS_TYPE_STRUCT; dbus_message_iter_next(&a)) {
            DBusMessageIter s;
            dbus_message_iter_recurse(&a, &s);
            int32_t id = -1;
            const char* event = "";
            dbus_message_iter_get_basic(&s, &id);
            dbus_message_iter_next(&s);
            dbus_message_iter_get_basic(&s, &event);
            if (!clicked(id, event)) errors.push_back(id);
        }
    }
    appendInts(&c.out, errors);
}
void aboutToShow(Call& c)   // (the list is the menu as it was shown: nothing to update)
{
    const dbus_bool_t no = FALSE;
    dbus_message_iter_append_basic(&c.out, DBUS_TYPE_BOOLEAN, &no);
}
void aboutToShowGroup(Call& c)
{
    std::vector<int> errors;
    for (int id : readInts(&c.in))
        if (!itemOf(id)) errors.push_back(id);
    appendInts(&c.out, {});
    appendInts(&c.out, errors);
}
void get(Call& c)   // (the interface's name skipped: the object has one set of its own)
{
    c.readString();
    appendBusProperty(&c.out, c.readString().c_str());
}
void getAll(Call& c)
{
    DBusMessageIter a;
    dbus_message_iter_open_container(&c.out, DBUS_TYPE_ARRAY, "{sv}", &a);
    for (const char* name : { "Version", "TextDirection", "Status", "IconThemePath" }) {
        DBusMessageIter e;
        dbus_message_iter_open_container(&a, DBUS_TYPE_DICT_ENTRY, nullptr, &e);
        dbus_message_iter_append_basic(&e, DBUS_TYPE_STRING, &name);
        appendBusProperty(&e, name);
        dbus_message_iter_close_container(&a, &e);
    }
    dbus_message_iter_close_container(&c.out, &a);
}
void introspect(Call& c) { dbus_message_iter_append_basic(&c.out, DBUS_TYPE_STRING, &kIntrospection); }

// The methods answered, by interface and name (the first that matches)
struct Method {
    const char* iface;
    const char* member;
    void (*answer)(Call&);
};
constexpr Method kMethods[] = {
    { kMenu, "GetLayout", getLayout },
    { kMenu, "GetGroupProperties", getGroupProperties },
    { kMenu, "GetProperty", getProperty },
    { kMenu, "Event", event },
    { kMenu, "EventGroup", eventGroup },
    { kMenu, "AboutToShow", aboutToShow },
    { kMenu, "AboutToShowGroup", aboutToShowGroup },
    { DBUS_INTERFACE_PROPERTIES, "Get", get },
    { DBUS_INTERFACE_PROPERTIES, "GetAll", getAll },
    { DBUS_INTERFACE_INTROSPECTABLE, "Introspect", introspect },
};
// the method a call names (a call without an interface: any of that name), or none
const Method* methodOf(const char* iface, const char* member)
{
    for (const Method& m : kMethods)
        if ((!iface || std::strcmp(iface, m.iface) == 0) && std::strcmp(member, m.member) == 0) return &m;
    return nullptr;
}

DBusHandlerResult message(DBusConnection* conn, DBusMessage* msg, void*)
{
    const char* iface = dbus_message_get_interface(msg);
    const char* member = dbus_message_get_member(msg);
    if (dbus_message_get_type(msg) != DBUS_MESSAGE_TYPE_METHOD_CALL || !member) return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    Call c{ msg, dbus_message_new_method_return(msg), {}, {} };
    dbus_message_iter_init(msg, &c.in);
    dbus_message_iter_init_append(c.reply, &c.out);
    const Method* m = methodOf(iface, member);
    if (!m) {
        dbus_message_unref(c.reply);
        return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }
    m->answer(c);
    dbus_connection_send(conn, c.reply, nullptr);
    dbus_message_unref(c.reply);
    return DBUS_HANDLER_RESULT_HANDLED;
}

// ---- the bus ----------------------------------------------------------------------------------------------------------
void registerMenu()   // (with the desktop's registrar, if one runs: no answer waited for)
{
    DBusMessage* m = dbus_message_new_method_call(kRegistrar, kRegistrarPath, kRegistrar, "Register");
    const char* id = gBus.appId.c_str();
    const char* path = kPath;
    dbus_message_append_args(m, DBUS_TYPE_STRING, &id, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
    dbus_message_set_no_reply(m, TRUE);
    dbus_message_set_auto_start(m, FALSE);
    dbus_connection_send(gBus.conn, m, nullptr);
    dbus_message_unref(m);
}

DBusHandlerResult filter(DBusConnection*, DBusMessage* msg, void*)   // (the registrar (re)started: told again)
{
    if (dbus_message_is_signal(msg, DBUS_INTERFACE_DBUS, "NameOwnerChanged")) {
        const char *name = "", *from = "", *to = "";
        if (dbus_message_get_args(msg, nullptr, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &from, DBUS_TYPE_STRING, &to, DBUS_TYPE_INVALID) && std::strcmp(name, kRegistrar) == 0 && *to)
            registerMenu();
    }
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

bool connect()   // (once: false when there is no session bus - the menu then the window's alone)
{
    if (gBus.tried) return gBus.conn != nullptr;
    gBus.tried = true;
    DBusError e;
    dbus_error_init(&e);
    gBus.conn = dbus_bus_get_private(DBUS_BUS_SESSION, &e);
    if (!gBus.conn) {
        std::fprintf(stderr, "win32ui: no session bus (%s): the window's menu is not on the desktop's menu bar\n", e.message ? e.message : "?");
        dbus_error_free(&e);
        return false;
    }
    dbus_connection_set_exit_on_disconnect(gBus.conn, FALSE);
    dbus_connection_set_watch_functions(
        gBus.conn,
        [](DBusWatch* w, void*) -> dbus_bool_t {
            gBus.watches.push_back(w);
            return TRUE;
        },
        [](DBusWatch* w, void*) { std::erase(gBus.watches, w); }, [](DBusWatch*, void*) {}, nullptr, nullptr);   // (enabled or not: read as the loop polls)
    static const DBusObjectPathVTable vtable = { nullptr, message, nullptr, nullptr, nullptr, nullptr };
    dbus_connection_register_object_path(gBus.conn, kPath, &vtable, nullptr);
    dbus_connection_add_filter(gBus.conn, filter, nullptr, nullptr);
    dbus_bus_add_match(gBus.conn, "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='org.ooidget.AppMenu'", nullptr);
    return true;
}
void disconnect()   // (the bus gone: its menu with it)
{
    dbus_connection_close(gBus.conn);
    dbus_connection_unref(gBus.conn);
    gBus.conn = nullptr;
    gBus.watches.clear();
}
}

void show(HWND h, HMENU bar, const std::string& appId)
{
    if (!bar && gBus.window != h) return;   // (another window's menu stays)
    if (!gBus.conn && (!bar || !connect())) return;
    const bool renamed = gBus.appId != appId;   // (the first time, or the app's id set since: registered under it)
    gBus.window = bar ? h : nullptr;
    gBus.appId = appId;
    gBus.items = { Item{} };
    if (bar) addChildren(bar, 0);
    ++gBus.revision;
    if (renamed) registerMenu();
    DBusMessage* m = dbus_message_new_signal(kPath, kMenu, "LayoutUpdated");
    const int32_t parent = 0;
    dbus_message_append_args(m, DBUS_TYPE_UINT32, &gBus.revision, DBUS_TYPE_INT32, &parent, DBUS_TYPE_INVALID);
    dbus_connection_send(gBus.conn, m, nullptr);
    dbus_message_unref(m);
}

void forget(HWND h) { show(h, nullptr, gBus.appId); }
HWND window() { return gBus.window; }

void addPollFds(std::vector<pollfd>& fds)
{
    for (DBusWatch* w : gBus.watches) {
        if (!dbus_watch_get_enabled(w)) continue;
        const unsigned flags = dbus_watch_get_flags(w);
        fds.push_back({ dbus_watch_get_unix_fd(w), (short)((flags & DBUS_WATCH_READABLE ? POLLIN : 0) | (flags & DBUS_WATCH_WRITABLE ? POLLOUT : 0)), 0 });
    }
}

void handle(const std::vector<pollfd>& fds)
{
    if (!gBus.conn) return;
    for (const pollfd& p : fds) {
        if (!p.revents) continue;
        for (DBusWatch* w : std::vector<DBusWatch*>(gBus.watches)) {   // (a watch handled may add or remove others)
            if (dbus_watch_get_unix_fd(w) != p.fd || !dbus_watch_get_enabled(w)) continue;
            unsigned flags = 0;
            if (p.revents & POLLIN) flags |= DBUS_WATCH_READABLE;
            if (p.revents & POLLOUT) flags |= DBUS_WATCH_WRITABLE;
            if (p.revents & POLLHUP) flags |= DBUS_WATCH_HANGUP;
            if (p.revents & POLLERR) flags |= DBUS_WATCH_ERROR;
            dbus_watch_handle(w, flags & (dbus_watch_get_flags(w) | DBUS_WATCH_HANGUP | DBUS_WATCH_ERROR));
        }
    }
    while (dbus_connection_dispatch(gBus.conn) == DBUS_DISPATCH_DATA_REMAINS) {}
    if (!dbus_connection_get_is_connected(gBus.conn)) disconnect();
}
}
