// ImageCache's tests: a private directory of small files, the caps shrunk so none is large. No window, no host.
#include "ImageCache.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace fs = std::filesystem;
using ooidget_app::ImageCache;

static int failures = 0;
#define CHECK(cond, what)                                                                                                                                                                              \
    do {                                                                                                                                                                                               \
        if (!(cond)) {                                                                                                                                                                                 \
            std::fprintf(stderr, "FAILED: %s (%s)\n", what, #cond);                                                                                                                                    \
            ++failures;                                                                                                                                                                                \
        }                                                                                                                                                                                              \
    } while (0)

static void write(const fs::path& file, const std::string& text, int secondsAhead = 0)
{
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    // A same-size rewrite within the clock's granularity must still count as changed.
    fs::last_write_time(file, fs::file_time_type::clock::now() + std::chrono::seconds(secondsAhead));
}

static bool is(const ImageCache::Bytes* bytes, const std::string& text) { return bytes && std::string(bytes->begin(), bytes->end()) == text; }

int main()
{
    const fs::path base = fs::canonical(fs::temp_directory_path()) / ("oo_image_cache_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path root = base / "root";
    fs::create_directories(root);
    write(root / "a.png", "first");
    write(base / "outside.png", "secret");

    {
        ImageCache cache(root);
        CHECK(is(cache.find(root / "a.png"), "first"), "a file under the root is read");
        write(root / "a.png", "other", 5);   // same size, later mtime
        CHECK(is(cache.find(root / "a.png"), "other"), "a replaced file (same size) is re-read");
        write(root / "a.png", "a longer text", 10);
        CHECK(is(cache.find(root / "a.png"), "a longer text"), "a replaced file (new size) is re-read");

        CHECK(cache.find(root / "missing.png") == nullptr, "a missing file has no bytes");
        write(root / "missing.png", "now here");
        CHECK(is(cache.find(root / "missing.png"), "now here"), "a file that appears later is picked up");

        CHECK(cache.find(base / "outside.png") == nullptr, "a file outside the root is refused");
        CHECK(cache.find(root / ".." / "outside.png") == nullptr, "a .. escape is refused");
        CHECK(cache.find("a.png") == nullptr, "a relative path is refused");
#ifndef _WIN32   // (creating a symlink there needs a privilege; the FIFOs below do not exist in its filesystem)
        fs::create_symlink(base / "outside.png", root / "link.png");
        CHECK(cache.find(root / "link.png") == nullptr, "a symlink out of the root is refused");
#endif

        // servable() says why without opening anything: a FIFO must not even be opened (it would block).
        std::string why;
        CHECK(!ImageCache::servable(root, root / "a.png", why).empty() && why.empty(), "a regular file is servable");
        CHECK(ImageCache::servable(root, base / "outside.png", why).empty() && why.find("outside") != std::string::npos, "outside: refused with its reason");
#ifndef _WIN32
        CHECK(ImageCache::servable(root, root / "link.png", why).empty(), "a link out of the root is not servable");
#endif
        CHECK(ImageCache::servable(root, root, why).empty() && why.find("regular") != std::string::npos, "a directory is not servable");
        CHECK(ImageCache::servable(root, root / "nope.png", why).empty() && why.find("exist") != std::string::npos, "a missing file is not servable");
        CHECK(ImageCache::servable({}, root / "a.png", why).empty(), "no root: nothing is servable");
#ifndef _WIN32
        CHECK(mkfifo((root / "pipe.png").c_str(), 0600) == 0, "a FIFO is made");
        CHECK(ImageCache::servable(root, root / "pipe.png", why).empty() && why.find("regular") != std::string::npos, "a FIFO is not servable");
        CHECK(cache.find(root / "pipe.png") == nullptr, "a FIFO is not opened by find");
        fs::create_symlink(base / "outside.fifo", root / "outlink.png");
        CHECK(mkfifo((base / "outside.fifo").c_str(), 0600) == 0, "a FIFO outside is made");
        CHECK(cache.find(root / "outlink.png") == nullptr, "a link to a FIFO outside is not opened");
#endif
    }
    {
        ImageCache cache(root, 8, 1u << 20);   // an 8-byte image cap
        write(root / "big.png", "123456789", 20);
        CHECK(cache.find(root / "big.png") == nullptr, "an oversized file is refused");
        CHECK(cache.find(root / "big.png") == nullptr, "and still, from its cached refusal");
        write(root / "big.png", "1234", 30);
        CHECK(is(cache.find(root / "big.png"), "1234"), "a refused file that shrinks is read");
        write(root / "empty.png", "");
        CHECK(cache.find(root / "empty.png") == nullptr, "an empty file is refused");
    }
    {
        // Each entry costs more than its bytes; the total holds two of three files of 100 bytes.
        ImageCache probe(root, 1000, 1u << 20);
        write(root / "p.png", std::string(100, 'p'));
        probe.find(root / "p.png");
        const size_t one = probe.totalBytes();
        ImageCache cache(root, 1000, one * 2 + one / 2);
        for (const char* name : { "x.png", "y.png", "z.png" }) write(root / name, std::string(100, name[0]));
        cache.find(root / "x.png");
        cache.find(root / "y.png");
        cache.find(root / "x.png");   // x is now the more recent
        cache.find(root / "z.png");   // y, the least recent, goes
        CHECK(cache.totalBytes() <= one * 2 + one / 2, "the total stays under its cap");
        write(root / "y.png", std::string(100, 'Y'), 40);   // proves y is re-read from disk, not held
        CHECK(is(cache.find(root / "y.png"), std::string(100, 'Y')), "an evicted file is read again");
        CHECK(cache.totalBytes() <= one * 2 + one / 2, "and the total still holds");
    }
    fs::remove_all(base);
    return failures ? 1 : 0;
}
