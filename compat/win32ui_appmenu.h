// A window's menu (win32ui::setMenu: Win32's menu bar, as data) on the desktop's global menu bar, Linux's: exported on
// the session bus as a com.canonical.dbusmenu object (/MenuBar) and registered with the desktop's registrar
// (org.ooidget.AppMenu: Register(app id, path), again whenever the registrar starts); the desktop's picks come back as
// the window's WM_COMMAND. One menu at a time is the program's: the active window's, else the last one set. The bus
// (libdbus) runs on win32ui_wayland.cpp's poll loop: its fds polled with the display's. compat/win32ui_appmenu.cpp.
#pragma once
#include "win32/win32ui.h"
#include <poll.h>
#include <string>
#include <vector>

namespace win32ui::appmenu {
// the menu the desktop shows for the program: h's bar (null: none), as it is now - shown again after it changes
void show(HWND h, HMENU bar, const std::string& appId);
void forget(HWND h);   // (h destroyed or its menu taken away: its menu, if shown, no longer)
HWND window();   // (whose menu is shown: null, none)
// the bus's fds for the loop's poll (appended to fds), then what the poll found on them handled
void addPollFds(std::vector<pollfd>& fds);
void handle(const std::vector<pollfd>& fds);
}
