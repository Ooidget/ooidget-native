// The canvas's GPU relight pass as registered (Canvas::RelightPass): apart from Canvas.cpp, so a program that registers one -
// any that links the baker, whose pass registers itself as the program loads - links this alone where it draws no canvas, not the
// canvas, its assets and its renderers (tests/RelightLink.cpp holds it)
#include "Canvas.h"

namespace ooidget_ui {
std::shared_ptr<Canvas::RelightPass>& Canvas::relightPass()
{
    static std::shared_ptr<RelightPass> p;
    return p;
}
void Canvas::setRelightPass(std::shared_ptr<RelightPass> pass) { relightPass() = std::move(pass); }
bool Canvas::hasRelightPass() { return relightPass() != nullptr; }
}
