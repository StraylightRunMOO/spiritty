# ESCapade core — C11, shared by native and browser consumers.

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
    memory.c
    unicode.c
    history.c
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

target_include_directories(escapade_core SYSTEM PRIVATE "${halyard_SOURCE_DIR}/include" "${memento_SOURCE_DIR}/include")

target_compile_options(escapade_core PRIVATE
    $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:
        -Wall -Wextra -Wpedantic -Wshadow
        -Wstrict-aliasing=2 -Wcast-align -Wnull-dereference
        $<$<NOT:$<BOOL:${EMSCRIPTEN}>>:-fno-plt>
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

find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/prepare_halyard.py"
    "${halyard_SOURCE_DIR}/include/rope.h" "${CMAKE_CURRENT_BINARY_DIR}/halyard_owned.h"
    RESULT_VARIABLE ESC_GENERATE_RESULT)
if(NOT ESC_GENERATE_RESULT EQUAL 0)
    message(FATAL_ERROR "ESCapade code generation failed")
endif()
target_sources(escapade_core PRIVATE "${utf8proc_SOURCE_DIR}/utf8proc.c")
target_include_directories(escapade_core PRIVATE "${utf8proc_SOURCE_DIR}")
target_compile_definitions(escapade_core PRIVATE UTF8PROC_STATIC)
if(NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)
    target_link_libraries(escapade_core PRIVATE Threads::Threads)
endif()

if(ESC_BUILD_FONTS)
    include("${CMAKE_SOURCE_DIR}/cmake/EmbedFonts.cmake")
    escapade_embed_fonts(escapade_core "${CMAKE_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/fonts_embed.h")
    target_sources(escapade_core PRIVATE text.c chx_font.c grid_glyph.c)
    target_compile_definitions(escapade_core PUBLIC ESC_HAVE_FONTS=1)
    if(ESC_FONT_BACKEND STREQUAL "LITE")
        target_sources(escapade_core PRIVATE font_lite.c)
        include("${CMAKE_SOURCE_DIR}/cmake/LiteKB.cmake")
        escapade_lite_kb(escapade_core "${CMAKE_SOURCE_DIR}")
        if(ESC_LITE_KB)
            install(FILES "${ESC_KB_INCLUDE_DIR}/kb_text_shape.h" DESTINATION share/licenses/ESCapade/kb)
        endif()
        target_include_directories(escapade_core SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/third_party/stb")
        target_compile_definitions(escapade_core PUBLIC ESC_FONT_LITE=1)
        if(UNIX OR EMSCRIPTEN)
            target_link_libraries(escapade_core PRIVATE m)
        endif()
        install(FILES "${CMAKE_SOURCE_DIR}/third_party/stb/NOTICE.md"
                "${CMAKE_SOURCE_DIR}/third_party/stb/imstb_truetype.h" DESTINATION share/licenses/ESCapade/stb)
    else()
        target_sources(escapade_core PRIVATE font.c)
        target_link_libraries(escapade_core PRIVATE $<BUILD_INTERFACE:freetype> $<BUILD_INTERFACE:harfbuzz>
            $<INSTALL_INTERFACE:ESCapade::freetype> $<INSTALL_INTERFACE:ESCapade::harfbuzz>)
        install(FILES $<TARGET_FILE:freetype> $<TARGET_FILE:harfbuzz> DESTINATION lib)
    endif()
elseif(ESC_BUILD_GL_RENDERER OR EMSCRIPTEN)
    message(FATAL_ERROR "GPU renderers require ESC_BUILD_FONTS=ON; disable GL for a headless build")
endif()

if(ESC_PROFILE)
    target_compile_options(escapade_core PRIVATE -pg)
    target_link_options(escapade_core INTERFACE -pg)
endif()

option(ESC_WARNINGS_AS_ERRORS "Treat core warnings as errors" OFF)
if(ESC_WARNINGS_AS_ERRORS)
    target_compile_options(escapade_core PRIVATE -Werror)
endif()
