# ESCapade C11 tests.
# All tests use the header-only framework in `test_framework.h`. Each test
# file's translation unit registers its tests at static-init time; the main
# entry point is in `test_main.c`.

set(ESC_TEST_SOURCES
    test_reflow.c
    test_remote_merge.c
    test_release.c
    test_main.c
    test_buffer.c
    test_parser.c
    test_selection.c
    test_terminal.c
    test_renderer.c
)

add_executable(escapade_tests ${ESC_TEST_SOURCES})

set_target_properties(escapade_tests PROPERTIES
    C_STANDARD          11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS        OFF
)

target_include_directories(escapade_tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/src   # for internal.h when needed
)

target_link_libraries(escapade_tests PRIVATE escapade)

if(ESC_BUILD_GL_RENDERER)
    target_compile_definitions(escapade_tests PRIVATE ESC_HAVE_GL=1)
endif()

target_compile_options(escapade_tests PRIVATE
    $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:
        -Wall -Wextra -Wpedantic -Wshadow
    >
)

add_test(NAME escapade_tests COMMAND escapade_tests)

# Standalone perf smoke — built but NOT registered with ctest. Perf
# numbers are noisy under CI and we don't want them gating PRs. Invoke
# explicitly with `./build/test/escapade_perf_smoke`.
add_executable(escapade_perf_smoke perf_smoke.c)
set_target_properties(escapade_perf_smoke PROPERTIES
    C_STANDARD          11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS        OFF
)
target_link_libraries(escapade_perf_smoke PRIVATE escapade)
if(ESC_BUILD_FONTS)
    target_sources(escapade_tests PRIVATE test_font.c)
endif()
add_executable(escapade_facade_test test_facade.cpp)
target_link_libraries(escapade_facade_test PRIVATE escapade)
target_compile_options(escapade_facade_test PRIVATE -fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic -UNDEBUG)
add_test(NAME escapade_facade_test COMMAND escapade_facade_test)
if(ESC_FUZZ)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "ESC_FUZZ requires Clang libFuzzer")
    endif()
    foreach(_fuzz parser terminal)
        add_executable(${_fuzz}_fuzz fuzz/${_fuzz}_fuzz.c)
        target_link_libraries(${_fuzz}_fuzz PRIVATE escapade)
        target_compile_options(${_fuzz}_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
        target_link_options(${_fuzz}_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
    endforeach()
endif()
if(ESC_BUILD_GL_RENDERER AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(OpenGL REQUIRED)
    find_library(ESC_EGL_LIBRARY EGL)
    if(ESC_EGL_LIBRARY)
        add_executable(escapade_render_smoke render_smoke.c)
        target_compile_definitions(escapade_render_smoke PRIVATE ESC_HAVE_GL=1 ESC_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
        target_link_libraries(escapade_render_smoke PRIVATE escapade ${ESC_EGL_LIBRARY} OpenGL::GL)
        add_test(NAME native_render COMMAND escapade_render_smoke)
        set_tests_properties(native_render PROPERTIES SKIP_RETURN_CODE 77 ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1")
        if(EXISTS "/usr/share/glvnd/egl_vendor.d/50_mesa.json")
            set_property(TEST native_render APPEND PROPERTY ENVIRONMENT
                "__EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json")
        endif()
    endif()
endif()
target_compile_definitions(escapade_tests PRIVATE ESC_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_executable(escapade_workload_bench workload_bench.c)
target_include_directories(escapade_workload_bench PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(escapade_workload_bench PRIVATE escapade)
if(ESC_BUILD_FONTS)
    add_executable(esc_grid_glyph_test test_grid_glyph.c)
    target_include_directories(esc_grid_glyph_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(esc_grid_glyph_test PRIVATE escapade)
    add_test(NAME esc_grid_glyph COMMAND esc_grid_glyph_test)
    if(ESC_FONT_BACKEND STREQUAL "LITE" AND ESC_LITE_KB)
        add_executable(esc_kb_font_test test_kb_font.c)
        target_include_directories(esc_kb_font_test PRIVATE "${CMAKE_SOURCE_DIR}/src")
        target_link_libraries(esc_kb_font_test PRIVATE escapade)
        add_test(NAME esc_kb_font COMMAND esc_kb_font_test)
    endif()
endif()
