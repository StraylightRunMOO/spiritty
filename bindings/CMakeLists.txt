# ESCapade WASM bindings — only built when ESC_BUILD_WASM=ON, which
# in turn requires the Emscripten toolchain. The output is a single ES6
# module (escapade.mjs + escapade.wasm + escapade.d.ts) that the TS
# project in ts/ imports directly.

if(NOT EMSCRIPTEN)
    message(FATAL_ERROR
        "ESC_BUILD_WASM=ON but the configured toolchain is not "
        "Emscripten. Use -DCMAKE_TOOLCHAIN_FILE=cmake/EmscriptenToolchain.cmake")
endif()

add_executable(escapade_wasm embind.cpp)

set_target_properties(escapade_wasm PROPERTIES
    OUTPUT_NAME              "escapade"
    SUFFIX                   ".mjs"
    CXX_STANDARD             17
    CXX_STANDARD_REQUIRED    ON
    CXX_EXTENSIONS           OFF
)

target_link_libraries(escapade_wasm PRIVATE escapade)

# Embind needs RTTI; the rest of the project is -fno-rtti / -fno-exceptions.
# We also bind embind.cpp so it can throw across the C++/JS boundary if it
# needs to surface a TypeError or RangeError to the JS side.
target_compile_options(escapade_wasm PRIVATE
    -frtti
    -fexceptions
    -O3
    -flto
    -Wall -Wextra -Wpedantic
)

# Emscripten link flags. Each flag is its own list element so CMake passes
# them through unmodified — packing them as one string would mangle
# everything past the first space.
target_link_options(escapade_wasm PRIVATE
    "-O3"
    "-flto"
    "-fexceptions"
    "--bind"
    "-sMODULARIZE=1"
    "-sEXPORT_ES6=1"
    "-sEXPORT_NAME=ESCapade"
    "-sUSE_WEBGL2=1"
    "-sFULL_ES3=1"
    "-sMIN_WEBGL_VERSION=2"
    "-sMAX_WEBGL_VERSION=2"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sINITIAL_MEMORY=33554432"  # 32 MB; growth handles spikes.
    "-sFILESYSTEM=0"
    "-sENVIRONMENT=web,worker"
    "-sEXPORTED_RUNTIME_METHODS=['HEAPU8','HEAPU32','HEAPF32','wasmMemory']"
)

target_link_options(escapade_wasm PRIVATE "--emit-tsd=${CMAKE_SOURCE_DIR}/ts/src/wasm/escapade.d.mts")

# Drop output into ts/src/wasm/ so Vite resolves escapade.mjs as a real
# module (with transforms + sourcemaps + bundling) instead of a public
# asset. Files in /public are intentionally rejected by Vite when imported
# from source code — the dev middleware refuses to load them, citing
# "should not be imported from source code; can only be referenced via
# HTML tags." Putting the .mjs in src/ resolves that and lets the .wasm
# sit next to it for `new URL("./escapade.wasm", import.meta.url)`
# resolution from the Embind glue.
set_target_properties(escapade_wasm PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/ts/src/wasm"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/ts/src/wasm"
)
