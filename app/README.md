# ooidget_app: the application host

The native implementation of the [application host interface](https://ooidget.org/spec/app-host) (its source:
ooidget-website's `routes/spec/app-host.md`): windows of Ooidget components, the app loop, state and commands, the
clipboard, images, module calls and offscreen snapshots, on Windows, macOS and Linux (Wayland). The programming
interface, in C, is [`include/ooidget_app.h`](include/ooidget_app.h).

A window's frame is the system's, unless the app asks for its own (`oo_app_use_own_frame`): no system title bar, the
root drawing it. On Linux the corners are cut and the shadow is the compositor's to draw
([`../compat/FrameShape.h`](../compat/FrameShape.h), [`src/DesktopFrame.h`](src/DesktopFrame.h): Breeze's look on KDE),
through KWin's `org_kde_kwin_shadow`; compositors without it draw none. macOS keeps the traffic lights over the root;
Windows its shadow, corners and snap layouts (both unverified: not built or run there).

Requirements, configuring and building are in the [top-level README](../README.md#build) (`-D OOIDGET_APP=ON`). Its tests, and
installing the library, its header and `ooidget-app.pc`:

```sh
ctest --test-dir build -R ooidget_app
cmake --install build --component ooidget_app --prefix <prefix>   # the library, ooidget_app.h, ooidget-app.pc
```

A program finds an installed host with pkg-config (`PKG_CONFIG_PATH=<prefix>/lib/pkgconfig pkg-config --cflags --libs
ooidget-app`) and, unless `<prefix>/lib` is a system folder, tells its loader where the library is (an rpath). Built
inside another CMake project, `-D OOIDGET_APP_TESTS=ON` adds the tests; `ooidget_app_programs` builds the library and
all of them.

A part's [tooltip](https://ooidget.org/spec/document#the-widget-object) shows once the pointer has rested on it for half
a second (`src/TooltipRest.h`, a window timer): under the part or over it, a part larger than a button by the pointer,
always clear of the pointer and inside the window, in the context menu's colours (`OoidgetHost::drawThemedTooltip`); a
press, a key, the wheel or leaving ends it, and it does not return until the pointer is on another part.
`oo_app_add_font_face` reaches the windows already open, so an app may register a face when it is first wanted. An
instance whose `clip` is true clips its own layers as well as its children (a scrolled text past its box was drawn over what lay beside it).

An application tests its screens' input with `ooidget_app_drive` (built with the tests): a script of input to a headless
window, and what the window was after it, for tests in any language ([`tests/Drive.cpp`](tests/Drive.cpp)).

**Closing, refusable** (`oo_window_on_close_request`, `oo_window_request_close`, `oo_app_request_quit`; the header says
the rest, tests in `tests/CloseRequestTest.cpp`). A close asked by someone other than the app - the system's `WM_CLOSE` (a
title bar's button, the compositor's `xdg_toplevel` close, macOS's Quit on the key window), a root's `window.close`, a
request or a quit - is put to the app's function, which keeps the window (0) or lets it go (1); an edit under way is
committed and told first. `oo_window_close` and `oo_app_quit` are the app's own and ask no one, as do a layer surface the
compositor closed and a lost display. No signal is handled: SIGTERM ends the process as before. Not wired: Windows'
`WM_QUERYENDSESSION` (a log-off) and macOS's `applicationShouldTerminate` (the Dock's Quit).

**Checking a module** (`oo_check_module`; ooidget-core's `checkModule` in `ModuleCalls.h`, tests in
`tests/ModuleCheckTest.cpp`). Whether a text compiles as an ES module, for an editor of modules: NULL, else
`{ "message", "line", "column" }`, line and column from 1, the column in UTF-16 units; `line` and `column` are left out
where the engine names no place (an export of a name nothing declares), and a check that could not be made answers a
`message` too, never NULL. Compile only: nothing of the module runs, so a loop that never ends at its top level cannot hold
the caller up, and what it imports is not looked for (an unknown module, or a name it does not export, is found only as
`oo_app_call` loads it, as is anything thrown at its top level). No app, any thread, a QuickJS of its own a call.

**Timers and file dialogs** (`oo_app_timer_start` / `oo_app_timer_stop`, `oo_app_file_dialog`; the header says the rest). A
timer's function runs on the UI thread as `oo_app_post`'s work does: one library thread (`src/Timers.h`) sleeps until the
next is due and posts the tick, so a timer may be started from any thread and costs nothing while idle; a repeating timer
skips a tick while the last has not run. A file dialog (open, folder, save, with a suggested name, start folder and
filters) is asked for as JSON and answered as JSON later, once, on the UI thread (`src/FileDialogs.h`). On Linux the panel
is xdg-desktop-portal's FileChooser over the libdbus the app already links (macOS: the system's panels); an app with no
shown window, or no portal, is answered `unavailable` so it can degrade (Windows: not wired yet). A test sets a responder
with `oo_app_set_file_dialog_responder` and answers each request itself: nothing is ever shown headless.

**Reveal in the file manager** (`oo_app_reveal`, `oo_app_set_reveal_responder`; [`src/Reveal.h`](src/Reveal.h), tests in
`tests/RevealTest.cpp` and `tests/HostAsyncTest.cpp`). `{ "path": "/abs/file", "select"?: true }` in, `{ "status": "shown" |
"missing" | "unavailable", "reason"? }` out, later, once, on the UI thread, never from inside the call (the file dialog's
shape). `missing` is answered first, by the host, for a path that is not there. On Linux, with a window shown, the host asks
`org.freedesktop.FileManager1.ShowItems` (`ShowFolders` for `select: false`) on the session bus, else the desktop portal's
`org.freedesktop.portal.OpenURI.OpenDirectory` (the item in its folder: `select` is not honoured there), and only where
neither is on the bus runs `xdg-open <folder>` - an argv array, no shell, the path absolute and checked to exist. `shown`
means the file manager was asked and did not refuse, not that it drew the window. A headless app with no responder is
answered `unavailable` and nothing is opened; a test sets a responder (it hears `{ "path", "select" }` for paths that
exist). The chain is tested against a private D-Bus daemon with no service files, whose FileManager1 and portal the test
plays, so nothing real is started. macOS and Windows: `unavailable` for now.

**Keyboard focus and a multi-line input's keys** (`oo_window_focus`, `oo_window_focused`, `oo_window_on_focus`,
`oo_window_on_edit_key`, `oo_window_edit_state`; [`src/Focus.h`](src/Focus.h), tests in `tests/FocusTest.cpp`). An app moves
the focus to an instance by the `id` (else `key`) its entry has in the document, or by path, or into the document filling a
slot; it reads where the focus is and is told when it moves - after a click, a key, its own call, and when the node holding it
goes. The focus is the host's own: Tab goes on from it, and focusing ends an edit under way elsewhere. A multi-line free-text
input's keys - Tab (which ends a field's edit by default), Shift+Tab, Enter - are offered to the app before the edit takes them,
with the text, the caret and the selection's anchor in UTF-16 units; the app replies with a replacement text and caret, or
leaves the key to the edit. Only the root's own input is offered, not a nested document's; the driver runs both
(`"focus"`, `"editKeys"` steps; `focusNode`, `focusChanges`, `editState`, `editKeyEvents` observed).
