/* ooidget_app: an application's windows of Ooidget components, from any language that calls C: the application host
 * interface (ooidget.org/spec/app-host).
 *
 * A window shows one root component of a bundle (an Ooidget document: components, tokens, themes, styles, modules) in a
 * window whose frame the system draws - its title bar, buttons, edges and shadow, as the user set them (env.windowFrame
 * "system") - with the kit's chrome conventions: regions named "drag" move it too, window.minimise / window.maximise /
 * window.close do so. Where the system leaves a window bare (a Wayland compositor without xdg-decoration, GNOME's) its
 * env.windowFrame is "app": the root draws the buttons, and the window's edges resize it. An app may ask for its windows
 * to be so without a title bar (oo_app_use_own_frame).
 * The app pushes state to the root and hears its commands and the state the UI wrote. The same code
 * runs on Windows, macOS and Linux: ooidget-native draws it, its compat layer stands in for Win32 off Windows.
 *
 * Threads: every call but oo_check_module, oo_app_post, oo_app_call, oo_window_slot_pixels and oo_window_slot_clear is the UI thread's (the one
 * that called oo_app_new).
 * Errors: no call throws; one that fails returns 0 / NULL and leaves the reason in oo_app_last_error().
 * Strings returned are the library's, valid until the next call on the same thread; copy what you keep.
 */
#ifndef OOIDGET_APP_H
#define OOIDGET_APP_H

#ifdef _WIN32
#ifdef OOIDGET_APP_BUILD
#define OO_APP_API __declspec(dllexport)
#else
#define OO_APP_API __declspec(dllimport)
#endif
#else
#define OO_APP_API __attribute__((visibility("default")))
#endif

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OoApp OoApp;
typedef struct OoWindow OoWindow;

OO_APP_API const char* oo_app_last_error(void);

/* The app: one a process. ui_font: the interface's main face (a TTF/OTF file; NULL: the platform's). */
OO_APP_API OoApp* oo_app_new(const char* name, const char* ui_font);
OO_APP_API void oo_app_free(OoApp* app);
OO_APP_API int oo_app_add_font_file(OoApp* app, const char* path); /* another face windows may name (a text's serif) */
/* A single TTF/OTF face registered by family, which need not be its embedded name: for the windows open and those
 * opened and snapshots taken after. */
OO_APP_API int oo_app_add_font_face(OoApp* app, const char* family, const char* path);
/* Enable absolute image paths under a local UTF-8 directory for future windows and snapshots. */
OO_APP_API int oo_app_set_image_root(OoApp* app, const char* directory);
/* 1 when the image root serves this absolute UTF-8 path (it resolves, symlinks too, to a regular file under the root), else
 * 0 with the reason in oo_app_last_error. Opens nothing: a caller reads an image's header only after this says 1. */
OO_APP_API int oo_app_image_in_root(OoApp* app, const char* path);
/* The app's icon on its windows - the title bar's, the task bar's, the switcher's -: a square PNG file (UTF-8 path; 8 bits
 * a channel, not interlaced; at most 4 MiB and 512 x 512; any other format, a JPEG too, refused: "icon must be a PNG"),
 * for the windows open and those opened after. The file is read from one descriptor that does not wait (a FIFO or a
 * device is refused at once), its chunks walked within the file, and decoded by the host itself into a buffer of exactly
 * its rows: what is guaranteed is that bound - its output, and so its memory, no more than its header says -, not the
 * file's integrity: chunk CRCs and IHDR's compression and filter-method bytes are not checked, and bytes after the
 * compressed stream in its last IDAT are ignored. Linux: given the compositor
 * (xdg-toplevel-icon) over the icon its desktop entry names, where it takes one (a compositor without the protocol shows
 * the desktop entry's). 0, the reason in oo_app_last_error, when the file is not such an image (it is checked before it is
 * decoded), and where windows cannot be given one: a Linux build whose wayland-protocols predates 1.37 (no
 * xdg-toplevel-icon), and Windows and macOS, whose windows show the program's own icon (its icon resource, its bundle's) -
 * the file is not read there. */
OO_APP_API int oo_app_set_icon(OoApp* app, const char* path);
/* members over the system's environment for every window and snapshot after: { "platform": "windows" } previews another
 * system's conventions (env.platform, env.desktop, env.windowButtons - the spec's environment) */
