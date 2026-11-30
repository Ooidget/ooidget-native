// Win32's windows, messages and shell, off Windows: the subset ooidget-ui apps' shells use (user32, a
// little of GDI, shell32, comdlg, OLE drag and drop, kernel32's files, processes and settings), with Windows' names and
// semantics, implemented on the platform's own (win32ui_mac.mm: AppKit). An app's Win32 code - its window procedure,
// its message loop - stays the same file on every platform.
//
// What it is: one top-level window class drawn by the canvas (the app's), and EDIT children (native text fields); the
// message queue a Win32 loop reads (input, timers, posted messages, WM_PAINT when nothing else is waiting); menus as data
// (the apps draw their own); the shell's file dialogs, clipboard and drag and drop as the platform has them.
#pragma once
#include "d2dshim.h"
#include <string>
#include <thread>
#include <ctime>
#include <cwchar>
#include <strings.h>

// ---- types ---------------------------------------------------------------------------------------------------------
typedef uintptr_t WPARAM, UINT_PTR, ULONG_PTR, DWORD_PTR;
typedef intptr_t LPARAM, LRESULT, INT_PTR, LONG_PTR;
typedef uint16_t WORD, ATOM;
typedef int16_t SHORT;
typedef wchar_t WCHAR;
typedef wchar_t* LPWSTR;
typedef wchar_t* PWSTR;
typedef const wchar_t* LPCWSTR;
typedef void* HANDLE;
typedef void* HINSTANCE;
typedef void* HICON;
typedef void* HCURSOR;
typedef void* HGLOBAL;
typedef void* HLOCAL;
typedef void* HMONITOR;
typedef DWORD COLORREF;
struct HMENU__;
typedef HMENU__* HMENU;
struct HGDIOBJ__ { virtual ~HGDIOBJ__() = default; };
typedef HGDIOBJ__* HGDIOBJ;
struct HFONT__ : HGDIOBJ__ {
    std::wstring face;
    int px = 12, weight = 400;
    void* font = nullptr;
    ~HFONT__() override;
};
typedef HFONT__* HFONT;
struct HBRUSH__ : HGDIOBJ__ { COLORREF colour = 0; };
typedef HBRUSH__* HBRUSH;
struct HDC__ {
    HWND window = nullptr;
    HGDIOBJ selected = nullptr;
    COLORREF text = 0, back = 0xffffff;
};
typedef HDC__* HDC;
struct HDROP__ { std::vector<std::wstring> files; };
typedef HDROP__* HDROP;
typedef void* HWINEVENTHOOK;
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define MAX_PATH 260
#define CALLBACK
#define APIENTRY
#define LOWORD(l) ((WORD)(((DWORD_PTR)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))
#define GET_X_LPARAM(lp) ((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp) ((int)(short)HIWORD(lp))
#define GET_WHEEL_DELTA_WPARAM(wp) ((short)HIWORD(wp))
#define GET_KEYSTATE_WPARAM(wp) (LOWORD(wp))
#define MAKELPARAM(lo, hi) ((LPARAM)(DWORD)(((WORD)(((DWORD_PTR)(lo)) & 0xffff)) | ((DWORD)((WORD)(((DWORD_PTR)(hi)) & 0xffff))) << 16))
#define MAKEWPARAM(lo, hi) ((WPARAM)(DWORD)MAKELPARAM(lo, hi))
#define MAKEINTRESOURCEW(i) ((LPCWSTR)(uintptr_t)(WORD)(i))
#define RGB(r, g, b) ((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(c) ((BYTE)(c))
#define GetGValue(c) ((BYTE)(((WORD)(c)) >> 8))
#define GetBValue(c) ((BYTE)((c) >> 16))
#define WHEEL_DELTA 120

typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef void (*TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
struct MSG {
    HWND hwnd = nullptr;
    UINT message = 0;
    WPARAM wParam = 0;
    LPARAM lParam = 0;
    DWORD time = 0;
    POINT pt;
};
struct WNDCLASSEXW {
    UINT cbSize = 0, style = 0;
    WNDPROC lpfnWndProc = nullptr;
    int cbClsExtra = 0, cbWndExtra = 0;
    HINSTANCE hInstance = nullptr;
    HICON hIcon = nullptr;
    HCURSOR hCursor = nullptr;
    HBRUSH hbrBackground = nullptr;
    LPCWSTR lpszMenuName = nullptr, lpszClassName = nullptr;
    HICON hIconSm = nullptr;
};
struct CREATESTRUCTW {
    void* lpCreateParams = nullptr;
    HINSTANCE hInstance = nullptr;
    HMENU hMenu = nullptr;
    HWND hwndParent = nullptr;
    int cy = 0, cx = 0, y = 0, x = 0;
    LONG style = 0;
    LPCWSTR lpszName = nullptr, lpszClass = nullptr;
    DWORD dwExStyle = 0;
};
struct PAINTSTRUCT {
    HDC hdc = nullptr;
    WINBOOL fErase = FALSE;
    RECT rcPaint;
};
struct MINMAXINFO { POINT ptReserved, ptMaxSize, ptMaxPosition, ptMinTrackSize, ptMaxTrackSize; };
struct NCCALCSIZE_PARAMS {
    RECT rgrc[3];
    void* lppos = nullptr;
};
struct TEXTMETRICW { LONG tmHeight = 0, tmAscent = 0, tmDescent = 0, tmInternalLeading = 0, tmExternalLeading = 0, tmAveCharWidth = 0, tmMaxCharWidth = 0, tmWeight = 0; };
struct MONITORINFO {
    DWORD cbSize = 0;
    RECT rcMonitor, rcWork;
    DWORD dwFlags = 0;
};
struct TRACKMOUSEEVENT {
    DWORD cbSize = 0, dwFlags = 0;
    HWND hwndTrack = nullptr;
    DWORD dwHoverTime = 0;
};
struct SYSTEMTIME { WORD wYear = 0, wMonth = 0, wDayOfWeek = 0, wDay = 0, wHour = 0, wMinute = 0, wSecond = 0, wMilliseconds = 0; };
struct FILETIME { DWORD dwLowDateTime = 0, dwHighDateTime = 0; };
struct MENUITEMINFOW {
    UINT cbSize = 0, fMask = 0, fType = 0, fState = 0, wID = 0;
    HMENU hSubMenu = nullptr;
    void *hbmpChecked = nullptr, *hbmpUnchecked = nullptr;
    ULONG_PTR dwItemData = 0;
    LPWSTR dwTypeData = nullptr;
    UINT cch = 0;
    void* hbmpItem = nullptr;
};
struct STARTUPINFOW {
    DWORD cb = 0;
    DWORD pad[16]{};
};
struct PROCESS_INFORMATION {
    HANDLE hProcess = nullptr, hThread = nullptr;
    DWORD dwProcessId = 0, dwThreadId = 0;
};
struct SECURITY_ATTRIBUTES {
    DWORD nLength = 0;
    void* lpSecurityDescriptor = nullptr;
    WINBOOL bInheritHandle = FALSE;
};
struct POINTL { LONG x = 0, y = 0; };

// ---- constants -----------------------------------------------------------------------------------------------------
enum : UINT {
    WM_NULL = 0,
    WM_CREATE = 0x0001,
    WM_DESTROY = 0x0002,
    WM_MOVE = 0x0003,
    WM_SIZE = 0x0005,
    WM_ACTIVATE = 0x0006,
    WM_SETFOCUS = 0x0007,
    WM_KILLFOCUS = 0x0008,
    WM_SETTEXT = 0x000C,
    WM_GETTEXT = 0x000D,
    WM_GETTEXTLENGTH = 0x000E,
    WM_PAINT = 0x000F,
    WM_CLOSE = 0x0010,
    WM_QUIT = 0x0012,
    WM_ERASEBKGND = 0x0014,
    WM_SETCURSOR = 0x0020,
    WM_GETMINMAXINFO = 0x0024,
    WM_SETFONT = 0x0030,
    WM_GETFONT = 0x0031,
    WM_NCCREATE = 0x0081,
    WM_NCDESTROY = 0x0082,
    WM_NCCALCSIZE = 0x0083,
    WM_NCHITTEST = 0x0084,
    WM_NCPAINT = 0x0085,
    WM_NCACTIVATE = 0x0086,
    WM_NCMOUSEMOVE = 0x00A0,
    WM_NCLBUTTONDOWN = 0x00A1,
    WM_KEYDOWN = 0x0100,
    WM_KEYUP = 0x0101,
    WM_CHAR = 0x0102,
    WM_SYSKEYDOWN = 0x0104,
    WM_SYSKEYUP = 0x0105,
    WM_SYSCHAR = 0x0106,
    WM_COMMAND = 0x0111,
    WM_SYSCOMMAND = 0x0112,
    WM_TIMER = 0x0113,
    WM_CTLCOLOREDIT = 0x0133,
    WM_MOUSEFIRST = 0x0200,
    WM_MOUSEMOVE = 0x0200,
    WM_LBUTTONDOWN = 0x0201,
    WM_LBUTTONUP = 0x0202,
    WM_LBUTTONDBLCLK = 0x0203,
    WM_RBUTTONDOWN = 0x0204,
    WM_RBUTTONUP = 0x0205,
    WM_RBUTTONDBLCLK = 0x0206,
    WM_MBUTTONDOWN = 0x0207,
    WM_MBUTTONUP = 0x0208,
    WM_MBUTTONDBLCLK = 0x0209,
    WM_MOUSEWHEEL = 0x020A,
    WM_MOUSEHWHEEL = 0x020E,
    WM_MOUSELAST = 0x020E,
    // (the Wayland compat layer's own - never Windows': a touchpad's scroll ended, wl_pointer.axis_stop, the fingers
    // lifted - after its last WM_MOUSEWHEEL or WM_MOUSEHWHEEL; wParam 0 up and down, 1 across; lParam the pointer, on the
    // screen. Kinetic scrolling carries on from it; a window that doesn't take it leaves it to DefWindowProc: nothing)
    WM_OOIDGET_SCROLLEND = 0x020F,
    WM_KEYFIRST = 0x0100,
    WM_KEYLAST = 0x0109,
    WM_CAPTURECHANGED = 0x0215,
    WM_DROPFILES = 0x0233,
    WM_MOUSELEAVE = 0x02A3,
    WM_DPICHANGED = 0x02E0,
    WM_USER = 0x0400,
    WM_APP = 0x8000,
};
#define WIN32UI_SCROLLEND 1   // (WM_OOIDGET_SCROLLEND is here: a program built on older headers too tests for it)
enum : UINT {
    SW_HIDE = 0,
    SW_SHOWNORMAL = 1,
    SW_NORMAL = 1,
    SW_SHOWMINIMIZED = 2,
    SW_SHOWMAXIMIZED = 3,
    SW_MAXIMIZE = 3,
    SW_SHOWNOACTIVATE = 4,
    SW_SHOW = 5,
    SW_MINIMIZE = 6,
    SW_SHOWNA = 8,
    SW_RESTORE = 9
};
enum : UINT {
    SWP_NOSIZE = 0x1,
    SWP_NOMOVE = 0x2,
    SWP_NOZORDER = 0x4,
    SWP_NOREDRAW = 0x8,
    SWP_NOACTIVATE = 0x10,
    SWP_FRAMECHANGED = 0x20,
    SWP_SHOWWINDOW = 0x40,
    SWP_HIDEWINDOW = 0x80,
    SWP_NOCOPYBITS = 0x100
};
#define HWND_TOP ((HWND)0)
#define HWND_BOTTOM ((HWND)1)
#define HWND_TOPMOST ((HWND) - 1)
#define HWND_MESSAGE ((HWND) - 3)   // (a parent making a message-only window: no NSWindow, no view - its messages and timers alone)
enum : UINT {
    HTERROR = (UINT)-2,
    HTTRANSPARENT = (UINT)-1,
    HTNOWHERE = 0,
    HTCLIENT = 1,
    HTCAPTION = 2,
    HTMINBUTTON = 8,
    HTMAXBUTTON = 9,
    HTLEFT = 10,
    HTRIGHT = 11,
    HTTOP = 12,
    HTTOPLEFT = 13,
    HTTOPRIGHT = 14,
    HTBOTTOM = 15,
    HTBOTTOMLEFT = 16,
    HTBOTTOMRIGHT = 17,
    HTCLOSE = 20
};
enum : UINT { SC_SIZE = 0xF000, SC_MOVE = 0xF010, SC_MINIMIZE = 0xF020, SC_MAXIMIZE = 0xF030, SC_CLOSE = 0xF060, SC_KEYMENU = 0xF100, SC_RESTORE = 0xF120 };
enum : DWORD {
    WS_OVERLAPPED = 0,
    WS_POPUP = 0x80000000u,
    WS_CHILD = 0x40000000u,
    WS_MINIMIZE = 0x20000000u,
    WS_VISIBLE = 0x10000000u,
    WS_CLIPSIBLINGS = 0x04000000u,
    WS_CLIPCHILDREN = 0x02000000u,
    WS_MAXIMIZE = 0x01000000u,
    WS_CAPTION = 0x00C00000u,
    WS_BORDER = 0x00800000u,
    WS_SYSMENU = 0x00080000u,
    WS_THICKFRAME = 0x00040000u,
    WS_MINIMIZEBOX = 0x00020000u,
    WS_MAXIMIZEBOX = 0x00010000u,
    WS_TABSTOP = 0x00010000u,
    WS_OVERLAPPEDWINDOW = 0x00CF0000u
};
constexpr int CW_USEDEFAULT = (int)0x80000000;
enum : DWORD { WS_EX_TOOLWINDOW = 0x80, WS_EX_APPWINDOW = 0x40000, WS_EX_NOACTIVATE = 0x08000000u, WS_EX_TOPMOST = 0x8 };
enum : DWORD { ES_LEFT = 0, ES_CENTER = 1, ES_RIGHT = 2, ES_MULTILINE = 4, ES_PASSWORD = 0x20, ES_AUTOHSCROLL = 0x80 };
enum : UINT { EN_SETFOCUS = 0x0100, EN_KILLFOCUS = 0x0200, EN_CHANGE = 0x0300, EM_SETSEL = 0x00B1, EM_GETSEL = 0x00B0 };
enum : UINT { CS_VREDRAW = 1, CS_HREDRAW = 2, CS_DBLCLKS = 8 };
enum : UINT { MK_LBUTTON = 1, MK_RBUTTON = 2, MK_SHIFT = 4, MK_CONTROL = 8, MK_MBUTTON = 0x10 };
enum : UINT { MF_STRING = 0, MF_GRAYED = 1, MF_DISABLED = 2, MF_CHECKED = 8, MF_POPUP = 0x10, MF_SEPARATOR = 0x800, MF_BYPOSITION = 0x400 };
enum : UINT { MFT_STRING = 0, MFT_SEPARATOR = 0x800, MFS_DISABLED = 3, MFS_CHECKED = 8, MIIM_STATE = 1, MIIM_ID = 2, MIIM_SUBMENU = 4, MIIM_STRING = 0x40, MIIM_FTYPE = 0x100 };
enum : UINT { MB_OK = 0, MB_OKCANCEL = 1, MB_YESNOCANCEL = 3, MB_YESNO = 4, MB_ICONERROR = 0x10, MB_ICONQUESTION = 0x20, MB_ICONWARNING = 0x30, MB_ICONINFORMATION = 0x40, MB_DEFBUTTON2 = 0x100 };
enum : int { IDOK = 1, IDCANCEL = 2, IDYES = 6, IDNO = 7 };
enum : UINT { RDW_INVALIDATE = 1, RDW_ERASE = 4, RDW_FRAME = 0x400, RDW_UPDATENOW = 0x100, RDW_ALLCHILDREN = 0x80 };
enum : int { SM_CXSCREEN = 0, SM_CYSCREEN = 1, SM_CXICON = 11, SM_CYICON = 12, SM_CXSMICON = 49, SM_CYSMICON = 50, SM_CXDRAG = 68, SM_CYDRAG = 69 };
enum : UINT { SPI_GETWORKAREA = 0x30 };
enum : int { GWLP_USERDATA = -21, GWLP_WNDPROC = -4, GWLP_ID = -12, GWL_STYLE = -16, GWL_EXSTYLE = -20 };   // (GWL_EXSTYLE: WS_EX_NOACTIVATE taken off - the window then activated as any)
enum : UINT { IMAGE_ICON = 1, LR_DEFAULTCOLOR = 0 };
enum : UINT { CF_TEXT = 1, CF_HDROP = 15, CF_UNICODETEXT = 13 };
enum : UINT { GMEM_MOVEABLE = 2, GMEM_ZEROINIT = 0x40 };
enum : UINT { TME_LEAVE = 2 };
enum : DWORD { DROPEFFECT_NONE = 0, DROPEFFECT_COPY = 1, DROPEFFECT_MOVE = 2, DROPEFFECT_LINK = 4 };
enum : DWORD { EVENT_SYSTEM_FOREGROUND = 3, WINEVENT_OUTOFCONTEXT = 0 };
enum : int { FW_NORMAL = 400, FW_MEDIUM = 500, FW_SEMIBOLD = 600, FW_BOLD = 700, DEFAULT_CHARSET = 1, OUT_DEFAULT_PRECIS = 0, CLIP_DEFAULT_PRECIS = 0, CLEARTYPE_QUALITY = 5, DEFAULT_PITCH = 0 };
enum : int {
    VK_LBUTTON = 1,
    VK_RBUTTON = 2,
    VK_MBUTTON = 4,
    VK_PAUSE = 0x13,
    VK_CAPITAL = 0x14,
    VK_INSERT = 0x2D,
    VK_NUMPAD0 = 0x60,
    VK_NUMPAD1,
    VK_NUMPAD2,
    VK_NUMPAD3,
    VK_NUMPAD4,
    VK_NUMPAD5,
    VK_NUMPAD6,
    VK_NUMPAD7,
    VK_NUMPAD8,
    VK_NUMPAD9,
    VK_F1 = 0x70,
    VK_F2,
    VK_F3,
    VK_F4,
    VK_F5,
    VK_F6,
    VK_F7,
    VK_F8,
    VK_F9,
    VK_F10,
    VK_F11,
    VK_F12,
    VK_LSHIFT = 0xA0,
    VK_RSHIFT,
    VK_LCONTROL,
    VK_RCONTROL,
    VK_LMENU,
    VK_RMENU,
    VK_OEM_PLUS = 0xBB,
    VK_OEM_COMMA,
    VK_OEM_MINUS,
    VK_OEM_PERIOD
};
enum : UINT { DWMWA_WINDOW_CORNER_PREFERENCE = 33, DWMWA_BORDER_COLOR = 34 };
enum DWM_WINDOW_CORNER_PREFERENCE { DWMWCP_DEFAULT = 0, DWMWCP_DONOTROUND = 1, DWMWCP_ROUND = 2, DWMWCP_ROUNDSMALL = 3 };
#define DWMWA_COLOR_NONE 0xFFFFFFFE
#define DPI_AWARENESS_CONTEXT_UNAWARE ((void*)-1)
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((void*)-4)
#define IDC_ARROW MAKEINTRESOURCEW(32512)
#define IDC_IBEAM MAKEINTRESOURCEW(32513)
#define IDC_WAIT MAKEINTRESOURCEW(32514)
#define IDC_CROSS MAKEINTRESOURCEW(32515)
#define IDC_SIZENWSE MAKEINTRESOURCEW(32642)
#define IDC_SIZENESW MAKEINTRESOURCEW(32643)
#define IDC_SIZEWE MAKEINTRESOURCEW(32644)
#define IDC_SIZENS MAKEINTRESOURCEW(32645)
#define IDC_SIZEALL MAKEINTRESOURCEW(32646)
#define IDC_NO MAKEINTRESOURCEW(32648)
#define IDC_HAND MAKEINTRESOURCEW(32649)
#define LoadCursorW LoadCursor
// files, processes, errors
enum : DWORD { FILE_SHARE_READ = 1, FILE_SHARE_WRITE = 2, CREATE_NEW = 1, CREATE_ALWAYS = 2, OPEN_EXISTING = 3, OPEN_ALWAYS = 4, FILE_ATTRIBUTE_NORMAL = 0x80, FILE_ATTRIBUTE_DIRECTORY = 0x10 };
#define INVALID_FILE_ATTRIBUTES ((DWORD) - 1)
enum : DWORD { ERROR_SUCCESS = 0, ERROR_FILE_NOT_FOUND = 2, ERROR_ACCESS_DENIED = 5, ERROR_ALREADY_EXISTS = 183, ERROR_PIPE_BUSY = 231, ERROR_PIPE_CONNECTED = 535 };
enum : DWORD { WAIT_OBJECT_0 = 0, WAIT_TIMEOUT = 258, WAIT_FAILED = 0xFFFFFFFFu, INFINITE = 0xFFFFFFFFu, STILL_ACTIVE = 259 };
enum : DWORD { PROCESS_QUERY_LIMITED_INFORMATION = 0x1000, SYNCHRONIZE = 0x100000, PROCESS_TERMINATE = 1, DETACHED_PROCESS = 8, CREATE_NO_WINDOW = 0x08000000u };
enum : DWORD { STD_INPUT_HANDLE = (DWORD)-10, STD_OUTPUT_HANDLE = (DWORD)-11, STD_ERROR_HANDLE = (DWORD)-12 };
#define ALL_PROCESSOR_GROUPS 0xffff
#define _TRUNCATE ((size_t)-1)

// ---- windows and messages ------------------------------------------------------------------------------------------
ATOM RegisterClassExW(const WNDCLASSEXW* wc);
struct WNDCLASSW {
    UINT style = 0;
    WNDPROC lpfnWndProc = nullptr;
    int cbClsExtra = 0, cbWndExtra = 0;
    HINSTANCE hInstance = nullptr;
    HICON hIcon = nullptr;
    HCURSOR hCursor = nullptr;
    HBRUSH hbrBackground = nullptr;
    LPCWSTR lpszMenuName = nullptr, lpszClassName = nullptr;
};
inline ATOM RegisterClassW(const WNDCLASSW* wc)
{
    if (!wc) return 0;
    WNDCLASSEXW x;
    x.cbSize = sizeof x;
    x.style = wc->style;
    x.lpfnWndProc = wc->lpfnWndProc;
    x.hInstance = wc->hInstance;
    x.hCursor = wc->hCursor;
    x.hbrBackground = wc->hbrBackground;
    x.lpszClassName = wc->lpszClassName;
    return RegisterClassExW(&x);
}
HWND CreateWindowExW(DWORD exStyle, LPCWSTR cls, LPCWSTR title, DWORD style, int x, int y, int w, int h, HWND parent, HMENU idOrMenu, HINSTANCE, void* param);
WINBOOL DestroyWindow(HWND h);
LRESULT DefWindowProcW(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT SendMessageW(HWND h, UINT m, WPARAM w, LPARAM l);
WINBOOL PostMessageW(HWND h, UINT m, WPARAM w, LPARAM l);
#define PostMessage PostMessageW
void PostQuitMessage(int code);
WINBOOL GetMessageW(MSG* msg, HWND, UINT, UINT);
WINBOOL PeekMessageW(MSG* msg, HWND, UINT, UINT, UINT remove);
#define PM_NOREMOVE 0
#define PM_REMOVE 1
WINBOOL TranslateMessage(const MSG*);
LRESULT DispatchMessageW(const MSG* msg);
WINBOOL ShowWindow(HWND h, int cmd);
WINBOOL UpdateWindow(HWND h);
WINBOOL SetWindowPos(HWND h, HWND after, int x, int y, int w, int hgt, UINT flags);
WINBOOL MoveWindow(HWND h, int x, int y, int w, int hgt, WINBOOL repaint);
WINBOOL GetWindowRect(HWND h, RECT* r);
WINBOOL IsZoomed(HWND h);
WINBOOL IsIconic(HWND h);
WINBOOL IsWindowVisible(HWND h);
WINBOOL SetWindowTextW(HWND h, LPCWSTR text);
int GetWindowTextW(HWND h, LPWSTR out, int max);
int GetWindowTextLengthW(HWND h);
int GetClassNameW(HWND h, LPWSTR out, int max);
int GetDlgCtrlID(HWND h);
LONG_PTR SetWindowLongPtrW(HWND h, int index, LONG_PTR v);
LONG_PTR GetWindowLongPtrW(HWND h, int index);
WINBOOL InvalidateRect(HWND h, const RECT* r, WINBOOL erase);
WINBOOL ValidateRect(HWND h, const RECT* r);
WINBOOL RedrawWindow(HWND h, const RECT* r, void* rgn, UINT flags);
HDC BeginPaint(HWND h, PAINTSTRUCT* ps);
WINBOOL EndPaint(HWND h, const PAINTSTRUCT* ps);
UINT_PTR SetTimer(HWND h, UINT_PTR id, UINT ms, TIMERPROC proc);
WINBOOL KillTimer(HWND h, UINT_PTR id);
WINBOOL ClientToScreen(HWND h, POINT* p);
WINBOOL ScreenToClient(HWND h, POINT* p);
int MapWindowPoints(HWND from, HWND to, POINT* pts, UINT n);
WINBOOL GetCursorPos(POINT* p);
WINBOOL SetCursorPos(int x, int y);
int ShowCursor(WINBOOL show);
HCURSOR LoadCursor(HINSTANCE, LPCWSTR id);
HCURSOR SetCursor(HCURSOR c);
HWND SetCapture(HWND h);
WINBOOL ReleaseCapture();
HWND GetCapture();
HWND SetFocus(HWND h);
HWND GetFocus();
HWND GetForegroundWindow();
WINBOOL SetForegroundWindow(HWND h);
SHORT GetKeyState(int vk);
SHORT GetAsyncKeyState(int vk);
UINT GetDoubleClickTime();
int GetSystemMetrics(int i);
WINBOOL SystemParametersInfoW(UINT what, UINT, void* out, UINT);
UINT GetDpiForSystem();
void* SetProcessDpiAwarenessContext(void* c);   // (unaware: everything at 1x, 96 DPI - the same pixels on any display, as UI tests want)
void* SetThreadDpiAwarenessContext(void* c);
inline HRESULT DwmSetWindowAttribute(HWND, DWORD, const void*, DWORD) { return S_OK; }   // (the platform's own window corners and border)
WINBOOL TrackMouseEvent(TRACKMOUSEEVENT* t);
inline HICON LoadIconW(HINSTANCE, LPCWSTR) { return nullptr; }   // (the app's icon: its bundle's)
inline HICON LoadImageW(HINSTANCE, LPCWSTR, UINT, int, int, UINT) { return nullptr; }   // (the app's icon: its bundle's)
DWORD GetWindowThreadProcessId(HWND h, DWORD* pid);
typedef void (*WINEVENTPROC)(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
inline HWINEVENTHOOK SetWinEventHook(DWORD, DWORD, HMODULE, WINEVENTPROC, DWORD, DWORD, DWORD) { return nullptr; }
inline WINBOOL UnhookWinEvent(HWINEVENTHOOK) { return TRUE; }
WINBOOL GetMonitorInfoW(HMONITOR, MONITORINFO* mi);
HMONITOR MonitorFromWindow(HWND, DWORD);
inline HMONITOR MonitorFromPoint(POINT, DWORD) { return (HMONITOR)1; }   // (the main screen: GetMonitorInfoW's one)
#define MONITOR_DEFAULTTONEAREST 2
#define MONITOR_DEFAULTTOPRIMARY 1
#define MONITOR_DEFAULTTONULL 0
int MessageBoxW(HWND owner, LPCWSTR text, LPCWSTR caption, UINT type);
// menus: data only (the apps draw theirs)
HMENU CreatePopupMenu();
WINBOOL AppendMenuW(HMENU m, UINT flags, UINT_PTR idOrSub, LPCWSTR text);
WINBOOL DestroyMenu(HMENU m);
int GetMenuItemCount(HMENU m);
WINBOOL GetMenuItemInfoW(HMENU m, UINT item, WINBOOL byPosition, MENUITEMINFOW* mi);
// GDI, as far as an EDIT's font and colours
HFONT CreateFontW(int height, int width, int esc, int orient, int weight, DWORD italic, DWORD underline, DWORD strike, DWORD charset, DWORD outPrecision, DWORD clipPrecision, DWORD quality,
                  DWORD pitch, LPCWSTR face);
HBRUSH CreateSolidBrush(COLORREF c);
WINBOOL DeleteObject(HGDIOBJ o);
HDC GetDC(HWND h);
int ReleaseDC(HWND h, HDC dc);
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o);
COLORREF SetTextColor(HDC dc, COLORREF c);
COLORREF SetBkColor(HDC dc, COLORREF c);
WINBOOL GetTextMetricsW(HDC dc, TEXTMETRICW* tm);
int GetTextFaceW(HDC dc, int n, LPWSTR out);
HANDLE AddFontMemResourceEx(void* data, DWORD size, void*, DWORD* fonts);

// ---- shell, clipboard, drag and drop -------------------------------------------------------------------------------
HINSTANCE ShellExecuteW(HWND, LPCWSTR op, LPCWSTR file, LPCWSTR params, LPCWSTR dir, int show);
LPCWSTR GetCommandLineW();
LPWSTR* CommandLineToArgvW(LPCWSTR line, int* argc);
HLOCAL LocalFree(HLOCAL p);
void win32ui_setArgs(int argc, char** argv);
#ifdef __APPLE__
// macOS's close / minimise / zoom buttons in a frameless (WS_POPUP) window, the first at x, centred on y (DIPs, the
// window's top left): they post WM_CLOSE, minimise, and maximise / restore as ShowWindow does
void win32ui_trafficLights(HWND h, float x, float centreY);
// h's title bar taken into its content, which fills the window: transparent and untitled, the system's window buttons over
// the content, centred in its top `height` points, x 20 from the left - its shadow and corners the system's. A "caption" the
// app reports (WM_NCHITTEST) moves it.
void win32ui_overlayTitleBar(HWND h, float height);
#endif   // (main()'s arguments: GetCommandLineW / CommandLineToArgvW)
WINBOOL OpenClipboard(HWND);
WINBOOL CloseClipboard();
WINBOOL EmptyClipboard();
HANDLE SetClipboardData(UINT format, HANDLE data);
HANDLE GetClipboardData(UINT format);
HGLOBAL GlobalAlloc(UINT flags, size_t bytes);
void* GlobalLock(HGLOBAL g);
WINBOOL GlobalUnlock(HGLOBAL g);
HGLOBAL GlobalFree(HGLOBAL g);
size_t GlobalSize(HGLOBAL g);
UINT DragQueryFileW(HDROP d, UINT i, LPWSTR out, UINT max);
void DragFinish(HDROP d);
inline void DragAcceptFiles(HWND, WINBOOL) {}
enum DVASPECT { DVASPECT_CONTENT = 1 };
enum TYMED { TYMED_HGLOBAL = 1 };
typedef WORD CLIPFORMAT;
struct FORMATETC {
    CLIPFORMAT cfFormat = 0;
    void* ptd = nullptr;
    DWORD dwAspect = 0;
    LONG lindex = -1;
    DWORD tymed = 0;
};
struct STGMEDIUM {
    DWORD tymed = 0;
    HGLOBAL hGlobal = nullptr;
    IUnknown* pUnkForRelease = nullptr;
};
struct IDataObject : IUnknown {
    virtual HRESULT GetData(FORMATETC* f, STGMEDIUM* m) = 0;
    virtual HRESULT QueryGetData(FORMATETC* f) = 0;
};
void ReleaseStgMedium(STGMEDIUM* m);
struct IDropTarget : IUnknown {
    virtual HRESULT DragEnter(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) = 0;
    virtual HRESULT DragOver(DWORD keys, POINTL at, DWORD* effect) = 0;
    virtual HRESULT DragLeave() = 0;
    virtual HRESULT Drop(IDataObject* data, DWORD keys, POINTL at, DWORD* effect) = 0;
};
HRESULT RegisterDragDrop(HWND h, IDropTarget* t);
HRESULT RevokeDragDrop(HWND h);
inline HRESULT OleInitialize(void*) { return S_OK; }
inline void OleUninitialize() {}
enum : DWORD { COINIT_APARTMENTTHREADED = 0x2, COINIT_MULTITHREADED = 0x0 };
inline HRESULT CoInitializeEx(void*, DWORD) { return S_OK; }
inline void CoUninitialize() {}
void CoTaskMemFree(void* p);
// file dialogs (IFileDialog): the platform's open / save panels
struct COMDLG_FILTERSPEC { LPCWSTR pszName = nullptr, pszSpec = nullptr; };
typedef DWORD FILEOPENDIALOGOPTIONS;
enum : DWORD { FOS_OVERWRITEPROMPT = 2, FOS_NOCHANGEDIR = 8, FOS_PICKFOLDERS = 0x20, FOS_FORCEFILESYSTEM = 0x40, FOS_ALLOWMULTISELECT = 0x200, FOS_PATHMUSTEXIST = 0x800, FOS_FILEMUSTEXIST = 0x1000 };
enum SIGDN { SIGDN_FILESYSPATH = (int)0x80058000 };
struct IShellItem : IUnknown {
    HRESULT GetDisplayName(SIGDN, LPWSTR* out);
    std::wstring path;
};
struct IShellItemArray : IUnknown {
    HRESULT GetCount(DWORD* n)
    {
        *n = (DWORD)items.size();
        return S_OK;
    }
    HRESULT GetItemAt(DWORD i, IShellItem** out);
    std::vector<std::wstring> items;
};
struct IFileDialog : IUnknown {
    HRESULT SetFileTypes(UINT n, const COMDLG_FILTERSPEC* specs);
    HRESULT SetFileTypeIndex(UINT i)
    {
        typeIndex = i;
        return S_OK;
    }
    HRESULT GetFileTypeIndex(UINT* i)
    {
        *i = typeIndex;
        return S_OK;
    }
    HRESULT SetDefaultExtension(LPCWSTR e)
    {
        defExt = e ? e : L"";
        return S_OK;
    }
    HRESULT GetOptions(FILEOPENDIALOGOPTIONS* o)
    {
        *o = options;
        return S_OK;
    }
    HRESULT SetOptions(FILEOPENDIALOGOPTIONS o)
    {
        options = o;
        return S_OK;
    }
    HRESULT SetFolder(IShellItem* f)
    {
        folder = f ? f->path : L"";
        return S_OK;
    }
    HRESULT SetFileName(LPCWSTR n)
    {
        name = n ? n : L"";
        return S_OK;
    }
    HRESULT SetTitle(LPCWSTR t)
    {
        title = t ? t : L"";
        return S_OK;
    }
    HRESULT Show(HWND owner);
    HRESULT GetResult(IShellItem** out);
    bool save = false;
    std::vector<std::pair<std::wstring, std::wstring>> types;
    UINT typeIndex = 1;
    std::wstring defExt, folder, name, title;
    FILEOPENDIALOGOPTIONS options = 0;
    std::vector<std::wstring> picked;
};
struct IFileOpenDialog : IFileDialog { HRESULT GetResults(IShellItemArray** out); };
typedef IFileDialog IFileSaveDialog;
enum CLSID_FILEDIALOG { CLSID_FileOpenDialog = 1, CLSID_FileSaveDialog = 2 };
HRESULT CoCreateInstance(CLSID_FILEDIALOG which, void*, CLSCTX, IFileDialog** out);
inline HRESULT CoCreateInstance(CLSID_FILEDIALOG which, void* o, CLSCTX c, IFileOpenDialog** out)
{
    IFileDialog* d = nullptr;
    const HRESULT r = CoCreateInstance(CLSID_FileOpenDialog, o, c, &d);
    (void)which;
    *out = static_cast<IFileOpenDialog*>(d);
    return r;
}
HRESULT SHCreateItemFromParsingName(LPCWSTR path, void*, IShellItem** out);
enum KNOWNFOLDERID_ENUM { FOLDERID_LocalAppData = 1, FOLDERID_RoamingAppData = 2, FOLDERID_Documents = 3, FOLDERID_Music = 4, FOLDERID_Desktop = 5 };
typedef KNOWNFOLDERID_ENUM KNOWNFOLDERID;
HRESULT SHGetKnownFolderPath(const KNOWNFOLDERID& id, DWORD, HANDLE, PWSTR* out);

// ---- kernel32: environment, settings, files, processes, time -------------------------------------------------------
DWORD GetEnvironmentVariableW(LPCWSTR name, LPWSTR out, DWORD max);
WINBOOL SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value);
DWORD GetPrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD max, LPCWSTR file);
UINT GetPrivateProfileIntW(LPCWSTR section, LPCWSTR key, int def, LPCWSTR file);
WINBOOL WritePrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file);
DWORD GetLastError();
void SetLastError(DWORD e);
DWORD GetCurrentProcessId();
DWORD GetCurrentThreadId();
HANDLE GetCurrentProcess();
HANDLE OpenProcess(DWORD access, WINBOOL inherit, DWORD pid);
WINBOOL QueryFullProcessImageNameW(HANDLE p, DWORD flags, LPWSTR out, DWORD* n);
WINBOOL GetExitCodeProcess(HANDLE p, DWORD* code);
WINBOOL TerminateProcess(HANDLE p, UINT code);
WINBOOL GetProcessTimes(HANDLE p, FILETIME* created, FILETIME* exited, FILETIME* kernel, FILETIME* user);
WINBOOL CreateProcessW(LPCWSTR app, LPWSTR cmd, void*, void*, WINBOOL inherit, DWORD flags, void* env, LPCWSTR dir, STARTUPINFOW* si, PROCESS_INFORMATION* pi);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
WINBOOL CloseHandle(HANDLE h);
DWORD GetModuleFileNameW(HMODULE, LPWSTR out, DWORD max);
// A library loaded at run time (dlopen: a .dylib / .so), its functions by name
HMODULE LoadLibraryW(LPCWSTR path);
void* GetProcAddress(HMODULE m, const char* name);
WINBOOL FreeLibrary(HMODULE m);
// A thread's priority as a quality-of-service class (the application's: below normal = utility - the efficiency cores first)
enum : int {
    THREAD_PRIORITY_LOWEST = -2,
    THREAD_PRIORITY_BELOW_NORMAL = -1,
    THREAD_PRIORITY_NORMAL = 0,
    THREAD_PRIORITY_ABOVE_NORMAL = 1,
    THREAD_PRIORITY_HIGHEST = 2,
    THREAD_PRIORITY_TIME_CRITICAL = 15
};
inline HANDLE GetCurrentThread() { return (HANDLE)(intptr_t)-2; }   // (this thread: the only one these take)
int GetThreadPriority(HANDLE thread);
WINBOOL SetThreadPriority(HANDLE thread, int priority);
// (an environment variable, a copy the caller frees; APPDATA - Windows' roaming folder - is ~/Library/Application Support)
int _wdupenv_s(wchar_t** out, size_t* n, const wchar_t* name);
// A program's resources (its .rc's RCDATA and ICON, built in as data by ooidget_ui_resources() - CMakeLists.txt): by
// numeric id and type, the program's own (the module ignored)
struct HRSRC__;
typedef HRSRC__* HRSRC;
#define RT_ICON MAKEINTRESOURCEW(3)
#define RT_RCDATA MAKEINTRESOURCEW(10)
#define RT_GROUP_ICON MAKEINTRESOURCEW(14)
HRSRC FindResourceW(HMODULE, LPCWSTR name, LPCWSTR type);
inline HGLOBAL LoadResource(HMODULE, HRSRC r) { return (HGLOBAL)r; }
const void* LockResource(HGLOBAL g);
DWORD SizeofResource(HMODULE, HRSRC r);
namespace ooidget_ui { void registerResource(int id, int type, const void* data, size_t size); }   // (the generated table's)
WINBOOL GetComputerNameW(LPWSTR out, DWORD* n);
DWORD GetActiveProcessorCount(WORD group);
DWORD GetTickCount();
inline void Sleep(DWORD ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
void GetLocalTime(SYSTEMTIME* t);
void GetSystemTimeAsFileTime(FILETIME* t);
DWORD GetTempPathW(DWORD n, LPWSTR out);
DWORD GetFileAttributesW(LPCWSTR path);
WINBOOL CreateDirectoryW(LPCWSTR path, void*);
HANDLE CreateFileW(LPCWSTR path, DWORD access, DWORD share, void*, DWORD disposition, DWORD flags, HANDLE);
WINBOOL ReadFile(HANDLE f, void* buf, DWORD n, DWORD* got, void*);
WINBOOL WriteFile(HANDLE f, const void* buf, DWORD n, DWORD* wrote, void*);
WINBOOL FlushFileBuffers(HANDLE f);
HANDLE GetStdHandle(DWORD which);
// C runtime (MSVC's)
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
inline int _wcsnicmp(const wchar_t* a, const wchar_t* b, size_t n) { return wcsncasecmp(a, b, n); }
inline int _wtoi(const wchar_t* s) { return (int)std::wcstol(s, nullptr, 10); }
inline long long _wtoi64(const wchar_t* s) { return std::wcstoll(s, nullptr, 10); }
inline double _wtof(const wchar_t* s) { return std::wcstod(s, nullptr); }
template <size_t N> int wcscpy_s(wchar_t (&d)[N], const wchar_t* s)
{
    std::wcsncpy(d, s, N - 1);
    d[N - 1] = 0;
    return 0;
}
inline int wcscpy_s(wchar_t* d, size_t n, const wchar_t* s)
{
    std::wcsncpy(d, s, n - 1);
    d[n - 1] = 0;
    return 0;
}
template <size_t N> int wcsncpy_s(wchar_t (&d)[N], const wchar_t* s, size_t) { return wcscpy_s(d, s); }
inline int _wfopen_s(FILE** f, const wchar_t* path, const wchar_t* mode)
{
    *f = _wfopen(path, mode);
    return *f ? 0 : 1;
}
inline int fopen_s(FILE** f, const char* path, const char* mode)
{
    *f = std::fopen(path, mode);
    return *f ? 0 : 1;
}
inline int localtime_s(struct tm* out, const time_t* t) { return localtime_r(t, out) ? 0 : 1; }
inline int gmtime_s(struct tm* out, const time_t* t) { return gmtime_r(t, out) ? 0 : 1; }
template <size_t N> int sprintf_s(char (&buf)[N], const char* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    const int n = std::vsnprintf(buf, N, fmt, a);
    va_end(a);
    return n;
}
template <size_t N> int _snwprintf_s(wchar_t (&buf)[N], size_t, const wchar_t* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    const int n = std::vswprintf(buf, N, fmt, a);
    va_end(a);
    return n;
}
inline int sscanf_s(const char* s, const char* fmt, float* a, float* b) { return std::sscanf(s, fmt, a, b); }
// (paths as a std::filesystem::path's c_str() gives them off Windows)
inline int _wcsicmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _wfopen_s(FILE** f, const char* path, const wchar_t* mode)
{
    *f = _wfopen(path, mode);
    return *f ? 0 : 1;
}
// text encodings: UTF-8 and UTF-32 wchar_t (CP_UTF8 only; CP_ACP taken as UTF-8)
#define CP_ACP 0
#define CP_UTF8 65001
#define MB_ERR_INVALID_CHARS 0x8   // (accepted; the stand-ins decode leniently)
int MultiByteToWideChar(UINT cp, DWORD flags, const char* s, int n, LPWSTR out, int max);
int WideCharToMultiByte(UINT cp, DWORD flags, LPCWSTR s, int n, char* out, int max, const char*, WINBOOL*);
// window details the shells ask about
enum : UINT { SIZE_RESTORED = 0, SIZE_MINIMIZED = 1, SIZE_MAXIMIZED = 2, WA_INACTIVE = 0, WA_ACTIVE = 1, WA_CLICKACTIVE = 2 };
HRESULT DwmFlush();   // (waits for the main screen's next refresh, as the compositor's does)
int FillRect(HDC dc, const RECT* r, HBRUSH b);
// named pipes: a client's end (CreateFileW on "\\.\pipe\name") is a Unix socket at win32ui_pipePath(name); ReadFile /
// WriteFile / CloseHandle on it as on a file. (A server: the app's own socket code, at the same path.)
std::string win32ui_pipePath(const wchar_t* pipeName);
inline WINBOOL WaitNamedPipeW(LPCWSTR, DWORD ms)
{
    Sleep(ms);
    return TRUE;
}
