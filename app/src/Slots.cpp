#include "Slots.h"
#include "RenderValues.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace ooidget_app {

namespace {
// where the pointer is when it has left the window: nothing is under it, so the root's widgets lose their hover
constexpr float kNowhere = -1e6f;

// one channel premultiplied by alpha, rounded
uint32_t premultiplied(unsigned channel, unsigned alpha) { return (channel * alpha + 127) / 255; }
}

std::shared_ptr<const SlotBuffer> makeSlotBuffer(const uint8_t* rgba, int w, int h, int stride, uint64_t version)
{
    if (!rgba) throw std::invalid_argument("a slot's pixels are not there");
    if (w <= 0 || h <= 0 || w > kMaxSlotSide || h > kMaxSlotSide) throw std::invalid_argument("a slot's image is 1 to 16384 pixels each way");
    if ((int64_t)stride < (int64_t)w * 4) throw std::invalid_argument("a slot's stride is less than a row of its pixels");
    auto buffer = std::make_shared<SlotBuffer>();
    buffer->w = w;
    buffer->h = h;
    buffer->version = version;
    buffer->px.resize((size_t)w * h);
    for (int y = 0; y < h; ++y) {
        const uint8_t* in = rgba + (size_t)y * stride;
        uint32_t* out = buffer->px.data() + (size_t)y * w;
        for (int x = 0; x < w; ++x, in += 4) out[x] = (uint32_t)in[3] << 24 | premultiplied(in[0], in[3]) << 16 | premultiplied(in[1], in[3]) << 8 | premultiplied(in[2], in[3]);
    }
    return buffer;
}

// --- the fills -------------------------------------------------------------------------------------------------------

std::shared_ptr<const SlotBuffer> SlotFills::find(const std::string& name) const
{
    const std::lock_guard hold(lock_);
    const auto it = fills_.find(name);
    return it == fills_.end() ? nullptr : it->second.image;
}

SlotFills::Document SlotFills::findDocument(const std::string& name) const
{
    const std::lock_guard hold(lock_);
    const auto it = fills_.find(name);
    return it == fills_.end() ? nullptr : it->second.document;
}

bool SlotFills::filled(const std::string& name) const
{
    const std::lock_guard hold(lock_);
    return fills_.contains(name);
}

bool SlotFills::anyDocument() const
{
    const std::lock_guard hold(lock_);
    return std::any_of(fills_.begin(), fills_.end(), [](const auto& fill) { return fill.second.document != nullptr; });
}

SlotFills::Document SlotFills::put(const std::string& name, std::shared_ptr<const SlotBuffer> buffer)
{
    const std::lock_guard hold(lock_);
    Fill& fill = fills_[name];
    fill.image = std::move(buffer);
    return std::exchange(fill.document, nullptr);
}

void SlotFills::putDocument(const std::string& name, Document document)
{
    const std::lock_guard hold(lock_);
    fills_[name] = Fill{ nullptr, std::move(document) };
}

SlotFills::Document SlotFills::erase(const std::string& name, bool* had)
{
    const std::lock_guard hold(lock_);
    const auto it = fills_.find(name);
    if (had) *had = it != fills_.end();
    if (it == fills_.end()) return nullptr;
    Document document = std::move(it->second.document);
    fills_.erase(it);
    return document;
}

std::vector<SlotFills::Document> SlotFills::documents() const
{
    const std::lock_guard hold(lock_);
    std::vector<Document> out;
    for (const auto& fill : fills_)
        if (fill.second.document) out.push_back(fill.second.document);
    return out;
}

bool SlotFills::documentsMoving() const
{
    const auto all = documents();
    return std::any_of(all.begin(), all.end(), [](const Document& d) { return d->moving(); });
}

bool SlotFills::documentsBlinking() const
{
    const auto all = documents();
    return std::any_of(all.begin(), all.end(), [](const Document& d) { return d->blinking(); });
}

// --- their drawing ---------------------------------------------------------------------------------------------------

bool SlotDrawer::draw(ooidget_ui::Canvas& c, const SlotFills& fills, const std::string& name, ooidget::Rect at)
{
    const auto image = fills.find(name);
    if (!image) return false;
    drawn_.insert(name);
    // (keyed by version: the canvas keeps a texture it has the key of, so a version already shown is not uploaded again)
    const std::wstring key = L"slot|" + ooidget::render::wide(name) + L"|" + std::to_wstring(image->version);
    std::wstring& shown = keys_[name];
    if (!shown.empty() && shown != key) c.discardTexture(shown);
    shown = key;
    c.clip(at);
    const bool drew = c.texture(at, key, (unsigned)image->w, (unsigned)image->h, [&](uint32_t* px) { std::copy(image->px.begin(), image->px.end(), px); });
    c.unclip();
    return drew;
}