OO_APP_API int oo_app_set_environment(OoApp* app, const char* env_json);
/* The app's windows without the system's title bar, their roots filling them to their edges and drawing the title bar:
 * asked before the first window is opened (0 once one is open). titlebar: the height, in design units, of the band at a
 * root's top that serves as it, which the system's buttons are centred in where it draws them (> 0).
 * Their env.windowFrame, and snapshots', is
 *   - "app" on Linux and Windows: the root draws the window's buttons (env.windowButtons: their side and order); a
 *     region named "drag" moves the window (a double click maximises, a right click gives its menu) and its edges (and a
 *     16-unit square at its bottom right) resize it. Linux: the corners are rounded and, on a compositor that draws a shadow given it (KWin), the shadow is the
 *     desktop's own look (KDE: Breeze's settings) - none elsewhere; both gone while maximised, full screen or tiled; a
 *     compositor that insists on its own frame has it ("system"). Windows: the system's shadow and corners stay, and a
 *     region named "maximise" is the maximise button to it (its snap layouts).
 *   - "overlay" on macOS: the system's own buttons over the root's top left, which keeps them room; its shadow and
 *     corners.
 * Such a window's env also has windowActive and windowMaximised. */
OO_APP_API int oo_app_use_own_frame(OoApp* app, float titlebar);
/* The app's windows as desktop-shell layer surfaces (Wayland's wlr-layer-shell: a launcher, a palette, a panel) instead of
 * toplevels: placed by the compositor at the edges they are anchored to, in the output's middle along an axis they are
 * not anchored on both sides of or on neither - a window anchored to the bottom alone sits at the bottom, centred
 * horizontally, whichever output it is on, always in the same place. It is for the windows opened after it: one opened
 * before stays an ordinary window. anchors: 1 top, 2 bottom, 4 left, 8 right, or'd; margins in design units from those edges; keyboard: 0 none, 1
 * exclusive (every key, as a palette wants), 2 on demand (once clicked: it has none before its first press). 16 or'd to the anchors: over everything - the
 * shell's overlay layer, above full-screen windows too, which the layer it is on otherwise (top) may be under -, its edges
 * the screen's own, not those the desktop's panels leave free.
 * A root with "pointerIn": "children" takes the pointer only in its own shown children (those whose "pointerEvents" is not
 * "none"), wherever the last frame put them: a press beside them goes to the window under the layer. Its overlays (a menu,
 * a tooltip) take none outside those children. Any other root takes it everywhere. Where the compositor has no layer shell the
 * windows are ordinary ones. 1 on Linux, 0 elsewhere (the system places windows). */
OO_APP_API int oo_app_use_layer(OoApp* app, int anchors, int margin_top, int margin_right, int margin_bottom, int margin_left, int keyboard);
/* Whether the user can resize the app's windows: 1 (the default) yes, 0 they keep the size they are opened with, as a
 * dialog does. Asked before the first window is opened (0 once one is). On Wayland a window is given equal smallest and
 * largest sizes; elsewhere its frame has no sizing border and no maximise button. 1, or 0 with the reason in
 * oo_last_error. */
OO_APP_API int oo_app_set_resizable(OoApp* app, int resizable);
/* The screen's size in design units (the first output's). 1, or 0 with the reason in oo_last_error. */
OO_APP_API int oo_app_screen_size(OoApp* app, float* width, float* height);
/* The code modules of a bundle (JSON, as oo_window_new takes it), in place of any added before: what oo_app_call
 * calls. */
OO_APP_API int oo_app_add_modules(OoApp* app, const char* bundle_json);
/* module's exported function fn - one of those added - called with argument_json's value: its result as JSON. Callable
 * from any thread (not while or after oo_app_free). The modules run as ECMAScript modules apart from the components',
 * without their globals (measure, token) or I/O, each module called in a QuickJS of its own with 512 MB and 30 s a
 * call: calls of one module run one at a time, those of different modules may run at once, and none shares its state.
 * NULL when there is no such module or function, the argument is not JSON, or the call failed: the reason in
 * oo_app_last_error. */
OO_APP_API const char* oo_app_call(OoApp* app, const char* module, const char* fn, const char* argument_json);
/* Whether source compiles as the ECMAScript module name, without running any of it: no top-level statement, so no side
 * effect and no loop that never ends (the call takes as long as compiling the text does). NULL: it compiles. Else JSON
 * { "message", "line", "column" }: the engine's words ("SyntaxError: ..."), the place counted from 1 (lines ended by
 * "\n", "\r\n" or "\r"; the column in UTF-16 units, as an editor counts it); "line" and "column" are both left out where
 * the engine names no place (an export of a name nothing declares). What source imports is not looked for - an unknown
 * module, or a name its module does not export, is no error here: oo_app_call finds that, as it loads. A check that
 * could not be made (an argument NULL, no memory for a script runtime) answers { "message" } too, never NULL. name:
 * the module's, as an import would name it. Needs no app; callable from any thread. */
OO_APP_API const char* oo_check_module(const char* name, const char* source);
OO_APP_API int oo_app_run(OoApp* app); /* until the last window closes, or quit */
OO_APP_API void oo_app_quit(OoApp* app); /* the run loop ended at once: no window is asked (the app's own decision) */
/* The person asking to quit: from the run loop (soon, never from inside this call) every window is asked in the order
 * opened, as a close of it asked from outside is (oo_window_on_close_request). All willing: each is closed as by
 * oo_window_close - on_close told - and the run loop ends with the last. One refusing: no window is closed and the app goes
 * on (the windows asked before it have had their edits committed); once it has what it refused for, the app closes that
 * window or asks to quit again. With no window the loop just ends. 1, or 0 with the reason in oo_app_last_error. */
