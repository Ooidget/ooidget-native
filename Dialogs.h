// ooidget_ui::dialogs - the platform's file dialogs placed as an app's own windows are: centred on the window they belong to
// (its owner, when it is there - shown and not minimised), otherwise on the screen the pointer is on.
#pragma once
#include <cstdint>

struct IFileDialog;

namespace ooidget_ui::dialogs {

struct Box { int x = 0, y = 0, w = 0, h = 0; };

// where a dialog w x h goes: centred on the owner's box when there is one, else on the screen's work area; kept on that work
// area (a big dialog over a small window starts at its edge, not off it)
Box centred(int w, int h, const Box* owner, const Box& workArea);

// shows the dialog (IFileDialog::Show) centred as above; the owner may be null. Its result is Show's.
long show(IFileDialog* dialog, void* ownerWindow);
}
