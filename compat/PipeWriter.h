#pragma once
// Bytes written into a pipe another program reads - our clipboard's or drag's data, which Wayland hands over as a file
// descriptor per read - on a thread of their own, so a reader that drains slowly (or never) cannot hold up the window's
// messages. POSIX; the compat layers' (win32ui_wayland.cpp).
//
// When a write ends:
//   - every byte taken: done;
//   - the reader closed its end (EPIPE, POLLHUP or POLLERR; SIGPIPE held back on the writing thread): at once;
//   - a stall: no byte taken for stallMs (30 s by default) in a row. Each write that takes bytes starts the wait anew,
//     so a reader that is slow but alive - however slow, for however long in all - gets the whole payload; there is no
//     limit on the total time;
//   - any other write or poll error: at once.
// The fd is closed in every case. A write that ends short is told on stderr (how much of how much, and why).
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <poll.h>
#include <pthread.h>
#include <string>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace win32ui::pipes {
inline constexpr int kStallMs = 30000;   // (a reader that takes nothing for this long in a row is given up on)

using Clock = std::chrono::steady_clock;

// a write that took nothing waits for room: nullptr to write again (room, the wait ran out short of the stall, a signal),
// else why the write ends - the reader stalled stallMs since lastProgress, or closed, or the poll failed
inline const char* waitForRoom(int fd, Clock::time_point lastProgress, int stallMs)
{
    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - lastProgress).count();
    if (waited >= stallMs) return "the reader stalled";
    pollfd p{ fd, POLLOUT, 0 };
    if (poll(&p, 1, (int)(stallMs - waited)) < 0) return errno == EINTR ? nullptr : std::strerror(errno);
    return (p.revents & (POLLERR | POLLHUP)) ? "the reader closed" : nullptr;
}

// all of `bytes` into `fd`, then `fd` closed, as the header says. The count written.
inline size_t writeAll(int fd, const std::string& bytes, int stallMs = kStallMs)
{
    sigset_t pipe;
    sigemptyset(&pipe);
    sigaddset(&pipe, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipe, nullptr);   // (a closed reader: EPIPE here, not the process killed)
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    size_t at = 0;
    const char* why = nullptr;
    auto lastProgress = Clock::now();
    while (at < bytes.size() && !why) {
        const ssize_t n = write(fd, bytes.data() + at, bytes.size() - at);
        if (n > 0) {
            at += (size_t)n;
            lastProgress = Clock::now();
        } else if (n < 0 && errno == EPIPE) {
            why = "the reader closed";
        } else if (n < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
            why = std::strerror(errno);
        } else if (!(n < 0 && errno == EINTR)) {
            why = waitForRoom(fd, lastProgress, stallMs);
        }
    }
    close(fd);
    if (at < bytes.size()) std::fprintf(stderr, "win32ui: a pipe write ended short: %zu of %zu bytes (%s)\n", at, bytes.size(), why ? why : "?");
    return at;
}

// a detached thread running work (std::thread's: std::system_error when none can be made)
inline void startDetached(std::function<void()> work) { std::thread(std::move(work)).detach(); }

// writeAll on a thread of its own (start's: a test's own), which owns its copy of the bytes: returns at once. False when
// no thread could be made (std::system_error): then nothing is written, fd is closed - the reader sees an empty
// payload - and stderr says so.
inline bool writeDetached(int fd, std::string bytes, void (*start)(std::function<void()>) = startDetached)
{
    try {
        start([fd, b = std::move(bytes)] { writeAll(fd, b); });
        return true;
    } catch (const std::system_error& e) {
        close(fd);
        std::fprintf(stderr, "win32ui: no thread to write a pipe (%s): its reader gets nothing\n", e.what());
        return false;
    }
}
}