OO_APP_API int oo_app_request_quit(OoApp* app);
/* fn(ctx) on the UI thread, soon: callable from any thread (a server's). Returns 0 (and fn is never called) when the app
 * has no window, or its wake-up could not be sent. Every fn accepted runs exactly once: by the run loop, or - if the last
 * window closed before it ran - in oo_app_free, on the thread that frees the app. */
OO_APP_API int oo_app_post(OoApp* app, void (*fn)(void* ctx), void* ctx);

/* fn(ctx) on the UI thread after ms, and then every ms while repeat is not 0 - in the run loop, or the pump of a
 * headless test, as oo_app_post's work: one thread of the library sleeps until the next timer is due (no polling), and a
 * timer that is late ticks at its next whole period, not in a burst. A repeating timer whose last tick has not run yet
 * skips the next one. A tick with no window to run on (oo_app_post would refuse it) is dropped. Callable from any thread.
 * Returns the timer's id (never 0), or 0 - no function, ms 0, the app closing - with the reason in oo_app_last_error. */
OO_APP_API unsigned long long oo_app_timer_start(OoApp* app, unsigned ms, int repeat, void (*fn)(void* ctx), void* ctx);
/* Stops a timer; from the UI thread, fn is never called after this returns (from another thread, a tick already handed over
 * may still run once). 1 if it was running; 0 for an id that is not (a one-shot that fired, one stopped already). Timers
 * still running when the app is freed are stopped by oo_app_free. */
OO_APP_API int oo_app_timer_stop(OoApp* app, unsigned long long id);

/* A file dialog - open, choose a folder, save - answered later, once, from the run loop on the UI thread (never from inside
 * this call): done(ctx, answer_json). Returns 1 if it will be (0, the reason in oo_app_last_error: a request that is not
 * valid, or no window for the work to run on). Both are JSON:
 *   request: { "kind": "open" | "folder" | "save", "title"?, "name"? (the suggested file name, save), "directory"? (where it
 *              starts), "filters"? [{ "name": "Images", "patterns": ["*.png", "*.jpg"] }], "multiple"? (open) }
 *   answer:  { "status": "chosen", "paths": [UTF-8 paths], "filter"?: index of the filter picked },
 *            { "status": "cancelled" (a "reason" says when it failed: another dialog was open) } or
 *            { "status": "unavailable", "reason" } - callers degrade: typing a path, a default folder.
 * Only one dialog is open at a time. Where it comes from: the responder below when the app has one; else the system's
 * panel (Linux: xdg-desktop-portal's FileChooser over D-Bus, the library's libdbus; macOS: the open and save panels) while
 * the app has a shown window; else "unavailable" - a headless app never opens a panel, and neither does Windows yet. */
OO_APP_API int oo_app_file_dialog(OoApp* app, const char* request_json, void (*done)(void* ctx, const char* answer_json), void* ctx);
/* Instead of any panel: fn(ctx, request_json) answers a dialog asked for, on the UI thread, with the answer's JSON (as
 * above; NULL, "" or "null": cancelled; { "paths": [...] } alone: chosen) - how an application's tests answer dialogs
 * deterministically, headless. fn's string need only live until it returns. NULL fn removes the responder. */
OO_APP_API void oo_app_set_file_dialog_responder(OoApp* app, const char* (*fn)(void* ctx, const char* request_json), void* ctx);

/* A file or folder shown in the desktop's file manager - answered later, once, from the run loop on the UI thread (never from
 * inside this call): done(ctx, answer_json). Returns 1 if it will be (0, the reason in oo_app_last_error: a request that is not
 * valid, or no window for the work to run on). Both are JSON:
 *   request: { "path": the absolute UTF-8 path, "select"?: true (the default: the item chosen in its folder) | false (its folder
 *              opened - the folder itself, for a folder) }
 *   answer:  { "status": "shown" } (the file manager was asked: whether it then shows it is its own),
 *            { "status": "missing", "reason" } (nothing is at the path) or
 *            { "status": "unavailable", "reason" } - callers degrade: say where the file is.
 * Where it comes from: the responder below when the app has one; else, while the app has a shown window, the file manager -
 * Linux: org.freedesktop.FileManager1 ShowItems / ShowFolders on the session bus, else the desktop portal's
 * OpenURI.OpenDirectory, else (neither on the bus) xdg-open given the folder, started without a shell; elsewhere not wired yet;
 * else "unavailable" - a headless app never opens a file manager. A path that is not there is "missing" in every case. */
