cmake_minimum_required(VERSION 3.16)
project(ESCapade
    VERSION   1.0.0
    LANGUAGES C CXX
)

set(ESC_VERSION_STRING "1.0.0-rc3")

# ---- Standards ------------------------------------------------------------
set(CMAKE_C_STANDARD              11)
set(CMAKE_C_STANDARD_REQUIRED     ON)
set(CMAKE_C_EXTENSIONS            OFF)
set(CMAKE_CXX_STANDARD            17)
set(CMAKE_CXX_STANDARD_REQUIRED   ON)
set(CMAKE_CXX_EXTENSIONS          OFF)

# Default visibility: hidden — public API uses ESC_API explicitly.
set(CMAKE_C_VISIBILITY_PRESET   hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- Options --------------------------------------------------------------
option(ESC_BUILD_EXAMPLES   "Build C example programs"          ON)
option(ESC_BUILD_CHX        "Build optional CHARADE-X frame source" OFF)
option(ESC_BUILD_TESTS      "Build the test suite"              OFF)
option(ESC_BUILD_IMGUI_DEMO "Build the GLFW + ImGui demo"       OFF)
option(ESC_BUILD_WASM       "Build Embind bindings + WASM core" OFF)
option(ESC_FETCH_SHADERS    "Fetch the ghostty-shaders pack"    OFF)
option(ESC_BUILD_FONTS "Build font rendering" ON)
set(ESC_FONT_BACKEND "FULL" CACHE STRING "Font backend: FULL (FreeType/HarfBuzz) or LITE (built-in fonts, stb)")
set_property(CACHE ESC_FONT_BACKEND PROPERTY STRINGS FULL LITE)
option(ESC_LITE_KB "Experimental isolated-grapheme KB shaping in LITE" OFF)
if(ESC_LITE_KB AND (NOT ESC_BUILD_FONTS OR NOT ESC_FONT_BACKEND STREQUAL "LITE"))
    message(FATAL_ERROR "ESC_LITE_KB requires the LITE font backend")
endif()
option(ESC_LITE_REGULAR_ONLY "Embed only the regular face in LITE (no distinct bold/italic glyphs)" OFF)
if(ESC_LITE_REGULAR_ONLY AND NOT ESC_FONT_BACKEND STREQUAL "LITE")
    message(FATAL_ERROR "ESC_LITE_REGULAR_ONLY requires ESC_FONT_BACKEND=LITE")
endif()
if(NOT ESC_FONT_BACKEND MATCHES "^(FULL|LITE)$")
    message(FATAL_ERROR "ESC_FONT_BACKEND must be FULL or LITE")
endif()
option(ESC_FUZZ             "Build libFuzzer harnesses"         OFF)
option(ESC_PROFILE          "Instrument core for gprof"         OFF)

if(EMSCRIPTEN)
    set(_default_gl OFF)
else()
    set(_default_gl ON)
endif()
option(ESC_BUILD_GL_RENDERER "Build the OpenGL 3.3 native renderer backend" ${_default_gl})

# suspenders.h is Linux-only (io_uring). Default ON when we're on Linux and
# building the ImGui demo; OFF everywhere else. macOS path stays on the
# blocking-socket reader thread until we add a kqueue backend to suspenders.h.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT EMSCRIPTEN)
    set(_default_suspenders ON)
else()
    set(_default_suspenders OFF)
endif()
option(ESC_USE_SUSPENDERS
    "Use suspenders.h coroutines + io_uring for the ImGui demo's network loop (Linux only)"
    ${_default_suspenders})

if(ESC_USE_SUSPENDERS AND NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    message(FATAL_ERROR
        "ESC_USE_SUSPENDERS=ON requires Linux (io_uring). "
        "Disable with -DESC_USE_SUSPENDERS=OFF on this platform.")
endif()

# ---- Dependencies ---------------------------------------------------------
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/FetchDependencies.cmake)

# ---- Subdirectories -------------------------------------------------------
add_subdirectory(src)

if(ESC_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(ESC_BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()

if(ESC_BUILD_CHX)
    option(ESC_CHX_TESTS "Build dependency-free bridge tests" ${ESC_BUILD_TESTS})
    add_subdirectory(extensions/charade_x)
    if(ESC_BUILD_FONTS AND ESC_BUILD_TESTS)
        add_executable(esc_chx_font_test test/test_chx_font.c)
        target_link_libraries(esc_chx_font_test PRIVATE escapade escapade_chx)
        add_test(NAME esc_chx_real_font COMMAND esc_chx_font_test)
    endif()
    install(TARGETS escapade_chx EXPORT ESCapadeTargets ARCHIVE DESTINATION lib)
    install(FILES extensions/charade_x/chx.v.glsl extensions/charade_x/chx.f.glsl
        extensions/charade_x/chx_retained.v.glsl DESTINATION share/ESCapade/shaders/charade_x)
endif()

if(ESC_BUILD_IMGUI_DEMO)
    add_subdirectory(apps/imgui_demo)
endif()

if(ESC_BUILD_WASM)
    if(NOT EMSCRIPTEN)
        message(FATAL_ERROR
            "ESC_BUILD_WASM=ON requires the Emscripten toolchain. "
            "Configure with -DCMAKE_TOOLCHAIN_FILE=cmake/EmscriptenToolchain.cmake")
    endif()
    add_subdirectory(bindings)
endif()

# ---- Headers + config -----------------------------------------------------
install(DIRECTORY include/ DESTINATION include)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/escapade_config.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/escapade_config.h"
)

include(CMakePackageConfigHelpers)
configure_package_config_file(cmake/ESCapadeConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/ESCapadeConfig.cmake"
    INSTALL_DESTINATION lib/cmake/ESCapade)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/ESCapadeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(EXPORT ESCapadeTargets NAMESPACE ESCapade:: DESTINATION lib/cmake/ESCapade)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ESCapadeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/ESCapadeConfigVersion.cmake" DESTINATION lib/cmake/ESCapade)
install(DIRECTORY licenses/ DESTINATION share/licenses/ESCapade)
install(FILES LICENSE DESTINATION share/licenses/ESCapade)
if(ESC_BUILD_FONTS AND ESC_EMBED_FONT_REGULAR)
    install(FILES "${ESC_EMBED_FONT_LICENSE}" DESTINATION share/licenses/ESCapade RENAME embedded-font-license.txt)
else()
    install(FILES assets/fonts/OFL.txt DESTINATION share/licenses/ESCapade RENAME ObelMono-OFL.txt)
endif()
