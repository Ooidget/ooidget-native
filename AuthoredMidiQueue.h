#pragma once
#include <nlohmann/json.hpp>
#include <array>
#include <cstdint>
#include <functional>
#include <set>
#include <vector>

namespace ooidget_ui {
// A host adapter for the vector keyboard and performance wheels. The queue is
// UI state; ownership and the acknowledged cursor belong to the native session.
class AuthoredMidiQueue {
public:
    using Message = std::array<uint8_t, 3>;
    using Send = std::function<void(const Message&)>;
    void release(const Send& send)
    {
        if (send) {
            for (int note : notes_) send({ 128, uint8_t(note), 0 });
            if (bent_) send({ 224, 0, 64 });
        }
        notes_.clear();
        bent_ = false;
    }
    bool consume(const nlohmann::json& state, const Send& send, bool enabled = true)
    {
        const json latest = state.value("keyboard_event_id", json(0));
        if (!integer(latest, 9007199254740991LL)) {
            release(send);
            return false;
        }
        const int64_t end = latest.get<int64_t>();
        if (!enabled) {
            release(send);
            cursor_ = end;
            return true;
        }
        if (end < cursor_) {
            release(send);
            cursor_ = 0;
        }
        if (end == cursor_) return true;
        const json events = state.value("keyboard_events", json::array());
        std::vector<Message> pending;
        // Validate the entire unseen batch before sending any of it; a rejection releases the held notes.
        if (!events.is_array() || events.size() > 256 || !validate(events, end, pending)) {
            release(send);
            return false;
        }
        play(pending, send);
        cursor_ = end;
        return true;
    }

private:
    using json = nlohmann::json;
    static bool integer(const json& v, int64_t limit) { return v.is_number_integer() && v >= 0 && v <= limit; }
    // (a 3-byte message the keyboard and wheels may send: note off/on, pitch bend, or the mod wheel's CC 1)
    static bool allowedBytes(const json& bytes)
    {
        if (!integer(bytes[0], 255) || !integer(bytes[1], 127) || !integer(bytes[2], 127)) return false;
        const int status = bytes[0].get<int>();
        return status == 128 || status == 144 || status == 224 || (status == 176 && bytes[1] == 1);
    }
    // Appends one event of the batch to `pending` when its id is unseen; `next` is the id the next unseen event must
    // carry. False rejects the batch (a malformed event, or one out of order).
    bool acceptEvent(const json& event, int64_t end, int64_t& next, std::vector<Message>& pending) const
    {
        if (!event.is_object() || !event.contains("id") || !integer(event["id"], end)) return false;
        const int64_t id = event["id"].get<int64_t>();
        if (id <= cursor_) return true;
        if (id != ++next || !event.contains("bytes") || !event["bytes"].is_array() || event["bytes"].size() != 3) return false;
        const auto& bytes = event["bytes"];
        if (!allowedBytes(bytes)) return false;
        pending.push_back({ bytes[0].get<uint8_t>(), bytes[1].get<uint8_t>(), bytes[2].get<uint8_t>() });
        return true;
    }
    // Collects the unseen events, which must run without a gap from the cursor up to `end`.
    bool validate(const json& events, int64_t end, std::vector<Message>& pending) const
    {
        int64_t next = cursor_;
        for (const auto& event : events)
            if (!acceptEvent(event, end, next, pending)) return false;
        return next == end;
    }
    // Sends a validated batch, tracking the held notes (a duplicate note on or an unheld note off is dropped) and
    // whether the pitch wheel is off centre.
    void play(const std::vector<Message>& pending, const Send& send)
    {
        for (const auto& bytes : pending) {
            if (bytes[0] == 144 && bytes[2] > 0) {
                if (notes_.insert(bytes[1]).second && send) send(bytes);
            } else if (bytes[0] == 128 || bytes[0] == 144) {
                if (notes_.erase(bytes[1]) && send) send({ 128, bytes[1], 0 });
            } else {
                if (bytes[0] == 224) bent_ = bytes[1] != 0 || bytes[2] != 64;
                if (send) send(bytes);
            }
        }
    }

    int64_t cursor_ = 0;
    std::set<int> notes_;
    bool bent_ = false;
};
}
