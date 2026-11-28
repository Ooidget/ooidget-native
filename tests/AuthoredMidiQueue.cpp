#include "AuthoredMidiQueue.h"
#include <stdexcept>
#include <iostream>
using nlohmann::json;
using Queue = ooidget_ui::AuthoredMidiQueue;
static void check(bool yes, int line)
{
    if (!yes) throw std::runtime_error("MIDI queue regression line " + std::to_string(line));
}
#define require(...) check((__VA_ARGS__), __LINE__)
int main()
try {
    Queue queue;
    std::vector<Queue::Message> sent;
    const auto send = [&](const Queue::Message& m) { sent.push_back(m); };
    const auto state = [](int id, std::initializer_list<json> events) {
        json rows = json::array();
        for (const auto& e : events) rows.push_back(e);
        return json{ { "keyboard_event_id", id }, { "keyboard_events", rows } };
    };
    const auto event = [](int id, json bytes) { return json{ { "id", id }, { "bytes", bytes } }; };
    auto s = state(1, { event(1, { 144, 60, 100 }) });
    if (!queue.consume(s, send)) throw std::runtime_error("First queue rejected: " + s.dump());
    require(sent.size() == 1);
    require(queue.consume(s, send) && sent.size() == 1);   // no replay
    s = state(3, { event(1, { 144, 60, 100 }), event(2, { 144, 60, 100 }), event(3, { 224, 0, 80 }) });
    require(queue.consume(s, send) && sent.size() == 2);   // duplicate owned note suppressed
    require(queue.consume(s, send, false) && sent.size() == 4);
    require(sent[2] == Queue::Message{ 128, 60, 0 } && sent[3] == Queue::Message{ 224, 0, 64 });
    require(queue.consume(s, send) && sent.size() == 4);   // hidden queue cannot replay on return
    require(queue.consume(state(0, {}), send));
    require(queue.consume(state(1, { event(1, { 144, 64, 90 }) }), send));
    const size_t before = sent.size();
    require(!queue.consume(state(3, { event(2, { 144, 65, 90 }), event(3, { 176, 123, 0 }) }), send));
    require(sent.size() == before + 1 && sent.back() == Queue::Message{ 128, 64, 0 });   // atomic reject; owned note released
    require(queue.consume(state(0, {}), send));
    require(!queue.consume(state(2, { event(2, { 144, 60, 90 }) }), send));   // gap
    require(!queue.consume(state(1, { event(1, { 144, 128, 90 }) }), send));   // invalid data byte
    require(queue.consume(state(1, { event(1, { 176, 1, 127 }) }), send));
    require(sent.back() == Queue::Message{ 176, 1, 127 });
    queue.release(send);
    const size_t released = sent.size();
    queue.release(send);
    require(sent.size() == released);
    std::cout << "Authored MIDI queue: replay, ownership, release, reset, validation and wheel checks passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
