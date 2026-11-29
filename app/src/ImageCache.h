// The image bytes a window's host reads through its asset callback: only files under one root, each read once.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

namespace ooidget_app {

// Why 64 MiB: the platform decoders take at most an int's worth, and a document's figure is far smaller; one huge
// file must not fill the memory a window may hold.
constexpr size_t kMaxImageBytes = size_t(64) << 20;
// Why 256 MiB: some dozens of large figures stay decoded-ready; the least recently used go first.
constexpr size_t kMaxCacheBytes = size_t(256) << 20;

class ImageCache {
public:
    using Bytes = std::vector<unsigned char>;

    // `root` is canonical. The caps are parameters only so a test needs no 64 MiB file.
    explicit ImageCache(std::filesystem::path root, size_t maxImage = kMaxImageBytes, size_t maxTotal = kMaxCacheBytes);

    // The bytes of the absolute path `requested`, or nullptr when it is missing, outside the root, empty, over the
    // image cap or unreadable (an answer cached too, until the file's modification time or size changes). The pointer
    // holds until the next call.
    const Bytes* find(const std::filesystem::path& requested);

    size_t totalBytes() const { return total; }

    // The canonical path of `requested` when this root may serve it: absolute, resolving (symlinks too) to a regular
    // file under `root`. Else an empty path, with `why` saying which test failed. The one answer for find() and for
    // callers that must not open a file the host would not serve (a FIFO, a device, a link out of the root).
    static std::filesystem::path servable(const std::filesystem::path& root, const std::filesystem::path& requested, std::string& why);

private:
    struct Entry {
        std::filesystem::file_time_type modified;
        std::uintmax_t size = 0;
        Bytes bytes;   // (empty: refused)
        std::list<std::string>::iterator used;
    };
    const Bytes* load(const std::filesystem::path& file, const std::string& key, std::filesystem::file_time_type modified, std::uintmax_t size);
    Bytes read(const std::filesystem::path& file, std::uintmax_t size) const;
    static size_t cost(const std::string& key, const Entry& entry) { return key.size() + entry.bytes.size() + sizeof(Entry); }
    void drop(std::unordered_map<std::string, Entry>::iterator entry);
    void evictOthersThan(const std::string& keep);

    std::filesystem::path root;
    size_t maxImage, maxTotal, total = 0;
    std::unordered_map<std::string, Entry> entries;
    std::list<std::string> recency;   // (front: the latest)
};

}
