#include "AppIcon.h"
#include <algorithm>
#include <stdexcept>
#include <string>
#if defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>
#endif

namespace ooidget_app {
namespace {
using Bytes = std::vector<unsigned char>;

unsigned bigEndian(const unsigned char* b, size_t n)
{
    unsigned v = 0;
    for (size_t k = 0; k < n; ++k) v = v << 8 | b[k];
    return v;
}
unsigned bigEndian(const Bytes& b, size_t at, size_t n) { return bigEndian(b.data() + at, n); }

bool isPng(const Bytes& b)
{
    static const unsigned char signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    return b.size() >= 8 && std::equal(signature, signature + 8, b.begin());
}

// (a PNG's IHDR: its first chunk, right after the signature)
std::optional<std::pair<unsigned, unsigned>> pngSize(const Bytes& b)
{
    if (b.size() < 24 || !isPng(b) || std::string(b.begin() + 12, b.begin() + 16) != "IHDR") return std::nullopt;
    return std::pair{ bigEndian(b, 16, 4), bigEndian(b, 20, 4) };
}

std::string named(const std::filesystem::path& path)
{
    const std::u8string u = path.u8string();
    return std::string(u.begin(), u.end());
}

[[noreturn]] void refuse(const std::string& why, const std::filesystem::path& path) { throw std::invalid_argument(why + ": " + named(path)); }

#if defined(__linux__)
// (the file's bytes from one descriptor: opened without waiting - a FIFO or a device answers at once -, checked as a
// regular file of at most the cap on that descriptor, read to its size and no further: a file swapped after a check, or
// growing while it is read, is refused, never waited on nor taken in part. The last link of a path followed: the
// descriptor is what is checked)
Bytes readBounded(const std::filesystem::path& path)
{
    const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) refuse("an icon is a regular file", path);
    struct Closer {
        int fd;
        ~Closer() { ::close(fd); }
    } closer{ fd };
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) refuse("an icon is a regular file", path);
    if (st.st_size <= 0 || (std::uintmax_t)st.st_size > kMaxIconFileBytes) refuse("an icon's file is 1 byte to 4 MiB", path);
    Bytes bytes((size_t)st.st_size + 1);   // (one byte more: a file grown since is seen)
    size_t got = 0;
    while (got < bytes.size()) {
        const ssize_t n = ::read(fd, bytes.data() + got, bytes.size() - got);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) refuse("cannot read", path);
        if (n == 0) break;
        got += (size_t)n;
    }
    if (got != (size_t)st.st_size) refuse("an icon's file changed while it was read", path);
    bytes.resize(got);
    return bytes;
}

// --- a PNG, decoded here and nowhere else: its chunks walked, its pixels inflated into a buffer of exactly its rows (and
// one byte to see a stream that goes on), unfiltered, made premultiplied 0xAARRGGBB as the canvas' decoder makes them.
// The decoder of the canvas never sees an icon's PNG: no stream it would size its own way.
struct PngHead { unsigned w = 0, h = 0, colour = 0, channels = 0; };
struct PngChunks {
    std::vector<std::pair<size_t, uint32_t>> idat;   // (each IDAT's data: where, how long)
    const unsigned char* plte = nullptr;
    const unsigned char* trns = nullptr;
    uint32_t plteLength = 0, trnsLength = 0;
};

unsigned channelsOf(unsigned colour) { return colour == 0 || colour == 3 ? 1 : colour == 2 ? 3 : colour == 4 ? 2 : colour == 6 ? 4 : 0; }

// (IHDR: whole, 8 bits a channel, a colour type there is, not interlaced)
PngHead pngHead(const Bytes& b, const std::filesystem::path& path)
{
    if (b.size() < 8 + 25) refuse("an icon's PNG is cut short", path);   // (its signature, then IHDR whole)
    PngHead head{ bigEndian(b, 16, 4), bigEndian(b, 20, 4), b[25], channelsOf(b[25]) };
    if (bigEndian(b, 8, 4) != 13 || b[24] != 8 || !head.channels) refuse("an icon's PNG is 8 bits a channel", path);
    if (b[28] != 0) refuse("an icon's PNG is not interlaced", path);
    return head;
}

// (one chunk's rule: an IDAT's data kept, a palette and its transparency taken)
void takeChunk(PngChunks& c, const std::string& type, size_t at, uint32_t length, const Bytes& b)
{
    if (type == "IDAT") c.idat.push_back({ at, length });
    else if (type == "PLTE") c.plte = b.data() + at, c.plteLength = length;
    else if (type == "tRNS") c.trns = b.data() + at, c.trnsLength = length;
}

// (the chunks after IHDR: each length within the file, IEND last and the file's end)
PngChunks walkChunks(const Bytes& b, const std::filesystem::path& path)
{
    PngChunks c;
    for (size_t at = 8 + 25;;) {
        if (at + 12 > b.size()) refuse("an icon's PNG is cut short", path);
        const uint32_t length = bigEndian(b, at, 4);
        if (length > b.size() - at - 12) refuse("an icon's PNG is cut short (a chunk runs past the file's end)", path);
        const std::string type(b.begin() + (long)at + 4, b.begin() + (long)at + 8);
        takeChunk(c, type, at + 8, length, b);
        at += 12 + (size_t)length;
        if (type == "IEND") {
            if (at != b.size()) refuse("an icon's PNG does not end with IEND", path);
            return c;
        }
    }
}