OO_APP_API int oo_app_reveal(OoApp* app, const char* request_json, void (*done)(void* ctx, const char* answer_json), void* ctx);
/* Instead of any file manager: fn(ctx, request_json) answers a reveal asked for, on the UI thread, with the answer's JSON (as
 * above; NULL, "" or anything without a known status: unavailable) - how an application's tests answer reveals
 * deterministically, headless. Only paths that exist reach it; its request is { "path", "select" }. fn's string need only live
 * until it returns. NULL fn removes the responder. */
OO_APP_API void oo_app_set_reveal_responder(OoApp* app, const char* (*fn)(void* ctx, const char* request_json), void* ctx);

/* A window of root, from a bundle's JSON; shown. Its size in design units (DIPs). */
OO_APP_API OoWindow* oo_window_new(OoApp* app, const char* title, int width, int height, const char* bundle_json, const char* root);
/* A window that is never shown (a message-only window): its state, commands, text measures and lifetime without a
 * screen - for tests and headless hosts. */
OO_APP_API OoWindow* oo_window_new_headless(OoApp* app, int width, int height, const char* bundle_json, const char* root);
/* Closes (destroys) the window, asking no one (the app's own decision: oo_window_on_close_request is not called). First its root is left, as oo_window_set_root leaves one: an edit under way is
 * committed, and its commands and what the root wrote and on_change had not yet told are told. Then on_close's fn is
 * called, and the app frees the window - its handle must not be used once on_close's fn ran, whoever closed it (this
 * call, or the window's own close button). All before this returns, but when called from inside the window's input or
 * frame (a command's handler) while an edit is under way: then once that returns. */
OO_APP_API void oo_window_close(OoWindow* window);
/* fn(ctx) once, as the window goes away; after it, no callback the window was given is called again. */
OO_APP_API void oo_window_on_close(OoWindow* window, void (*fn)(void* ctx), void* ctx);
/* A close asked by someone other than the app may be refused: the system's (a title bar's button, Alt+F4, the compositor's
 * xdg_toplevel close, macOS's Quit while the window is the key one), a root's "window.close" command,
 * oo_window_request_close and oo_app_request_quit. fn(ctx) on the UI thread, from the run loop, answers 1: close it, or 0:
 * keep it - to ask the person first, say, and later close it with oo_window_close (which asks no one). Before fn is called
 * an edit under way in the root is committed, its commands and writes told, so that what fn judges is all there is; the
 * focus stays on the node, the edit over. fn may set state, move the focus or close the window; a close asked again from
 * inside it is refused. NULL: no one is asked, every request closes (as before). Not asked: oo_window_close, oo_app_quit,
 * oo_app_free, a layer surface the compositor closed (its surface is gone), a lost connection to the display, and the
 * process being told to end (SIGTERM, SIGINT: the library handles no signals). */
OO_APP_API void oo_window_on_close_request(OoWindow* window, int (*fn)(void* ctx), void* ctx);
/* The window asked to close, as its close button does: posted, answered from the run loop. 1, or 0 with the reason in
 * oo_app_last_error. */
OO_APP_API int oo_window_request_close(OoWindow* window);
/* The window's client area made w x h design units, as oo_window_new sizes one, its place kept: a window that grows with
 * what it shows (a search field that opens a list under it). On Wayland the compositor takes the next frame's size; a
 * maximised window keeps what the system gave it. 1, or 0 with the reason in oo_last_error. */
OO_APP_API int oo_window_resize(OoWindow* window, int w, int h);
/* The whole window drawn at alpha (0 clear, 1 as it is) over what is behind it - whatever it draws - by the compositor
 * (Wayland: wp_alpha_modifier; KWin, Mutter, Sway have it). Applied as the window is shown when it is not yet. 0: this
 * system or compositor cannot (the window stays as it is: draw the fade in the root instead), with the reason in
 * oo_last_error. */
OO_APP_API int oo_window_set_opacity(OoWindow* window, float alpha);
/* A window's own animation, run by the host on a timer, so that no app needs a clock of its own: its opacity and its
 * size eased between values over a duration, together or one after the other. spec_json, an object whose members are all
 * optional:
 *   "duration": ms (300), "delay": ms (0), "easing": a CSS easing function (ease-out: "cubic-bezier(.22, 1, .36, 1)",
 *   "linear", "ease-in-out"...; the core's, Motion.h);
 *   "opacity": [from, to];
 *   "smoke": [from, to]: 0 the window as it is, 1 all of it gone as smoke (Linux, on the graphics card, a window whose
 *   frames keep their alpha: a layer or an own frame's; elsewhere the window as it is). Room round what the root draws
 *   is room for the smoke to drift into;
 *   "width": [from, to] and "height": [from, to], in design units (as oo_window_new's);
 *   "order": "together" (both eased over the whole duration), "width-first" or "height-first" (the first over the first
 *   half, the other over the second: a field that grows wide, then a list that opens under it).
 * A new one replaces one still going: what it does not name stays where it is. 1, or 0 with the reason in oo_last_error. */
