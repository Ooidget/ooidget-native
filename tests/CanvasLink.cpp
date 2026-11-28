// A program of the canvas alone (ooidget_canvas): it links with none of the toolkit or the host - linking it is the test.
#include "Canvas.h"

int main()
{
    void (ooidget_ui::Canvas::*fill)(ooidget::Rect, uint32_t, float, float) = &ooidget_ui::Canvas::fill;   // (its drawing linked in, not run)
    const ooidget_ui::Canvas canvas;
    return fill && ooidget_ui::Canvas::sceneTextCounts().drawn == 0 ? 0 : 1;
}
