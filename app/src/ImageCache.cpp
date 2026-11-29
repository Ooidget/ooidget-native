#include "ImageCache.h"
#include <algorithm>
#include <fstream>

namespace ooidget_app {

namespace {
bool under(const std::filesystem::path& root, const std::filesystem::path& file)
{
    // Compare path components after resolving symlinks, not just a string prefix.
    return std::mismatch(root.begin(), root.end(), file.begin(), file.end()).first == root.end();
}
}

ImageCache::ImageCache(std::filesystem::path rootPath, size_t image, size_t all) : root(std::move(rootPath)), maxImage(image), maxTotal(all) {}

std::filesystem::path ImageCache::servable(const std::filesystem::path& root, const std::filesystem::path& requested, std::string& why)
{
    std::error_code error;
    if (root.empty()) why = "no image root is set";
    else if (!requested.is_absolute()) why = "the image path is not absolute";
    else if (const auto file = std::filesystem::canonical(requested, error); error) why = "the image does not exist";
    else if (!under(root, file)) why = "the image is outside the image root";
    else if (!std::filesystem::is_regular_file(file, error)) why = "the image is not a regular file";
    else return file;
    return {};
}

const ImageCache::Bytes* ImageCache::find(const std::filesystem::path& requested)
{
    std::string why;
    // (a missing file costs this one call: nothing to key it by)
    const auto file = servable(root, requested, why);
    if (file.empty()) return nullptr;
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(file, error);
    const auto size = error ? 0 : std::filesystem::file_size(file, error);
    if (error) return nullptr;

    const std::string key = file.generic_string();
    if (const auto found = entries.find(key); found != entries.end()) {
        if (found->second.modified == modified && found->second.size == size) {
            recency.splice(recency.begin(), recency, found->second.used);
            return found->second.bytes.empty() ? nullptr : &found->second.bytes;
        }
        drop(found);   // (replaced on disk)
    }
    return load(file, key, modified, size);
}

const ImageCache::Bytes* ImageCache::load(const std::filesystem::path& file, const std::string& key, std::filesystem::file_time_type modified, std::uintmax_t size)
{
    // A refusal is an entry too (empty bytes), so a repaint does not read or stat-and-open the file again.
    Entry entry{ modified, size, size == 0 || size > maxImage ? Bytes{} : read(file, size), {} };
    recency.push_front(key);
    entry.used = recency.begin();
    total += cost(key, entry);
    const auto stored = entries.emplace(key, std::move(entry)).first;
    evictOthersThan(key);
    return stored->second.bytes.empty() ? nullptr : &stored->second.bytes;
}

ImageCache::Bytes ImageCache::read(const std::filesystem::path& file, std::uintmax_t size) const
{
    // Open first, then check what was opened: between the check of the path and the open, a component may have been
    // swapped for a symlink. Resolving again after the open must give the same file, still under the root.
    // Known residual: a hard link inside the root to a file outside it is the same file, and passes. The window between
    // this check and the read is not closed either (an ifstream hides the descriptor to compare); both need an
    // attacker with write access to the library, who could replace the image itself.
    std::ifstream input(file, std::ios::binary);
    std::error_code error;
    const auto again = std::filesystem::canonical(file, error);
    if (!input || error || again != file || !under(root, again)) return {};
    Bytes bytes(static_cast<size_t>(size));
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) return {};
    return bytes;
}

void ImageCache::drop(std::unordered_map<std::string, Entry>::iterator entry)
{
    total -= cost(entry->first, entry->second);
    recency.erase(entry->second.used);
    entries.erase(entry);
}

void ImageCache::evictOthersThan(const std::string& keep)
{
    // The newest stays even over the cap alone (its own cap is smaller), as the caller holds its pointer.
    while (total > maxTotal && recency.size() > 1 && recency.back() != keep) drop(entries.find(recency.back()));
}

}
