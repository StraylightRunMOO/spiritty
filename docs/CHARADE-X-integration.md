# ESCapade 1.0.0-rc3 × Charade v0.1 P5

## Executive summary

The supplied ESCapade snapshot already provides the right abstraction boundaries:
a renderer vtable, shared CPU text preparation (`src/text.c`), retained font sets,
R8 glyph atlas, and GLSL shared by OpenGL 3.3 and WebGL2. ANSI terminal state,
scrollback, selection and network input remain separate from negotiated CHARADE-X
logical state. The included RC merge report records 171 C behavior tests and
native/browser checks on the original ARM64 host; these are historical results,
not tests repeated in this environment.

This pass adds a dependency-free optional CHX session and reference renderer
adapter plus a working GPU shader/instance-packet prototype. It intentionally
does not alter the existing ANSI renderer or parser. The new C/GLSL implementation
is tested locally; native and browser application integration remains next.

## Source review: concrete findings

| Priority | Location in supplied snapshot | Finding and remedy |
|---|---|---|
| P0 | `src/renderer_gl.c:800–838`, `src/renderer_webgl.c:505–539` and background packers | The public batch vtable accepts `cell_count`, `rows`, `cols` and `cells` independently. Both GPU backends allocate background instances by `cell_count`, then iterate `rows*cols` without validating the relationship or `cells`. A malformed direct host batch can read/write out of bounds. The normal terminal producer supplies consistent values; this is an API-boundary risk, not a demonstrated remotely exploitable bug. Add shared checked multiplication, dimension/count equality, non-null pointer, and GLsizei/byte limits before any rendering work. Test malformed direct batches. |
| P0 | `src/terminal.c:262–286,325–352` | Flatten can return zero on allocation failure; rendering has already begun and the runtime always clears dirty flags. Renderer vtable operations return void, so submission failure cannot be propagated. Make preparation transactional and preserve damage until successful submission. Add allocation/GL upload failure injection. |
| P1 | `src/text.c:240–310`, `src/text.h`, `src/buffer.c:274–277` | Two arrays each reserve 16 76-byte instances per visible cell, irrespective of actual shaping output. At 240x80 the nominal reservation is 46,694,400 B (44.53 MiB), excluding atlas, previous cells and GPU buffers. At the allowed 4,194,304-cell logical limit, those two arrays alone would request 9.5 GiB. These are calculated allocation requests, not measured RSS. Replace with actual per-row ranges/arena, sparse offsets, bounded spill and separate shaping/paint caches. |
| P1 | `src/text.c:73–95,253–254` | Glyph lookup is linear over up to 8192 entries. A full atlas substitutes its first entry and resets the whole cache on the next prepare; repeated over-capacity working sets can thrash. Existing fallback is intentional but merits a hashed index, page/generation eviction and explicit diagnostics. Benchmark multilingual glyph churn and oversized glyphs. |
| P1 | `src/terminal.c:276–322`, `src/text.c:255–260,296–317`, `src/renderer_gl.c:827–890`, `src/renderer_webgl.c:529–590` | Every render flattens the visible grid, walks it for cursor/selection/reverse, compares full cell state, and reuploads packed buffers. Changed colors or cursor overlays can invalidate text-row shape caches despite unchanged glyph content. Existing row cache is useful; split shape identity from color/selection, consume row dirty flags, retain GPU ranges and upload only changed ranges. |
| P1 | `src/parser.c:1140–1153` | DCS states discard payload until ESC. This is not a CHX parser and should not be repurposed as one. Keep binary and DCS framing on an explicitly negotiated dedicated stream; a mixed stream needs a deliberate tokenizer, trust boundary and tests. |
| P2 | `src/text.c:100–105`, `src/font.c:130–154` | The bitmap loader treats every non-GRAY mode as packed monochrome and grayscale assumes 256 levels. Current normal raster mode and fonts mostly constrain this, but explicitly validate pixel mode, num_grays, pitch and fallback face; reject unsupported color formats. Add fixture coverage. |

