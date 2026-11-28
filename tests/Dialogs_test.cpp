// Where a file dialog goes (Dialogs.h): centred on its owner window when there is one, otherwise on the screen, and kept
// on the screen's work area.
#include <catch2/catch_test_macros.hpp>
#include "Dialogs.h"

using namespace ooidget_ui::dialogs;

TEST_CASE("dialogs: centred on the owner window, else on the screen, kept on its work area", "[dialogs]")
{
    const Box work{ 0, 0, 1920, 1040 };
    const Box owner{ 100, 50, 1200, 800 };
    const Box a = centred(800, 500, &owner, work);   // (on the window: its centre the window's)
    CHECK(a.x == 300);
    CHECK(a.y == 200);
    CHECK(a.w == 800);
    CHECK(a.h == 500);
    const Box b = centred(800, 500, nullptr, work);   // (no window: the screen's centre)
    CHECK(b.x == 560);
    CHECK(b.y == 270);
    const Box tiny{ 1700, 900, 200, 100 };   // (a small window by the corner: the dialog kept on the screen)
    const Box c = centred(800, 500, &tiny, work);
    CHECK(c.x == 1120);
    CHECK(c.y == 540);
    const Box gone{ 0, 0, 0, 0 };   // (an owner with no size - minimised: as if none)
    const Box d = centred(800, 500, &gone, work);
    CHECK(d.x == 560);
    CHECK(d.y == 270);
    const Box second{ 1920, 0, 2560, 1400 };   // (a second screen's work area)
    const Box e = centred(800, 500, nullptr, second);
    CHECK(e.x == 1920 + 880);
    CHECK(e.y == 450);
}
