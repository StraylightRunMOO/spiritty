# ESCapade external dependencies, all consumed via FetchContent.
# Pin to commit SHAs (not tags) so builds are reproducible.

include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

# ---------------------------------------------------------------------------
# nlohmann/json — config files (kept from original).
# ---------------------------------------------------------------------------
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        9cca280a4d0ccf0c08f47a99aa71d1b0e52f8d03
)

# ---------------------------------------------------------------------------
# Halyard — single-header C11 rope, backs scrollback + active screen.
# ---------------------------------------------------------------------------
FetchContent_Declare(
    halyard
    GIT_REPOSITORY https://github.com/StraylightRunMOO/halyard.git
    GIT_TAG        cd5b9dc820d1fe2a0f72be54cbdb4c908f196cf2 # master @ 2026-05-01
)

# ---------------------------------------------------------------------------
# Memento — multi-strategy allocator (arena/pool/slab) for hot paths.
# ---------------------------------------------------------------------------
FetchContent_Declare(
    memento
    GIT_REPOSITORY https://github.com/StraylightRunMOO/memento.git
    GIT_TAG        5d61027fe061675b2945d6c5ae9a8c465cb16ada # v3.1.1 (peeled tag)
)

# ---------------------------------------------------------------------------
# Telnetty — TELNET protocol parser (ImGui demo network session).
# ---------------------------------------------------------------------------
FetchContent_Declare(
    telnetty
    GIT_REPOSITORY https://github.com/StraylightRunMOO/telnetty.h.git
    GIT_TAG        cea57bd22d9dd1686968886ce069de2eee775d0f # Telnetty C 1.2.1
)

# ---------------------------------------------------------------------------
# suspenders.h — Linux-only stackful coroutine runtime + io_uring + zero-copy
# channels + QoS scheduler. Drives the ImGui demo's network loop on Linux.
# In-house library; macOS support (kqueue backend) deferred post-v1.
# ---------------------------------------------------------------------------
FetchContent_Declare(
    suspenders
    GIT_REPOSITORY https://github.com/StraylightRunMOO/suspenders.h.git
    GIT_TAG        7db2e5607302a18ee241728673d75a5a222b0d09
)

# ---------------------------------------------------------------------------
# Dear ImGui — native GUI demo. No upstream CMakeLists, we build the sources
# manually in apps/imgui_demo/CMakeLists.txt.
# ---------------------------------------------------------------------------
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        f401021d5a5d56fe2304056c391e78f81c8d4b8f
)

# ---------------------------------------------------------------------------
# GLFW — window/GL context for the native demo. macOS universal handled
# via CMAKE_OSX_ARCHITECTURES at configure time.
# ---------------------------------------------------------------------------
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS    OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS     OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL        OFF CACHE BOOL "" FORCE)
# Wayland needs libxkbcommon-dev; some target distros (Jetson L4T) ship
# Wayland headers without xkbcommon, which fails GLFW's configure. Pin
# to X11 — works on every Linux desktop GLFW supports. Override on the
# CLI with -DGLFW_BUILD_WAYLAND=ON if your environment has xkbcommon.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_X11     ON  CACHE BOOL "" FORCE)
endif()
FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG        7b6aead9fb88b3623e3b3725ebb42670cbe4c579
)

# ---------------------------------------------------------------------------
# ghostty-shaders — runtime-loadable Ghostty-style fragment shaders.
# License unverified upstream; we vendor sources read-only and never
# modify them. If license is non-permissive we can swap to download-on-
# demand without touching the ESCapade core.
# ---------------------------------------------------------------------------
FetchContent_Declare(
    ghostty_shaders
    GIT_REPOSITORY https://github.com/0xhckr/ghostty-shaders.git
    GIT_TAG        aa6121ba2ddd5251ac75b92729c758fe41256e55 # main @ 2026-05-01
)

# ---------------------------------------------------------------------------
# nlohmann/json builds cleanly via MakeAvailable.
# ---------------------------------------------------------------------------
FetchContent_MakeAvailable(nlohmann_json)

# ---------------------------------------------------------------------------
# Halyard / Memento / Telnetty are all single-header style libs whose own
# CMakeLists pull in tests, examples, and benchmarks we don't want — and
# their `BUILD_TESTS` option names collide with ours. We Populate them
# without MakeAvailable, then expose include dirs through interface targets.
# ---------------------------------------------------------------------------
set(_esc_header_deps halyard memento)
if(ESC_BUILD_IMGUI_DEMO)
    list(APPEND _esc_header_deps telnetty)
endif()
foreach(_dep IN LISTS _esc_header_deps)
    FetchContent_GetProperties(${_dep})
    if(NOT ${_dep}_POPULATED)
        FetchContent_Populate(${_dep})
    endif()
