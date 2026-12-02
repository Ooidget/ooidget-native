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
 * Threads: every call but oo_app_post and oo_app_call is the UI thread's (the one that called oo_app_new).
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
 * horizontally, whichever output it is on, always in the same place. Asked before the first window is opened (0 once one
 * is). anchors: 1 top, 2 bottom, 4 left, 8 right, or'd; margins in design units from those edges; keyboard: 0 none, 1
 * exclusive (every key, as a palette wants), 2 on demand (once clicked). Where the compositor has no layer shell the
 * windows are ordinary ones. 1 on Linux, 0 elsewhere (the system places windows). */
OO_APP_API int oo_app_use_layer(OoApp* app, int anchors, int margin_top, int margin_right, int margin_bottom, int margin_left, int keyboard);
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
OO_APP_API int oo_app_run(OoApp* app); /* until the last window closes, or quit */
OO_APP_API void oo_app_quit(OoApp* app);
/* fn(ctx) on the UI thread, soon: callable from any thread (a server's). Returns 0 (and fn is never called) when the app
 * has no window, or its wake-up could not be sent. Every fn accepted runs exactly once: by the run loop, or - if the last
 * window closed before it ran - in oo_app_free, on the thread that frees the app. */
OO_APP_API int oo_app_post(OoApp* app, void (*fn)(void* ctx), void* ctx);

/* A window of root, from a bundle's JSON; shown. Its size in design units (DIPs). */
OO_APP_API OoWindow* oo_window_new(OoApp* app, const char* title, int width, int height, const char* bundle_json, const char* root);
/* A window that is never shown (a message-only window): its state, commands, text measures and lifetime without a
 * screen - for tests and headless hosts. */
OO_APP_API OoWindow* oo_window_new_headless(OoApp* app, int width, int height, const char* bundle_json, const char* root);
/* Closes (destroys) the window. First its root is left, as oo_window_set_root leaves one: an edit under way is
 * committed, and its commands and what the root wrote and on_change had not yet told are told. Then on_close's fn is
 * called, and the app frees the window - its handle must not be used once on_close's fn ran, whoever closed it (this
 * call, or the window's own close button). All before this returns, but when called from inside the window's input or
 * frame (a command's handler) while an edit is under way: then once that returns. */
OO_APP_API void oo_window_close(OoWindow* window);
/* fn(ctx) once, as the window goes away; after it, no callback the window was given is called again. */
OO_APP_API void oo_window_on_close(OoWindow* window, void (*fn)(void* ctx), void* ctx);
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
/* the environment windows get (env: platform, desktop, windowFrame, windowButtons, dark when the system tells it), JSON.
 * One member is a window's own: windowFrame is "system" here (an app's own frame's, once asked for), and a shown window
 * may differ - "app" where its compositor draws it no frame (Wayland without xdg-decoration), "system" where it draws one
 * the app asked not to have: known only once the window is shown. */
OO_APP_API const char* oo_app_environment(OoApp* app);
/* fn(ctx, the environment as JSON) on the UI thread each time it changes: the desktop's settings changed (Linux: the
 * settings portal's - dark, the window buttons), while the app runs. Every window has it already, and is redrawn. */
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