void SlotDrawer::endFrame(ooidget_ui::Canvas& c)
{
    for (auto it = keys_.begin(); it != keys_.end();) {
        if (drawn_.contains(it->first)) {
            ++it;
            continue;
        }
        c.discardTexture(it->second);
        it = keys_.erase(it);
    }
    drawn_.clear();
}

// --- their input -----------------------------------------------------------------------------------------------------

SlotFills::Document SlotInput::taker(const std::string& name) const
{
    auto document = fills_.findDocument(name);
    return document && document->mode == 0 ? document : nullptr;
}

std::optional<SlotInput::Under> SlotInput::under(float x, float y) const
{
    if (!listening()) return std::nullopt;
    ooidget::Rect box;
    std::string name = host_.slotAt(x, y, &box);
    if (name.empty() || !fills_.filled(name) || (!fn_ && !taker(name))) return std::nullopt;
    return Under{ std::move(name), box };
}

template <class F> bool SlotInput::forward(const std::string& slot, const char* type, json event, F&& call)
{
    if (const auto document = taker(slot)) return call(*document);
    emit(slot, type, std::move(event));
    return false;
}

// the pointer now over `in`: a slot it was over before is left, and a root's widget it was over loses its hover - true when
// that changed what the root shows
bool SlotInput::entered(const Under& in)
{
    box_ = in.box;
    if (hover_ == in.name) return false;
    const bool fromRoot = hover_.empty();
    leave();
    hover_ = in.name;
    return fromRoot && host_.mouseMove(kNowhere, kNowhere);
}

// (a document that lost its hover has changed what it shows: dirty_ tells the window, whoever asked)
void SlotInput::leave()
{
    if (hover_.empty()) return;
    const std::string slot = std::exchange(hover_, std::string());
    dirty_ |= forward(slot, "leave", json::object(), [&](NestedSlot& n) { return n.leave(held()); });
}

bool SlotInput::takeDirty() { return std::exchange(dirty_, false); }

nlohmann::json SlotInput::point(float x, float y) const
{
    const float z = host_.zoom() > 0 ? host_.zoom() : 1;
    return { { "x", (x - box_.x) / z }, { "y", (y - box_.y) / z }, { "w", box_.w / z }, { "h", box_.h / z } };
}

void SlotInput::emit(const std::string& slot, const char* type, nlohmann::json event) const
{
    if (!fn_) return;
    event["type"] = type;
    event["shift"] = host_.shiftHeld;
    event["ctrl"] = host_.ctrlHeld;
    event["alt"] = host_.altHeld;
    fn_(ctx_, slot.c_str(), event.dump(-1, ' ', false, json::error_handler_t::replace).c_str());
}

SlotInput::Taken SlotInput::move(float x, float y)
{
    if (!listening()) return std::nullopt;
    const auto moveIn = [&](NestedSlot& n) { return n.move(x, y, held()); };
    if (!captured_.empty()) return forward(captured_, "move", point(x, y), moveIn);
    if (outerDown_) return std::nullopt;
    const auto in = under(x, y);
    if (!in) {
        leave();
        return std::nullopt;
    }
    const bool changed = entered(*in);
    return forward(in->name, "move", point(x, y), moveIn) || changed;
}

SlotInput::Taken SlotInput::down(float x, float y)
{
    if (!listening()) return std::nullopt;
    const auto in = under(x, y);
    const std::string was = std::exchange(focus_, in ? in->name : std::string());
    if (was != focus_)
        if (const auto old = taker(was)) old->focusOut(held());   // (the keys moved on: its edit under way ends)
    outerDown_ = !in;
    if (!in) return std::nullopt;
    entered(*in);
    captured_ = in->name;
    host_.focusOut();   // (the slot has the keys now: no field is edited, no widget focused, behind it)
    forward(captured_, "down", point(x, y), [&](NestedSlot& n) { return n.down(x, y, held()); });
    return true;
}

