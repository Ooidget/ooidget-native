// What an app puts in a window's slots (a root's `slot` layers, which the host fills): its pixel buffers or nested
// documents, their drawing, and the pointer and keys that fall on a filled slot, sent to the app (or the document) instead
// of the root's widgets.
#pragma once
#include "Canvas.h"
#include "NestedSlot.h"
#include "Focus.h"
#include "OoidgetHost.h"
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ooidget_app {

// An image an app gave a slot: premultiplied BGRA, the Canvas's own format, so drawing it converts nothing. Never changed
// once made: a new image is a new buffer, swapped in whole.
struct SlotBuffer {
    int w = 0, h = 0;
    uint64_t version = 0;
    std::vector<uint32_t> px;
};

// w x h straight-alpha RGBA rows (stride bytes apart) made a buffer; throws std::invalid_argument for sizes that cannot be
const int kMaxSlotSide = 16384;
std::shared_ptr<const SlotBuffer> makeSlotBuffer(const uint8_t* rgba, int w, int h, int stride, uint64_t version);

// The slots an app has filled, by name, each with an image or a nested document. Any thread may fill one with an image or
// clear one: the draw takes its buffer by shared_ptr under the lock, so a frame never sees a half-written image nor holds
// the lock while it draws. A document is the UI thread's: put, and drawn, there - but one that an image or a clear from
// another thread replaces is handed back, to be let go of on the UI thread.
class SlotFills {
public:
    using Document = std::shared_ptr<NestedSlot>;
    std::shared_ptr<const SlotBuffer> find(const std::string& name) const;
    Document findDocument(const std::string& name) const;
    bool filled(const std::string& name) const;
    bool anyDocument() const;
    [[nodiscard]] Document put(const std::string& name, std::shared_ptr<const SlotBuffer> buffer);
    void putDocument(const std::string& name, Document document);
    [[nodiscard]] Document erase(const std::string& name, bool* had = nullptr);
    // the documents, to be asked of: the UI thread's, as a frame draws them
    std::vector<Document> documents() const;
    bool documentsMoving() const;   // (a document drawn in the last frame has a motion running)
    bool documentsBlinking() const;   // (... or an edit's caret blinking)

private:
    struct Fill {
        std::shared_ptr<const SlotBuffer> image;
        Document document;
    };
    mutable std::mutex lock_;
    std::map<std::string, Fill> fills_;
};

// Draws the fills in a frame (the UI thread's) and keeps the canvas's textures to one a slot: a texture is uploaded once per
// version, the one it replaces is discarded, and so is that of a slot a frame did not draw (cleared, hidden).
class SlotDrawer {
public:
    // name's image stretched into `at`, clipped to it; false: it has none (the placeholder is drawn instead)
    bool draw(ooidget_ui::Canvas& c, const SlotFills& fills, const std::string& name, ooidget::Rect at);
    void endFrame(ooidget_ui::Canvas& c);   // (after each frame: what it did not draw is let go of)

private:
    std::map<std::string, std::wstring> keys_;   // (the canvas's texture key of each slot's image)
    std::set<std::string> drawn_;   // (the slots this frame drew)
};

// Routes a window's pointer and keys over a filled slot to the app, as events (JSON) with the pointer in the slot's own
// design units: { "type": "move" | "down" | "up" | "context" | "wheel" | "key" | "keyup" | "char" | "leave" | "cancel", ... },
// each with "shift", "ctrl" and "alt". The slot's box is {"w","h"} on the pointer events, so the app maps them.
// A slot filled with a document (mode 0) takes them itself instead: the pointer and keys given to its own host, and the app
// told only of a wheel, a key press or a release the document did not use.
// A press that begins on a slot is the slot's until its release - wherever the pointer goes -, and one that begins
// elsewhere is the root's until its release, over a slot or not. Each call answers whether the root's widgets are to see the
// event: nullopt, they are; a value, the slot took it, and the value is whether it changed what the root shows.
class SlotInput {
public:
    using json = nlohmann::json;
    using Taken = std::optional<bool>;
    SlotInput(ooidget_ui::OoidgetHost& host, const SlotFills& fills) : host_(host), fills_(fills) {}
    // fn(ctx, slot, event as JSON); none (null): no slot takes input, every event is the root's
    void listen(void (*fn)(void*, const char*, const char*), void* ctx)
    {
        fn_ = fn;
        ctx_ = ctx;
    }
    Taken move(float x, float y);
    Taken down(float x, float y);
    Taken up(float x, float y);
    Taken context(float x, float y);
    Taken wheel(float x, float y, float notchesX, float notchesY);
    Taken left();   // (the pointer left the window)
    Taken key(int vk, bool pressed);
    Taken character(wchar_t ch);
    std::string cursor(const std::string& root) const;   // (the cursor of the document the pointer is over, else `root`)
    // the window lost the focus, or its root is going: a press under way is cancelled, the pointer has left
    void release();
    // whether a document lost its hover (or the like) with no event's answer to tell it: the window redraws
    bool takeDirty();
    // the keys given to a document's slot, and its focus moved to the node the target names (a target with no node: the document's
    // focus as it is) - the root's focus let go of; throws, saying why, when the slot is not filled with a document that takes
    // input, or the target's node is not shown
    void focus(const FocusTarget& target);
    // the keys given back to the root's widgets (the slot's document loses its focus); false: they were there
    bool focusRoot();
    // where the keys are, when a slot has them: { slot, path?, use?, id? } - the document's focused node; null: the root's
    json focused() const;

private:
    struct Under {
        std::string name;
        ooidget::Rect box;
    };
    std::optional<Under> under(float x, float y) const;
    bool entered(const Under& in);
    void leave();
    json point(float x, float y) const;
    void emit(const std::string& slot, const char* type, json event = json::object()) const;
    bool takesKeys() const;
    bool listening() const { return fn_ || fills_.anyDocument(); }   // (a document takes input with no app to hear it)
    // the slot's document that takes the input itself - not one the app drives alone (mode 1) - or null
    SlotFills::Document taker(const std::string& name) const;
    // `type` to the app, or to the slot's document by `call` - its answer: whether it changed what is shown
    template <class F> bool forward(const std::string& slot, const char* type, json event, F&& call);
    NestedSlot::Modifiers held() const { return { host_.shiftHeld, host_.ctrlHeld, host_.altHeld }; }

    ooidget_ui::OoidgetHost& host_;
    const SlotFills& fills_;
    void (*fn_)(void*, const char*, const char*) = nullptr;
    void* ctx_ = nullptr;
    std::string hover_;   // (the slot the pointer is over)
    std::string captured_;   // (the slot a press began on, until its release)
    std::string focus_;   // (the slot the last press began on: where the keys go)
    ooidget::Rect box_;   // (captured_'s, or hover_'s: where the pointer is measured from)
    bool dirty_ = false;
    bool outerDown_ = false;   // (a press began on the root's widgets)
};

}
