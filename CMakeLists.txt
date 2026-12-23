# calligrus: a small native Markdown viewer (Dear ImGui + GLFW + OpenGL 3, md4c parser).
#
# Dependencies are downloaded and built by CMake itself (FetchContent, see cmake/deps.cmake): a plain
#   cmake -S . -B build && cmake --build build --config Release
# is all it takes. Pass -DCALLIGRUS_USE_SYSTEM_LIBS=ON to use the system's libraries instead.
cmake_minimum_required(VERSION 3.21)

# Single-file exe on Windows: every library is linked in statically, and so is the C/C++ runtime (/MT instead of
# /MD), so calligrus.exe needs no DLLs next to it. Must be set before project(). (Ignored by other compilers.)
if(WIN32 AND NOT CALLIGRUS_USE_SYSTEM_LIBS)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

project(calligrus VERSION 0.9.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Which "Android" is this? CMake says ANDROID for two different things:
#   - the APK (android/, Gradle + the NDK toolchain): GameActivity window layer, OpenGL ES 3, touch UI. Gradle passes
#     -DCALLIGRUS_ANDROID_APP=ON; the NDK's ANDROID_ABI is the fallback. The C++ sources see it as the macro
#     CALLIGRUS_ANDROID_APP (never as __ANDROID__, which Termux's clang defines as well).
#   - Termux (a native CMake run on the device, CMAKE_SYSTEM_NAME Android, no NDK toolchain): an ordinary Linux / X11
#     desktop build over Bionic: GLFW, platform_linux.cpp, the runtime-loaded GL. CALLIGRUS_TERMUX is ON there.
# CALLIGRUS_LINUX_LIKE: the Linux desktop build (glibc Linux, or Termux).
if(ANDROID AND (CALLIGRUS_ANDROID_APP OR DEFINED ANDROID_ABI))
    set(CALLIGRUS_ANDROID_APP ON)
    add_compile_definitions(CALLIGRUS_ANDROID_APP)
else()
    set(CALLIGRUS_ANDROID_APP OFF)
endif()
if(ANDROID AND NOT CALLIGRUS_ANDROID_APP)
    set(CALLIGRUS_TERMUX ON)
else()
    set(CALLIGRUS_TERMUX OFF)
endif()
if(CALLIGRUS_TERMUX OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(CALLIGRUS_LINUX_LIKE ON)
else()
    set(CALLIGRUS_LINUX_LIKE OFF)
endif()

# Release builds: one section per function and per data object, and the linker drops every one that nothing
# uses (and folds identical ones), for our code and the downloaded libraries alike (these flags come before
# deps.cmake). MSVC: /Gy /Gw with /OPT:REF /OPT:ICF. GCC/Clang (Linux, Android; the NDK does this already):
# -ffunction-sections -fdata-sections with --gc-sections, and the symbols stripped (-s) on desktop (Android's
# Gradle build strips by itself). Nothing here changes what the program can do.
if(MSVC)
    string(APPEND CMAKE_C_FLAGS_RELEASE " /Gy /Gw")
    string(APPEND CMAKE_CXX_FLAGS_RELEASE " /Gy /Gw")
    string(APPEND CMAKE_EXE_LINKER_FLAGS_RELEASE " /OPT:REF /OPT:ICF")
else()
    string(APPEND CMAKE_C_FLAGS_RELEASE " -ffunction-sections -fdata-sections")
    string(APPEND CMAKE_CXX_FLAGS_RELEASE " -ffunction-sections -fdata-sections")
    if(NOT APPLE)
        string(APPEND CMAKE_EXE_LINKER_FLAGS_RELEASE " -Wl,--gc-sections")
        string(APPEND CMAKE_SHARED_LINKER_FLAGS_RELEASE " -Wl,--gc-sections")
        if(NOT CALLIGRUS_ANDROID_APP)
            string(APPEND CMAKE_EXE_LINKER_FLAGS_RELEASE " -s")
        endif()
    endif()
endif()

# Per-OS pieces: platform.cpp (Win32), platform_android.cpp (Android: the app is a shared library
# loaded by GameActivity, see cmake/android.cmake) or platform_linux.cpp, and the system libraries
# the small console tools need besides their own code.
if(WIN32)
    set(CALLIGRUS_PLATFORM_SRC src/platform.cpp)
    set(CALLIGRUS_PLATFORM_LIBS shell32 comdlg32 dwmapi advapi32)
elseif(CALLIGRUS_ANDROID_APP)
    set(CALLIGRUS_PLATFORM_SRC src/android/platform_android.cpp)
    set(CALLIGRUS_PLATFORM_LIBS "")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-unknown-pragmas>)  # MSVC-only `#pragma warning` lines
else()
    set(CALLIGRUS_PLATFORM_SRC src/platform_linux.cpp)
    set(CALLIGRUS_PLATFORM_LIBS "")
    find_package(Threads REQUIRED)
    link_libraries(Threads::Threads)
    # Portable Linux binary: the C++ runtime is linked in (only libc and libm stay dynamic; GLFW opens X11 / Wayland / EGL
    # itself, and the GL calls go through src/gl_funcs.h), so it runs on any distribution whose glibc is old enough.
    # (Before the targets are created: it applies to the ones made afterwards, tests included.)
    # (Not for Termux: its clang links libc++, and the program runs where it was built.)
    if(NOT APPLE AND NOT CALLIGRUS_TERMUX)
        add_link_options(-static-libstdc++ -static-libgcc)
    endif()
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-unknown-pragmas>)  # MSVC-only `#pragma warning` lines
endif()

