// The app's icon file (oo_app_set_icon's, AppIcon.h) is checked before anything is decoded: its header's size read alone,
// a file that is not a regular one or is too large refused without being read, a picture larger than an icon refused
// before its pixels are, and the shared memory a compositor would get worked out in 64 bits. What needs a compositor -
// the icon shown on a title bar, the frame that commits it to a window already shown - is not tested here: the desktop
// capture is its proof (cs2skin's tasks/todo.md).
#include "AppIcon.h"
#include "Png.h"
#include "ooidget_app.h"
#if defined(__linux__)
#include "wayland/ShmBuffer.h"
#include <sys/stat.h>
#include <zlib.h>
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace ooidget_app;

// (every byte asked of malloc while `counting` - the decoder's and ours alike: this program's malloc is the one every
// library calls - so a refusal's whole cost shows. glibc's only: it needs its __libc_* entry points; elsewhere the bombs
// are still refused, their bytes not counted)
namespace {
std::atomic<bool> counting{ false };
std::atomic<size_t> counted{ 0 };
}
#if defined(__GLIBC__)
#define OOIDGET_COUNTS_ALLOCATIONS 1
extern "C" {
void* __libc_malloc(size_t);
void* __libc_calloc(size_t, size_t);
void* __libc_realloc(void*, size_t);
void __libc_free(void*);
void* malloc(size_t n)
{
    if (counting.load(std::memory_order_relaxed)) counted += n;
    return __libc_malloc(n);
}
void* calloc(size_t a, size_t b)
{
    if (counting.load(std::memory_order_relaxed)) counted += a * b;
    return __libc_calloc(a, b);
}
void* realloc(void* p, size_t n)
{
    if (counting.load(std::memory_order_relaxed)) counted += n;
    return __libc_realloc(p, n);
}
void free(void* p) { __libc_free(p); }
}
#else
#define OOIDGET_COUNTS_ALLOCATIONS 0
#endif

namespace {
int failures = 0;
void check(bool ok, const char* what)
{
    if (!ok) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failures;
    }
}

namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;

Bytes bytesOf(const std::string& s) { return Bytes(s.begin(), s.end()); }

// (a PNG's first 24 bytes, claiming w x h: no pixels follow - a decoder would fail on it, the header check refuses first)
std::string pngHeader(unsigned w, unsigned h)
{
    std::string b = "\x89PNG\r\n\x1a\n";
    b += std::string("\0\0\0\x0d", 4) + "IHDR";
    for (unsigned v : { w, h })
        for (int s = 24; s >= 0; s -= 8) b += char((v >> s) & 0xff);
    return b + std::string(5, '\0');
}

void write(const fs::path& p, const std::string& bytes) { std::ofstream(p, std::ios::binary) << bytes; }

// (what readIcon says about path: "" when it takes it)
std::string refusal(const fs::path& p)
{
    try {
        readIcon(p);
        return "";
    } catch (const std::invalid_argument& e) {
        return e.what();
    }
}

void headerSizes()
{
    const auto png = imageHeaderSize(bytesOf(pngHeader(96, 64)));
    check(png && png->first == 96 && png->second == 64, "a PNG's size from its IHDR");
    check(!imageHeaderSize(bytesOf("GIF89a")), "no PNG: none");
    check(!imageHeaderSize(bytesOf(pngHeader(1, 1).substr(0, 20))), "a PNG header cut short: none");
}

