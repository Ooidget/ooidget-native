// ooidget_ui::FileDrop - files dragged onto a window from the system's file manager: told when they hover, and their
// paths when they land. Keeps nothing of the app's: what they mean is up to it.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ooidget_ui {

class FileDrop {
public:
    FileDrop();
    ~FileDrop();
    FileDrop(const FileDrop&) = delete;
    FileDrop& operator=(const FileDrop&) = delete;

    bool attach(void* window);   // (HWND; OLE started by the app) false: files won't land here. Let go of when this goes
    std::function<void(bool over)> onHover;   // files over the window, or gone from it
    std::function<void(std::vector<std::wstring> paths)> onDrop;

    static std::vector<std::wstring> paths(void* drop);   // what an HDROP holds (WM_DROPFILES too)

private:
    struct Target;
    std::unique_ptr<Target> target;
    void* window = nullptr;
};

}
