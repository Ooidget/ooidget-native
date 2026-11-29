# ooidget_app: the host library the app's Swift calls (include/ooidget_app.h) - a shared library with ooidget-native and
# ooidget-core built into it, only its C API exported. The same sources on Windows, macOS and Linux.
#   cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build native/build
cmake_minimum_required(VERSION 3.22)
project(ooidget_app LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(OOIDGET_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../ThirdParty")
set(OOIDGET_CORE_DIR "${OOIDGET_ROOT}/ooidget-core" CACHE PATH "ooidget-core's checkout")
set(OOIDGET_NATIVE_DIR "${OOIDGET_ROOT}/ooidget-native" CACHE PATH "ooidget-native's checkout")
set(OOIDGET_UI_SCRIPT ON CACHE BOOL "" FORCE)   # (components' interactions run: QuickJS)
set(OOIDGET_UI_WAVEFORM OFF CACHE BOOL "" FORCE)
add_subdirectory("${OOIDGET_NATIVE_DIR}" ooidget-native EXCLUDE_FROM_ALL)

set(OOIDGET_APP_SOURCES src/App.cpp src/CApi.cpp src/Document.cpp src/ImageCache.cpp src/Png.cpp src/Assets.cpp src/Platform.cpp)
add_library(ooidget_app SHARED ${OOIDGET_APP_SOURCES})
if(UNIX AND NOT APPLE)   # (the desktop's settings portal: where it puts a window's buttons)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(OOIDGET_APP_DBUS REQUIRED IMPORTED_TARGET dbus-1)
    target_link_libraries(ooidget_app PRIVATE PkgConfig::OOIDGET_APP_DBUS)
endif()
target_include_directories(ooidget_app PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
find_package(Threads REQUIRED)   # (SettingsWatch's thread: Platform.cpp)
target_link_libraries(ooidget_app PRIVATE ooidget_ui_kit ooidget_toolkit ooidget_harfbuzz Threads::Threads)
set_target_properties(ooidget_app PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(UNIX AND NOT APPLE)
    target_link_options(ooidget_app PRIVATE "LINKER:--exclude-libs,ALL")   # (the libraries inside it keep their symbols to themselves)
endif()
if(MSVC)
    target_compile_options(ooidget_app PRIVATE /utf-8 /W4)
endif()

option(OOIDGET_APP_TESTS "Build ooidget_app's tests" ON)
if(OOIDGET_APP_TESTS)
    enable_testing()
    add_executable(ooidget_app_tests tests/AppTest.c)
    target_link_libraries(ooidget_app_tests PRIVATE ooidget_app)
    target_compile_definitions(ooidget_app_tests PRIVATE OOIDGET_APP_FONT="${OOIDGET_NATIVE_DIR}/kit/fonts/InterVariable.ttf"
                                                         OOIDGET_APP_BOOK_FONTS="${CMAKE_CURRENT_SOURCE_DIR}/../UI/assets/fonts"
                                                         OOIDGET_APP_OUT="${CMAKE_CURRENT_BINARY_DIR}")
    add_test(NAME ooidget_app_tests COMMAND ooidget_app_tests)
    add_executable(ooidget_app_platform_tests tests/PlatformTest.cpp src/Platform.cpp)
    target_include_directories(ooidget_app_platform_tests PRIVATE src)
    target_link_libraries(ooidget_app_platform_tests PRIVATE nlohmann_json::nlohmann_json $<$<TARGET_EXISTS:PkgConfig::OOIDGET_APP_DBUS>:PkgConfig::OOIDGET_APP_DBUS>)
    target_link_libraries(ooidget_app_platform_tests PRIVATE Threads::Threads)
    add_test(NAME ooidget_app_platform_tests COMMAND ooidget_app_platform_tests)
    # (a desktop setting's change heard, on a bus of its own: a signal on the desktop's bus would reach every app there)
    find_program(OOIDGET_APP_DBUS_RUN_SESSION dbus-run-session)
    if(UNIX AND NOT APPLE AND OOIDGET_APP_DBUS_RUN_SESSION)
        add_test(NAME ooidget_app_settings_watch_tests COMMAND "${OOIDGET_APP_DBUS_RUN_SESSION}" -- $<TARGET_FILE:ooidget_app_platform_tests> --watch)
    endif()
    # (a root switched from a command's handler, mid-press: the library's own sources, its internals reachable)
    add_executable(ooidget_app_reentry_tests tests/ReentryTest.cpp ${OOIDGET_APP_SOURCES})
    target_include_directories(ooidget_app_reentry_tests PRIVATE src include)
    target_link_libraries(ooidget_app_reentry_tests PRIVATE ooidget_ui_kit ooidget_toolkit ooidget_harfbuzz Threads::Threads
                                                            $<$<TARGET_EXISTS:PkgConfig::OOIDGET_APP_DBUS>:PkgConfig::OOIDGET_APP_DBUS>)
    target_compile_definitions(ooidget_app_reentry_tests PRIVATE OOIDGET_APP_FONT="${OOIDGET_NATIVE_DIR}/kit/fonts/InterVariable.ttf"
                                                                 OOIDGET_APP_BUNDLE="${CMAKE_CURRENT_SOURCE_DIR}/../UI/book.bundle.json"
                                                                 OOIDGET_APP_SAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/../UI/samples/library.json")
    add_test(NAME ooidget_app_reentry_tests COMMAND ooidget_app_reentry_tests)
    # (the chapter text drawn as a window draws it: edited in place, and a long chapter on the graphics card - Linux's
    #  GPU path through ooidget-native's offscreen window, skipped without a GPU)
    add_executable(ooidget_app_editor_tests tests/EditorTest.cpp ${OOIDGET_APP_SOURCES})
    target_include_directories(ooidget_app_editor_tests PRIVATE src include "${OOIDGET_NATIVE_DIR}/tests")
    target_link_libraries(ooidget_app_editor_tests PRIVATE ooidget_ui_kit ooidget_toolkit ooidget_harfbuzz Threads::Threads
                                                           $<$<TARGET_EXISTS:PkgConfig::OOIDGET_APP_DBUS>:PkgConfig::OOIDGET_APP_DBUS>)
    target_compile_definitions(ooidget_app_editor_tests PRIVATE OOIDGET_APP_FONT="${OOIDGET_NATIVE_DIR}/kit/fonts/InterVariable.ttf"
                                                               OOIDGET_APP_BOOK_FONTS="${CMAKE_CURRENT_SOURCE_DIR}/../UI/assets/fonts"
                                                               OOIDGET_APP_BUNDLE="${CMAKE_CURRENT_SOURCE_DIR}/../UI/book.bundle.json")
    add_test(NAME ooidget_app_editor_tests COMMAND ooidget_app_editor_tests)
    add_executable(ooidget_app_library_menu_tests tests/LibraryMenuTest.cpp ${OOIDGET_APP_SOURCES})
    target_include_directories(ooidget_app_library_menu_tests PRIVATE src include)
    target_link_libraries(ooidget_app_library_menu_tests PRIVATE ooidget_ui_kit ooidget_toolkit ooidget_harfbuzz Threads::Threads
                                                                 $<$<TARGET_EXISTS:PkgConfig::OOIDGET_APP_DBUS>:PkgConfig::OOIDGET_APP_DBUS>)
    target_compile_definitions(ooidget_app_library_menu_tests PRIVATE OOIDGET_APP_FONT="${OOIDGET_NATIVE_DIR}/kit/fonts/InterVariable.ttf"
                                                                      OOIDGET_APP_BUNDLE="${CMAKE_CURRENT_SOURCE_DIR}/../UI/book.bundle.json"
                                                                      OOIDGET_APP_SAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/../UI/samples/library.json")
    add_test(NAME ooidget_app_library_menu_tests COMMAND ooidget_app_library_menu_tests)
    add_executable(ooidget_app_post_queue_tests tests/PostQueueTest.cpp)
    target_include_directories(ooidget_app_post_queue_tests PRIVATE src)
    add_test(NAME ooidget_app_post_queue_tests COMMAND ooidget_app_post_queue_tests)
    add_executable(ooidget_app_image_cache_tests tests/ImageCacheTest.cpp src/ImageCache.cpp)
    target_include_directories(ooidget_app_image_cache_tests PRIVATE src)
    add_test(NAME ooidget_app_image_cache_tests COMMAND ooidget_app_image_cache_tests)
endif()