// (its IDAT data inflated - any of deflate's modes - into exactly `rows` bytes: a stream that would give one more is
// refused once it has, the buffer never larger than rows + 1)
Bytes inflateRows(const Bytes& b, const PngChunks& c, size_t rows, const std::filesystem::path& path)
{
    Bytes out(rows + 1);
    z_stream z{};
    if (inflateInit(&z) != Z_OK) refuse("cannot check", path);
    struct Ender {
        z_stream& z;
        ~Ender() { inflateEnd(&z); }
    } ender{ z };
    z.next_out = out.data();
    z.avail_out = (uInt)out.size();
    int r = Z_OK;
    for (const auto& [at, length] : c.idat) {
        z.next_in = const_cast<unsigned char*>(b.data() + at);
        z.avail_in = length;
        while (z.avail_in > 0 && r != Z_STREAM_END) {
            r = inflate(&z, Z_NO_FLUSH);
            if (z.total_out > rows) refuse("an icon's PNG inflates past its size", path);
            if (r != Z_OK && r != Z_STREAM_END) refuse("an icon's PNG is corrupt", path);
        }
    }
    if (r != Z_STREAM_END || z.total_out != rows) refuse("an icon's PNG holds other than its rows", path);
    out.resize(rows);
    return out;
}

unsigned char paeth(int a, int b, int c)
{
    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return (unsigned char)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

// (one row unfiltered in place - PNG's five filters -, its pixels `bpp` bytes, the row above `up` (none: zeros))
void unfilterRow(unsigned char filter, unsigned char* row, const unsigned char* up, size_t length, unsigned bpp)
{
    for (size_t i = 0; i < length; ++i) {
        const int a = i >= bpp ? row[i - bpp] : 0, u = up ? up[i] : 0, c = up && i >= bpp ? up[i - bpp] : 0;
        const int add = filter == 1 ? a : filter == 2 ? u : filter == 3 ? (a + u) / 2 : filter == 4 ? paeth(a, u, c) : 0;
        row[i] = (unsigned char)(row[i] + add);
    }
}

// (the rows, unfiltered: each row's first byte its filter, then its w x channels bytes)
void unfilter(Bytes& raw, const PngHead& head, const std::filesystem::path& path)
{
    const size_t length = (size_t)head.w * head.channels;
    for (size_t y = 0; y < head.h; ++y) {
        unsigned char* row = raw.data() + y * (length + 1);
        if (row[0] > 4) refuse("an icon's PNG has a row of no filter there is", path);
        unfilterRow(row[0], row + 1, y ? row - length : nullptr, length, head.channels);
    }
}

uint32_t premultiplied(unsigned r, unsigned g, unsigned b, unsigned a)
{
    const auto pre = [a](unsigned v) { return (uint32_t)((v * a + 127) / 255); };
    return (uint32_t)a << 24 | pre(r) << 16 | pre(g) << 8 | pre(b);
}

// (a pixel of the unfiltered row: its colour type read - grey, RGB, a palette's, grey and alpha, RGBA -, a tRNS colour
// or the palette's alphas in)
uint32_t pixelOf(const unsigned char* p, const PngHead& head, const PngChunks& c, const std::filesystem::path& path)
{
    switch (head.colour) {
    case 0: return premultiplied(p[0], p[0], p[0], c.trnsLength >= 2 && bigEndian(c.trns, 2) == p[0] ? 0 : 255);
    case 2: {
        const bool clear = c.trnsLength >= 6 && bigEndian(c.trns, 2) == p[0] && bigEndian(c.trns + 2, 2) == p[1] && bigEndian(c.trns + 4, 2) == p[2];
        return premultiplied(p[0], p[1], p[2], clear ? 0 : 255);
    }
    case 3: {
        if ((uint32_t)p[0] * 3 + 3 > c.plteLength) refuse("an icon's PNG has a pixel past its palette", path);
        const unsigned char* q = c.plte + p[0] * 3;
        return premultiplied(q[0], q[1], q[2], p[0] < c.trnsLength ? c.trns[p[0]] : 255);
    }
    case 4: return premultiplied(p[0], p[0], p[0], p[1]);
    default: return premultiplied(p[0], p[1], p[2], p[3]);
    }
}

ooidget_ui::DecodedImage decodePng(const Bytes& b, const std::filesystem::path& path)
{
    const PngHead head = pngHead(b, path);
    const PngChunks chunks = walkChunks(b, path);
    if (head.colour == 3 && !chunks.plte) refuse("an icon's PNG has no palette", path);
    const size_t length = (size_t)head.w * head.channels;
    Bytes raw = inflateRows(b, chunks, head.h * (length + 1), path);
    unfilter(raw, head, path);
    ooidget_ui::DecodedImage image{ head.w, head.h, std::vector<uint32_t>((size_t)head.w * head.h) };
    for (size_t y = 0; y < head.h; ++y)
        for (size_t x = 0; x < head.w; ++x) image.pixels[y * head.w + x] = pixelOf(raw.data() + y * (length + 1) + 1 + x * head.channels, head, chunks, path);
    return image;
}

#endif
}

std::optional<std::pair<unsigned, unsigned>> imageHeaderSize(const Bytes& bytes) { return pngSize(bytes); }

ooidget_ui::DecodedImage readIcon(const std::filesystem::path& path)
{
#if defined(__linux__)
    const Bytes bytes = readBounded(path);
    const auto side = imageHeaderSize(bytes);
    if (!side) refuse("an icon must be a PNG", path);   // (no other format: the canvas' decoder never sees an icon's file)
    if (side->first != side->second) refuse("an icon is square", path);
    if (side->first == 0 || side->first > kMaxIconSide) refuse("an icon is at most 512 x 512", path);
    return decodePng(bytes, path);
#else
    refuse("a window's icon is read on Linux only", path);
#endif
}

}
