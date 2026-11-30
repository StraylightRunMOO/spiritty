# ESCapade 1.0.0-rc.1 validation

This records the original RC preparation. See [merge validation](merge-validation.md)
for the later integration with the remote refactor branch.

Local validation was performed on Linux ARM64 (Jetson, Cortex-A78AE, six cores,
maximum 1.728 GHz), kernel 5.15.148-tegra, with Clang 22.1.3, GCC 11.4.0,
CMake 3.28.3, Node 24.15.0 and Emscripten 5.0.7. Results below describe this
host. Adding CI does not establish results for other platforms.

## Acceptance results

| Check | Local result |
| --- | --- |
| Clang Release, strict core warnings | 142 C behavior tests, facade and native GL checks pass |
| GCC Release, strict core warnings | CTest passes, including the thread network backend |
| Clang Release, suspenders backend | CTest passes, including real io_uring/TELNET replay |
| Headless, fonts and GL disabled | C tests and C++ facade pass without FreeType/HarfBuzz |
| ASan, UBSan, LeakSanitizer | Core, fonts, facade and Mesa GL teardown pass |
| Bounded libFuzzer | Parser and two-terminal lifecycle harnesses pass 30-second runs |
| Clang path analyzer | No warnings in maintained core sources; upstream finding reviewed below |
| Clang-Tidy | Buffer, parser, terminal and selection pass with warnings treated as errors |
| Installed package | Separate C and C++17 consumers build, link and run |
| WASM and TypeScript | Regenerated module, binary and declarations; typecheck and Vite build pass |
| Chromium WebGL2 | Keyboard, logical Unicode selection, copied fallback faces, styles, shader replacement, DPI, clipboard, mobile layout and destruction pass; no application errors |
| Native EGL/GL 3.3 | Styles, antialiasing, combining marks, CJK and Arabic fallback, orientation, selection, DPI, resize, shader failure/replacement and destruction pass |
| GLFW/ImGui window under Xvfb | Keyboard to TCP peer, drag selection, clipboard copy/paste, resize and orderly close pass |

Coverage includes fragmented and malformed UTF-8/escapes, injected allocation
failures, checked dimensions, isolated owner heaps, bounded history eviction,
alternate screens, wide-cell edits, grapheme extraction, copied font ownership,
atlas exhaustion and unchanged-row cache reuse. Test-only fallback subsets cover
the displayed Arabic and CJK text; applications supply their own fallback faces.

The native GPU test explicitly selects Mesa when its EGL vendor file is present.
The system's default NVIDIA EGL driver reported 12,045 bytes of process-exit
allocations; selecting Mesa removed those reports without suppressing leaks in
the application. ASan/UBSan and leak detection remain enabled for the passing run.

The path analyzer follows a hypothetical route in Memento v3.1.1 from a sized
free through a TLS-owned large allocation into `memento_free_size_class`, and
reports an unchecked symbolic size-class index in the upstream header. ESCapade
creates explicit owner heaps and never installs them as the TLS heap, so that
branch is unreachable for its allocations. The warning remains visible in the
analysis output; the analysis script gates warnings in maintained core files.
Clang-Tidy excludes the API-design advisory about adjacent row/column parameters.

## Reproduce

```sh
cmake -S . -B build-rc -DCMAKE_BUILD_TYPE=Release \
  -DESC_BUILD_TESTS=ON -DESC_WARNINGS_AS_ERRORS=ON
cmake --build build-rc -j4
ctest --test-dir build-rc --output-on-failure
python3 tools/static_analysis.py build-rc
clang-tidy -p build-rc --warnings-as-errors='*' src/{buffer,parser,terminal,selection}.c
cmake --install build-rc --prefix /tmp/esc-install
python3 tools/check_install.py /tmp/esc-install
```

Repeat the native demo configuration with `ESC_BUILD_IMGUI_DEMO=ON` and each of
`ESC_USE_SUSPENDERS=ON` and `OFF`. The replay test binds only a local socket and
checks byte-fragmented TELNET data, escaped IAC output, EOF and joined teardown.
Unavailable io_uring returns an explicit skipped test, rather than a passing replay.

```sh
cmake -S . -B build-san -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DESC_BUILD_TESTS=ON -DESC_FUZZ=ON -DESC_BUILD_GL_RENDERER=OFF \
  -DCMAKE_C_FLAGS='-fsanitize=address,undefined,fuzzer-no-link' \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined,fuzzer-no-link' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
cmake --build build-san -j4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build-san --output-on-failure
python3 tools/run_fuzz.py build-san 30
```

