// A program that shows Ooidget components (ooidget_host): it links with the canvas and the core, none of the toolkit -
// linking it is the test.
#include "OoidgetHost.h"

int main()
{
    ooidget_ui::OoidgetHost host;
    ooidget_ui::Canvas canvas;
    const nlohmann::json widget = { { "size", { 10, 10 } }, { "layers", nlohmann::json::array() } };
    host.draw(canvas, widget, { 0, 0, 10, 10 }, [](const std::string&) -> const nlohmann::json* { return nullptr; }, 1.f);
    return 0;
}
