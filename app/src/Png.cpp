#include "Png.h"
#include <array>

namespace ooidget_app {
namespace {
// (PNG's CRC-32, and zlib's Adler-32: the format's own checksums)
const std::array<uint32_t, 256>& crcTable()
{
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[n] = c;
        }
        return t;
    }();
    return table;
}
uint32_t crc(const std::string& bytes, size_t from)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = from; i < bytes.size(); ++i) c = crcTable()[(c ^ (unsigned char)bytes[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
void be32(std::string& out, uint32_t v)
{
    for (int s = 24; s >= 0; s -= 8) out += (char)((v >> s) & 0xFF);
}
void chunk(std::string& out, const char* type, const std::string& data)
{
    be32(out, (uint32_t)data.size());
    const size_t start = out.size();
    out += type;
    out += data;
    be32(out, crc(out, start));
}
// (one unpremultiplied RGBA pixel from the canvas's premultiplied 0xAARRGGBB)
void rgba(std::string& out, uint32_t p)
{
    const unsigned a = p >> 24;
    const auto un = [a](unsigned c) { return a == 0 ? 0u : a == 255 ? c : (c * 255 + a / 2) / a; };
    out += (char)un((p >> 16) & 0xFF);
    out += (char)un((p >> 8) & 0xFF);
    out += (char)un(p & 0xFF);
    out += (char)a;
}
// the image's rows, each led by filter 0, in zlib's stored (uncompressed) blocks: larger than deflated, but no library
std::string zlibStored(const std::string& raw)
{
    constexpr size_t kBlock = 65535;
    std::string z = "\x78\x01";
    for (size_t at = 0; at < raw.size() || at == 0; at += kBlock) {
        const size_t n = std::min(kBlock, raw.size() - at);
        z += (char)(at + n >= raw.size() ? 1 : 0);
        z += (char)(n & 0xFF);
        z += (char)(n >> 8);
        z += (char)(~n & 0xFF);
        z += (char)((~n >> 8) & 0xFF);
        z.append(raw, at, n);
        if (raw.empty()) break;
    }
    uint32_t a = 1, b = 0;
    for (const char c : raw) {
        a = (a + (unsigned char)c) % 65521;
        b = (b + a) % 65521;
    }
    be32(z, (b << 16) | a);
    return z;
}
}

std::string encodePng(const std::vector<uint32_t>& pixels, unsigned width, unsigned height)
{
    std::string raw;
    raw.reserve((size_t)height * (width * 4 + 1));
    for (unsigned y = 0; y < height; ++y) {
        raw += '\0';
        for (unsigned x = 0; x < width; ++x) rgba(raw, pixels[(size_t)y * width + x]);
    }
    std::string header;
    be32(header, width);
    be32(header, height);
    header += std::string("\x08\x06\x00\x00\x00", 5);   // (8 bits a channel, RGBA, no interlace)
    std::string png = "\x89PNG\r\n\x1a\n";
    chunk(png, "IHDR", header);
    chunk(png, "IDAT", zlibStored(raw));
    chunk(png, "IEND", "");
    return png;
}

}