OO_APP_API int oo_window_animate(OoWindow* window, const char* spec_json);
/* A token with which another window, of any process, may take the focus this one has (Wayland's xdg-activation); "": none to
 * be had. Copy it before the next call. */
OO_APP_API const char* oo_window_activation_token(OoWindow* window);
/* The window brought to the front, with a token a window that had the focus got (or a launcher: XDG_ACTIVATION_TOKEN). 1, or
 * 0 where it cannot be. */
OO_APP_API int oo_window_activate(OoWindow* window, const char* token);
OO_APP_API void oo_window_set_title(OoWindow* window, const char* title);
/* Merged into the root's state; redrawn. The patch is checked against the root's interface props, when it has them: a
 * member they do not declare, or a value that does not fit its schema, and none of it is applied (0, the reasons in
 * oo_app_last_error). A "#boxes" member is no state: it is merged by name into the window's drawings, which decorated
 * inputs draw (ooidget.org/spec/layers#boxes), kept across roots and never given back by oo_window_state. */
OO_APP_API int oo_window_set_state(OoWindow* window, const char* patch_json);
/* the root's state, JSON: its initial members from the moment it is shown, then what is set and what the UI writes */
OO_APP_API const char* oo_window_state(OoWindow* window);
/* ["dark"]: the bundle's themes on. Called from a command's handler, they are on once that returns; else before this
 * returns. A press or key held is released as they go on: its commands and what it wrote are told. */
OO_APP_API int oo_window_set_themes(OoWindow* window, const char* themes_json);
/* Another root of the window's bundle in the same window (a screen replacing another), with its whole state (state_json:
 * a JSON object - what oo_window_state gave when it was last shown, to come back to it as it was - or NULL: its
 * defaults). Called from a command's handler (while the window's input or frame is under way), the root is replaced once
 * that returns; else before this returns. First the old root is left, nothing of it lost: an edit under way is committed,
 * and its commands (on_command) and what the old root wrote and on_change had not yet told are told, in that order.
 * oo_window_state and oo_window_set_state, from the call on and in those callbacks, read and write the waiting root's
 * state; a root asked for in them is shown instead. Then what the old root had laid out, focused or pressed is let go of,
 * the new root is shown and on_root is told. Nothing of the new root's state is told back to on_change. */
OO_APP_API int oo_window_set_root(OoWindow* window, const char* root, const char* state_json);
/* fn(ctx, root) once a root asked for by oo_window_set_root is shown: what on_command and on_change told before it was
 * the old root's, what they tell after it is this one's - for an app whose roots send commands of the same name. */
OO_APP_API void oo_window_on_root(OoWindow* window, void (*fn)(void* ctx, const char* root), void* ctx);
/* commands the root sends: fn(ctx, method, params as JSON) - a window.* command is done to the window first */
OO_APP_API void oo_window_on_command(OoWindow* window, void (*fn)(void* ctx, const char* method, const char* params_json), void* ctx);
/* state the UI wrote (typing, a toggle): fn(ctx, the changed root members as a JSON object) after each input */
OO_APP_API void oo_window_on_change(OoWindow* window, void (*fn)(void* ctx, const char* patch_json), void* ctx);
/* the window's new size in DIPs once a frame while it changes - the latest, just before the frame that shows it, so a
 * drag's sizes between two frames are told once (an app that paginates does so again) */
OO_APP_API void oo_window_on_resize(OoWindow* window, void (*fn)(void* ctx, float width, float height), void* ctx);
/* its size now, as its root's area: whole DIPs covering its pixels (rounded up: at 125% at times a unit more than it
 * was opened at) */
OO_APP_API int oo_window_size(OoWindow* window, float* width, float* height);
/* the height a paragraph takes at width, in the window's face named font (NULL: the UI face) at size */
OO_APP_API float oo_window_text_height(OoWindow* window, const char* font, float size, float width, const char* text);
/* text's width as a component's script measures it - measure(text, size, family), the spec's: each character's advance in
 * family (a CSS font list; NULL or "": the UI face) at size and weight 400, summed - on the window's canvas, so a page laid
 * out with it breaks its lines where the component's script does */
OO_APP_API float oo_window_text_width(OoWindow* window, const char* family, float size, const char* text);
/* the same measure without a window (pagination before one opens, snapshots): a text-only canvas with the app's faces */
OO_APP_API float oo_app_text_width(OoApp* app, const char* family, float size, const char* text);
/* both at a CSS weight (0: the regular, as the two above) - the script's measure(text, size, family, weight): a bold word
 * measured as a runs layer with that "weight" draws it */