void refusals(const fs::path& dir)
{
    using clock = std::chrono::steady_clock;
    write(dir / "huge.png", pngHeader(4096, 4096));
    check(refusal(dir / "huge.png").find("at most 512") != std::string::npos, "a picture larger than an icon refused from its header");
    write(dir / "wide.png", pngHeader(64, 32));
    check(refusal(dir / "wide.png").find("square") != std::string::npos, "an oblong one refused from its header");
    write(dir / "text.png", "not a picture");
    check(refusal(dir / "text.png").find("must be a PNG") != std::string::npos, "a file that is no picture refused");
    // (a JPEG - SOI, a baseline frame header of 16 x 16, EOI -: refused as one, not read on: an icon is a PNG)
    write(dir / "icon.jpg", std::string("\xff\xd8\xff\xc0\x00\x0b\x08\x00\x10\x00\x10\x01\x01\x11\x00\xff\xd9", 17));
    check(refusal(dir / "icon.jpg").find("must be a PNG") != std::string::npos, "a JPEG refused: an icon must be a PNG");
    write(dir / "cut.png", pngHeader(64, 64));
    check(refusal(dir / "cut.png").find("cut short") != std::string::npos, "a header with no picture after it: refused unread");
    check(refusal(dir).find("regular file") != std::string::npos, "a folder refused");
    check(refusal(dir / "missing.png").find("regular file") != std::string::npos, "a missing file refused");
    {
        std::ofstream(dir / "big.png", std::ios::binary) << pngHeader(64, 64);
        fs::resize_file(dir / "big.png", kMaxIconFileBytes + 1);   // (sparse: no 4 MiB written)
    }
    check(refusal(dir / "big.png").find("4 MiB") != std::string::npos, "a file over 4 MiB refused unread");
#if defined(__linux__)
    // a FIFO with no writer: opening it would wait for one, for good - refused before it is opened
    const fs::path fifo = dir / "fifo.png";
    if (mkfifo(fifo.c_str(), 0600) == 0) {
        const auto start = clock::now();
        check(refusal(fifo).find("regular file") != std::string::npos, "a FIFO refused");
        check(clock::now() - start < std::chrono::seconds(1), "and at once, unopened");
    } else check(false, "a FIFO to try (mkfifo)");
#endif
    // a square snapshot: taken
    OoApp* app = oo_app_new("icon tests", OOIDGET_APP_FONT);
    const char* bundle = R"({"components":{"dot":{"widget":{"size":[48,48],"layers":[{"shape":"rect","effects":[{"type":"fill","color":"#cc3344"}]}]}}}})";
    const std::string square = (dir / "square.png").string();
    check(oo_snapshot_png(app, bundle, "dot", nullptr, nullptr, 48, 48, 1, square.c_str()) != 0, "a square snapshot");
    const ooidget_ui::DecodedImage icon = readIcon(square);
    check(icon.width == 48 && icon.height == 48 && icon.pixels.size() == 48 * 48, "a square PNG taken, at its header's size");
    check(icon.pixels[24 * 48 + 24] == 0xffcc3344u, "its pixels decoded");
    oo_app_free(app);
}

#if defined(__linux__)
// (a PNG of the chunks given: the signature, each chunk's length, type, data and CRC)
std::string chunk(const std::string& type, const std::string& data)
{
    std::string c;
    for (int s = 24; s >= 0; s -= 8) c += char((data.size() >> s) & 0xff);
    c += type + data;
    const uLong crc = crc32(crc32(0, Z_NULL, 0), reinterpret_cast<const Bytef*>((type + data).data()), (uInt)(type + data).size());
    for (int s = 24; s >= 0; s -= 8) c += char((crc >> s) & 0xff);
    return c;
}
std::string ihdr(unsigned side, unsigned depth = 8, unsigned interlace = 0, unsigned colour = 6)
{
    std::string d;
    for (unsigned v : { side, side })
        for (int s = 24; s >= 0; s -= 8) d += char((v >> s) & 0xff);
    d += char(depth);
    d += char(colour);
    d += std::string(2, '\0');
    d += char(interlace);
    return chunk("IHDR", d);
}
std::string deflated(const std::string& raw)
{
    uLongf n = compressBound((uLong)raw.size());
    std::string z(n, '\0');
    compress2(reinterpret_cast<Bytef*>(z.data()), &n, reinterpret_cast<const Bytef*>(raw.data()), (uLong)raw.size(), 9);
    z.resize(n);
    return z;
}
// (raw deflated in one of deflate's modes: level 0 its stored blocks; Z_FIXED its fixed Huffman codes)
std::string deflatedWith(const std::string& raw, int level, int strategy)
{
    z_stream z{};
    deflateInit2(&z, level, Z_DEFLATED, 15, 8, strategy);
    std::string out(deflateBound(&z, (uLong)raw.size()) + 64, '\0');
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(raw.data()));
    z.avail_in = (uInt)raw.size();
    z.next_out = reinterpret_cast<Bytef*>(out.data());
    z.avail_out = (uInt)out.size();
    deflate(&z, Z_FINISH);
    out.resize(z.total_out);
    deflateEnd(&z);
    return out;
}
const std::string kSignature = "\x89PNG\r\n\x1a\n";
std::string png(const std::string& head, const std::string& idat) { return kSignature + head + chunk("IDAT", idat) + chunk("IEND", ""); }