For browser checks, follow the README's WASM build, run Vite on port 5173, install
Playwright Chromium with `cd ts && npx playwright install chromium`, then run
`node tools/browser_smoke.cjs`. `ESC_QA_OUT` names an existing screenshot directory.
The browser connector was unavailable locally, so Playwright exercised the app.

For native GUI checks on Linux, start an isolated Xvfb display, then run
`python3 tools/native_gui_smoke.py build/apps/imgui_demo/escapade_demo /tmp/esc-ui`.
The script documents its X11/XTest and ImageMagick dependencies. Native EGL checks
run through CTest and do not need an X display.

## Performance

All throughput measurements use Release builds with Clang 22, an 80×24 grid,
1,000 history lines, no GPU work, deterministic input, 64 KiB writes and five
10 MiB iterations. Creation and input generation are outside the timed interval.
CPU clocks were not locked; these are local observations, not portable guarantees.

| Implementation | Median | Best |
| --- | ---: | ---: |
| Repaired C11 baseline | 38.0 MiB/s | 38.1 MiB/s |
| Release candidate | 38.1 MiB/s | 38.4 MiB/s |
| Historical C++ | 19.0 MiB/s | 19.1 MiB/s |

The repaired baseline removes the broken row pool and corresponds to the first
rename commit's parser/buffer behavior. The RC adds strict decoding, bounded
graphemes, wider cells and Halyard history. Their measured throughput is within
local noise. The historical revision is
`4197d24163e5b821b9a44296f374075b3a262413`; its 94 original tests pass, and the
harness calls `open()` before writes with GPU acceleration disabled. It supports
a different behavior set, so the table is not a general speedup claim.
`tools/historical_bench.py` reconstructs that tree outside the checkout and runs
the same input generator. `--json-source` optionally supplies a cached dependency.

`escapade_workload_bench` warms history with 2,000 writes, then records 1,000
batches of 100 writes (one resize per sample in the resize case):

| Workload | Throughput | Median batch | p95 batch | Memento allocations after warm-up |
| --- | ---: | ---: | ---: | ---: |
| ASCII | 33.52 MiB/s | 171.62 µs | 216.90 µs | 0 |
| ANSI | 14.66 MiB/s | 212.68 µs | 234.28 µs | 0 |
| Unicode | 7.15 MiB/s | 235.49 µs | 272.93 µs | 0 |
| Scrolling | 3.04 MiB/s | 186.53 µs | 207.68 µs | 0 |
| Alternating 80×24 / 81×25 resize | — | 107.68 µs | 131.91 µs | 25,475 total |

The counter measures calls through the row/history owner allocator, not all
system allocations. Resize deliberately allocates replacement rows before
committing. Unchanged 80×24 CPU render preparation measured 12.41 µs/frame,
with zero additional shaping calls; changing one row added one shaping call.
This measures CPU preparation, not GPU frame latency. Profiling identified
per-scalar dispatch and history encoding as input costs; the ASCII span path
and recycled owned history arenas address those costs without changing output.
Raw measurements are in [performance.txt](performance.txt).

## Pending sign-off

macOS ARM64 and Intel builds, native GPU/clipboard interaction on macOS, and all
remote CI jobs remain pending. Linux x86-64 and physical HiDPI GPU checks also
remain pending; local DPI checks used software rendering and simulated scale.
CI defines Linux GCC/Clang, both network configurations, sanitizers/fuzzing,
macOS architectures and Emscripten. No jobs have been pushed or run remotely.
The candidate is prepared for review; these pending checks prevent a claim of
complete cross-platform release sign-off.

Paragraph bidi resolution, color emoji, PTY/local shells, SSH, browser transport
bridging and a macOS coroutine backend remain outside v1. The suspenders demo
backend supports one active network session per process. The atlas is one bounded
grayscale page; exhaustion uses a replacement glyph for that frame and resets
the generation at the next frame boundary. No font fallback is selected from
the operating system implicitly.

Visual evidence: [native GL](native.png), [native GUI](native-gui.png),
[browser](browser.png), [DPI](browser-dpi.png), [mobile](browser-mobile.png).

## Final checkout verification

The checkout was moved to `/home/damus/Projects/escapade` after both local
commits. Fresh `build-final` (Clang Release, strict core warnings, native demo,
suspenders) and `build-wasm-release` configurations build successfully there.
The native CTest suite passes all four checks, including 142 behavior tests and
network replay; separate installed C/C++ consumers pass. TypeScript builds and
post-move browser and GLFW interaction checks pass. The regenerated WASM and
Vite distribution are byte-identical to the committed artifacts. Pre-move CMake
caches should be treated as historical; use these fresh directories or a new one.

The compact command results are in [checkout-verification.txt](checkout-verification.txt).
