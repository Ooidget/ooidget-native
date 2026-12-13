// What a window is on Linux beyond Win32's: its Wayland surface, a desktop shell's layer (wlr-layer-shell: a panel, a
// launcher, a wallpaper, a lock screen), its app id, its menu bar, its frame, files dragged out of it, fds its loop
// watches, a locked pointer. compat/win32ui_wayland.cpp. A window made by CreateWindowExW
// becomes one of these before its first ShowWindow; after it, it stays what it was shown as.
#pragma once
#include "win32ui.h"
#include "../FrameShape.h"
#include <optional>
#include <vector>

namespace win32ui {
// WM_CLOSE's wParam when the surface is gone already (a layer surface the compositor closed: its output went): a window
// cannot choose to stay. 0, as Windows sends it, for a close that is asked for.
inline constexpr unsigned kCloseSurfaceGone = 1;
// A layer surface (zwlr_layer_shell_v1) instead of a toplevel: its layer, the output edges it is anchored to (both of
// two opposite ones: it spans that axis, its size there the output's), the room it keeps for itself along its edge (its
// exclusive zone: other windows placed beside it; 0 moves aside for others' zones, -1 ignores them), its margins (DIPs)
// and whether it takes the keyboard. Its size is the window's (DIPs), but along an axis it spans.
struct Layer {
    enum Kind { Background, Bottom, Top, Overlay } layer = Top;
    enum Edge : unsigned { AnchorTop = 1, AnchorBottom = 2, AnchorLeft = 4, AnchorRight = 8 };
    unsigned anchors = 0;
    int exclusiveZone = 0;
    int marginTop = 0, marginRight = 0, marginBottom = 0, marginLeft = 0;
    enum Keyboard { None, Exclusive, OnDemand } keyboard = None;
    std::string name = "ooidget";   // (its namespace: what the compositor's rules know it by)
};
// h a layer surface when shown (false: the compositor has no layer shell, or h is shown already - it stays a toplevel)
bool setLayer(HWND h, const Layer& layer);
// Where a layer surface takes the pointer (surface units: a window's pixels over its scale); elsewhere, a press goes to what
// is under it. Empty: nowhere. nullopt, as it is until asked: all of it. Kept, and given again to a surface made anew.
struct InputRect {
    int x = 0, y = 0, w = 0, h = 0;
    bool operator==(const InputRect&) const = default;
};
void setInputRegion(HWND h, std::optional<std::vector<InputRect>> region);
// h drawn at `alpha` (0..1) over what is behind it, the whole window, whatever it draws: the compositor's wp_alpha_modifier
// (KWin, Mutter, Sway and the others that have it). Kept, and applied as the window maps, when it is not shown yet; false:
// the compositor has no such protocol (the window is drawn as it is), or h is none that can be.
bool setOpacity(HWND h, double alpha);
// h's frames turned to smoke by `amount` (0 as drawn, 1 nothing left) as they are shown, on the graphics card (SmokeShader.h):
// for a window whose frames keep their alpha (a layer, an own frame's). A window drawn on the CPU is shown as it is.
void setSmoke(HWND h, double amount);
// h's next paint held until the display wants a frame, though the last one changed nothing and was not shown
void awaitFrame(HWND h);
// xdg-activation: a token that lets another window (of any process) take the focus h has now - got from the last input h
// had; empty: the compositor gives none -, and h brought to the front with such a token
std::string activationToken(HWND h);
bool activate(HWND h, const std::string& token);
// its wl_surface (null: none - an EDIT, a message-only window, no display)
void* waylandSurface(HWND h);
// h's menu bar, Win32's SetMenu: a CreatePopupMenu whose items are MF_POPUP menus, each item's text Win32's ("&Copy\t
// Ctrl+C": its mnemonic and shortcut). The desktop's global menu bar shows it while h is active (com.canonical.dbusmenu
// on the session bus, registered with org.ooidget.AppMenu); a pick comes as WM_COMMAND (its id). Set again after
// changing it; null takes it away. h owns it from then (destroyed with h); one it replaces is the caller's again.
void setMenu(HWND h, HMENU menu);
// A window drawing its own frame (its chrome: a WS_POPUP one, or one whose WM_NCCALCSIZE takes the whole window - its
// frames translucent, premultiplied): the band around its visible frame its client area also draws - a shadow, room to
// grab its edges - in pixels from the client area's edges, and how much of that band next to the frame takes the
// pointer (the edges' grip: WM_NCHITTEST's HTLEFT... there). The compositor places, snaps and tiles the visible frame
// (the window geometry); the pointer falls through the rest. Set again as it changes (maximised: none).
struct FrameInsets {
    int left = 0, top = 0, right = 0, bottom = 0;
    int grip = 0;
};
void setFrameInsets(HWND h, const FrameInsets& insets);
// h's frame's shape (FrameShape.h), for one that draws its own: its corners cut out of its frames and its shadow given
// the compositor (KWin's org_kde_kwin_shadow; a compositor without it draws none) while it floats - neither while it is
// maximised, full screen or tiled, nor where the compositor draws the frame after all. Set again as it changes.
void setFrameShape(HWND h, const FrameShape& shape);
// full screen asked of the compositor (xdg_toplevel's set_fullscreen, on the output it chooses), or left: what it
// grants comes back as WindowState's fullscreen, with WM_SIZE
void setFullScreen(HWND h, bool on);
// Ask the compositor for window layout choices using the current input serial.
void showWindowMenu(HWND h, bool keyboard = false);
// what the compositor says of a window, for its chrome to draw by (maximised as IsZoomed; activated as WM_ACTIVATE and
// WM_NCACTIVATE tell it; tiled - edges against others or the output's - and fullscreen with WM_SIZE): and whether its
// frame is the compositor's after all (it asked for its own, the compositor would not)
struct WindowState {
    bool maximized = false, fullscreen = false, activated = false;
    bool tiledLeft = false, tiledRight = false, tiledTop = false, tiledBottom = false;
    bool ownFrame = false, compositorFrame = false;
};
WindowState windowState(HWND h);
// the keyboard moved to window `to`, or left (null): the compositor's keyboard enter and leave - a test's call, standing
// in for them. The window that had the keys is told it lost them (WM_KILLFOCUS).
void keyboardMoved(HWND to);
// the compositor's word on h's frame - whether it draws it one (xdg-decoration's mode) and whether h is full screen: a
// test's call, standing in for its decoration and configure events. Whether h asks to draw its own is asked of it first.
void frameConfigured(HWND h, bool compositorFrame, bool fullscreen);
// its app id (the toplevel's, and its menu's on the global menu bar): its desktop entry's name without ".desktop"
// (org.ooidget.Files: org.ooidget.Files.desktop) - the desktop's dock and switcher know it by that, its icon, its pinned
// place. Default: the program's file name. Best before its first ShowWindow; told the compositor again if later.
void setAppId(HWND h, const std::string& id);
// its icon - the title bar's, the task bar's, the switcher's - over the one its desktop entry names: side x side
// premultiplied ARGB pixels (0xAARRGGBB), given the compositor with its toplevel (xdg-toplevel-icon; from its next frame
// when it is shown already: a frame is asked for, which commits it). false: the compositor takes no icon from a window,
// this build has no xdg-toplevel-icon (OOIDGET_UI_WINDOW_ICONS: wayland-protocols older than 1.37), the pixels are not
// side x side, their buffer could not be made, or h is no window that can have one
bool setIcon(HWND h, unsigned side, const std::vector<uint32_t>& pixels);
// Files dragged out of h - to another program, or another of its windows: their paths offered (text/uri-list, and
// their paths as text), from the left button's press it still holds (call it from WM_MOUSEMOVE); allowed: DROPEFFECT_COPY
// and / or _MOVE. The compositor has the pointer then (no WM_LBUTTONUP comes); how it ended comes as WM_DRAGDONE, its
// wParam DROPEFFECT_COPY, _MOVE (the target moved them: they are gone from here) or _NONE (cancelled, or no taker).
// false: no drag (no press held, no display)
inline constexpr UINT WM_DRAGDONE = 0xBF00;
bool startDrag(HWND h, const std::vector<std::wstring>& files, DWORD allowed);
// the action of the drop IDropTarget::Drop is delivering (Wayland's: the one its source and this target agreed -
// moved where the source allows it, copied else): DROPEFFECT_MOVE - the target moves the files, the source leaves them -
// or _COPY; DROPEFFECT_NONE outside a Drop
DWORD dropEffect();
// an fd the message loop watches (an inotify one, a socket): msg posted to h, its wParam the fd, when it can be read -
// and watched again once that message is dispatched (read it in its handler); gone with h, or unwatchFd
void watchFd(int fd, HWND h, UINT msg);
void unwatchFd(int fd);
// the pointer held where it is and hidden; WM_MOUSEMOVE then carries where it was locked, moved by each motion's
// relative movement (an endless drag); false when the compositor cannot lock it
bool lockPointer(HWND h, bool locked);
}
// Win32's: the one registered format the clipboard takes beside CF_UNICODETEXT and CF_HDROP - "Preferred DropEffect",
// an HGLOBAL DWORD: DROPEFFECT_MOVE for cut files, _COPY copied (Explorer's; GNOME's and KDE's "cut" or "copy" here); 0 else
UINT RegisterClipboardFormatW(LPCWSTR name);
