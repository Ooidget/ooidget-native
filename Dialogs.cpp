#include "Dialogs.h"
#include <algorithm>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shobjidl.h>
#else
#include "compat/win32/win32ui.h"
#endif

namespace ooidget_ui::dialogs {

Box centred(int w, int h, const Box* owner, const Box& work)
{
    const Box& on = owner && owner->w > 0 && owner->h > 0 ? *owner : work;
    Box b{ on.x + (on.w - w) / 2, on.y + (on.h - h) / 2, w, h };
    b.x = std::max(work.x, std::min(b.x, work.x + work.w - w));   // (on the work area: its left / top edge wins when it is too big)
    b.y = std::max(work.y, std::min(b.y, work.y + work.h - h));
    return b;
}

#ifdef _WIN32
namespace {
// the dialog's events: at its first (its first folder, as it opens), its window found and moved - once
struct Placer final : IFileDialogEvents {
    LONG refs = 1;
    HWND owner = nullptr;
    bool placed = false;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
    {
        if (id == IID_IUnknown || id == __uuidof(IFileDialogEvents)) {
            *out = static_cast<IFileDialogEvents*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG n = InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE OnFileOk(IFileDialog*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnFolderChanging(IFileDialog*, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnFolderChange(IFileDialog* d) override
    {
        place(d);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnSelectionChange(IFileDialog*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnShareViolation(IFileDialog*, IShellItem*, FDE_SHAREVIOLATION_RESPONSE*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnTypeChange(IFileDialog*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnOverwrite(IFileDialog*, IShellItem*, FDE_OVERWRITE_RESPONSE*) override { return S_OK; }
    void place(IFileDialog* d)
    {
        if (placed) return;
        placed = true;
        IOleWindow* ow = nullptr;
        HWND self = nullptr;
        if (FAILED(d->QueryInterface(IID_PPV_ARGS(&ow)))) return;
        ow->GetWindow(&self);
        ow->Release();
        if (!self) return;
        RECT r{};
        GetWindowRect(self, &r);
        // (the owner's box when it shows; the screen: the owner's, else the pointer's)
        const bool hasOwner = owner && IsWindowVisible(owner) && !IsIconic(owner);
        POINT pt{};
        GetCursorPos(&pt);
        const HMONITOR mon = hasOwner ? MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{ sizeof mi };
        GetMonitorInfoW(mon, &mi);
        const Box work{ mi.rcWork.left, mi.rcWork.top, mi.rcWork.right - mi.rcWork.left, mi.rcWork.bottom - mi.rcWork.top };
        Box ob;
        if (hasOwner) {
            RECT o{};
            GetWindowRect(owner, &o);
            ob = { o.left, o.top, o.right - o.left, o.bottom - o.top };
        }
        const Box b = centred(r.right - r.left, r.bottom - r.top, hasOwner ? &ob : nullptr, work);
        SetWindowPos(self, nullptr, b.x, b.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
};
}

long show(IFileDialog* d, void* ownerWindow)
{
    Placer* p = new Placer;
    p->owner = (HWND)ownerWindow;
    DWORD cookie = 0;
    const bool advised = SUCCEEDED(d->Advise(p, &cookie));
    const HRESULT hr = d->Show((HWND)ownerWindow);
    if (advised) d->Unadvise(cookie);
    p->Release();
    return hr;
}
#else
long show(IFileDialog* d, void* ownerWindow) { return d->Show((HWND)ownerWindow); }   // (the platform's panel: placed as it places its sheets)
#endif
}
