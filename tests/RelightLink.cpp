// A program that registers a relight pass and draws no canvas links: no assets of its own, nothing drawn (an application tool that
// links a renderer that registers one did not, its registration pulling the whole canvas in). Built with the core's tests: linking it is the test
#include "Canvas.h"

int main()
{
    ooidget_ui::Canvas::setRelightPass(nullptr);
    return ooidget_ui::Canvas::hasRelightPass() ? 1 : 0;
}
