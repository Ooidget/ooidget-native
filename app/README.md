# ooidget_app: the application host

The native implementation of the [application host interface](https://ooidget.org/spec/app-host) (its source:
ooidget-website's `routes/spec/app-host.md`): windows of Ooidget components, the app loop, state and commands, the
clipboard, images, module calls and offscreen snapshots, on Windows, macOS and Linux (Wayland). The programming
interface, in C, is [`include/ooidget_app.h`](include/ooidget_app.h).

From ooidget-native's folder, with ooidget-core beside it:

```sh
cmake -S . -B build -D OOIDGET_APP=ON -D CMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build -R ooidget_app
cmake --install build --component ooidget_app --prefix <prefix>   # the library, ooidget_app.h, ooidget-app.pc
```

A program finds an installed host with pkg-config (`PKG_CONFIG_PATH=<prefix>/lib/pkgconfig pkg-config --cflags --libs
ooidget-app`) and, unless `<prefix>/lib` is a system folder, tells its loader where the library is (an rpath). Built
inside another CMake project, `-D OOIDGET_APP_TESTS=ON` adds the tests; `ooidget_app_programs` builds the library and
all of them.

An application tests its screens' input with `ooidget_app_drive` (built with the tests): a script of input to a headless
window, and what the window was after it, for tests in any language ([`tests/Drive.cpp`](tests/Drive.cpp)).
