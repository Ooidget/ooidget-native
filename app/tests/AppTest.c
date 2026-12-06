/* ooidget_app's tests, in C as a caller of its API: offscreen only (no window shown). */
#include "ooidget_app.h"
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, what)                                                                                                                  \
    do {                                                                                                                                   \
        if (!(cond)) {                                                                                                                     \
            fprintf(stderr, "FAILED: %s (%s) - %s\n", what, #cond, oo_app_last_error());                                                    \
            ++failures;                                                                                                                    \
        }                                                                                                                                  \
    } while (0)

static const char* kBundle =
    "{\"components\":{\"card\":{\"widget\":{\"size\":[120,60],\"state\":{\"label\":\"Hi\"},\"layers\":["
    "{\"shape\":\"rect\",\"radius\":8,\"effects\":[{\"type\":\"fill\",\"color\":\"{color.face}\"}]},"
    "{\"text\":\"s.label\",\"size\":14,\"color\":\"#ffffff\",\"align\":\"center\"}]}}},"
    "\"tokens\":{\"color\":{\"face\":{\"$type\":\"color\",\"$value\":\"#3366cc\"}}}}";

/* the PNG's width and height from its header, and whether it is one */
static int pngSize(const char* path, unsigned* w, unsigned* h)
{
    unsigned char b[24];
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    const size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n < 24 || memcmp(b, "\x89PNG\r\n\x1a\n", 8) != 0) return 0;
    *w = (unsigned)b[16] << 24 | (unsigned)b[17] << 16 | (unsigned)b[18] << 8 | b[19];
    *h = (unsigned)b[20] << 24 | (unsigned)b[21] << 16 | (unsigned)b[22] << 8 | b[23];
    return 1;
}

/* two roots of one bundle: a window shows one, then the other in its place */
static const char* kTwoRoots = "{\"components\":{\"card\":{\"widget\":{\"size\":[120,60],\"state\":{\"label\":\"Hi\"},\"layers\":[]}},"
                               "\"page\":{\"widget\":{\"size\":[120,60],\"state\":{\"page\":1},\"layers\":[]}}}}";

/* one window, its root replaced and then put back as it was: the state given is the state shown */
static void rootReplaced(OoApp* app)
{
    OoWindow* window = oo_window_new_headless(app, 300, 200, kTwoRoots, "card");
    CHECK(window != NULL, "a window of two roots' bundle");
    if (!window) return;
    CHECK(oo_window_set_state(window, "{\"label\":\"Kept\",\"scroll\":240}"), "the first root's state");
    char kept[256];
    snprintf(kept, sizeof kept, "%s", oo_window_state(window));
    CHECK(oo_window_set_root(window, "page", "{\"page\":7}"), "the other root in the same window");
    CHECK(strstr(oo_window_state(window), "\"page\":7") != NULL && strstr(oo_window_state(window), "Kept") == NULL, "its own state, none of the first's");
    CHECK(!oo_window_set_root(window, "nothing", NULL) && strstr(oo_app_last_error(), "nothing") != NULL, "an unknown root refused");
    CHECK(strstr(oo_window_state(window), "\"page\":7") != NULL, "and the root shown kept");
    CHECK(!oo_window_set_root(window, "card", "[1]"), "a state that is not an object refused");
    CHECK(oo_window_set_root(window, "card", kept), "the first root back");
    CHECK(strstr(oo_window_state(window), "\"Kept\"") != NULL && strstr(oo_window_state(window), "\"scroll\":240") != NULL, "as it was left");
    CHECK(oo_window_set_root(window, "page", NULL) && strstr(oo_window_state(window), "\"Kept\"") == NULL, "no state: the root's own");
    CHECK(!oo_window_set_root(NULL, "page", NULL), "no window refused");
    oo_window_close(window);
}

static int posted = 0;
static void ran(void* ctx) { ++*(int*)ctx; }

static int closings = 0;
static void closed(void* ctx)
{
    ++closings;
    CHECK(ctx == (void*)&closings, "on_close's context");
}

