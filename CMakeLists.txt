# ooidget-native: a vector UI library for any app (Direct2D / DirectWrite on Windows, CoreGraphics on macOS). No JUCE, no
# plugin or app specifics - an app's own drawings live in the app (a subclass of the canvas).
# The canvas, the widgets, the grid, the window chrome (toolbars, menus, captions), the bench, the themes, widget scripts.
#
#   ooidget_canvas    Canvas and its platforms (compat/: Direct2D's calls drawn by CoreGraphics, Metal, Cairo, OpenGL ES)
#   ooidget_toolkit   C++ drawn on the canvas, immediate-mode: widgets, grid, roll, bench, chrome, dialogs, text field
#   ooidget_host      Ooidget components on the canvas: the core's draw list painted (OoidgetHost.h), painters, SVG
#   ooidget_ui_kit    the chrome kit: Ooidget components of the window's chrome (host and toolkit)
# ooidget_ui (canvas and toolkit) and ooidget_ui_widgets (host and toolkit) are the names apps linked before the split.
#
# In a project:   add_subdirectory(<ooidget-native> ${CMAKE_BINARY_DIR}/ooidget-native)   then link what it uses - a
# program that only shows components, ooidget_host; an app that calls the canvas itself (its assets: Assets.h) links its
# assets library into ooidget_canvas.
# The project provides assets::svg() and assets::font() (Assets.h): its own icons and font, built into its binary.
# It depends on no extension: a renderer that relights on the GPU (the baker) registers its pass (Canvas::setRelightPass).
# On its own:     cmake -B build && cmake --build build --config Release && build\Release\ooidget_ui_tests.exe
# Shared (Linux): -D OOIDGET_SHARED=ON - its libraries in one libooidget-ui.so.0 (Ooidget::ui, Ooidget::shell), the core's in
# libooidget-core.so.0; cmake --install lays out Ooidget.framework (../ooidget-core/cmake/OoidgetShared.cmake)
cmake_minimum_required(VERSION 3.22)
project(ooidget_ui LANGUAGES C CXX)
set(OOIDGET_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../ooidget-core" CACHE PATH "ooidget-core's checkout")
include("${OOIDGET_CORE_DIR}/cmake/OoidgetShared.cmake")   # (OOIDGET_SHARED: static or shared libraries)

add_library(ooidget_canvas ${OOIDGET_LIBRARY_KIND} Canvas.cpp CanvasRelightPass.cpp)
target_include_directories(ooidget_canvas PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${OOIDGET_CORE_DIR}/plugin")   # (the plugin interface with it: a host's plugin header reads ooidget_plugin.hpp)
target_compile_features(ooidget_canvas PUBLIC cxx_std_20)
target_compile_definitions(ooidget_canvas PUBLIC NOMINMAX UNICODE _UNICODE)
if(WIN32)
    target_link_libraries(ooidget_canvas PUBLIC d2d1 dwrite dcomp d3d11 dxgi shlwapi windowscodecs ole32)
elseif(APPLE)
    # Off Windows the same canvas code, its Direct2D / DirectWrite calls drawn by compat/d2dshim_cg.cpp (CoreGraphics,
    # CoreText, ImageIO, Accelerate - the system's: nothing added to the program's size; nanosvg for SVG documents).
    # compat/win32 stands in for the Windows SDK's headers of the same names.
    target_sources(ooidget_canvas PRIVATE compat/d2dshim_cg.cpp)
    # A window's frames on the graphics card: NanoVG on Metal (compat/nanovg, vendored: zlib / MIT) under d2dshim_gpu.mm;
    # every other bitmap stays CoreGraphics'. OOIDGET_UI_GPU=0 at run time: everything on the CPU.
    target_sources(ooidget_canvas PRIVATE compat/d2dshim_gpu.mm compat/nanovg/nanovg.c compat/nanovg/nanovg_mtl.m)
    set_source_files_properties(compat/d2dshim_gpu.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++;-fobjc-arc")
    set_source_files_properties(compat/nanovg/nanovg_mtl.m PROPERTIES LANGUAGE C COMPILE_OPTIONS "-xobjective-c;-fobjc-arc;-w")
    set_source_files_properties(compat/nanovg/nanovg.c PROPERTIES COMPILE_OPTIONS "-w" COMPILE_DEFINITIONS NVG_NO_STB)   # (no image files loaded by NanoVG: stb_image left to the app, which may have its own)
    target_link_libraries(ooidget_canvas PUBLIC "-framework Metal")
    target_include_directories(ooidget_canvas PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/compat/win32")
    target_link_libraries(ooidget_canvas PUBLIC "-framework CoreFoundation" "-framework CoreGraphics" "-framework CoreText" "-framework ImageIO" "-framework Accelerate")
    # the native view the canvas draws into (platform/View.h): an NSView
    target_sources(ooidget_canvas PRIVATE platform/mac/View.mm)   # (Objective-C++ as C++ with -x: an app's project need not enable OBJCXX)
    set_source_files_properties(platform/mac/View.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++")
    target_include_directories(ooidget_canvas PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/platform")
    target_link_libraries(ooidget_canvas PUBLIC "-framework AppKit" "-framework QuartzCore" "-framework Carbon")
    # Win32's windows, messages and shell for an app's Win32 shell (compat/win32/win32ui.h): its own library, linked by
    # the apps that have one - an embedded view (a plugin's editor) needs none of it
    add_library(ooidget_ui_win32ui STATIC compat/win32ui_mac.mm)
    set_source_files_properties(compat/win32ui_mac.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++")
    target_link_libraries(ooidget_ui_win32ui PUBLIC ooidget_canvas "-framework UniformTypeIdentifiers")
elseif(UNIX)
    # Linux: the same canvas code, its Direct2D / DirectWrite calls drawn by compat/d2dshim_cairo.cpp (Cairo; FreeType,
    # HarfBuzz and fontconfig for text; libpng for snapshots; stb_image and nanosvg, vendored, for images and SVG
    # documents) - on the CPU; a window's frames on the GPU when built with EGL (below). compat/win32 stands in for the
    # Windows SDK's headers.
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)   # (the core's C API is a shared library: the static code in it position-independent, as macOS's always is)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(OOIDGET_UI_LINUX REQUIRED IMPORTED_TARGET cairo cairo-ft freetype2 fontconfig libpng)
    pkg_check_modules(OOIDGET_UI_HARFBUZZ REQUIRED IMPORTED_TARGET harfbuzz)
    if(NOT TARGET ooidget_harfbuzz)   # (the system's HarfBuzz is the core's too - FreeType links it: never two in one program)
        add_library(ooidget_harfbuzz INTERFACE)
        target_link_libraries(ooidget_harfbuzz INTERFACE PkgConfig::OOIDGET_UI_HARFBUZZ)
    endif()
    target_sources(ooidget_canvas PRIVATE compat/d2dshim_cairo.cpp)
    target_include_directories(ooidget_canvas PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/compat/win32")
    target_link_libraries(ooidget_canvas PUBLIC PkgConfig::OOIDGET_UI_LINUX)
    # Wayland's client library, 1.23 or newer (wl_proxy_get_display: win32ui_wayland.cpp): found first, as the GPU path below
    # takes its copy too - a program links one wayland-client, never an older system one beside it. An older host (Ubuntu
    # 24.04: 1.22) points PKG_CONFIG_PATH at a newer build's pkgconfig directory.
    set(OOIDGET_UI_WAYLAND_MIN 1.23)
    # Every configure resolves them afresh: pkg_check_modules skips a prefix it checked before and find_library a library it
    # cached, so a tree configured earlier (an older wayland, another PKG_CONFIG_PATH) would keep its old copy.
    foreach(entry pkgcfg_lib_OOIDGET_UI_WAYLAND_wayland-client pkgcfg_lib_OOIDGET_UI_WAYLAND_wayland-cursor __pkg_config_checked_OOIDGET_UI_WAYLAND
                  __pkg_config_checked_OOIDGET_UI_WAYLAND_ANY pkgcfg_lib_OOIDGET_UI_GL_wayland-client pkgcfg_lib_OOIDGET_UI_GL_wayland-egl
                  OOIDGET_UI_GL_WAYLAND_EGL __pkg_config_checked_OOIDGET_UI_GL)
        unset(${entry} CACHE)
    endforeach()
    pkg_check_modules(OOIDGET_UI_WAYLAND IMPORTED_TARGET "wayland-client>=${OOIDGET_UI_WAYLAND_MIN}" wayland-cursor xkbcommon)
    if(NOT OOIDGET_UI_WAYLAND_FOUND)
        pkg_check_modules(OOIDGET_UI_WAYLAND_ANY QUIET wayland-client)
        set(found "none")
        if(OOIDGET_UI_WAYLAND_ANY_FOUND)
            set(found "${OOIDGET_UI_WAYLAND_ANY_VERSION}")
        endif()
        message(FATAL_ERROR "ooidget-ui: wayland-client >= ${OOIDGET_UI_WAYLAND_MIN} (with wayland-cursor and xkbcommon) is required; pkg-config finds: ${found}. "
                "Point PKG_CONFIG_PATH at a newer copy's pkgconfig directory "
                "(PKG_CONFIG_PATH=<prefix>/lib/pkgconfig:<prefix>/share/pkgconfig) and configure again.")
    endif()
    # A window's frames on the graphics card: NanoVG on OpenGL ES 3 through EGL (compat/d2dshim_gl.cpp; compat/nanovg and its
    # GL backend, vendored: zlib), shown through wayland-egl; every other bitmap stays Cairo's. Without EGL, GLES 3 and
    # wayland-egl (a system with no Mesa yet) no GPU path is built (OOIDGET_UI_GL); OOIDGET_UI_GPU=0 at run time: none used.
    # Its wayland-egl needs wayland-client: CMake's lookup per module would take the first copy on the system's paths, so the
    # libraries are given from the Wayland check's own directory (the cache entries pkg_check_modules reads).
    pkg_get_variable(OOIDGET_UI_WAYLAND_LIBDIR wayland-client libdir)
    set(pkgcfg_lib_OOIDGET_UI_GL_wayland-client "${pkgcfg_lib_OOIDGET_UI_WAYLAND_wayland-client}" CACHE FILEPATH "wayland-client, as the Wayland check found it" FORCE)
    find_library(OOIDGET_UI_GL_WAYLAND_EGL wayland-egl HINTS "${OOIDGET_UI_WAYLAND_LIBDIR}" NO_DEFAULT_PATH)
    if(OOIDGET_UI_GL_WAYLAND_EGL)
        set(pkgcfg_lib_OOIDGET_UI_GL_wayland-egl "${OOIDGET_UI_GL_WAYLAND_EGL}" CACHE FILEPATH "wayland-egl, beside that wayland-client" FORCE)
    else()
        message(STATUS "ooidget-ui: no wayland-egl beside wayland-client (${OOIDGET_UI_WAYLAND_LIBDIR}) - the system's is linked")
    endif()
    pkg_check_modules(OOIDGET_UI_GL IMPORTED_TARGET egl glesv2 wayland-egl)
    if(OOIDGET_UI_GL_FOUND)
        target_sources(ooidget_canvas PRIVATE compat/d2dshim_gl.cpp compat/SceneGles.cpp compat/nanovg/nanovg.c compat/nanovg/nanovg_gles3.c)
        set_source_files_properties(compat/nanovg/nanovg.c compat/nanovg/nanovg_gles3.c PROPERTIES COMPILE_OPTIONS "-w;-fvisibility=hidden" COMPILE_DEFINITIONS NVG_NO_STB)   # (vendored: none of it exported by libooidget-ui)
        target_compile_definitions(ooidget_canvas PUBLIC OOIDGET_UI_GL=1)
        target_link_libraries(ooidget_canvas PUBLIC PkgConfig::OOIDGET_UI_GL)
    else()
        message(STATUS "ooidget-ui: no EGL / GLES 3 / wayland-egl - window frames on the CPU only")
    endif()
    # Win32's windows, messages and shell (compat/win32/win32ui.h) on Wayland (compat/win32ui_wayland.cpp: xdg-shell,
    # wlr-layer-shell - compat/win32/win32ui_wayland.h - xkbcommon keys) and POSIX (compat/win32ui_linux.cpp). The
    # protocols' code made by wayland-scanner: wayland-protocols', and wlr-layer-shell's, vendored (compat/wayland)
    pkg_get_variable(OOIDGET_UI_WAYLAND_PROTOCOLS wayland-protocols pkgdatadir)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
    # The session bus (libdbus): a window's menu on the desktop's global menu bar - com.canonical.dbusmenu
    # (compat/win32ui_appmenu.cpp) - and the desktop's file chooser, xdg-desktop-portal's (compat/win32ui_portal.cpp)
    pkg_check_modules(OOIDGET_UI_DBUS REQUIRED IMPORTED_TARGET dbus-1)
    add_library(ooidget_ui_win32ui ${OOIDGET_LIBRARY_KIND} compat/win32ui_wayland.cpp compat/win32ui_appmenu.cpp compat/win32ui_portal.cpp compat/win32ui_linux.cpp)
    foreach(xml stable/xdg-shell/xdg-shell.xml stable/viewporter/viewporter.xml unstable/xdg-decoration/xdg-decoration-unstable-v1.xml staging/fractional-scale/fractional-scale-v1.xml
                staging/cursor-shape/cursor-shape-v1.xml unstable/tablet/tablet-unstable-v2.xml unstable/pointer-constraints/pointer-constraints-unstable-v1.xml
                unstable/relative-pointer/relative-pointer-unstable-v1.xml unstable/text-input/text-input-unstable-v3.xml
                "${CMAKE_CURRENT_SOURCE_DIR}/compat/wayland/wlr-layer-shell-unstable-v1.xml")
        if(NOT IS_ABSOLUTE "${xml}")
            set(xml "${OOIDGET_UI_WAYLAND_PROTOCOLS}/${xml}")
        endif()
        get_filename_component(name "${xml}" NAME_WE)
        set(out "${CMAKE_CURRENT_BINARY_DIR}/wayland/${name}")
        add_custom_command(OUTPUT "${out}-client-protocol.h" "${out}-protocol.c" COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/wayland"
                           COMMAND "${WAYLAND_SCANNER}" client-header "${xml}" "${out}-client-protocol.h" COMMAND "${WAYLAND_SCANNER}" private-code "${xml}" "${out}-protocol.c" DEPENDS "${xml}" VERBATIM)
        target_sources(ooidget_ui_win32ui PRIVATE "${out}-client-protocol.h" "${out}-protocol.c")
    endforeach()
    target_include_directories(ooidget_ui_win32ui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/wayland")
    target_link_libraries(ooidget_ui_win32ui PUBLIC ooidget_canvas PkgConfig::OOIDGET_UI_WAYLAND PRIVATE PkgConfig::OOIDGET_UI_DBUS)
    if(NOT OOIDGET_SHARED)   # (shared, both are in libooidget-ui: OBJECT libraries take no cycle)
        target_link_libraries(ooidget_canvas PUBLIC ooidget_ui_win32ui)   # (the canvas's own Win32 calls - text, clipboard, dialogs: GNU ld wants them after it)
    endif()
    # the native view the canvas draws into (platform/View.h): a window of win32ui's
    target_sources(ooidget_canvas PRIVATE platform/linux/View.cpp)
    target_include_directories(ooidget_canvas PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/platform")
else()
    message(FATAL_ERROR "ooidget-ui: no drawing backend for this platform yet (compat/win32/d2dshim.h wants one)")
endif()
# The toolkit: immediate-mode widgets, the module grid, the piano roll, the bench, the window chrome, dialogs, the text
# field, crash reports and file drops - C++ drawn on the canvas, none of it Ooidget components
add_library(ooidget_toolkit ${OOIDGET_LIBRARY_KIND} Widgets.cpp Roll.cpp Grid.cpp Bench.cpp Chrome.cpp Dialogs.cpp TextField.cpp CrashReports.cpp FileDrop.cpp)
target_link_libraries(ooidget_toolkit PUBLIC ooidget_canvas)
add_library(ooidget_ui INTERFACE)   # (the canvas and the toolkit by the name they had as one)
target_link_libraries(ooidget_ui INTERFACE ooidget_canvas ooidget_toolkit)
include(FetchContent)
# The spec's core (ooidget-core, beside this checkout): the headless core, glyph ink, plugins and the C API. A Skia frame's
# own HarfBuzz is given to it first (ooidget_harfbuzz): never two in one program.
set(SKIA_DIR "" CACHE PATH "a Skia checkout with out/native/skia.lib built")
option(OOIDGET_UI_SKIA_FRAME "The Canvas's frame drawn by Skia (SKIA_DIR/out/frame)" OFF)
foreach(hb "${SKIA_DIR}/out/frame/harfbuzz.lib" "${SKIA_DIR}/out/frame/libharfbuzz.a")
    if(OOIDGET_UI_SKIA_FRAME AND SKIA_DIR AND EXISTS "${hb}" AND NOT TARGET ooidget_harfbuzz)
        add_library(ooidget_harfbuzz INTERFACE)
        target_link_libraries(ooidget_harfbuzz INTERFACE "${hb}")
        target_include_directories(ooidget_harfbuzz INTERFACE "${SKIA_DIR}/third_party/externals/harfbuzz/src")
    endif()
endforeach()
option(OOIDGET_UI_SCRIPT "Build the core and its widget scripts (QuickJS)" ${PROJECT_IS_TOP_LEVEL})
if(NOT TARGET ooidget_glyphink)
    set(OOIDGET_CORE_SCRIPT ${OOIDGET_UI_SCRIPT} CACHE BOOL "" FORCE)
    set(OOIDGET_CORE_TESTS ${PROJECT_IS_TOP_LEVEL} CACHE BOOL "" FORCE)   # (built on its own: the core's tests with its own)
    add_subdirectory("${OOIDGET_CORE_DIR}" "${CMAKE_BINARY_DIR}/ooidget-core")
endif()
target_link_libraries(ooidget_canvas PUBLIC ooidget_glyphink PRIVATE ooidget_harfbuzz)
if(NOT WIN32)   # (Windows does not compile NanoSVG, which uses the core's header-only colour parser)
    target_link_libraries(ooidget_canvas PRIVATE nlohmann_json::nlohmann_json)
endif()
# An app's resources: ooidget_ui_resources(<target> <file.rc>) - the .rc compiled on Windows; elsewhere its ICON and RCDATA
# files built in as data (an assembler .incbin each), found by FindResourceW as on Windows.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/OoidgetResources.cmake")

# Widget behaviour scripts (WidgetScript.h): QuickJS (quickjs-ng, builds with MSVC), opt-in - a project that doesn't set
# OOIDGET_UI_SCRIPT neither fetches nor links it (an app without scripts stays its size). Link `ooidget_ui_script` to use it.
# An extension: a waveform's data, nothing of Canvas; core links nothing of it. Off when embedded unless asked for.
option(OOIDGET_UI_WAVEFORM "Build ooidget_ui_waveform (extensions/waveform)" ${PROJECT_IS_TOP_LEVEL})
if(OOIDGET_UI_WAVEFORM)
    add_library(ooidget_ui_waveform ${OOIDGET_LIBRARY_KIND} extensions/waveform/Peaks.cpp)
    target_include_directories(ooidget_ui_waveform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_features(ooidget_ui_waveform PUBLIC cxx_std_20)
endif()
if(OOIDGET_UI_SCRIPT)
    add_library(ooidget_ui_script INTERFACE)
    target_link_libraries(ooidget_ui_script INTERFACE ooidget_canvas ooidget_core)
    # Widget components (OoidgetHost.h): a component's state and behaviour, its layers other components - interactive
    # parts defined as data, drawn here and on the web alike. Needs nlohmann/json (the project's: the baker brings it)
    add_library(ooidget_host ${OOIDGET_LIBRARY_KIND} OoidgetHost.cpp Paint.cpp)
    if(NOT TARGET ooidget_fields)   # (procedural fields - fill effects with a field: here, unless the baker added them first)
        add_subdirectory(fields)
    endif()
    target_link_libraries(ooidget_host PUBLIC ooidget_canvas ooidget_ui_script ooidget_fields nlohmann_json::nlohmann_json)
    add_library(ooidget_ui_widgets INTERFACE)   # (the host and the toolkit by the name they had as one)
    target_link_libraries(ooidget_ui_widgets INTERFACE ooidget_host ooidget_toolkit)
    if(MSVC)
        target_compile_options(ooidget_host PRIVATE /utf-8)
    endif()
    # The chrome kit (kit/Kit.h): the window's header and caption buttons, toolbars, buttons, the stepper, a menu and the
    # status bar as Ooidget components (kit/build.mjs makes kit/chrome.kit.json and its built-in copy, KitBundle.inc)
    add_library(ooidget_ui_kit ${OOIDGET_LIBRARY_KIND} kit/Kit.cpp)
    target_include_directories(ooidget_ui_kit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/kit")
    target_link_libraries(ooidget_ui_kit PUBLIC ooidget_host ooidget_toolkit)
    if(TARGET ooidget_ui_win32ui)   # (macOS: apply's window commands through win32ui)
        target_link_libraries(ooidget_ui_kit PUBLIC ooidget_ui_win32ui)
    endif()
    if(MSVC)
        target_compile_options(ooidget_ui_kit PRIVATE /utf-8 /bigobj)
    endif()
    # Painters on Skia (PaintSkia.h): the CPU raster CanvasKit runs on the web - the same pixels there. A Skia built at
    # SKIA_DIR (out/native/skia.lib: tools/skia-spike/build.sh native - Release, /MD); off: painters on the Canvas
    option(OOIDGET_UI_SKIA "Painters drawn on Skia (SKIA_DIR)" OFF)
    set(SKIA_DIR "" CACHE PATH "a Skia checkout with out/native/skia.lib built")
    # SVG layers on Skia's SVG module (SvgSkia.h): masks, patterns, images, <use> as the browser draws them. A Skia with
    # it at SKIA_DIR/out/svg (tools/skia-spike/build.sh svg); without it, the Canvas's own SVG
    option(OOIDGET_UI_SKIA_SVG "SVG layers drawn by Skia's SVG module (SKIA_DIR/out/svg)" ON)
    set(OOIDGET_UI_SKIA_LIBS "${SKIA_DIR}/out/native")
    if(WIN32)   # (Skia's libraries and what they draw through: .lib and Windows' DLLs; .a and CoreText/CoreGraphics on Apple)
        set(OOIDGET_UI_SKIA_PRE "")
        set(OOIDGET_UI_SKIA_EXT ".lib")
        set(OOIDGET_UI_SKIA_SYS user32 gdi32 ole32 dwrite fontsub usp10 opengl32 windowscodecs)
    else()
        set(OOIDGET_UI_SKIA_PRE "lib")
        set(OOIDGET_UI_SKIA_EXT ".a")
        set(OOIDGET_UI_SKIA_SYS "-framework CoreText" "-framework CoreGraphics" "-framework CoreFoundation" "-framework ImageIO")
    endif()
    # The Canvas's frame drawn by Skia (CanvasSkia.h): a Skia with HarfBuzz and ICU - text shaped as Chrome shapes it - at
    # SKIA_DIR/out/frame; it serves the SVG layers and painters too. Off, or not built: Direct2D's frame (CanvasSkiaNone.cpp)
    option(OOIDGET_UI_SKIA_FRAME "The Canvas's frame drawn by Skia (SKIA_DIR/out/frame)" OFF)
    set(OOIDGET_UI_SKIA_FRAME_ON OFF)
    if(OOIDGET_UI_SKIA_FRAME AND EXISTS "${SKIA_DIR}/out/frame/${OOIDGET_UI_SKIA_PRE}skunicode_icu${OOIDGET_UI_SKIA_EXT}")
        set(OOIDGET_UI_SKIA_FRAME_ON ON)
    endif()
    if(OOIDGET_UI_SKIA_FRAME_ON)   # (the frame is the host's, with the Skia it links: a program with it links the host)
        target_sources(ooidget_host PRIVATE CanvasSkia.cpp)
        target_include_directories(ooidget_host PRIVATE "${SKIA_DIR}")
    else()
        target_sources(ooidget_canvas PRIVATE CanvasSkiaNone.cpp)   # (no Skia frame: the canvas draws its own)
    endif()
    if(OOIDGET_UI_SKIA_SVG AND (OOIDGET_UI_SKIA_FRAME_ON OR EXISTS "${SKIA_DIR}/out/svg/${OOIDGET_UI_SKIA_PRE}svg${OOIDGET_UI_SKIA_EXT}"))
        set(OOIDGET_UI_SKIA_LIBS "${SKIA_DIR}/out/svg")   # (one Skia for both: the SVG build's, painters' too)
        if(OOIDGET_UI_SKIA_FRAME_ON)
            set(OOIDGET_UI_SKIA_LIBS "${SKIA_DIR}/out/frame")   # (the frame's: SVG, painters and the frame, one Skia)
        endif()
        target_sources(ooidget_host PRIVATE SvgSkia.cpp)
        if(NOT MSVC)   # (Skia is built without RTTI: its classes derived here have no typeinfo to link)
            set_source_files_properties(SvgSkia.cpp PROPERTIES COMPILE_OPTIONS -fno-rtti)
        endif()
        target_include_directories(ooidget_host PRIVATE "${SKIA_DIR}")
        set(OOIDGET_UI_SKIA_LIST svg skshaper skresources skia expat libpng zlib wuffs skcms)
        if(OOIDGET_UI_SKIA_FRAME_ON)
            list(APPEND OOIDGET_UI_SKIA_LIST skunicode_icu skunicode_core harfbuzz icu icu_bidi)
        endif()
        set(skia_libraries "")
        foreach(l ${OOIDGET_UI_SKIA_LIST})
            if(NOT EXISTS "${OOIDGET_UI_SKIA_LIBS}/${OOIDGET_UI_SKIA_PRE}${l}${OOIDGET_UI_SKIA_EXT}")
                continue()   # (a library this build of Skia has not: linked when it has)
            endif()
            string(REGEX REPLACE "^liblib" "lib" n "${OOIDGET_UI_SKIA_PRE}${l}")
            list(APPEND skia_libraries "${OOIDGET_UI_SKIA_LIBS}/${n}${OOIDGET_UI_SKIA_EXT}")
        endforeach()
        target_link_libraries(ooidget_host PUBLIC ${skia_libraries} ${OOIDGET_UI_SKIA_SYS})
        foreach(l raw_ptr allocator_base allocator_core)   # (a clang-cl Skia's partition_alloc - raw_ptr's checks; MSVC's has none)
            if(EXISTS "${OOIDGET_UI_SKIA_LIBS}/${l}.lib")
                target_link_libraries(ooidget_host PUBLIC "${OOIDGET_UI_SKIA_LIBS}/${l}.lib" winmm)
            endif()
        endforeach()
    else()
        target_sources(ooidget_host PRIVATE SvgSkiaNone.cpp)
    endif()
    if(OOIDGET_UI_SKIA AND EXISTS "${OOIDGET_UI_SKIA_LIBS}/${OOIDGET_UI_SKIA_PRE}skia${OOIDGET_UI_SKIA_EXT}")
        target_sources(ooidget_host PRIVATE PaintSkia.cpp)
        target_include_directories(ooidget_host PRIVATE "${SKIA_DIR}")
        target_link_libraries(ooidget_host PUBLIC "${OOIDGET_UI_SKIA_LIBS}/${OOIDGET_UI_SKIA_PRE}skia${OOIDGET_UI_SKIA_EXT}" ${OOIDGET_UI_SKIA_SYS})
    else()
        target_sources(ooidget_host PRIVATE PaintSkiaNone.cpp)
    endif()
else()
    target_sources(ooidget_canvas PRIVATE CanvasSkiaNone.cpp)   # (no Skia frame without the scripts' block: the canvas's own)
endif()
if(MSVC)
    target_compile_options(ooidget_canvas PRIVATE /W4 /utf-8)
    target_compile_options(ooidget_toolkit PRIVATE /W4 /utf-8)
endif()

# Shared: the libraries above as one, libooidget-ui.so.0 (on libooidget-core.so.0), and the framework's part of it - the
# library, the headers (the canvas's and widgets', compat/win32's stand-ins, the platform's view, the kit's, the fields',
# the extensions'; and the shell's main(), compiled into each app) and the CMake package (Ooidget::ui, Ooidget::shell,
# ooidget_ui_resources)
if(OOIDGET_SHARED)
    set(components ooidget_canvas ooidget_toolkit ooidget_ui_win32ui)
    foreach(component ooidget_host ooidget_ui_kit ooidget_fields ooidget_ui_waveform)
        if(TARGET ${component})
            list(APPEND components ${component})
        endif()
    endforeach()
    ooidget_shared_library(ooidget_ui_shared ooidget-ui ${components})
    foreach(name ooidget_ui ooidget_ui_widgets)   # (the old names: the library too)
        if(TARGET ${name})
            set_property(TARGET ${name} PROPERTY OOIDGET_SHARED_LIBRARY ooidget_ui_shared)
        endif()
    endforeach()
    target_link_libraries(ooidget_ui_shared PUBLIC Ooidget::core)
    ooidget_install_headers(ooidget-native "${CMAKE_CURRENT_SOURCE_DIR}" *.h compat/win32/*.h compat/win32/wrl/*.h platform/*.h kit/*.h fields/*.h extensions/*/*.h compat/win32main.cpp)
    ooidget_install_package(ooidget_ui_shared Ui "ooidget-native;ooidget-native/compat/win32;ooidget-native/platform;ooidget-native/kit;ooidget-native/fields" Ooidget::core)
    install(FILES cmake/OoidgetResources.cmake DESTINATION "${OOIDGET_PACKAGE_DIR}" COMPONENT Ooidget)
endif()
# An app's Win32 shell, on any platform (ooidget_ui_shell): windows and messages, sockets (winsock2.h), the process
# (psapi.h) - Windows' own libraries there, compat/win32's stand-ins (win32ui) elsewhere.
add_library(ooidget_ui_shell INTERFACE)
if(WIN32)
    target_link_libraries(ooidget_ui_shell INTERFACE ooidget_ui psapi ws2_32)
elseif(APPLE)
    target_link_libraries(ooidget_ui_shell INTERFACE ooidget_ui_win32ui)
    target_sources(ooidget_ui_shell INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/compat/win32main.cpp")   # (main(), into wWinMain)
elseif(UNIX)
    ooidget_link_libraries(ooidget_ui_shell INTERFACE ooidget_ui_win32ui)
    target_sources(ooidget_ui_shell INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/compat/win32main.cpp")
endif()
add_library(Ooidget::shell ALIAS ooidget_ui_shell)

# The widgets' tests (no window): built here when ooidget-native is the top project; a project with Catch2 can add
# OOIDGET_UI_TEST_SOURCES to its own test program instead.
set(OOIDGET_UI_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tests/Widgets_test.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tests/Roll_test.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tests/TextField_test.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tests/CrashReports_test.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/tests/FileDrop_test.cpp" CACHE INTERNAL "")
if(OOIDGET_UI_WAVEFORM)   # (its tests with the widgets': an app that asks for the extension runs them too)
    set(OOIDGET_UI_TEST_SOURCES ${OOIDGET_UI_TEST_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/tests/WaveformPeaks_test.cpp" CACHE INTERNAL "")
endif()
set(OOIDGET_UI_MOTION_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tests/Motion_test.cpp" CACHE INTERNAL "")   # (with the widgets' library: Motion.cpp)   # (the fields' own: OOIDGET_FIELDS_TEST_SOURCES - with their library)
if(PROJECT_IS_TOP_LEVEL)
    add_executable(ooidget_authored_midi_tests tests/AuthoredMidiQueue.cpp)
    target_include_directories(ooidget_authored_midi_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(ooidget_authored_midi_tests PRIVATE nlohmann_json::nlohmann_json)
    include(FetchContent)
    FetchContent_Declare(Catch2 GIT_REPOSITORY https://github.com/catchorg/Catch2.git GIT_TAG v3.5.4)
    FetchContent_MakeAvailable(Catch2)
    add_executable(ooidget_ui_tests ${OOIDGET_UI_TEST_SOURCES} ${OOIDGET_FIELDS_TEST_SOURCES} $<$<TARGET_EXISTS:ooidget_ui_widgets>:${OOIDGET_UI_MOTION_TEST_SOURCES}> tests/Tokens_test.cpp tests/WheelDeltas_test.cpp tests/Assets_stub.cpp tests/NoDialogs.cpp)
    if(TARGET ooidget_ui_waveform)
        ooidget_link_libraries(ooidget_ui_tests PRIVATE ooidget_ui_waveform)
    endif()
    ooidget_link_libraries(ooidget_ui_tests PRIVATE ooidget_ui Catch2::Catch2WithMain)
    if(TARGET ooidget_ui_win32ui)   # (macOS: TextField's clipboard through win32ui)
        ooidget_link_libraries(ooidget_ui_tests PRIVATE ooidget_ui_win32ui)
    endif()
    if(UNIX AND NOT APPLE)   # (Linux's file dialogs against a stand-in for the desktop's file chooser, on the session bus)
        target_sources(ooidget_ui_tests PRIVATE tests/FileChooser_test.cpp tests/KeysymVk_test.cpp)   # (and its keys: xkb's symbols as virtual keys)
        target_link_libraries(ooidget_ui_tests PRIVATE PkgConfig::OOIDGET_UI_DBUS)
        # (the installed fonts followed while the app runs: a program of its own, its fontconfig set before any lookup)
        add_executable(ooidget_font_reload_tests tests/FontReload_test.cpp tests/Assets_stub.cpp tests/NoDialogs.cpp)
        ooidget_link_libraries(ooidget_font_reload_tests PRIVATE ooidget_ui Catch2::Catch2WithMain)
        target_compile_definitions(ooidget_font_reload_tests PRIVATE OOIDGET_TEST_FONTS="${CMAKE_CURRENT_SOURCE_DIR}/tests/fonts")
    endif()
    target_compile_definitions(ooidget_ui_tests PRIVATE OOIDGET_KIT_TESTS="${CMAKE_CURRENT_SOURCE_DIR}/tests")
    if(TARGET ooidget_ui_widgets)   # (motion's tests: the widgets' library)
        ooidget_link_libraries(ooidget_ui_tests PRIVATE ooidget_ui_widgets)
        target_compile_definitions(ooidget_ui_tests PRIVATE OOIDGET_UI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    if(TARGET ooidget_fields)   # (the procedural fields' tests: their library)
        ooidget_link_libraries(ooidget_ui_tests PRIVATE ooidget_fields)
    endif()
    if(MSVC)
        target_compile_options(ooidget_ui_tests PRIVATE /utf-8)
    endif()
    if(TARGET ooidget_ui_kit)   # (the kit against Chrome.cpp / Widgets.cpp, offscreen; and a window built from it)
        add_executable(ooidget_ui_kit_tests tests/Kit_test.cpp tests/TilePicker_test.cpp tests/Winui_test.cpp tests/Macos_test.cpp tests/Dialogs_test.cpp tests/Input_test.cpp tests/ExprProps_test.cpp tests/Parity_test.cpp tests/Golden_test.cpp tests/Shaper_test.cpp tests/FontText_test.cpp tests/Controls_test.cpp tests/BlackMultiply_test.cpp tests/Canvas_test.cpp tests/Assets_kit.cpp tests/NoDialogs.cpp)
        ooidget_link_libraries(ooidget_ui_kit_tests PRIVATE ooidget_ui_kit Catch2::Catch2WithMain)
        target_include_directories(ooidget_ui_kit_tests PRIVATE "${OOIDGET_CORE_DIR}/tests")   # (BenchPage.h: a page as the core frames it)
        # (the layers apart: a program of the canvas alone links with no toolkit, one of the host alone with no toolkit either)
        add_executable(ooidget_canvas_link tests/CanvasLink.cpp tests/Assets_stub.cpp)
        ooidget_link_libraries(ooidget_canvas_link PRIVATE ooidget_canvas)
        add_executable(ooidget_host_link tests/HostLink.cpp tests/Assets_stub.cpp)
        ooidget_link_libraries(ooidget_host_link PRIVATE ooidget_host)
        add_executable(ooidget_ui_relight_link tests/RelightLink.cpp)   # (a relight pass registered by a program with no canvas: linked, it passes)
        ooidget_link_libraries(ooidget_ui_relight_link PRIVATE ooidget_canvas)
        if(OOIDGET_SHARED)   # (the whole canvas in libooidget-ui: the assets it reads, a program's own, given empty)
            target_sources(ooidget_ui_relight_link PRIVATE tests/Assets_stub.cpp)
        endif()
        add_executable(ooidget_ui_kit_sample WIN32 kit/sample/KitSample.cpp tests/Assets_kit.cpp)
        ooidget_link_libraries(ooidget_ui_kit_sample PRIVATE ooidget_ui_kit)
        target_compile_definitions(ooidget_ui_kit_tests PRIVATE OOIDGET_KIT_FONT="${CMAKE_CURRENT_SOURCE_DIR}/kit/fonts/InterVariable.ttf" OOIDGET_CORE_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}" OOIDGET_SPEC_CORE="${OOIDGET_CORE_DIR}")
        target_compile_definitions(ooidget_ui_kit_sample PRIVATE OOIDGET_KIT_FONT="${CMAKE_CURRENT_SOURCE_DIR}/kit/fonts/InterVariable.ttf")
        if(UNIX AND NOT APPLE)   # (Linux's window layer, checked by hand or by a script on a compositor: a window, or a layer-shell bar)
            add_executable(ooidget_ui_wayland_window tests/WaylandWindow.cpp tests/Assets_kit.cpp)
            ooidget_link_libraries(ooidget_ui_wayland_window PRIVATE ooidget_ui_kit)
            target_compile_definitions(ooidget_ui_wayland_window PRIVATE OOIDGET_KIT_FONT="${CMAKE_CURRENT_SOURCE_DIR}/kit/fonts/InterVariable.ttf")
            # (the GPU path: frames on the card against Cairo's - skipped with no GPU)
            target_sources(ooidget_ui_kit_tests PRIVATE tests/GpuFrame_test.cpp)
        endif()
        if(MSVC)
            target_compile_options(ooidget_ui_kit_tests PRIVATE /utf-8)
            target_compile_options(ooidget_ui_kit_sample PRIVATE /utf-8)
        endif()
    endif()
endif()

# CTest, built on its own (ctest -C Release): its test programs, and the code's own checks (tests/analysis.cmake) -
# the C++ formatted, and no more functions over lizard's complexity limits than tests/complexity.baseline (a ratchet:
# lowered when one is split)
if(PROJECT_IS_TOP_LEVEL)
    enable_testing()
    if(TARGET ooidget_ui_tests)
        add_test(NAME ooidget_ui_tests COMMAND ooidget_ui_tests WORKING_DIRECTORY "$<TARGET_FILE_DIR:ooidget_ui_tests>")
        add_test(NAME ooidget_authored_midi_tests COMMAND ooidget_authored_midi_tests WORKING_DIRECTORY "$<TARGET_FILE_DIR:ooidget_authored_midi_tests>")
    endif()
    if(TARGET ooidget_font_reload_tests)
        add_test(NAME ooidget_font_reload_tests COMMAND ooidget_font_reload_tests)
    endif()
    foreach(link ooidget_canvas_link ooidget_host_link)
        if(TARGET ${link})
            add_test(NAME ${link} COMMAND ${link})
        endif()
    endforeach()
    if(TARGET ooidget_ui_kit_tests)
        add_test(NAME ooidget_ui_kit_tests COMMAND ooidget_ui_kit_tests WORKING_DIRECTORY "$<TARGET_FILE_DIR:ooidget_ui_kit_tests>")
    endif()
    foreach(check format complexity)
        add_test(NAME ooidget_ui_${check}_check COMMAND "${CMAKE_COMMAND}" "-DCHECK=${check}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/analysis.cmake")
        set_tests_properties(ooidget_ui_${check}_check PROPERTIES TIMEOUT 900)
    endforeach()
endif()

# Cortex definitions and strict-comparison invariants need no display server.
if(PROJECT_IS_TOP_LEVEL)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME ooidget_cortex_pipeline
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s ooidget-cortex/tests -v)
    set_tests_properties(ooidget_cortex_pipeline PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" TIMEOUT 30)
endif()

# Clinical fidelity is deliberately opt-in: normal unit/analysis tests stay usable
# while native reconstruction is incomplete. Run with -DOOIDGET_FIDELITY_TESTS=ON,
# then ctest -L fidelity; absent captures remain hard failures.
option(OOIDGET_FIDELITY_TESTS "Register the complete native fidelity gate" OFF)
set(OOIDGET_FIDELITY_CASES "${CMAKE_CURRENT_BINARY_DIR}/fidelity-cases" CACHE PATH
    "Directory containing the paired captures and matrix.json")
set(OOIDGET_FIDELITY_PROFILE "full" CACHE STRING "Native fidelity coverage profile: full or round3")
set_property(CACHE OOIDGET_FIDELITY_PROFILE PROPERTY STRINGS full round3)
if(PROJECT_IS_TOP_LEVEL AND OOIDGET_FIDELITY_TESTS)
    add_test(NAME ooidget_redmond_fidelity
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/ooidget-cortex/tools/gate.py"
                "${OOIDGET_FIDELITY_CASES}" --profile "${OOIDGET_FIDELITY_PROFILE}")
    set_tests_properties(ooidget_redmond_fidelity PROPERTIES LABELS fidelity TIMEOUT 300)
    if(TARGET ooidget_ui_kit_tests)
        add_test(NAME ooidget_redmond_behavior_fidelity
                 COMMAND ooidget_ui_kit_tests "[.fidelity-behavior]")
        set_tests_properties(ooidget_redmond_behavior_fidelity PROPERTIES LABELS fidelity TIMEOUT 30)
    endif()
endif()
