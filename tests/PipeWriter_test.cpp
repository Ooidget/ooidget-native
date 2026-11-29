// compat/PipeWriter.h: our clipboard's bytes handed to another program through a pipe, on a thread of their own - a
// payload far past a pipe's 64 KiB buffer to a reader that drains it slowly arrives whole while the caller goes on at
// once; a reader slow but alive gets it all however long it takes in all; a reader that closes early ends the write (no
// SIGPIPE); one that takes nothing for the stall time is given up on; no thread for the write: the fd closed, false.
// No display needed.
#include "PipeWriter.h"
#include <chrono>
#include <cstdio>
#include <string>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}
using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

std::string payload(size_t n)
{
    std::string s(n, ' ');
    for (size_t i = 0; i < n; ++i) s[i] = (char)('a' + i % 26);
    return s;
}

void slowReaderGetsItAll()
{
    int fds[2];
    if (pipe(fds) != 0) return check(false, "a pipe");
    const std::string sent = payload(300 * 1024);   // (well past a pipe's 64 KiB: a blocking write would wait here)
    const auto t0 = Clock::now();
    win32ui::pipes::writeDetached(fds[1], sent);
    check(msSince(t0) < 50, "the caller goes on at once");
    std::string got;
    char b[4096];
    for (;;) {
        const ssize_t n = read(fds[0], b, sizeof b);
        if (n <= 0) break;
        got.append(b, (size_t)n);
        std::this_thread::sleep_for(std::chrono::microseconds(200));   // (a reader that drains slowly)
    }
    close(fds[0]);
    check(got == sent, "the slow reader got every byte, in order");
    std::printf("pipe writer: %zu bytes to a slow reader in %.0f ms\n", got.size(), msSince(t0));
}

void closedReaderEndsIt()
{
    int fds[2];
    if (pipe(fds) != 0) return check(false, "a pipe");
    close(fds[0]);   // (the reader gone before a byte)
    const size_t n = win32ui::pipes::writeAll(fds[1], payload(200 * 1024));
    check(n == 0, "a reader gone: nothing written, the process alive (EPIPE, not SIGPIPE)");
}

void slowButAliveOutlastsTheStall()
{
    int fds[2];
    if (pipe(fds) != 0) return check(false, "a pipe");
    const std::string sent = payload(300 * 1024);
    size_t n = 0;
    const auto t0 = Clock::now();
    std::thread writer([&] { n = win32ui::pipes::writeAll(fds[1], sent, 200); });   // (a stall: 200 ms)
    std::string got;
    static char b[64 * 1024];
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(120));   // (under the stall each time, past it in all)
        const ssize_t r = read(fds[0], b, sizeof b);
        if (r <= 0) break;
        got.append(b, (size_t)r);
    }
    writer.join();
    close(fds[0]);
    check(msSince(t0) > 400, "the reader took longer in all than the stall");
    check(n == sent.size() && got == sent, "a slow but alive reader got every byte");
}

void noThreadClosesTheFd()
{
    int fds[2];
    if (pipe(fds) != 0) return check(false, "a pipe");
    const bool ok =
        win32ui::pipes::writeDetached(fds[1], payload(1024), [](std::function<void()>) { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again), "no thread"); });
    check(!ok, "no thread: false");
    char b[16];
    check(read(fds[0], b, sizeof b) == 0, "no thread: the fd closed, the reader at its end at once");
    close(fds[0]);
}

void stalledReaderIsGivenUp()
{
    int fds[2];
    if (pipe(fds) != 0) return check(false, "a pipe");
    const auto t0 = Clock::now();
    const size_t n = win32ui::pipes::writeAll(fds[1], payload(300 * 1024), 200);   // (a reader that never reads)
    check(n > 0 && n < 300 * 1024, "a stalled reader: what fits written, then given up");
    check(msSince(t0) < 2000, "given up after the stall, not waited on for ever");
    close(fds[0]);
}
}

int main()
{
    slowReaderGetsItAll();
    closedReaderEndsIt();
    slowButAliveOutlastsTheStall();
    noThreadClosesTheFd();
    stalledReaderIsGivenUp();
    if (!failures) std::printf("pipe writer: all passed\n");
    return failures ? 1 : 0;
}
