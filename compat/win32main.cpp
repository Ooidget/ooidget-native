// main() for a Win32 program off Windows (ooidget_ui_shell's): its arguments made Win32's command line, then the
// program's own wWinMain - as the application's macOS build entered it
#include <windows.h>
#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int);
int main(int argc, char** argv)
{
    win32ui_setArgs(argc, argv);
    std::wstring cmd;
    int n = 0;
    if (auto** a = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = 1; i < n; ++i) {
            if (i > 1) cmd += L' ';
            cmd += a[i];
        }
        LocalFree(a);
    }
    return wWinMain(nullptr, nullptr, cmd.data(), SW_SHOWNORMAL);
}
