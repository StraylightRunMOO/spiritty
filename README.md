# ESCapade

A C11 terminal emulator core with OpenGL 3.3 and WebGL2 renderers, a C++17 RAII facade, and TypeScript bindings. One terminal implementation for native and browser applications, rather than two implementations that disagree about what a backspace means.

ESCapade handles the terminal state machine, Unicode cells, history, selection, input and presentation. Your application owns the transport, window and event loop. There is a GLFW/Dear ImGui TELNET demo for those of us who still have a perfectly good excuse to connect to a MUD. If you wanted a shell, an SSH client or a TCP stack, those are different projects.

ESCapade builds on 1.0.0-rc3. The ordinary terminal renderer is usable; the CHARADE-X frame source, retained GPU packets, reference shaders and a context-owned GL/GLES presenter are available as an optional extension. Wiring the latter into the production renderers' frame lifecycle is still in progress. We prefer to make that distinction before you discover it yourself.

## Browser playground

The [Alpine playground](docs/ALPINE-PLAYGROUND.md) boots real Linux in the browser with unkernel, runs the Charade C11 demos, and offers a Dream-themed shell in the original ObelMono font. The stock and experimental Zsh images have passed browser CI; public hosting is a separate release gate.

## Quickstart

The shortest path that does something useful. Create a terminal, feed it bytes, destroy it. No window, no socket, no font engine required.

```c
#include <escapade/escapade.h>

int main(void) {
    esc_options options;
    esc_options_default(&options);
    options.cols = 80;
    options.rows = 24;

    esc_terminal *terminal = esc_terminal_create(&options);
    if (!terminal) return 1;

    const uint8_t input[] = "Hello, \033[1mESCapade\033[0m\r\n";
    esc_terminal_write(terminal, input, sizeof input - 1);

    esc_terminal_destroy(terminal);
    return 0;
}
```

Attach a renderer in a current GL context to see the result. The terminal owns its logical contents, not the renderer. The host owns the latter and detaches it before destruction. This makes it possible to test the terminal without persuading a graphics driver to participate.

## What it supports

| Area | What you get |
| --- | --- |
| Terminal controls | Streaming UTF-8, CSI, OSC, SGR (including 256 colors and true color), scrolling regions, alternate screens, cursor reports, insertion, erasure, and save/restore |
| Unicode | Grapheme-aware cells, wide-character ownership, bounded clusters, utf8proc segmentation and widths |
| History and selection | Soft-wrap-aware reflow, bounded history, logical UTF-8 selection, OSC 8 hyperlinks |
| Input | Bracketed paste, mouse reporting, clipboard request events, key/input handling in the browser wrapper |
| Rendering | Native GL 3.3 and WebGL2, grayscale R8 glyph atlas, cached shaped rows, premultiplied blending, optional Shadertoy-style postprocessing |
| Fonts | Embedded ObelMono by default; selectable static font assets; full or lightweight font engines |
| CHARADE-X | Optional transactional binary/DCS frame source, software effects reference, compact retained GPU instances and style/paint tables |
| Consumers | C11 API, C++17 facade without exceptions or RTTI, Emscripten/TypeScript wrapper |

Paragraph bidi resolution and color emoji are not implemented. Programming ligatures are disabled in the conventional full shaper. CHARADE-X is a separate negotiated frame source, not a collection of escape sequences to feed indiscriminately to the ANSI parser.

## Build and tests

You need CMake 3.16 or newer, Python 3, C11 and C++17 compilers. Native GPU builds also need OpenGL development libraries. CMake fetches pinned dependencies; existing source checkouts can be supplied through the usual `FETCHCONTENT_SOURCE_DIR_*` overrides. There is no particular virtue in downloading the same dependency for the eighteenth time.