# Third-party libraries (FetchContent, or the system's with CALLIGRUS_USE_SYSTEM_LIBS): imgui, md4c, glfw, stb,
# libwebp, toml++, HarfBuzz, zlib, FreeType.
include(cmake/deps.cmake)
if(WIN32)  # (Android: EGL and OpenGL ES come from the NDK. Linux: no GL library is linked, src/gl_funcs.h loads the calls)
    find_package(OpenGL REQUIRED)
endif()

# Shared data lives in this repository (themes, grammars, the spec's test files).
set(CALLIGRUS_DATA_DIR ${CMAKE_SOURCE_DIR})

# Embedded fonts, themes and demo document (library `calligrus-resources`).
include(cmake/resources.cmake)

set(CALLIGRUS_SOURCES
    src/main.cpp
    src/model.cpp
    src/org.cpp
    src/slides.cpp
    src/imagefilter.cpp
    src/marks.cpp
    src/pages.cpp
    src/sysfont.cpp
    src/fonts.cpp
    src/shaping.cpp
    src/prose_shaping.cpp
    src/shaped_draw.cpp
    src/font_index.cpp
    src/inline_layout.cpp
    src/text_capture.cpp
    src/render.cpp
    ${CALLIGRUS_PLATFORM_SRC}
    src/math.cpp
    src/images.cpp
    src/datauri.cpp
    src/gl_funcs.cpp
    src/gl_mask.cpp
    src/select.cpp
    src/find.cpp
    src/navigation.cpp
    src/tabs.cpp
    src/config.cpp
    src/userdir.cpp
    src/theme.cpp
    src/syntax_entries.cpp
    src/settings.cpp
    src/file_picker.cpp
    src/debug_capture.cpp
    src/session.cpp
    src/script.cpp
    src/editor.cpp
    src/pdf.cpp
    src/touch.cpp
)
if(CALLIGRUS_ANDROID_APP)
    # The app is a shared library that GameActivity loads (the Java side: android/).
    add_library(calligrus SHARED ${CALLIGRUS_SOURCES})
else()
    add_executable(calligrus ${CALLIGRUS_SOURCES})
endif()
if(WIN32)
    target_sources(calligrus PRIVATE src/app.rc)  # exe icon + version info
endif()
target_include_directories(calligrus PRIVATE ${Stb_INCLUDE_DIR})
target_link_libraries(calligrus PRIVATE WebP::webp tomlplusplus::tomlplusplus harfbuzz::harfbuzz harfbuzz::harfbuzz-subset ZLIB::ZLIB Freetype::Freetype calligrus-resources)