// Each refused at once: bombs in each of deflate's modes under a small header (with what they allocated, against a real
// icon's as a control), a chunk longer than the file, an interlaced or 16-bit PNG, a file cut short. (What no test here
// shows: the peak of memory, as against the bytes asked for; another C library's allocations.)
void adversarial(const fs::path& dir)
{
    using clock = std::chrono::steady_clock;
    const auto refusedAtOnce = [&](const std::string& name, const std::string& bytes, const char* why, const char* what) {
        write(dir / name, bytes);
        const auto start = clock::now();
        const std::string said = refusal(dir / name);
        check(said.find(why) != std::string::npos, what);
        if (said.find(why) == std::string::npos) std::fprintf(stderr, "  said: %s\n", said.c_str());
        check(clock::now() - start < std::chrono::seconds(1), "and at once");
    };
    const std::string rows16(16 * (1 + 16 * 4), '\0');   // (16 x 16 RGBA: each row its filter byte and 64 bytes)
    check(refusal(([&] {
              write(dir / "ok.png", png(ihdr(16), deflated(rows16)));
              return dir / "ok.png";
          })())
              .empty(),
          "a well-formed 16 x 16 PNG taken");
    // (bombs in each of deflate's modes - dynamic Huffman, stored blocks, fixed Huffman -, each over 1 MiB expanded, each
    //  refused once its output passes the 16 x 16 rows: what it allocated its file's bytes and a few KiB more)
    constexpr size_t kOverhead = size_t(64) << 10;
    size_t bombCost = 0;
    const auto bomb = [&](const char* name, const std::string& idat, const char* what) {
        const std::string bytes = png(ihdr(16), idat);
        counted = 0;
        counting = true;
        refusedAtOnce(name, bytes, "inflates past its size", what);
        counting = false;
        if (!OOIDGET_COUNTS_ALLOCATIONS) return;
        check(counted < bytes.size() + kOverhead, "and with its file's bytes and some KiB allocated, no more");
        if (counted >= bytes.size() + kOverhead) std::fprintf(stderr, "  allocated: %zu bytes for a %zu-byte file\n", counted.load(), bytes.size());
        bombCost = std::max(bombCost, counted.load());
    };
    bomb("bomb.png", deflated(std::string(size_t(8) << 20, '\0')), "a zlib bomb under a 16 x 16 header");
    bomb("stored.png", deflatedWith(std::string(size_t(3) << 19, '\0'), 0, Z_DEFAULT_STRATEGY), "1.5 MiB of stored blocks under a 16 x 16 header");
    bomb("fixed.png", deflatedWith(std::string(size_t(8) << 20, '\0'), 9, Z_FIXED), "a fixed-Huffman bomb under a 16 x 16 header");
    // (the control: a real 512 x 512 icon, decoded - its rows and pixels, 2 MiB - costs more than any bomb did: the counter
    //  counts)
    const std::string big(size_t(512) * (1 + 512 * 4), '\0');
    write(dir / "big-icon.png", png(ihdr(512), deflated(big)));
    counted = 0;
    counting = true;
    const std::string bigSaid = refusal(dir / "big-icon.png");
    counting = false;
    check(bigSaid.empty(), "a real 512 x 512 icon taken");
    if (OOIDGET_COUNTS_ALLOCATIONS) check(counted > bombCost && counted >= (size_t(2) << 20), "and its decode allocating more than any bomb's refusal");
    std::string longer = png(ihdr(16), deflated(rows16));
    longer[8 + 25 + 3] = char(0x7f);   // (the IDAT chunk's length, its lowest byte: past the file's end)
    longer[8 + 25 + 1] = char(0x7f);
    refusedAtOnce("longer.png", longer, "past the file's end", "a chunk length larger than the file");
    refusedAtOnce("interlaced.png", png(ihdr(16, 8, 1), deflated(rows16)), "not interlaced", "an interlaced PNG");
    refusedAtOnce("deep.png", png(ihdr(16, 16), deflated(rows16)), "8 bits", "a 16-bit PNG");
    const std::string whole = png(ihdr(16), deflated(rows16));
    refusedAtOnce("cut-png.png", whole.substr(0, whole.size() - 20), "cut short", "a PNG cut short");
}

// (filtered rows of an image's raw pixel bytes, row y with filter y % 5 - none, sub, up, average, Paeth - as an encoder
// writes them)
std::string filtered(const std::string& raw, unsigned w, unsigned h, unsigned bpp)
{
    const size_t length = (size_t)w * bpp;
    std::string out;
    for (unsigned y = 0; y < h; ++y) {
        const unsigned char filter = y % 5;
        out += char(filter);
        for (size_t i = 0; i < length; ++i) {
            const int x = (unsigned char)raw[y * length + i], a = i >= bpp ? (unsigned char)raw[y * length + i - bpp] : 0;
            const int u = y ? (unsigned char)raw[(y - 1) * length + i] : 0, c = y && i >= bpp ? (unsigned char)raw[(y - 1) * length + i - bpp] : 0;
            const int p = a + u - c, pa = std::abs(p - a), pb = std::abs(p - u), pc = std::abs(p - c);
            const int paeth = pa <= pb && pa <= pc ? a : pb <= pc ? u : c;
            const int pred = filter == 1 ? a : filter == 2 ? u : filter == 3 ? (a + u) / 2 : filter == 4 ? paeth : 0;
            out += char((x - pred) & 0xff);
        }
    }
    return out;
}