```sh
cmake -S . -B build -DESC_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

| CMake option | Default | Effect |
| --- | --- | --- |
| `ESC_BUILD_EXAMPLES` | ON | C examples |
| `ESC_BUILD_TESTS` | OFF | Test suite |
| `ESC_BUILD_GL_RENDERER` | ON on native | Native OpenGL renderer |
| `ESC_BUILD_FONTS` | ON | Font rendering |
| `ESC_FONT_BACKEND` | FULL | FreeType/HarfBuzz or LITE |
| `ESC_LITE_REGULAR_ONLY` | OFF | Embed one face instead of four in Lite |
| `ESC_LITE_KB` | OFF | Experimental isolated-grapheme shaping in Lite |
| `ESC_BUILD_IMGUI_DEMO` | OFF | Native TELNET demo |
| `ESC_USE_SUSPENDERS` | ON on native Linux | Demo's coroutine/io_uring network backend |
| `ESC_BUILD_WASM` | OFF | Browser bindings (Emscripten required) |
| `ESC_BUILD_CHX` | OFF | Optional CHARADE-X library |
| `ESC_WARNINGS_AS_ERRORS` | OFF | Treat core warnings as errors |

A headless build needs neither a font engine nor OpenGL:

```sh
cmake -S . -B build-headless -DESC_BUILD_GL_RENDERER=OFF -DESC_BUILD_FONTS=OFF
cmake --build build-headless -j
```

### Fonts: how much machinery do you need?

The full backend uses FreeType and HarfBuzz. It shapes script runs inside the terminal grid and allows explicit ordered fallback faces. Lite uses stb_truetype for trusted embedded fonts and direct glyph mapping. Both share the conventional text cache; the Lite renderer also generates box drawing, blocks, Braille and four Powerline separators procedurally (420 codepoints). That is a lot of perfectly ordinary rectangles and dots not to put in a font.

```sh
cmake -S . -B build-lite -DESC_FONT_BACKEND=LITE -DESC_BUILD_TESTS=ON
cmake --build build-lite -j
ctest --test-dir build-lite --output-on-failure
```

Add `-DESC_LITE_REGULAR_ONLY=ON` to use one face. Bold and italic then reuse regular coverage; synthetic styles are not implemented yet. Lite without KB uses replacement glyphs for unsupported clusters, preserving the logical contents. KB is an optional experiment, not full run-level shaping:

```sh
cmake -S . -B build-kb -DESC_FONT_BACKEND=LITE \
    -DESC_LITE_KB=ON -DESC_KB_INCLUDE_DIR=/path/to/kb \
    -DESC_BUILD_TESTS=ON
```

The directory must contain `kb_text_shape.h`. Both stb and KB are for trusted build assets, not arbitrary uploaded fonts. Lite rejects runtime external font bytes. Full remains the compatibility default.

Choose a different embedded font with `ESC_EMBED_FONT_REGULAR` and `ESC_EMBED_FONT_LICENSE`; supply the bold, italic and bold-italic paths for a four-face build. See [embedded fonts](docs/EMBEDDED_FONTS.md) for the complete options, variable-to-static instantiation, coverage auditing and subsetting. A variable font is a useful source asset, not a promise that stb can interpolate its outlines at runtime. [Grid and KB notes](docs/GRID_KB.md) describe the limitations and procedural path.

### Native demo

```sh
cmake -S . -B build-demo -DESC_BUILD_IMGUI_DEMO=ON \
    -DESC_USE_SUSPENDERS=OFF -DESC_FONT_BACKEND=LITE
cmake --build build-demo -j
./build-demo/apps/imgui_demo/escapade_demo --connect tcp://towel.blinkenlights.nl:23
```

Drag to select, Ctrl+Shift+C to copy, Ctrl+Shift+V to paste. The Shader window takes Shadertoy-style `mainImage` source and can restore the default pass when your shader turns the entire screen purple. Framebuffer scale controls physical font size.

Linux can use [Suspenders](https://github.com/StraylightRunMOO/suspenders.h) with liburing >= 2.0. The pinned scheduler supports one active demo network session per process. The blocking-socket worker backend works on Linux and macOS and can open multiple sessions. Both use [Telnetty](https://github.com/StraylightRunMOO/telnetty.h). Neither is a requirement of the terminal core.

## Using it from C and C++

Font sets are reference counted. A terminal retains the set you attach; you can release your reference immediately.

```c
#include <escapade/escapade_font.h>

