#include "FileDrop.h"
#ifdef _WIN32
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#else
#include "compat/win32/win32ui.h"
#endif

namespace ooidget_ui {

std::vector<std::wstring> FileDrop::paths(void* drop)
{
    const HDROP d = (HDROP)drop;
    std::vector<std::wstring> out;
    const UINT n = DragQueryFileW(d, 0xffffffff, nullptr, 0);
    for (UINT i = 0; i < n; ++i) {
        const UINT length = DragQueryFileW(d, i, nullptr, 0);
        std::wstring path(length + 1, 0);
        DragQueryFileW(d, i, path.data(), length + 1);
        path.resize(length);
        out.push_back(std::move(path));
    }
    return out;
}

struct FileDrop::Target : IDropTarget {
    FileDrop& owner;
    bool over = false;
    explicit Target(FileDrop& o) : owner(o) {}
    static FORMATETC files() { return { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL }; }
    void hover(bool on)
    {
        over = on;
        if (owner.onHover) owner.onHover(on);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
    {
        if (id == IID_IUnknown || id == IID_IDropTarget) {
            *out = this;
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }   // (owned by the FileDrop)
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD, POINTL, DWORD* effect) override
    {
        FORMATETC f = files();
        hover(data && data->QueryGetData(&f) == S_OK);
        *effect = over ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL, DWORD* effect) override
    {
        *effect = over ? DROPEFFECT_COPY : DROPEFFECT_NONE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override
    {
        hover(false);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD, POINTL, DWORD* effect) override
    {
        FORMATETC f = files();
        STGMEDIUM m{};
        if (data && data->GetData(&f, &m) == S_OK) {
            auto got = FileDrop::paths(m.hGlobal);
            ReleaseStgMedium(&m);
            if (owner.onDrop) owner.onDrop(std::move(got));
            *effect = DROPEFFECT_COPY;
        } else *effect = DROPEFFECT_NONE;
        hover(false);
        return S_OK;
    }
};

FileDrop::FileDrop() : target(std::make_unique<Target>(*this)) {}
FileDrop::~FileDrop()
{
    if (window) RevokeDragDrop((HWND)window);
}
bool FileDrop::attach(void* w)
{
    if (RegisterDragDrop((HWND)w, target.get()) != S_OK) return false;
    window = w;
    return true;
}

}