These are static source findings. Full ESCapade builds were attempted, including
headless, but CMake failed fetching nlohmann/json (GitHub DNS unavailable).
The pinned Halyard/Memento/Telnetty and native dependency build was not reproduced.
No speculative patch to existing renderer behavior is included in this integration.

## Implemented extension

- `escapade_chx.h`, `bridge.c`: opaque C/C++-compatible session, explicit hello,
  negotiated limits, bounded allocations once, feed/EOF, committed metadata,
  fallback conversion of compact cells, retained RGBA8 output. Uses Charade P5
  receiver and software raster oracle. The default legacy conversion is limited
  to a negotiated 16-byte glyph payload, preserving all corresponding scalars
  in the 16-scalar ESCapade cell. Host chooses memory caps. No hidden allocation
  after session creation inside the bridge. Software output is not published on
  a failed callback. Protocol failures preserve the last committed frame.
- `escapade_chx_gpu.h`, `chx.v.glsl`, `chx.f.glsl`: ordered instanced shader subset,
  shared normal blending, linear/radial/solid paint, all coordinate scopes,
  opacity/gradient animation, scale/rotation/mirroring/baseline, wide glyphs.
  GPU path rejects non-normal blend, glow and decorations before writing packets.
  Caller uses the complete software path for the entire unsupported frame.
- `test_bridge.c`, `test_gpu.c`, `check_gpu.py`, `test_cpp.cpp`, `bench_packets.c`:
  reproducible native tests and CPU benchmark. Existing null renderer used directly.
- Optional root CMake target, off by default; independent module build tested.

## Local verification

GCC 14.2 and Clang 17, x86-64 Intel Xeon Platinum 8573C virtual environment.
All new C11 code uses `-std=c11 -pedantic -Wall -Wextra -Werror`; C++ smoke is
C++17 with corresponding strict flags. Native release built with `-march=native`.

| Suite | Result |
|---|---|
| Native release | 5/5 (including Mesa EGL pixel differential) |
| Portable GCC release | 4/4 (GPU harness disabled) |
| Clang ASan/UBSan + leak detection | 4/4 (GPU harness disabled) |
| Wire captures | 132 fragmentation runs, 3,494 EOF cuts across P4/P5 binary/DCS |
| Cell copy and real ESCapade null renderer | All 240 cells per capture, CJK owner/continuation and combining scalar verified |
| Retained software pixels | Idle, animation, full/partial equivalence, palette/font generation, callback failure and retry |
| GPU packet fixture | 3 animation phases including reduced motion, normal blending, gradient scopes, wide glyph, unsupported glow rejection |
| GPU differential | 41,472 pixel positions, byte-identical RGBA8 on Mesa desktop GL 4.5 core using GLSL 330 and GLES 3.2 using GLSL ES 300 |

Mesa 25.0.7 llvmpipe LLVM 19.1.7 software driver, 96x72, six ink instances and
72 backgrounds, synthetic R8 coverage atlas, RGBA32F linear target. No WebGL
browser test, no physical GPU, no ESCapade FreeType/HarfBuzz glyph provider in
these tests. The finite comparisons are a meaningful correctness smoke test,
not proof of equality across every subpixel/phase boundary or actual hardware.

### Dense packet CPU benchmark

240x80 fully occupied text, warmed fixed atlas callback; GCC 14.2 -O3
-march=native, monotonic clock, median of nine batches of 32 calls. No GPU upload,
GPU work, shaping, network or allocations in timed loop. Source `bench_packets.c`.

| Operation | Median | Output size |
|---|---:|---:|
| Legacy fallback conversion | 230.21 µs | 1,536,000 B |
| Plain GPU packet build | 3.537 ms | 6,758,400 B |
| Animated gradient packet build | 5.348 ms | 6,758,400 B |

These are different outputs, not matched throughput comparisons. Packet prototype
materializes all 176-byte instances and resolves style math repeatedly; this is
intentionally not the optimized architecture. At 120 Hz it would produce about
811 MB/s of upload payload if every packet were uploaded anew. No measured GPU
performance claim is made.