/* terminal is an existing esc_terminal*. */
esc_font_set *fonts = esc_font_set_default(14, 2);
if (fonts) {
    esc_terminal_set_fonts(terminal, fonts);
    esc_font_set_destroy(fonts);
}
```

This API is available with `ESC_HAVE_FONTS`. In Full, `esc_font_set_add(fonts, bytes, length, ESC_FONT_REGULAR)` copies a face into the ordered fallback list. Matching styles are tried first, then Regular. Use `esc_font_set_metrics` for physical cell dimensions and baseline. Size/scale changes invalidate shaping and coverage caches.

C++ users get a thin RAII wrapper, not another terminal implementation:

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

Moves rebind callbacks to the new owner. Check `valid()`; disabling exceptions does not make allocation infallible.

### Install and consume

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

Full font-enabled packages include the FreeType/HarfBuzz static libraries and need a C++ linker. Lite and headless builds do not depend on HarfBuzz.

## In the browser

Activate Emscripten and install Node >=18. The same C core is compiled to WASM, with Embind and a TypeScript wrapper. There is no second parser lurking in JavaScript.

```sh
npm ci --prefix ts
emcmake cmake -S . -B build-wasm -DESC_BUILD_WASM=ON \
    -DESC_BUILD_EXAMPLES=OFF -DESC_FONT_BACKEND=LITE \
    -DCMAKE_BUILD_TYPE=Release
PATH="$PWD/ts/node_modules/.bin:$PATH" cmake --build build-wasm -j
npm run build --prefix ts
npm run dev --prefix ts -- --host 127.0.0.1
```

The build regenerates WASM, its ES module and declarations. For an existing canvas:

```ts
import { ESCapade } from "./escapade.js";

const terminal = await ESCapade.create({ canvas });
terminal.write("Hello, e\u0301 and 界\r\n");
terminal.onData(bytes => terminal.write(bytes)); // local echo
terminal.observeResize();
terminal.start();
// Later: terminal.destroy();
```

The wrapper owns the WebGL context and animation loop; `destroy()` is idempotent. Use `onData` to connect your transport, `setFontSize` for DPI changes and, in Full builds, `addFont` for explicit fallback faces. The browser cannot open arbitrary TELNET sockets. A transport bridge is up to you. The Lite build command above is a configuration to test, not a claim of a verified browser release.

## CHARADE-X

[Charade](https://github.com/StraylightRunMOO/charade) is our terminal UI library. Its extended protocol carries compact cell updates, styles, paints, transformations and animations independently of ANSI. The ESCapade extension provides a bounded transactional receiver, a software raster oracle and a retained GPU packet builder. An instance is 16 bytes per logical cell; style and paint resources live separately so animations need not resend glyphs.

```sh
cmake -S . -B build-chx -DESC_BUILD_CHX=ON \
    -DESC_BUILD_TESTS=ON -DESC_FONT_BACKEND=LITE \
    -DESC_BUILD_GL_RENDERER=OFF \
    -DESC_CHX_CHARADE_INCLUDE=/path/to/charade/include \
    -DESC_CHX_VECTORS=/path/to/charade/research/protocol-vectors
