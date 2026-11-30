# ESCapade 1.0.0-rc3

A C11 terminal core with OpenGL 3.3 and WebGL2 renderers, a C++17 RAII facade,
TypeScript bindings, and a GLFW/Dear ImGui TELNET demo.

The renderer embeds ObelMono 1.002 Regular, Bold, Italic and BoldItalic.
FreeType supplies grayscale antialiasing; HarfBuzz shapes script runs inside
terminal columns. Optional fallback fonts are copied into an explicit ordered
font set. Missing coverage produces a visible replacement glyph. The core's
UTF-8 decoding, grapheme segmentation and column widths use pinned utf8proc
Unicode data. Discretionary ligatures are disabled.

Both demos enable grayscale coverage AA from the R8 glyph atlas, with linear
texture filtering and premultiplied blending. There is no LCD/subpixel AA or
multisample scene buffer. `esc_renderer_opts.antialias = false` thresholds glyph
coverage for aliased text; it does not change post-process filtering. Native and
browser demos enable linear blending with stroke-weight correction. The sRGB
scene attachment preserves dark-color precision while its samples remain linear.
Custom shaders sample that scene through `iChannel0` and return the same working
space; the final pass converts linear RGB to sRGB exactly once. When linear
blending is disabled, scene samples and shader output are already sRGB. Identity
shaders preserve the rendered pixels, including AA, across resize and DPI changes.
`iResolution` contains framebuffer width, height and pixel aspect (1);
`iTime` comes from `esc_terminal_set_time` (the demos advance it each frame).

## Build and test

Requires CMake 3.16+, Python 3, C11 and C++17 compilers. Dependencies are pinned
and fetched by CMake. Native GPU builds require OpenGL development libraries.

```sh
cmake -S . -B build -DESC_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
```

Use a fresh build directory after moving a checkout. The delivered checkout has
verified `build-final` and `build-wasm-release` configurations.

For a headless build without FreeType, HarfBuzz or OpenGL:

```sh
cmake -S . -B build-headless -DESC_BUILD_GL_RENDERER=OFF -DESC_BUILD_FONTS=OFF
cmake --build build-headless -j4
```

For the native demo, enable `ESC_BUILD_IMGUI_DEMO`. Linux defaults to the
suspenders/io_uring backend and requires liburing >=2.0. Set
`ESC_USE_SUSPENDERS=OFF` for the blocking-socket worker backend, including macOS.

```sh
cmake -S . -B build-demo -DESC_BUILD_IMGUI_DEMO=ON -DESC_USE_SUSPENDERS=OFF
cmake --build build-demo -j4
./build-demo/apps/imgui_demo/escapade_demo --connect tcp://towel.blinkenlights.nl:23
```

Drag to select; Ctrl+Shift+C copies and Ctrl+Shift+V pastes. The Shader window
accepts Shadertoy-style `mainImage` source and can restore the default pass.
Framebuffer scale controls physical font size. The pinned suspenders scheduler
supports one active demo network session per process; the thread backend can
open multiple sessions. Separate terminal objects remain independent.

## C usage

```c
#include <escapade/escapade.h>

int main(void) {
    esc_options options;
    esc_options_default(&options);
    options.cols = 80;
    options.rows = 24;
    esc_terminal* terminal = esc_terminal_create(&options);
    if (!terminal) return 1;
    const uint8_t input[] = "Hello, \033[1mESCapade\033[0m\r\n";
    esc_terminal_write(terminal, input, sizeof input - 1);
    esc_terminal_destroy(terminal);
    return 0;
}
```

Attach a renderer configured for a current GL context to display the buffer.
The caller owns the renderer and detaches it before destruction. Font rendering
is available when `ESC_HAVE_FONTS` is defined:

```c
#include <escapade/escapade_font.h>
/* terminal is an existing esc_terminal*. */
esc_font_set* fonts = esc_font_set_default(14, 2); /* CSS size, device scale */
if (fonts) {
    esc_terminal_set_fonts(terminal, fonts); /* retains a reference */
    esc_font_set_destroy(fonts);
}
```

`esc_font_set_add(fonts, bytes, length, ESC_FONT_REGULAR)` copies a face into the
ordered fallback list. Matching style faces are tried first, then Regular.
Use `esc_font_set_metrics` for physical cell width, height and baseline.
Size or scale changes invalidate shaping and raster caches.

## C++17 usage

```cpp
#include <escapade/escapade.hpp>

int main() {
    escapade::Terminal terminal;
    if (!terminal.valid()) return 1;
    terminal.write("Hello\r\n");
#ifdef ESC_HAVE_FONTS
    escapade::FontSet fonts(14, 1);
    terminal.fonts(fonts);
#endif
}
```

The facade supports `-fno-exceptions -fno-rtti`. Moves rebind event callbacks to
the new owner. Check `valid()` after creation.

## Install and consume

```sh
cmake --install build --prefix /tmp/esc-install
python3 tools/check_install.py /tmp/esc-install
```

```cmake
project(my_terminal C CXX)
find_package(ESCapade 1 REQUIRED)
add_executable(my_terminal main.cpp)
target_link_libraries(my_terminal PRIVATE ESCapade::escapade)
```

