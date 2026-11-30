#include "KwinShadow.h"
#include "kde-shadow-client-protocol.h"
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>

namespace win32ui {
namespace {
using Attach = void (*)(org_kde_kwin_shadow*, wl_buffer*);
// (in Shadow::Tile's order)
constexpr Attach kAttach[Shadow::Count] = { org_kde_kwin_shadow_attach_left,  org_kde_kwin_shadow_attach_top_left,     org_kde_kwin_shadow_attach_top,    org_kde_kwin_shadow_attach_top_right,
                                            org_kde_kwin_shadow_attach_right, org_kde_kwin_shadow_attach_bottom_right, org_kde_kwin_shadow_attach_bottom, org_kde_kwin_shadow_attach_bottom_left };

// a tile's pixels in a buffer of shared memory; null when it has none, or no memory could be had for it
wl_buffer* bufferOf(wl_shm* shm, const ShadowTile& tile)
{
    const size_t bytes = (size_t)tile.width * tile.height * 4;
    if (!bytes || tile.pixels.size() * 4 != bytes) return nullptr;
    const int fd = memfd_create("win32ui-shadow", MFD_CLOEXEC);
    if (fd < 0) return nullptr;
    wl_buffer* buffer = nullptr;
    if (ftruncate(fd, (off_t)bytes) == 0)
        if (void* at = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0); at != MAP_FAILED) {
            std::memcpy(at, tile.pixels.data(), bytes);
            munmap(at, bytes);
            wl_shm_pool* pool = wl_shm_create_pool(shm, fd, (int32_t)bytes);
            buffer = wl_shm_pool_create_buffer(pool, 0, tile.width, tile.height, tile.width * 4, WL_SHM_FORMAT_ARGB8888);
            wl_shm_pool_destroy(pool);
        }
    close(fd);
    return buffer;
}
void destroy(org_kde_kwin_shadow* proxy)
{
    if (org_kde_kwin_shadow_get_version(proxy) >= ORG_KDE_KWIN_SHADOW_DESTROY_SINCE_VERSION) org_kde_kwin_shadow_destroy(proxy);
    else wl_proxy_destroy((wl_proxy*)proxy);
}
}

void SurfaceShadow::show(org_kde_kwin_shadow_manager* manager, wl_shm* shm, wl_surface* surface, const std::shared_ptr<const Shadow>& wanted)
{
    if (!manager || wanted == shown) return;
    org_kde_kwin_shadow* next = nullptr;
    std::vector<wl_buffer*> made;
    if (wanted) {
        for (const ShadowTile& tile : wanted->tiles)
            if (wl_buffer* buffer = bufferOf(shm, tile)) made.push_back(buffer);
        if (made.size() != Shadow::Count) {   // (no memory for them: the shadow shown stays, tried again at the next frame)
            for (wl_buffer* buffer : made) wl_buffer_destroy(buffer);
            return;
        }
        next = org_kde_kwin_shadow_manager_create(manager, surface);
        for (int i = 0; i < Shadow::Count; ++i) kAttach[i](next, made[i]);
        org_kde_kwin_shadow_set_left_offset(next, wl_fixed_from_int(wanted->left));
        org_kde_kwin_shadow_set_top_offset(next, wl_fixed_from_int(wanted->top));
        org_kde_kwin_shadow_set_right_offset(next, wl_fixed_from_int(wanted->right));
        org_kde_kwin_shadow_set_bottom_offset(next, wl_fixed_from_int(wanted->bottom));
        org_kde_kwin_shadow_commit(next);
    } else org_kde_kwin_shadow_manager_unset(manager, surface);
    forget();
    shown = wanted;
    proxy = next;
    buffers = std::move(made);
}

void SurfaceShadow::forget()
{
    if (proxy) destroy(proxy);
    for (wl_buffer* buffer : buffers) wl_buffer_destroy(buffer);
    proxy = nullptr;
    buffers.clear();
    shown.reset();
}

}