cmake --build build-chx -j
ctest --test-dir build-chx --output-on-failure
```

The extension also builds standalone from `extensions/charade_x`. With RC1 headers it enables the sparse receiver where scratch allocation permits. Older P5 headers use the original full-grid path. The C presenter now submits the retained buffers and atlas through real GL/GLES calls and has been exercised against the software oracle under Mesa EGL, including the actual embedded-font provider. Integration into the production GL/WebGL frame lifecycle remains the next milestone. Effects not implemented by the GPU packet builder require a whole-frame software fallback.

See [integration notes](docs/CHARADE-X-integration.md), [retained resources](docs/CHARADE-X-E2.md), [GL submission](docs/CHARADE-X-E4.md), and the [extension README](extensions/charade_x/README.md). Protocol negotiation and authentication belong to the host. A string arriving over TELNET is not permission to switch protocols.

## Operational rules

**One terminal, one thread.** Terminal objects and their font sets stay on their creating thread. Network callbacks enqueue bytes for the GUI thread. Event data is borrowed during the callback; do not reenter or destroy its emitter. Unregister callbacks before releasing their context. Cell pointers are borrowed until the next mutation. Selection strings are released with `esc_string_free`.

**The logical grid is authoritative.** Wide glyphs have a lead cell and a width-zero continuation. Edits clear split clusters. Cells hold at most 16 scalars; excess scalars replace the last one with U+FFFD. Main-screen resize reflows soft-wrapped paragraphs, including history, while alternate screens retain grid resize behavior. A failed resize preserves the old screen and dimensions. Font coverage never changes the underlying character.

**Drive the renderer on its owning context.** Grayscale antialiasing uses R8 coverage; disabling AA thresholds that coverage. There is no LCD/subpixel AA. Native and browser demos use linear blending and stroke-weight correction. Custom post shaders sample the scene through `iChannel0` and return the same working space; the final pass encodes linear RGB to sRGB once. When linear blending is disabled the scene is already sRGB. `iResolution` gives framebuffer dimensions and pixel aspect; `iTime` comes from `esc_terminal_set_time`.

**Network content is input.** OSC 52 emits a clipboard request; the host decides whether to honor it. Queries are ignored. OSC 8 keeps at most 256 distinct URI targets, then leaves new links untagged. A hyperlink event is not an instruction to launch something. Neither is a bell an instruction to wake the entire office.

**Memory is not infinite.** Row allocations are aligned and Memento-owned; Halyard history records are held in owned arenas. Glyph storage is bounded, and atlas generation changes invalidate stale UVs. A history capture can be dropped on allocation failure without destroying the live screen. Check creation and resize failures instead of hoping the allocator shares your enthusiasm.

## Validation and performance

The [release validation](docs/release/validation.md) and [merge validation](docs/release/merge-validation.md) record the baseline's commands, platforms and measurements. The feature work adds bridge fragmentation/truncation tests, retained-buffer differential tests, real-font coverage tests and optional Mesa/EGL pixel comparisons. See the extension documentation for reproduction commands. The local RC1-header Lite+KB root run passed 16 registered suites, including the 180 terminal behavior checks and real-font C presenter tests. Desktop GL matched the scalar oracle at RGBA8 precision and GLES differed by at most one channel LSB. This does not establish remote CI, native production GL, Emscripten or physical-GPU performance.

Use `build/test/escapade_perf_smoke` for the conventional core benchmark and `ESC_PROFILE=ON` for gprof instrumentation. Packet-building timings are not frame latency. Software-renderer timings are not GPU timings. We have enough numbers without inventing new ones.

## Where to look next

| Path | Purpose |
| --- | --- |
| `include/escapade/escapade.h` | Terminal C API |
| `include/escapade/escapade.hpp` | C++ facade |
| `include/escapade/escapade_renderer.h` | Renderer contract |
| `include/escapade/escapade_font.h` | Font sets and metrics |
| `src/` | Parser, buffer, history, text preparation, renderers |
| `extensions/charade_x/` | Extended protocol bridge and reference GPU pipeline |
| `extensions/font_lite/` | Standalone lightweight font tests and benchmarks |
| `ts/` and `bindings/` | Browser wrapper and WASM bindings |
| `apps/imgui_demo/` | Native demo |
| `test/` | Regression tests and fuzz harnesses |

The headers are the API reference. The demos show the plumbing. For the moment, PTY/local shell, SSH, browser transport bridging, macOS coroutine networking and production CHARADE-X GPU presentation are outside the supported feature set.

## License

Core code is [MIT licensed](LICENSE). Bundled ObelMono retains its OFL notice under `assets/fonts/OFL.txt`. See `licenses/`, `test/fonts/` and the third-party notices for dependencies and fixtures. Custom embedded fonts need their own redistribution notices. If you make it better, send a patch. If you simply use it to spend an evening killing imaginary goblins, that is a perfectly respectable outcome.
