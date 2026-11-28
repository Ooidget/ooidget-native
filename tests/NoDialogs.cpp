// Linked into each test program: with OOIDGET_NO_DIALOGS set, a Debug build's failed assertion goes to stderr and ends the
// process, with no window on the desktop waiting for a click. Tests run on Release; Debug is for when symbols are needed.
#if defined(_WIN32) && defined(_DEBUG)
#include <crtdbg.h>
#include <cstdlib>
#include <windows.h>

namespace {
const bool noDialogs = [] {
    if (!std::getenv("OOIDGET_NO_DIALOGS")) return false;
    for (const int kind : { _CRT_WARN, _CRT_ERROR, _CRT_ASSERT }) {
        _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
    }
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    return true;
}();
}
#endif