target_link_libraries(calligrus PRIVATE
    imgui::imgui
    md4c::md4c
)
if(NOT CALLIGRUS_ANDROID_APP)
    target_link_libraries(calligrus PRIVATE glfw)
endif()
if(WIN32)
    target_link_libraries(calligrus PRIVATE OpenGL::GL)
endif()
if(WIN32)
    target_link_libraries(calligrus PRIVATE
        comdlg32   # GetOpenFileNameW (native "Open" dialog)
        shell32    # ShellExecuteW (open links in the browser), CommandLineToArgvW
        dwmapi     # dark title bar
    )
endif()

# The version shown by `calligrus --version` (keep the release tag in step).
target_compile_definitions(calligrus PRIVATE CALLIGRUS_VERSION="${PROJECT_VERSION}")

if(MSVC)
    # UTF-8 source/execution charset, warnings on.
    target_compile_options(calligrus PRIVATE /utf-8 /W4 /permissive-)
    # A GUI app: no console window, but keep the normal `int main()` entry point.
    set_target_properties(calligrus PROPERTIES WIN32_EXECUTABLE ON)
    target_link_options(calligrus PRIVATE /ENTRY:mainCRTStartup)
endif()

# The console tools and tests are for desktop builds only.
if(NOT CALLIGRUS_ANDROID_APP)

# Console tool that prints the parsed Block/Span tree (parser debugging, no window).
add_executable(calligrus-dump src/dump.cpp src/model.cpp src/org.cpp ${CALLIGRUS_PLATFORM_SRC})
target_link_libraries(calligrus-dump PRIVATE md4c::md4c ${CALLIGRUS_PLATFORM_LIBS})
if(MSVC)
    target_compile_options(calligrus-dump PRIVATE /utf-8 /W4 /permissive-)
endif()