OO_APP_API float oo_window_text_width_weight(OoWindow* window, const char* family, float size, int weight, const char* text);
OO_APP_API float oo_app_text_width_weight(OoApp* app, const char* family, float size, int weight, const char* text);
/* The root's slots - its layers { "slot": name } - and what fills them. The host draws a placeholder in each until the app
 * fills it; it fills one with an image (oo_window_slot_pixels: a 3D viewport's frames) and then receives the pointer and
 * keys that fall on it instead of the root's widgets.
 * fn(ctx, slots as JSON) on the UI thread, once a frame after it, when the set of slots shown or one's box is not what the
 * app last heard: { "name": [x, y, w, h], ... } in the root's design units (the window's, for a root that fills it). Not
 * told when nothing changed. */
OO_APP_API void oo_window_on_slots(OoWindow* window, void (*fn)(void* ctx, const char* slots_json), void* ctx);
/* the same JSON now: the slots of the last frame (NULL on failure, the reason in oo_last_error) */
OO_APP_API const char* oo_window_slots(OoWindow* window);
/* fn(ctx, slot, event as JSON) for the pointer and keys on a slot the app has filled; none - NULL - and they are the
 * root's, as on an unfilled slot. The events, each with "shift", "ctrl", "alt" (booleans):
 *   { "type": "move" | "down" | "up" | "context", "x", "y", "w", "h" }: the pointer measured from the slot's top left in design
 *     units, "w" and "h" its box's size; down and up are the primary button's, context the secondary's release;
 *   { "type": "wheel", "x", "y", "w", "h", "dx", "dy" }: notches, + UP (dy: a wheel turned away from you, as a Windows wheel message) or right (dx); over a document, only a wheel it did
 *     not use (so the app may zoom or pan with it);
 *   { "type": "key" | "keyup", "key": the virtual key } and { "type": "char", "text" }: the keys go to the slot the last press
 *     began on - every key, Tab and Escape too -, until a press elsewhere or while a field of the root is edited; over a
 *     document, only a press or release it did not use (so the release of a key it used may arrive alone; no char: an app's
 *     shortcuts, or its way out of the document);
 *   { "type": "leave" }: the pointer left the slot (for another, the root, or the window);
 *   { "type": "cancel" }: a press under way will not end - the window lost the focus, or its root went.
 * A press that begins on a slot is the slot's until its button is up, wherever the pointer goes (its x, y then fall outside
 * 0..w, 0..h); one that begins elsewhere is the root's till then, over a slot or not. The root's widgets see none of what a
 * slot takes. Called while the window's input is under way, as on_command is. */
OO_APP_API void oo_window_on_slot_input(OoWindow* window, void (*fn)(void* ctx, const char* slot, const char* event_json), void* ctx);
/* The slot filled with an image: w x h straight-alpha RGBA, rows stride bytes apart (>= 4 w), stretched over its box; the
 * pixels are copied before this returns. A buffer given the version the slot already has is the same image - nothing is
 * copied or uploaded, so give each new image a new one. Callable from any thread, as often as frames are made: the window
 * is redrawn on the UI thread, one frame for any number of images given before it. An app must have stopped its threads
 * calling this before the window's on_close returns. 1, or 0 with the reason in oo_app_last_error (the thread's own). */
OO_APP_API int oo_window_slot_pixels(OoWindow* window, const char* slot, const uint8_t* rgba, int w, int h, int stride, uint64_t version);
/* The slot's image taken away: its placeholder is drawn again, and its input is the root's. Any thread. 1 when it had one. */
OO_APP_API int oo_window_slot_clear(OoWindow* window, const char* slot);
/* A slot filled with another DOCUMENT - a nested root of its own bundle, with its own state, focus, hover, selection and
 * clock, sharing nothing with the window's root but its environment (less the window's frame) and its clipboard. It is drawn
 * by the host, clipped to the slot's box; what falls on the box goes to it (below), and the app reads its boxes and what is
 * under a point to build an editor's selection over it.
 * UI THREAD ONLY - every call of this block, and the nested document's commands, which are told on it, once its host has
 * returned (never from inside its draw or input, so the app may answer them with any call here, a refill included).
 * oo_window_slot_pixels and oo_window_slot_clear (any thread) replace a document too; it is let go of on the UI thread. A
 * document is dropped cleanly when its slot is refilled or cleared, and when the window closes.
 * oo_window_slot_document: bundle_json as oo_window_new takes it, `root` its component, `state_json` its initial state ("" or
 * NULL: none); replaces any earlier fill, pixels or document. 1, or 0 with the reason (a bundle that does not parse, no such
 * root, a state its props refuse). */
OO_APP_API int oo_window_slot_document(OoWindow* window, const char* slot, const char* bundle_json, const char* root, const char* state_json);
/* How the document is drawn, until changed: its root at `zoom` (1: one of its design units to one of the window root's, so
 * 2 is twice as large; <= 0: the whole root fitted into the slot's box and centred, the default), its top left `pan_x`,
 * `pan_y` from the box's, in the window root's design units (ignored when fitted). Its text and hairlines are laid out for
 * the zoom, so they stay crisp. Its menus and popups are drawn inside the box (clipped); its tooltips are not shown. */