// The icon's own decoder against the canvas' (stb, the reference on these trusted pictures): each colour type at 8 bits -
// grey, RGB, a palette, grey and alpha, RGBA -, a tRNS colour or a palette's alphas, every filter, the stream in each of
// deflate's modes: the same premultiplied pixels
// (a side x side picture of colour type `colour`: its raw pixel bytes, from `next`, and its PLTE / tRNS chunks)
std::pair<std::string, std::string> pictureOf(unsigned colour, unsigned bpp, unsigned side, const std::function<unsigned char()>& next)
{
    std::string raw;
    for (unsigned i = 0; i < side * side * bpp; ++i) raw += char(colour == 3 ? next() % 12 : next() % 4 == 0 ? 7 : next());
    std::string extra;
    if (colour == 3) {
        std::string plte;
        for (int i = 0; i < 12 * 3; ++i) plte += char(next());
        extra = chunk("PLTE", plte) + chunk("tRNS", std::string("\x00\x40\x80\xc0\xff\x10", 6));
    }
    if (colour == 0) extra = chunk("tRNS", std::string("\x00\x07", 2));
    if (colour == 2) extra = chunk("tRNS", std::string("\x00\x07\x00\x07\x00\x07", 6));
    return { raw, extra };
}

// (the file's pixels by the icon's decoder equal the canvas' decoder's)
void sameAsTheCanvas(const fs::path& file, const std::string& bytes, unsigned colour)
{
    write(file, bytes);
    const auto reference = ooidget_ui::decodedImage(std::vector<unsigned char>(bytes.begin(), bytes.end()));
    std::string said;
    std::vector<uint32_t> ours;
    try {
        ours = readIcon(file).pixels;
    } catch (const std::exception& e) {
        said = e.what();
    }
    check(said.empty() && reference && ours == reference->pixels, "decoded as the canvas decodes it");
    if (!said.empty()) std::fprintf(stderr, "  colour %u: %s\n", colour, said.c_str());
}

void decodesAsTheCanvasDoes(const fs::path& dir)
{
    const unsigned side = 10;
    unsigned seed = 7;
    const std::function<unsigned char()> next = [&] { return (unsigned char)((seed = seed * 1103515245 + 12345) >> 16); };
    for (unsigned colour : { 0u, 2u, 3u, 4u, 6u }) {
        const unsigned bpp = colour == 0 || colour == 3 ? 1 : colour == 2 ? 3 : colour == 4 ? 2 : 4;
        const auto [raw, extra] = pictureOf(colour, bpp, side, next);
        const std::string rows = filtered(raw, side, side, bpp);
        int mode = 0;
        for (const std::string& idat : { deflated(rows), deflatedWith(rows, 0, Z_DEFAULT_STRATEGY), deflatedWith(rows, 9, Z_FIXED) }) {
            const std::string bytes = kSignature + ihdr(side, 8, 0, colour) + extra + chunk("IDAT", idat) + chunk("IEND", "");
            sameAsTheCanvas(dir / ("colour" + std::to_string(colour) + "-" + std::to_string(mode++) + ".png"), bytes, colour);
        }
    }
}
#endif

void sharedMemory()
{
#if defined(__linux__)
    check(win32ui::shmBytes(64, 64) == 64 * 64 * 4, "an icon's bytes");
    check(!win32ui::shmBytes(46341, 46341), "more than a pool's int32 size: none, not wrapped round");
    check(!win32ui::shmBytes(65536, 65536), "2^34 bytes: none, not 0 in 32 bits");
    check(!win32ui::shmBytes(0, 64) && !win32ui::shmBytes(64, -1), "no pixels: none");
    check(win32ui::pixelBuffer(nullptr, nullptr, 64, 64, "test") == nullptr, "no compositor: no buffer");
#endif
}
}

int main()
{
    const fs::path dir = fs::temp_directory_path() / ("ooidget-icon-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    headerSizes();
    refusals(dir);
#if defined(__linux__)
    adversarial(dir);
    decodesAsTheCanvasDoes(dir);
#endif
    sharedMemory();
    fs::remove_all(dir);
    if (!failures) std::printf("icon: all passed\n");
    return failures ? 1 : 0;
}
