# ESCapade core — C11. The C++ legacy files are excluded from the build
# during the Phase 1/2 transition; once the C port is feature-complete
# they get deleted.

include(${CMAKE_SOURCE_DIR}/cmake/EmbedShaders.cmake)

set(ESC_SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
set(ESC_SHADER_FILES
    ${ESC_SHADER_DIR}/common.glsl
    ${ESC_SHADER_DIR}/cell_bg.v.glsl
    ${ESC_SHADER_DIR}/cell_bg.f.glsl
    ${ESC_SHADER_DIR}/cell_text.v.glsl
    ${ESC_SHADER_DIR}/cell_text.f.glsl
    ${ESC_SHADER_DIR}/cursor.v.glsl
    ${ESC_SHADER_DIR}/cursor.f.glsl
    ${ESC_SHADER_DIR}/post.v.glsl
    ${ESC_SHADER_DIR}/post.f.glsl
    ${ESC_SHADER_DIR}/shadertoy_prefix.glsl
)
set(ESC_SHADERS_EMBED_H ${CMAKE_CURRENT_BINARY_DIR}/shaders_embed.h)

escapade_embed_shaders(
    OUTPUT  ${ESC_SHADERS_EMBED_H}
    SHADERS ${ESC_SHADER_FILES}
)

set(ESC_CORE_SOURCES
    buffer.c
    parser.c
    selection.c
    terminal.c
    renderer_null.c
)

if(ESC_BUILD_GL_RENDERER)
    list(APPEND ESC_CORE_SOURCES renderer_gl.c)
endif()

# WebGL2 backend is compiled under Emscripten only. The .c file guards
# itself with #ifdef __EMSCRIPTEN__ so listing it elsewhere is harmless,
# but we keep the gate explicit to make the dependency obvious.
if(EMSCRIPTEN)
    list(APPEND ESC_CORE_SOURCES renderer_webgl.c)
endif()

add_library(escapade_core STATIC
    ${ESC_CORE_SOURCES}
    ${ESC_SHADERS_EMBED_H}
)

set_target_properties(escapade_core PROPERTIES
    C_STANDARD          11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS        OFF
    POSITION_INDEPENDENT_CODE ON
    C_VISIBILITY_PRESET hidden
)

target_compile_definitions(escapade_core
    PRIVATE ESC_BUILDING=1
    $<$<BOOL:${ESC_BUILD_GL_RENDERER}>:ESC_HAVE_GL=1>
    $<$<BOOL:${EMSCRIPTEN}>:ESC_HAVE_WEBGL=1>
)

if(ESC_BUILD_GL_RENDERER AND NOT EMSCRIPTEN)
    find_package(OpenGL REQUIRED)
    target_link_libraries(escapade_core PRIVATE OpenGL::GL)
endif()

target_include_directories(escapade_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}
)

target_include_directories(escapade_core PRIVATE "${halyard_SOURCE_DIR}/include" "${memento_SOURCE_DIR}/include")

target_compile_options(escapade_core PRIVATE
    $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:
        -Wall -Wextra -Wpedantic -Wshadow
        -Wstrict-aliasing=2 -Wcast-align -Wnull-dereference
        -fno-plt
    >
    $<$<C_COMPILER_ID:MSVC>:/W4>
)

# Public umbrella target. Consumers link `escapade`.
add_library(escapade INTERFACE)
target_link_libraries(escapade INTERFACE escapade_core)
target_include_directories(escapade INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
    $<INSTALL_INTERFACE:include>
)

install(TARGETS escapade_core escapade
    EXPORT  ESCapadeTargets
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
    RUNTIME DESTINATION bin
)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../include/escapade
    DESTINATION include
    FILES_MATCHING
        PATTERN "*.h"
        PATTERN "*.hpp"
)

set_target_properties(escapade_core PROPERTIES EXPORT_NAME core)
add_library(ESCapade::escapade ALIAS escapade)