OO_APP_API int oo_window_slot_view(OoWindow* window, const char* slot, float zoom, float pan_x, float pan_y);
/* Who has the pointer and keys over the box: 0 (the default) the document, which also gets the cursor and keyboard focus
 * rules of a pixel slot (a press on it gives it the keys until a press elsewhere, Tab and Escape too; a press under way is
 * its own to the release); 1 the app alone, through oo_window_on_slot_input as for pixels, the document inert - an editor's
 * select, move and pen tools, which drive the document by its boxes and oo_window_slot_pick. */
OO_APP_API int oo_window_slot_mode(OoWindow* window, const char* slot, int mode);
/* A patch (JSON object) merged into the document's root's state, checked against its props - all or none; redraws. */
OO_APP_API int oo_window_slot_set_state(OoWindow* window, const char* slot, const char* patch_json);
/* What the document shows, JSON (NULL on failure, the reason in oo_app_last_error): what 0 its state; 3 its boxes
 * { path: [x, y, w, h] } in the root's own design units, as the last frame drew them;
 * 4 the error text of its last script or draw ("" none); 5 the root's size [w, h]. */
OO_APP_API const char* oo_window_slot_get(OoWindow* window, const char* slot, int what);
/* What is at x, y - in the nested root's own design units, as the last frame drew it: { "hit": true, "path", "use", "layer",
 * "layerKind", "box": [x, y, w, h] (the part's, in the same units) }, or { "hit": false }. */
OO_APP_API const char* oo_window_slot_pick(OoWindow* window, const char* slot, float x, float y);
/* fn(ctx, slot, command as JSON) for a command ($cmd) a nested document raised: { "method", "params", "from" }. UI thread,
 * after the document's host has returned from the input or frame that raised it. */
OO_APP_API void oo_window_on_slot_command(OoWindow* window, void (*fn)(void* ctx, const char* slot, const char* command_json), void* ctx);
/* the environment windows get (env: platform, desktop, windowFrame, windowButtons; dark and reducedMotion when the
 * system tells them - reducedMotion true sets each motion at its target at once), JSON.
 * One member is a window's own: windowFrame is "system" here (an app's own frame's, once asked for), and a shown window
 * may differ - "app" where its compositor draws it no frame (Wayland without xdg-decoration), "system" where it draws one
 * the app asked not to have: known only once the window is shown. */
OO_APP_API const char* oo_app_environment(OoApp* app);
/* fn(ctx, the environment as JSON) on the UI thread each time it changes: the desktop's settings changed (Linux: the
 * settings portal's - dark, reduced motion, the window buttons), while the app runs. Every window has it already, and is redrawn. */
OO_APP_API void oo_app_on_environment(OoApp* app, void (*fn)(void* ctx, const char* env_json), void* ctx);

/* The text selected in the window's root (Ooidget's text selection: selectable text and runs layers), as JSON:
 * { "anchor": { path, layer, offset }, "focus": {...}, "text": what a copy gives } - or null while nothing is selected. */
OO_APP_API const char* oo_window_selection(OoWindow* window);
/* Sets the selection, as oo_window_selection gives it ("text" ignored), or clears it (NULL, "null"): its menu closed. A
 * place the next frame finds no selectable text at drops it then. */
OO_APP_API int oo_window_select(OoWindow* window, const char* selection_json);
/* text (UTF-8) onto the clipboard the window's components copy to: the system's (Windows', Wayland's selection - Linux's
 * clipboard is Wayland's only, no X11 -, macOS's general pasteboard) - a command's copy, such as a code block's Copy
 * button. 0 when the clipboard did not take it (the reason in oo_app_last_error). A copy of the window's own (a text
 * selection's) that fails is told to on_command as "clipboardFailed": later, from the run loop (as oo_app_post's work),
 * never from inside the input that copied. */
OO_APP_API int oo_window_copy_text(OoWindow* window, const char* text);

/* The keyboard focus, in the root's own terms (the nodes Tab visits, the paths a handler's "$focus" names).
 * oo_window_focus moves it to a node, ending an edit under way elsewhere as a press there would. target_json is
 *   - "null": nothing focused (as the window itself, a click on nothing, has it);
 *   - a string: a path under the root, as a handler's "$focus": "a/b" is read ("" the root itself);
 *   - { "id": "name" }: the first shown instance whose entry's "key", else "id", is that - the name a document gives a
 *     part in its own layout; { "path": "2/0.3" } the same by path (not both);
 *   - either with "slot": "stage": the node in the document filling that slot of the root (a nested root of its own, with
 *     its own focus) - which has the keys from then on, the root's widgets none - and { "slot": "stage" } alone: the keys
 *     to that slot, its document's focus as it is;
 *   - "visible": true: the focus ring shown (focusVisible), as after a key; else as it was - a click's focus has none.
 * The node need be shown, not focusable: the same as "$focus" gives. The focus is kept in view (a scroller above it scrolls).
 * 1; 0 when no shown node is there, or the target is none of these (the reason in oo_app_last_error): the focus as it was. */
