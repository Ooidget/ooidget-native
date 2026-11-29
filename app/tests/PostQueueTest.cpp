// oo_app_post's queue: work whose wake-up fails is not kept (the caller frees what it refers to), work that was woken for
// runs once, in order.
#include "PostQueue.h"
#include <cstdio>

static int failures = 0;
#define CHECK(cond)                                                                                                                                                                                    \
    do {                                                                                                                                                                                               \
        if (!(cond)) {                                                                                                                                                                                 \
            std::fprintf(stderr, "FAILED: %s (line %d)\n", #cond, __LINE__);                                                                                                                           \
            ++failures;                                                                                                                                                                                \
        }                                                                                                                                                                                              \
    } while (0)

int main()
{
    ooidget_app::PostQueue queue;
    int ran = 0;
    CHECK(!queue.post([&] { ran += 100; }, [] { return false; }));   // (the window's message could not be posted)
    CHECK(queue.size() == 0);
    CHECK(queue.post([&] { ran += 1; }, [] { return true; }));
    CHECK(queue.post([&] { ran *= 10; }, [] { return true; }));
    for (auto& work : queue.take()) work();
    CHECK(ran == 10);   // (the refused work never ran; the others in order)
    CHECK(queue.take().empty());
    if (!failures) std::printf("post queue: all passed\n");
    return failures ? 1 : 0;
}
