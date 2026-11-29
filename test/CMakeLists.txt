# ESCapade C11 tests.
# All tests use the header-only framework in `test_framework.h`. Each test
# file's translation unit registers its tests at static-init time; the main
# entry point is in `test_main.c`.

set(ESC_TEST_SOURCES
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