OO_APP_API int oo_window_focus(OoWindow* window, const char* target_json);
/* Where the focus is, as JSON: { "path": "2/0.3", "use": "stroke_row", "id": "row" } ("use": the instance's component;
 * "id": its entry's key, else id, when it has one; "path" "": the root itself) - with "slot": "stage" when a slot's
 * document has the keys (its path, use and id then those of that document's node: absent while nothing there is focused) -
 * or null when nothing is. */
OO_APP_API const char* oo_window_focused(OoWindow* window);
/* fn(ctx, focus as oo_window_focused gives it) on the UI thread each time the focus is other than the app last heard it:
 * after a click, a key (Tab), an app's own oo_window_focus - and once more where it moved with no input - the node it was on
 * gone, a "$focus" given back. Never from inside the host's input: the app may call the window's functions from it. Not
 * told: the focus a window starts with (none). */
OO_APP_API void oo_window_on_focus(OoWindow* window, void (*fn)(void* ctx, const char* focus_json), void* ctx);
/* A multi-line input's keys, taken over by the app (Tab, Shift+Tab and Enter of a code editor: indenting, auto-indent).
 * fn(ctx, event_json) is called on the UI thread for each key pressed while a free-text multi-line input is being edited,
 * before the edit takes it - Tab, which would end the edit, and Enter too; not for a modifier alone, nor a nested document's
 * input. event_json: { "path", "id"?, "key": "Tab" (DOM names: "Enter", "ArrowLeft", "a"), "shift", "ctrl", "alt", "text": the
 * edit's, "caret", "anchor" } - offsets in UTF-16 code units, the caret where the edit's caret stands and the anchor where
 * its selection began (the same while nothing is selected). Return NULL, "null" or "default" for the edit's own handling of
 * the key, else a JSON object, the key taken: { "text"?: the edit's new text, "caret"?: its offset in it, "anchor"?: where
 * the selection begins (default: the caret) } - a member absent is kept (the caret of a new text: its end). A new text is
 * one change, one undo step, and the input's live commit follows; no change at all - {} - takes the key and does nothing.
 * The string returned is the app's, valid until fn is called again. fn may not call the window's functions. NULL fn: none. */
OO_APP_API void oo_window_on_edit_key(OoWindow* window, const char* (*fn)(void* ctx, const char* event_json), void* ctx);
/* The free-text edit under way, as JSON: { "path", "id"?, "text", "caret", "anchor", "start", "end" } - offsets in UTF-16
 * code units, start and end the selection's ends in order (equal: only a caret) - or null when no such edit is. */
OO_APP_API const char* oo_window_edit_state(OoWindow* window);

/* Headless: root of the bundle at width x height (DIPs) x scale, with state and themes, written as a PNG. No window. */
OO_APP_API int oo_snapshot_png(OoApp* app, const char* bundle_json, const char* root, const char* state_json, const char* themes_json, int width, int height, float scale, const char* path);
/* The same, after input given once the root is laid out, each step followed by a frame: input_json an array of
 *   - key names: "Tab", "Enter", "Escape", "Home", "End", "Left", "Right", "Up", "Down", "F2", "Menu" (the context menu
 *     key), each with "Shift+" or "Ctrl+" before it or not, as ["Tab", "Enter", "Ctrl+Home"];
 *   - pointer and typing, in design units: { "menu": [x, y] } a secondary click, { "move": [x, y] }, { "click": [x, y] },
 *     { "type": "text" };
 *   - { "rest": true } the pointer left where it is long enough for its tooltip, shown until a step that presses or
 *     moves it off;
 *   - a text selection, as oo_window_select takes it: { "select": { "anchor": {...}, "focus": {...} } }, or
 *     { "select": null } to clear it.
 * What they do shows as a window would show it: Tab's focus (focusVisible), a text field's edit begun by Enter or F2, its
 * caret moved by the keys after, a context menu opened and the item under the pointer highlighted. The caret is drawn:
 * the core shows it for one blink period (the host's, else the core's 530 ms) from its edit's start or its last move,
 * and the snapshot's frames follow the input at once - well within that, unless a frame takes longer. NULL or "[]": no
 * input, as oo_snapshot_png. An unknown name or step: 0, the reason in oo_app_last_error. */
OO_APP_API int oo_snapshot_png_input(OoApp* app, const char* bundle_json, const char* root, const char* state_json, const char* themes_json, int width, int height, float scale, const char* input_json,
                                     const char* path);

#ifdef __cplusplus
}
#endif
#endif