SlotInput::Taken SlotInput::up(float x, float y)
{
    if (captured_.empty()) {
        outerDown_ = false;
        return std::nullopt;
    }
    const std::string slot = std::exchange(captured_, std::string());
    const bool changed = forward(slot, "up", point(x, y), [&](NestedSlot& n) { return n.up(x, y, held()); });
    const auto in = under(x, y);
    if (!in || in->name != slot) leave();   // (it let go outside: it has left, as far as the slot is concerned)
    return changed;
}

SlotInput::Taken SlotInput::context(float x, float y)
{
    if (!listening() || outerDown_ || !captured_.empty()) return std::nullopt;
    const auto in = under(x, y);
    if (!in) return std::nullopt;
    const bool changed = entered(*in);
    return forward(in->name, "context", point(x, y), [&](NestedSlot& n) { return n.context(x, y, held()); }) || changed;
}

// a wheel the document did not use is the app's, as a pixel slot's is: it may zoom or pan with it
SlotInput::Taken SlotInput::wheel(float x, float y, float notchesX, float notchesY)
{
    if (!listening() || outerDown_) return std::nullopt;
    const auto in = under(x, y);
    if (!in) return std::nullopt;
    bool changed = entered(*in), used = false;
    if (const auto document = taker(in->name)) changed |= document->wheel(x, y, notchesX, notchesY, held(), used);
    if (!used) {
        json event = point(x, y);
        event["dx"] = notchesX;
        event["dy"] = notchesY;
        emit(in->name, "wheel", std::move(event));
    }
    return changed;
}

SlotInput::Taken SlotInput::left()
{
    if (!listening()) return std::nullopt;
    if (!captured_.empty()) return false;   // (a press goes on to its release, outside the window too)
    leave();
    return std::nullopt;   // (the root's widgets lose their hover as well)
}

// keys go to the slot the last press began on, while nothing of the root is being edited
bool SlotInput::takesKeys() const
{
    if (!listening() || focus_.empty() || host_.editing()) return false;
    return fills_.filled(focus_) && (fn_ || taker(focus_));
}

SlotInput::Taken SlotInput::key(int vk, bool pressed)
{
    if (!takesKeys()) return std::nullopt;
    const char* type = pressed ? "key" : "keyup";
    json event{ { "key", vk } };
    // (a press or a release the document did not use is the app's, as an unused wheel is: its shortcuts, or the way out of
    // the document; a release is often unused though its press was used)
    if (const auto document = taker(focus_)) {
        const std::string slot = focus_;   // (the document's answer may move the keys)
        const bool used = document->key(vk, pressed, held());
        if (!used) emit(slot, type, std::move(event));
        return used;
    }
    emit(focus_, type, std::move(event));
    return false;
}

SlotInput::Taken SlotInput::character(wchar_t ch)
{
    if (!takesKeys()) return std::nullopt;
    return forward(focus_, "char", { { "text", ooidget::render::narrow(std::wstring_view(&ch, 1)) } }, [&](NestedSlot& n) { return n.character(ch, held()); });
}

void SlotInput::focus(const FocusTarget& target)
{
    const auto document = taker(target.slot);
    if (!document || !fills_.filled(target.slot)) throw std::invalid_argument("slot \"" + target.slot + "\" is not filled with a document that takes input");
    if (!document->focus(target)) throw std::invalid_argument("no shown node " + target.value + " in slot \"" + target.slot + "\"");
    if (focus_ != target.slot) focusRoot();
    focus_ = target.slot;
    host_.focusOut();   // (the slot has the keys now, as after a press on it)
}

bool SlotInput::focusRoot()
{
    const std::string was = std::exchange(focus_, std::string());
    if (was.empty()) return false;
    if (const auto old = taker(was)) old->focusOut(held());
    return true;
}

json SlotInput::focused() const
{
    const auto document = taker(focus_);
    if (focus_.empty() || !document) return nullptr;
    json out = document->focused();
    if (!out.is_object()) out = json::object();
    out["slot"] = focus_;
    return out;
}

std::string SlotInput::cursor(const std::string& root) const
{
    const auto document = taker(hover_);
    const std::string own = document ? document->cursor() : std::string();
    return own.empty() ? root : own;
}

void SlotInput::release()
{
    const std::string slot = std::exchange(captured_, std::string());
    const std::string focused = std::exchange(focus_, std::string());
    outerDown_ = false;
    if (!slot.empty()) forward(slot, "cancel", json::object(), [&](NestedSlot& n) { return n.cancel(held()); });
    if (const auto document = taker(focused)) document->focusOut(held());
    leave();
}

}