/* a window that is never shown: its state, its measures (the app's), and its end - told once, then freed by the app */
static void headlessWindow(OoApp* app)
{
    CHECK(oo_window_new_headless(app, 100, 100, NULL, "card") == NULL, "a window without a bundle refused");
    OoWindow* window = oo_window_new_headless(app, 300, 200, kBundle, "card");
    CHECK(window != NULL, "a headless window");
    if (!window) return;
    CHECK(oo_window_set_state(window, "{\"label\":\"Named\"}"), "state set");
    CHECK(strstr(oo_window_state(window), "\"Named\"") != NULL, "state read back");
    CHECK(oo_window_text_width(window, "Inter", 20, "ab") == oo_app_text_width(app, "Inter", 20, "ab"), "a window's measure is the app's");
    CHECK(oo_window_text_width(NULL, "Inter", 20, "ab") == 0, "no window: no width");
    const float one = oo_window_text_height(window, NULL, 20, 1000, "a few words");
    const float more = oo_window_text_height(window, NULL, 20, 60, "a few words that wrap at a narrow width");
    CHECK(one > 10 && more > 2 * one, "paragraph heights grow as they wrap");
    CHECK(oo_window_text_height(window, "Inter", 20, 1000, "a few words") > 10, "a named face's height");
    CHECK(oo_window_text_height(window, NULL, 20, 1000, "a few words") == one, "and the face put back after it");
    /* work posted while a window is open, the window closed before any run loop ran it: run once, by oo_app_free */
    CHECK(oo_app_post(app, ran, &posted), "work posted to an open window");
    oo_window_on_close(window, closed, &closings);
    oo_window_close(window);
    CHECK(closings == 1, "on_close told once");
    CHECK(posted == 0, "not run by the close");
    CHECK(!oo_app_post(app, ran, &posted), "no window: refused");
}

#define ITALIC_FAMILY "Source Sans 3 Italic"
#define ITALIC_TEXT "a few words measured in italics"

static unsigned svgTextDigest(OoApp* app, float expectedWidth)
{
    /* A script's measurement followed by a computed SVG text span. */
    const char* bundle = "{\"components\":{\"page\":{\"widget\":{\"size\":[300,60],\"layers\":["
                         "{\"svgExpr\":\"!s.width || Math.abs(s.width - measure('" ITALIC_TEXT "', 20, '" ITALIC_FAMILY "')) < 0.01 ? "
                         "'<text x=\\\"10\\\" y=\\\"32\\\" font-size=\\\"20\\\" fill=\\\"#ffffff\\\" "
                         "font-family=\\\"" ITALIC_FAMILY ", Inter\\\">" ITALIC_TEXT "</text>' : ''\"}"
                         "]}}}}";
    const char* path = OOIDGET_APP_OUT "/italic.png";
    char state[64];
    snprintf(state, sizeof state, "{\"width\":%.6f}", expectedWidth);
    if (!oo_snapshot_png(app, bundle, "page", state, NULL, 300, 60, 1, path)) return 0;
    FILE* file = fopen(path, "rb");
    if (!file) return 0;
    unsigned digest = 0;
    for (int ch; (ch = fgetc(file)) != EOF;) digest = digest * 31u + (unsigned)ch;
    if (ferror(file)) digest = 0;
    fclose(file);
    remove(path);
    return digest;
}

static void italicAlias(OoApp* app)
{
    const char* text = ITALIC_TEXT;
    const char* family = ITALIC_FAMILY;
    const char* file = OOIDGET_APP_TEST_FONTS "/SourceSans3.ttf";
    const float fallback = oo_app_text_width(app, family, 20, text);
    const unsigned uprightPng = svgTextDigest(app, 0);
    CHECK(!oo_app_add_font_face(app, family, "missing.ttf"), "a missing font file is refused");
    CHECK(oo_app_add_font_face(app, family, file), "register the italic alias");
    const float italic = oo_app_text_width(app, family, 20, text);
    printf("Italic alias: %.3f; upright fallback: %.3f\n", italic, fallback);
    CHECK(italic > 0 && italic != fallback, "the italic alias is not measured in the upright fallback");
    const unsigned italicPng = svgTextDigest(app, 0);
    CHECK(uprightPng && italicPng && uprightPng != italicPng, "the italic alias changes the SVG text rendered");
    CHECK(italicPng && svgTextDigest(app, italic) == italicPng, "the component's script measures the same alias as the app");

    CHECK(oo_app_add_font_file(app, file), "register the same font under its original name");
    OoWindow* window = oo_window_new_headless(app, 300, 60, kBundle, "card");
    CHECK(window != NULL, "a headless window with the alias");
    if (!window) return;
    CHECK(oo_window_text_width(window, family, 20, text) == italic, "window widths use the same alias as app widths");
    const float height = oo_window_text_height(window, family, 20, 96, text);
    CHECK(height > 0 && height == oo_window_text_height(window, "Source Sans 3", 20, 96, text),
          "window heights use the aliased file");
    oo_window_close(window);
}