## Recommended production architecture

1. Add a negotiated frame-source abstraction separate from `esc_terminal`. On
   CHX commit, retain compact receiver tokens; use native 8-byte grid/dirty runs
   rather than re-expanding to 80-byte cells. Establish generation/epoch and
   failure contract at the frame source. Dedicated presentation stream only.
2. Reuse ESCapade's font set and shaping engine, but add normalized owner-box R8
   masks (compose all shaped glyphs of a grapheme into one logical box). Existing
   atlas rectangles are tight glyph bitmaps and cannot be substituted directly.
   Keep legacy text shaping behavior, including run-level joining scripts, as a
   separate design issue: transformations and owner-local masks need a defined
   cluster ownership policy. Explicit font-generation invalidation.
3. Retained GPU resources: upload immutable style and paint tables once per
   epoch as integer/float textures supported by GL3.3 and WebGL2. Separate
   geometry, style IDs and atlas keys. Use compact instance records (e.g. 16–32
   bytes) or derive position from grid IDs. Precompute sRGB conversion/angle per
   style, not per cell. Maintain resource-to-tile lists. Use texelFetch with
   explicit formats. No SSBO-only requirement for the shared browser backend.
4. Animation: retain geometry and resource tables; upload a small time uniform
   or per-period phase table per frame. Use integer modulo on CPU or precise
   bounded phase on GPU; avoid losing precision with large uptime. Only visible
   animated resources schedule repaint. Reduced-motion flag applies locally.
5. Damage: retained FBO, logical dirty rows -> old/new transformed bounds ->
   pixel tiles -> ordered replay. Separate cursor and selection overlays. Never
   re-sort overlapping ink by texture/style unless independent. Atlas eviction,
   resize and epoch reset force rebuild. Compare full and sparse pixel outputs.
6. Glow: first implement the exact finite three-box oracle kernel with cached
   transformed coverage/finite filter support or separable box passes. Cache
   geometry-dependent coverage independent of glow color/time. Do not substitute
   arbitrary Gaussian/SDF and call it equivalent. Destination-dependent blend
   modes require ordered destination reads via ping-pong or carefully verified
   framebuffer fetch; cannot be reproduced with source-over blend factors alone.
7. Integrate `renderer_gl.c` and `renderer_webgl.c` with shared CHX shaders and a
   linear-light scene FBO. Current legacy sRGB8 target is not the RGBA32F tested
   target; choose a blendable format based on context capabilities and establish
   error tolerance. Keep gamma correction/post-processing exactly once; actual
   browser extension availability must be negotiated. Run Jetson EGL and Chromium
   differential tests with identical font masks. Keep software fallback.
8. Harden wire receiver (still full-grid staging), add disjoint raster tiles,
   rich-resource epochs, scroll/copy/style runs and mixed-ANSI only afterwards.

Suggested performance gates on the Jetson: unchanged logical presentation must
perform no instance rebuild; animation-only frames must not resend cell geometry
or resource tables; sparse updates must scale with actual dirty spans; test
80x24 and 240x80 at 60/120 Hz for plain text, sparse glow and full effects.
Measure CPU packet/shape/submit, GPU timer (when supported), bytes uploaded,
frame latency distributions, atlas churn, resident memory, and correctness.
No numerical FPS target is claimed to be achieved by this prototype.

## Provenance and limitations

Input ESCapade zip SHA256: `284d9a03752a8ba2fc931e5185154c60aacd8b476f503cd482d822eb575e2ff6`.
Input Charade P5 zip SHA256: `b89fc6eede482a8b87dffb2873c3ec858f214126d5e8dca5b0213eb51f0ea07a`.
No changes to Charade, no remote repo commits, no font assets in the delivered
patch. Root CMake option not built due to dependency download failure. New
module is experimental, does not provide a complete GPU renderer, mixed ANSI
parser, cursor/selection integration, actual font shaping integration, WebGL
binding, or network transport wiring. It establishes the source boundary,
reference pixels and executable shared GLSL subset to build those on.
