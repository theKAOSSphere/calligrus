# TeX math engine (included from CMakeLists.txt).
#
# src/texmath/ is a C++ TeX math engine: parser, symbol tables, TeX layout, rasterizer, plus a small
# OpenType reader (font.cpp, cff.cpp) and a port of the tiny-skia rasterizer paths it uses (canvas.cpp).
set(TEXMATH_SOURCES
    ${CMAKE_SOURCE_DIR}/src/texmath/texmath.cpp
    ${CMAKE_SOURCE_DIR}/src/texmath/parse.cpp
    ${CMAKE_SOURCE_DIR}/src/texmath/macros.cpp
    ${CMAKE_SOURCE_DIR}/src/texmath/symbols.cpp
    ${CMAKE_SOURCE_DIR}/src/texmath/layout.cpp
    ${CMAKE_SOURCE_DIR}/src/texmath/raster.cpp
    ${CMAKE_SOURCE_DIR}/src/texmath/font.cpp
    ${CMAKE_SOURCE_DIR}/src/texmath/cff.cpp
    ${CMAKE_SOURCE_DIR}/src/texmath/canvas.cpp
)
target_sources(calligrus PRIVATE ${TEXMATH_SOURCES})

if(NOT CALLIGRUS_ANDROID_APP)  # (the tests are for desktop builds)
# Corpus, fuzz and abuse checks for the C++ engine.
# Console only, no window.
add_executable(calligrus-texmath-test src/texmath/texmath_test.cpp ${TEXMATH_SOURCES})
if(MSVC)
    target_compile_options(calligrus-texmath-test PRIVATE /utf-8 /W4 /permissive-)
endif()
# The test loads the math font from <exe dir>/assets/fonts, like the app.
add_custom_command(TARGET calligrus-texmath-test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:calligrus-texmath-test>/assets/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/assets/fonts/latinmodern-math.otf
            $<TARGET_FILE_DIR:calligrus-texmath-test>/assets/fonts/latinmodern-math.otf)

# Generate only the maths font for the standalone executable and its test.
set(TEXCLI_FONT_SOURCE ${CMAKE_BINARY_DIR}/texcli_math_font.cpp)
add_custom_command(OUTPUT ${TEXCLI_FONT_SOURCE}
    COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_SOURCE_DIR}/assets/fonts/latinmodern-math.otf
            -DOUT=${TEXCLI_FONT_SOURCE} -DSYMBOL=texcli_math_font -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${CMAKE_SOURCE_DIR}/assets/fonts/latinmodern-math.otf ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Embedding standalone TeX maths font" VERBATIM)
add_library(calligrus-tex-font OBJECT ${TEXCLI_FONT_SOURCE})

set(LATEX_SOURCES
    ${CMAKE_SOURCE_DIR}/src/latex/preamble.cpp
    ${CMAKE_SOURCE_DIR}/src/latex/text_font.cpp
    ${CMAKE_SOURCE_DIR}/src/latex/text_reader.cpp
    ${CMAKE_SOURCE_DIR}/src/latex/text_draw.cpp
    ${CMAKE_SOURCE_DIR}/src/latex/table.cpp
    ${CMAKE_SOURCE_DIR}/src/latex/algorithm.cpp
    ${CMAKE_SOURCE_DIR}/src/latex/render.cpp
)

# calligrus-tex: the standalone TeX maths renderer (SVG/PNG, math-preview protocol). No window, no GL.
add_executable(calligrus-tex src/texcli/main.cpp src/texcli/svg.cpp ${TEXMATH_SOURCES} ${LATEX_SOURCES})
target_include_directories(calligrus-tex PRIVATE ${Stb_INCLUDE_DIR})
target_compile_definitions(calligrus-tex PRIVATE CALLIGRUS_VERSION="${PROJECT_VERSION}" _CRT_SECURE_NO_WARNINGS)
target_link_libraries(calligrus-tex PRIVATE calligrus-tex-font)
if(MSVC)
    target_compile_options(calligrus-tex PRIVATE /utf-8 /W4 /permissive-)
endif()
add_executable(calligrus-tex-test src/texcli/test.cpp src/texcli/svg.cpp ${TEXMATH_SOURCES} ${LATEX_SOURCES})
target_include_directories(calligrus-tex-test PRIVATE ${Stb_INCLUDE_DIR})
target_compile_definitions(calligrus-tex-test PRIVATE CALLIGRUS_VERSION="${PROJECT_VERSION}"
    TEXCLI_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}" _CRT_SECURE_NO_WARNINGS)
target_link_libraries(calligrus-tex-test PRIVATE calligrus-tex-font)
if(MSVC)
    target_compile_options(calligrus-tex-test PRIVATE /utf-8 /W4 /permissive-)
endif()
add_dependencies(calligrus-tex-test calligrus-tex)
endif()