int main(void)
{
    OoApp* app = oo_app_new("tests", OOIDGET_APP_FONT);
    CHECK(app != NULL, "an app");
    const char* path = OOIDGET_APP_OUT "/card.png";
    CHECK(oo_snapshot_png(app, kBundle, "card", "{\"label\":\"Named\"}", "[]", 120, 60, 2, path), "a snapshot");
    unsigned w = 0, h = 0;
    CHECK(pngSize(path, &w, &h) && w == 240 && h == 120, "a 240 x 120 PNG");

    CHECK(!oo_snapshot_png(app, "{ not json", "card", NULL, NULL, 10, 10, 1, path), "bad JSON refused");
    CHECK(strstr(oo_app_last_error(), "parse") != NULL, "bad JSON's reason");
    CHECK(!oo_snapshot_png(app, kBundle, "nothing", NULL, NULL, 10, 10, 1, path), "an unknown root refused");
    CHECK(strstr(oo_app_last_error(), "nothing") != NULL, "an unknown root's reason");
    CHECK(!oo_window_set_state(NULL, "{}"), "no window refused");
    CHECK(!oo_app_post(app, NULL, NULL), "no work refused");

    /* the scripts' measure: the characters' advances summed, in proportion to the size */
    const float a = oo_app_text_width(app, "Inter", 20, "a"), b = oo_app_text_width(app, "Inter", 20, "b");
    const float ab = oo_app_text_width(app, "Inter", 20, "ab");
    CHECK(a > 4 && a < 20, "a letter's width");
    CHECK(ab == a + b, "a word's width its letters'");
    const float big = oo_app_text_width(app, "Inter", 40, "ab");
    CHECK(big > 1.99f * ab && big < 2.01f * ab, "width in proportion to size");
    CHECK(oo_app_text_width(app, NULL, 20, "") == 0, "nothing is no width");
    CHECK(oo_app_text_width(NULL, "Inter", 20, "a") == 0 && strstr(oo_app_last_error(), "no app") != NULL, "no app refused");
    CHECK(strstr(oo_app_environment(app), "\"platform\"") != NULL, "the environment names the platform");
    CHECK(strstr(oo_app_environment(app), "\"windowFrame\":\"system\"") != NULL, "the system draws the window's frame and buttons");

    /* a snapshot without a bundle, root or path is refused, not crashed into */
    CHECK(!oo_snapshot_png(app, NULL, "card", NULL, NULL, 10, 10, 1, path), "no bundle refused");
    CHECK(!oo_snapshot_png(app, kBundle, NULL, NULL, NULL, 10, 10, 1, path), "no root refused");
    CHECK(!oo_snapshot_png(app, kBundle, "card", NULL, NULL, 10, 10, 1, NULL), "no path refused");
    CHECK(strstr(oo_app_last_error(), "needs a bundle") != NULL, "a missing argument's reason");

    /* the app's icon: a square image file; the 240 x 120 snapshot, a font, a missing file refused with their reasons
     * (AppIcon.h's checks in full: IconTest.cpp). A build that gives windows no icon of their own says so */
    const char* square = OOIDGET_APP_OUT "/icon.png";
    CHECK(oo_snapshot_png(app, kBundle, "card", NULL, NULL, 60, 60, 1, square), "a square snapshot");
#if OOIDGET_APP_WINDOW_ICONS
    CHECK(oo_app_set_icon(app, square), "a square PNG is the app's icon");
    CHECK(!oo_app_set_icon(app, path) && strstr(oo_app_last_error(), "square") != NULL, "a 240 x 120 one refused");
    CHECK(!oo_app_set_icon(app, OOIDGET_APP_FONT) && strstr(oo_app_last_error(), "must be a PNG") != NULL, "a font refused");
    CHECK(!oo_app_set_icon(app, OOIDGET_APP_OUT "/missing.png") && strstr(oo_app_last_error(), "regular file") != NULL, "a missing file refused");
#else
    CHECK(!oo_app_set_icon(app, square) && strstr(oo_app_last_error(), "icon") != NULL, "no window icons here: refused, saying so");
#endif
    CHECK(!oo_app_set_icon(NULL, square), "no app refused");
    remove(square);

    italicAlias(app);
    rootReplaced(app);
    headlessWindow(app);
    oo_app_free(app);   /* (frees the closed window: run under a leak checker to see it) */
    CHECK(posted == 1, "the work no window ran is run once by oo_app_free");
    if (!failures) printf("ooidget_app: all passed\n");
    return failures ? 1 : 0;
}