Font-enabled packages include the pinned FreeType/HarfBuzz static libraries.
A font-enabled consumer needs a C++ linker for HarfBuzz, even if its own source
uses C. Headless packages require only the C core and platform thread library.

## Browser build and TypeScript

With Emscripten activated and Node >=18:

```sh
npm ci --prefix ts
emcmake cmake -S . -B build-wasm -DESC_BUILD_WASM=ON -DESC_BUILD_EXAMPLES=OFF -DCMAKE_BUILD_TYPE=Release
PATH="$PWD/ts/node_modules/.bin:$PATH" cmake --build build-wasm -j4
npm run build --prefix ts
npm run dev --prefix ts -- --host 127.0.0.1
```

WASM, its ES module, and `.d.mts` declarations are regenerated by the build.
The module factory and wrapper class are named `ESCapade`.

```ts
import { ESCapade } from "./escapade.js";

const terminal = await ESCapade.create({ canvas });
terminal.write("Hello, e\u0301 and 界\r\n");
terminal.onData(bytes => terminal.write(bytes)); // demo echo source
terminal.observeResize();
terminal.start();
// Later: terminal.destroy();
```

The wrapper owns the WebGL context and animation loop. `destroy()` is idempotent.
Use `addFont(bytes, style)` for explicit fallback faces, `setFontSize(size, scale)`
for DPI changes, and `onData` to supply an application transport. Input wiring in
`input.ts` handles keys, drag selection, clipboard, and sanitized paste. Browser
TELNET transport bridging is outside this release.

## Behavior and ownership

- Streaming UTF-8 is strict across write boundaries. Invalid sequences produce
  U+FFFD. CSI/OSC strings are bounded; cancel and malformed sequences recover.
- Supported controls include CR/LF/BS/HT/BEL, SGR colors and attributes, cursor
  addressing, character/line insertion and deletion, erasure, save/restore,
  alternate screens, cursor visibility, title events and cursor reports.
  DECSTBM scrolling regions, history navigation, bracketed paste, OSC palette
  changes, OSC 8 hyperlinks, OSC 52 clipboard request events and xterm mouse
  reporting are supported. Paragraph bidi resolution and color emoji are not supported.
- Wide glyphs use a lead cell plus a width-zero continuation. Edits clear split
  clusters. Selection returns logical UTF-8, skips continuations and joins soft
  wraps. A cell holds up to 16 grapheme scalars; excess scalars replace the last
  scalar with U+FFFD to keep storage bounded.
- A terminal and its font sets stay on their creating thread. Serialize all calls
  on that thread. Network callbacks enqueue input for the GUI thread. Independent
  terminals have separate allocator state; no TLS allocator selects a row owner.
- Event data is borrowed for the duration of the callback. A callback must not
  destroy or reenter its emitting terminal. Unregister before destroying callback
  context. Cell pointers are borrowed until the next mutation. Free selection
  strings with `esc_string_free`.
- Main-screen resize reflows soft-wrapped paragraphs across screen and history,
  preserving explicit newlines, written spaces, cell styles, links and graphemes.
  Wide characters stay intact; a one-column viewport retains their cluster until
  widened. Cursor positions and the scrolled viewport are remapped; selection is
  cleared. Height changes archive or restore rows within the history limit.
  Alternate screens retain grid resize behavior; the primary screen reflows on return.
- Creation returns NULL on failure. Resize commits only after all replacement
  rows and retained history allocate; failure preserves dimensions, contents,
  cursor and viewport and emits no resize. Ordinary output can drop a history
  capture on allocation failure while keeping the live screen usable.
- Row allocations are 64-byte aligned and Memento-owned. Halyard immutable history
  records use owned arenas; eviction recycles or releases every record. Rendering
  uses bounded glyph storage and invalidates all stale UV caches at frame boundaries
  when the atlas fills. Unchanged rows reuse shaped instances; atlas uploads cover
  only dirty scanlines.
- OSC 52 emits a borrowed clipboard request event for the host to handle; queries
  are ignored. OSC 8 keeps at most 256 distinct URI targets per terminal; when
  full, new links remain untagged so existing cells cannot change their targets.

## Validation and performance

See [release validation](docs/release/validation.md) for commands, measurements,
platform coverage and pending checks. The subsequent remote-branch integration
is recorded in [merge validation](docs/release/merge-validation.md). CI includes Linux GCC/Clang, sanitizers and
fuzzing, both Linux network configurations, macOS architectures, and Emscripten.
No remote CI result is implied by adding the workflow.

The recorded 10 MiB ANSI workload measured 38.0 MiB/s for the repaired baseline
and 38.1 MiB/s for the expanded core on this Linux ARM64 host. These are local
measurements, not a speedup claim. Use `build/test/escapade_perf_smoke` to reproduce
and `ESC_PROFILE=ON` for gprof instrumentation.

Core code is MIT licensed. Bundled fonts retain their OFL license and attribution
in `assets/fonts/OFL.txt`. Dependency and fixture notices are under `licenses/` and
`test/fonts/`. This release does not include PTY/local shell, SSH, browser transport
bridging or a macOS coroutine backend.
