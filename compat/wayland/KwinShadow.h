// A surface's shadow given to the compositor to draw (KWin's org_kde_kwin_shadow, kde-shadow.xml): win32ui's windows
// that draw their own frame (compat/win32ui_wayland.cpp). Nothing is drawn into the surface itself.
#pragma once
#include "../FrameShape.h"
#include <memory>
#include <vector>

struct org_kde_kwin_shadow;
struct org_kde_kwin_shadow_manager;
struct wl_buffer;
struct wl_shm;
struct wl_surface;

namespace win32ui {

// The shadow shown on a surface now, with the buffers its tiles are in: held while the compositor draws them.
class SurfaceShadow {
public:
    SurfaceShadow() = default;
    ~SurfaceShadow() { forget(); }
    SurfaceShadow(const SurfaceShadow&) = delete;
    SurfaceShadow& operator=(const SurfaceShadow&) = delete;
    // wanted on the surface from its next commit - none when wanted is null; nothing is sent when it is shown already,
    // or the compositor draws none (no manager)
    void show(org_kde_kwin_shadow_manager* manager, wl_shm* shm, wl_surface* surface, const std::shared_ptr<const Shadow>& wanted);
    void forget();   // (its proxy and buffers gone: the surface's going)

private:
    std::shared_ptr<const Shadow> shown;
    org_kde_kwin_shadow* proxy = nullptr;
    std::vector<wl_buffer*> buffers;
};

}