endforeach()

add_library(escapade_halyard INTERFACE)
target_include_directories(escapade_halyard INTERFACE
    "${halyard_SOURCE_DIR}/include"
)

add_library(escapade_memento INTERFACE)
target_include_directories(escapade_memento INTERFACE
    "${memento_SOURCE_DIR}/include"
)

if(ESC_BUILD_IMGUI_DEMO)
    add_library(escapade_telnetty INTERFACE)
    target_include_directories(escapade_telnetty SYSTEM INTERFACE "${telnetty_SOURCE_DIR}/include")
endif()

# ---------------------------------------------------------------------------
# Optional deps — only fetched when their feature is enabled.
# ---------------------------------------------------------------------------
if(ESC_BUILD_IMGUI_DEMO)
    FetchContent_MakeAvailable(glfw)
    # ImGui has no upstream CMakeLists; just populate and let the demo
    # compile the sources directly.
    FetchContent_GetProperties(imgui)
    if(NOT imgui_POPULATED)
        FetchContent_Populate(imgui)
    endif()
    set(ESC_IMGUI_SOURCE_DIR "${imgui_SOURCE_DIR}" CACHE INTERNAL "")

    # suspenders.h is Linux-only and gated by ESC_USE_SUSPENDERS. We
    # populate without MakeAvailable for the same reason as halyard/memento:
    # its CMakeLists pulls examples/tests we don't want.
    if(ESC_USE_SUSPENDERS)
        FetchContent_GetProperties(suspenders)
        if(NOT suspenders_POPULATED)
            FetchContent_Populate(suspenders)
        endif()
        add_library(escapade_suspenders INTERFACE)
        target_include_directories(escapade_suspenders INTERFACE
            "${suspenders_SOURCE_DIR}/include"
        )
        # liburing is a hard requirement on Linux; surface a clear error
        # rather than failing deep inside the demo build.
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(URING REQUIRED IMPORTED_TARGET liburing>=2.0)
        target_link_libraries(escapade_suspenders INTERFACE PkgConfig::URING)
    endif()
endif()

if(ESC_FETCH_SHADERS)
    FetchContent_GetProperties(ghostty_shaders)
    if(NOT ghostty_shaders_POPULATED)
        FetchContent_Populate(ghostty_shaders)
    endif()
    set(ESC_GHOSTTY_SHADERS_DIR "${ghostty_shaders_SOURCE_DIR}" CACHE INTERNAL "")
endif()

FetchContent_Declare(utf8proc
    URL https://codeload.github.com/JuliaStrings/utf8proc/tar.gz/refs/tags/v2.9.0
    URL_HASH SHA256=18c1626e9fc5a2e192311e36b3010bfc698078f692888940f1fa150547abb0c1)
FetchContent_GetProperties(utf8proc)
if(NOT utf8proc_POPULATED)
    FetchContent_Populate(utf8proc)
endif()

if(ESC_BUILD_FONTS AND ESC_FONT_BACKEND STREQUAL "FULL")
    set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
    set(FT_ENABLE_ERROR_STRINGS ON CACHE BOOL "" FORCE)
    FetchContent_Declare(freetype
        URL https://codeload.github.com/freetype/freetype/tar.gz/42608f77f20749dd6ddc9e0536788eaad70ea4b5
        URL_HASH SHA256=68ce87bb59ea209eb7350f41a94a27519ce16b37011b475a1e62d4abee154b66)
    set(HB_BUILD_UTILS OFF CACHE BOOL "" FORCE)
    set(HB_BUILD_SUBSET OFF CACHE BOOL "" FORCE)
    set(HB_HAVE_FREETYPE ON CACHE BOOL "" FORCE)
    set(HB_HAVE_GLIB OFF CACHE BOOL "" FORCE)
    set(HB_HAVE_ICU OFF CACHE BOOL "" FORCE)
    set(HB_HAVE_GOBJECT OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(harfbuzz
        URL https://codeload.github.com/harfbuzz/harfbuzz/tar.gz/9ef44a2d67ac870c1f7f671f6dc98d08a2579865
        URL_HASH SHA256=c82a779d9144c383f23f9d7cc8125e96ec90b137be767a9cc9c47a32502b15fb)
    FetchContent_MakeAvailable(freetype)
    set(FREETYPE_INCLUDE_DIRS "${freetype_SOURCE_DIR}/include;${freetype_BINARY_DIR}/include" CACHE STRING "" FORCE)
    set(FREETYPE_LIBRARY freetype CACHE STRING "" FORCE)
    set(FREETYPE_LIBRARIES freetype)
    FetchContent_MakeAvailable(harfbuzz)
endif()