# Front matter / footnote / callout preprocessing tests (console, no window).
add_executable(calligrus-model-test src/model_test.cpp src/model.cpp src/org.cpp src/slides.cpp src/imagefilter.cpp src/marks.cpp)
target_link_libraries(calligrus-model-test PRIVATE md4c::md4c)
if(MSVC)
    target_compile_options(calligrus-model-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Selection logic tests (console, no window):
add_executable(calligrus-select-test src/select_test.cpp src/select.cpp)
target_link_libraries(calligrus-select-test PRIVATE imgui::imgui)
if(MSVC)
    target_compile_options(calligrus-select-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Headless script-mode parser tests (console, no window).
add_executable(calligrus-script-test src/script_test.cpp src/script.cpp src/editor.cpp src/pdf.cpp src/pages.cpp)
target_include_directories(calligrus-script-test PRIVATE ${Stb_INCLUDE_DIR})
target_link_libraries(calligrus-script-test PRIVATE harfbuzz::harfbuzz harfbuzz::harfbuzz-subset ZLIB::ZLIB)
if(MSVC)
    target_compile_options(calligrus-script-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Editor protocol parser tests (console, no window).
add_executable(calligrus-editor-test src/editor_test.cpp src/editor.cpp)
if(MSVC)
    target_compile_options(calligrus-editor-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Input logic tests (console, no window): zoom steps, vim keys, heading jumps,
# middle-click autoscroll, find matching.
add_executable(calligrus-nav-test src/nav_test.cpp src/navigation.cpp src/find.cpp src/select.cpp)
target_link_libraries(calligrus-nav-test PRIVATE imgui::imgui)
if(MSVC)
    target_compile_options(calligrus-nav-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Tab order logic: moving, drop target, reopening closed tabs, the previous tab (console, no window).
add_executable(calligrus-tabs-test src/tabs_test.cpp src/tabs.cpp)
if(MSVC)
    target_compile_options(calligrus-tabs-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Folder access (Android, spec 35): relative paths, matching a document to a tree, the remembered trees (console, no window).
add_executable(calligrus-folder-test src/folder_access_test.cpp src/folder_access.cpp)
if(MSVC)
    target_compile_options(calligrus-folder-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Touch gestures (drag, tap, fling, pinch): synthetic finger events with timestamps (console, no window).
add_executable(calligrus-touch-test src/touch_test.cpp src/touch.cpp)
if(MSVC)
    target_compile_options(calligrus-touch-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Link / history / state-file tests (console, no window).
add_executable(calligrus-session-test src/session_test.cpp src/session.cpp src/userdir.cpp ${CALLIGRUS_PLATFORM_SRC})
target_link_libraries(calligrus-session-test PRIVATE tomlplusplus::tomlplusplus ${CALLIGRUS_PLATFORM_LIBS})
if(MSVC)
    target_compile_options(calligrus-session-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Config / writer / theme / syntax-lookup tests: runs every file of the shared
# test suite in spec/tests (console, no window).
add_executable(calligrus-config-test src/config_test.cpp src/config.cpp src/userdir.cpp src/theme.cpp src/syntax_entries.cpp)
target_link_libraries(calligrus-config-test PRIVATE imgui::imgui tomlplusplus::tomlplusplus calligrus-resources)
target_compile_definitions(calligrus-config-test PRIVATE
    CALLIGRUS_SPEC_TESTS_DIR="${CALLIGRUS_DATA_DIR}/spec/tests" CALLIGRUS_GRAMMARS_DIR="${CALLIGRUS_DATA_DIR}/grammars")
if(MSVC)
    target_compile_options(calligrus-config-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Fonts by family name (spec 8a): the shared fontpick-*.txt fixtures against the
# resolver, the resolve_fonts rules, and the real system-font scanner (console, no window).
add_executable(calligrus-fonts-test src/fonts_test.cpp src/font_index.cpp src/fonts.cpp src/shaping.cpp src/prose_shaping.cpp ${CALLIGRUS_PLATFORM_SRC})
target_link_libraries(calligrus-fonts-test PRIVATE harfbuzz::harfbuzz imgui::imgui calligrus-resources ${CALLIGRUS_PLATFORM_LIBS})
target_compile_definitions(calligrus-fonts-test PRIVATE CALLIGRUS_SPEC_TESTS_DIR="${CALLIGRUS_DATA_DIR}/spec/tests")
if(MSVC)
    target_compile_options(calligrus-fonts-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Text-sharpness tool: draws a line of text like the app, to a PNG (console, no
# window). Uses the embedded fonts.
add_executable(calligrus-glyphdump src/glyphdump.cpp src/fonts.cpp src/shaping.cpp src/prose_shaping.cpp src/prose_shaping.cpp ${CALLIGRUS_PLATFORM_SRC})
target_include_directories(calligrus-glyphdump PRIVATE ${Stb_INCLUDE_DIR})
target_link_libraries(calligrus-glyphdump PRIVATE harfbuzz::harfbuzz imgui::imgui calligrus-resources ${CALLIGRUS_PLATFORM_LIBS})
if(MSVC)
    target_compile_options(calligrus-glyphdump PRIVATE /utf-8 /W4 /permissive-)
endif()

add_executable(calligrus-datauri-test src/datauri_test.cpp src/datauri.cpp)
if(MSVC)
    target_compile_options(calligrus-datauri-test PRIVATE /utf-8 /W4 /permissive-)
endif()

endif()  # NOT CALLIGRUS_ANDROID_APP

if(NOT MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-unknown-pragmas>)  # MSVC-only `#pragma warning` lines
endif()

# Subsystems with their own build rules (sources added to `calligrus`, test tools).
include(cmake/highlight.cmake)  # syntax highlighting
include(cmake/texmath.cmake)    # TeX math engine
include(cmake/mermaid.cmake)    # pure C++ Mermaid renderer (work in progress, opt-in)

if(CALLIGRUS_ANDROID_APP)
    include(cmake/android.cmake)  # the Android shell: window, EGL, touch, JNI
endif()

# No post-build copying: fonts, themes and the demo are inside the exe
# (cmake/resources.cmake), so build\Release\calligrus.exe runs on its own.

if(NOT CALLIGRUS_ANDROID_APP)

# Page-break rules tests (console, no window):
add_executable(calligrus-pages-test src/pages_test.cpp src/pages.cpp)
if(MSVC)
    target_compile_options(calligrus-pages-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# System fonts for missing characters (spec 30): the choice logic on made-up faces, the cmap check on
# the bundled fonts, the document's characters (console, no window). Same cases as sysfont.rs.
add_executable(calligrus-sysfont-test src/sysfont_test.cpp src/sysfont.cpp src/font_index.cpp src/model.cpp src/org.cpp src/slides.cpp src/imagefilter.cpp src/marks.cpp ${CALLIGRUS_PLATFORM_SRC})
target_link_libraries(calligrus-sysfont-test PRIVATE md4c::md4c imgui::imgui calligrus-resources ${CALLIGRUS_PLATFORM_LIBS})
if(MSVC)
    target_compile_options(calligrus-sysfont-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Complex scripts in prose (spec 32): script runs, font choice, clusters, and real HarfBuzz shaping
# of Devanagari with the test font in spec/tests/fonts (console, no window).
add_executable(calligrus-prose-shaping-test src/prose_shaping_test.cpp src/prose_shaping.cpp)
target_link_libraries(calligrus-prose-shaping-test PRIVATE harfbuzz::harfbuzz)
target_compile_definitions(calligrus-prose-shaping-test PRIVATE CALLIGRUS_SPEC_TESTS_DIR="${CALLIGRUS_DATA_DIR}/spec/tests")
if(MSVC)
    target_compile_options(calligrus-prose-shaping-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# PDF writer (spec 33): CID fonts, subsetting, ToUnicode, predictor images; the bundled Plex font (console, no window).
add_executable(calligrus-pdf-test src/pdf_test.cpp src/pdf.cpp)
target_include_directories(calligrus-pdf-test PRIVATE ${Stb_INCLUDE_DIR})
target_link_libraries(calligrus-pdf-test PRIVATE harfbuzz::harfbuzz harfbuzz::harfbuzz-subset ZLIB::ZLIB calligrus-resources)
if(MSVC)
    target_compile_options(calligrus-pdf-test PRIVATE /utf-8 /W4 /permissive-)
endif()

# Built-in file picker model: directory listing, sorting, filtering, jump, parent path (console, no window).
add_executable(calligrus-filepicker-test src/file_picker_test.cpp src/file_picker.cpp)
target_link_libraries(calligrus-filepicker-test PRIVATE imgui::imgui)
if(MSVC)
    target_compile_options(calligrus-filepicker-test PRIVATE /utf-8 /W4 /permissive-)
endif()

endif()  # NOT CALLIGRUS_ANDROID_APP

# Linux install (`cmake --install build --component calligrus --prefix /usr/local`): the program, its desktop entry for
# application launchers (rofi's drun, the desktop menus), the icons and the editor plugins, plus calligrus-tex (the TeX renderer, when that
# target is configured). Only these, in the "calligrus" component: the fetched libraries bring install rules of their
# own (headers, static libraries), which are not wanted and are not in this component. The tests and tools are not
# installed.
if(CALLIGRUS_LINUX_LIKE)
    include(GNUInstallDirs)
    install(TARGETS calligrus RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT calligrus)
    if(TARGET calligrus-tex)
        install(TARGETS calligrus-tex RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT calligrus)
    endif()
    install(FILES assets/linux/calligrus.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT calligrus)
    install(FILES assets/icon/icon.svg RENAME calligrus.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps COMPONENT calligrus)
    install(FILES assets/icon/icon-256.png RENAME calligrus.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps COMPONENT calligrus)
    # The editor plugins, the whole folder as in the release archives (`calligrus --editors-dir` prints where).
    install(DIRECTORY editors/ DESTINATION ${CMAKE_INSTALL_DATADIR}/calligrus/editors COMPONENT calligrus)
endif()
