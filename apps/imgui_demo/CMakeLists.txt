# apps/imgui_demo/CMakeLists.txt
#
# The native GUI demo: GLFW window + OpenGL 3.3 core + Dear ImGui +
# ESCapade terminal + Telnetty-driven network session.
#
# Network backend selection:
#   - ESC_USE_SUSPENDERS=ON  (Linux default) → net_suspenders.c
#       (suspenders.h coroutines + io_uring + Telnetty)
#   - otherwise                   → net_thread.cpp
#       (std::thread + blocking POSIX socket + Telnetty)
#
# Both backends define TELNETTY_IMPLEMENTATION in exactly one TU; the
# other backend's TU does *not* link in the same build. The terminal
# widget and main.cpp are network-backend-agnostic — they only see net.h.

set(_imgui ${ESC_IMGUI_SOURCE_DIR})
if(NOT _imgui)
    message(FATAL_ERROR
        "ESC_IMGUI_SOURCE_DIR is empty — FetchDependencies.cmake must "
        "populate ImGui before this subdir is added.")
endif()

# Core ImGui + the GLFW/OpenGL3 backends. We compile these directly since
# upstream ships no CMakeLists.
set(IMGUI_SOURCES
    "${_imgui}/imgui.cpp"
    "${_imgui}/imgui_demo.cpp"
    "${_imgui}/imgui_draw.cpp"
    "${_imgui}/imgui_tables.cpp"
    "${_imgui}/imgui_widgets.cpp"
    "${_imgui}/backends/imgui_impl_glfw.cpp"
    "${_imgui}/backends/imgui_impl_opengl3.cpp"
)

add_executable(escapade_demo
    main.cpp
    terminal_widget.cpp
    ${IMGUI_SOURCES}
)

# Network backend — exactly one TU.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND ESC_USE_SUSPENDERS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/prepare_suspenders.py"
        "${suspenders_SOURCE_DIR}/include/suspenders.h" "${CMAKE_CURRENT_BINARY_DIR}/suspenders_pump.h"
        RESULT_VARIABLE ESC_GENERATE_RESULT)
    if(NOT ESC_GENERATE_RESULT EQUAL 0)
        message(FATAL_ERROR "ESCapade network adapter generation failed")
    endif()
    target_include_directories(escapade_demo PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_sources(escapade_demo PRIVATE net_suspenders.c)
    # suspenders.h uses Memento on its dedicated worker; the core's
    # memory.c provides the single allocator implementation.
    target_link_libraries(escapade_demo PRIVATE escapade_suspenders escapade_memento)
    target_compile_definitions(escapade_demo PRIVATE ESC_NET_BACKEND_SUSPENDERS=1)
else()
    target_sources(escapade_demo PRIVATE net_thread.cpp)
    target_compile_definitions(escapade_demo PRIVATE ESC_NET_BACKEND_THREAD=1)
endif()

target_include_directories(escapade_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    "${_imgui}"
    "${_imgui}/backends"
)

# The widget needs to know which renderer factory to call. The native
# build always has the GL renderer unless the user explicitly opted out.
if(ESC_BUILD_GL_RENDERER)
    target_compile_definitions(escapade_demo PRIVATE ESC_HAVE_GL=1)
endif()

target_link_libraries(escapade_demo PRIVATE
    escapade
    escapade_telnetty
    glfw
)

# OpenGL — Linux pulls in libGL via GLFW, but we link explicitly so the
# imgui_impl_opengl3 TU resolves cleanly on platforms where GLFW links
# against a software/EGL backend.
find_package(OpenGL REQUIRED)
target_link_libraries(escapade_demo PRIVATE OpenGL::GL)

# Threads — std::thread in net_thread.cpp + suspenders' pthread mutex.
find_package(Threads REQUIRED)
target_link_libraries(escapade_demo PRIVATE Threads::Threads)

# ImGui's GLFW/GL3 backends use ${CMAKE_DL_LIBS} on Linux for runtime
# symbol lookup. Harmless to link unconditionally.
if(CMAKE_DL_LIBS)
    target_link_libraries(escapade_demo PRIVATE ${CMAKE_DL_LIBS})
endif()

# Quiet a few -Wpedantic / -Wcast-align warnings that Dear ImGui's own
# sources trip — we don't want our strict flags to fail the demo build.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    set_source_files_properties(${IMGUI_SOURCES} PROPERTIES
        COMPILE_FLAGS "-Wno-pedantic -Wno-cast-align -Wno-unused-parameter")
endif()
if(ESC_BUILD_TESTS)
    add_executable(escapade_net_replay "${CMAKE_SOURCE_DIR}/test/net_replay.cpp")
    target_include_directories(escapade_net_replay PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(escapade_net_replay PRIVATE escapade escapade_telnetty Threads::Threads)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND ESC_USE_SUSPENDERS)
        target_sources(escapade_net_replay PRIVATE net_suspenders.c)
        target_link_libraries(escapade_net_replay PRIVATE escapade_suspenders escapade_memento)
    else()
        target_sources(escapade_net_replay PRIVATE net_thread.cpp)
    endif()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME network_replay COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/network_replay.py"
        $<TARGET_FILE:escapade_net_replay> "${CMAKE_CURRENT_BINARY_DIR}/network-replay.bin")
    set_tests_properties(network_replay PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
endif()
