// Pixels handed to the compositor in a buffer of shared memory, written once and never changed: what a protocol that
// takes a picture by wl_buffer wants (KWin's shadows' tiles, a toplevel's icon). compat/win32ui_wayland.cpp's frames
// keep their own, written again every frame.
#pragma once
#include <cstdint>
#include <cstring>
#include <optional>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

namespace win32ui {

// the bytes of width x height 32-bit pixels, worked out in 64 bits; none when either side is not positive or they do
// not fit a pool's size, an int32 in the protocol
inline std::optional<int32_t> shmBytes(int width, int height)
{
    if (width <= 0 || height <= 0) return std::nullopt;
    const uint64_t bytes = uint64_t(width) * uint64_t(height) * 4;
    if (bytes > uint64_t(INT32_MAX)) return std::nullopt;
    return int32_t(bytes);
}

// width x height premultiplied ARGB pixels (0xAARRGGBB) in a buffer of their own; null when there are none, they are too
// many for a pool, or any step - the memory, its mapping, the pool, the buffer - failed. name: the memory's, as /proc
// shows it
inline wl_buffer* pixelBuffer(wl_shm* shm, const uint32_t* pixels, int width, int height, const char* name)
{
    const std::optional<int32_t> bytes = shmBytes(width, height);
    if (!shm || !pixels || !bytes) return nullptr;
    const int fd = memfd_create(name, MFD_CLOEXEC);
    if (fd < 0) return nullptr;
    wl_buffer* buffer = nullptr;
    if (ftruncate(fd, (off_t)*bytes) == 0)
        if (void* at = mmap(nullptr, (size_t)*bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); at != MAP_FAILED) {
            std::memcpy(at, pixels, (size_t)*bytes);
            munmap(at, (size_t)*bytes);
            if (wl_shm_pool* pool = wl_shm_create_pool(shm, fd, *bytes)) {
                buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, WL_SHM_FORMAT_ARGB8888);
                wl_shm_pool_destroy(pool);
            }
        }
    close(fd);
    return buffer;
}

}
