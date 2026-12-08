# CHARADE-X E4.0 — retained GL submission

The reference GLSL programs now have a C presenter. The host still owns the
context and render target; we have not invented another window system.

`escapade_chx_gl.h` is available from the optional `ESCapade::chx` target.
The same presenter loads GL 3.3 or GLES 3.0 entry points through a host-supplied
loader. It embeds the existing retained vertex and fragment shaders at build
time. It has no direct dependency on GL development headers or a GL library.
The platform must actually provide a current context and callable entry points.

## What it does

- Keeps one 16-byte integer instance per logical cell in a resident VBO.
- Uploads only changed contiguous instance ranges; reallocates on cell-count change.
- Keeps separate RGBA32F style (5 texels/row) and paint (8 texels/row) textures.
  Table capacities grow geometrically up to `GL_MAX_TEXTURE_SIZE`; growth
  reuploads the populated prefix, while appends within capacity upload the suffix.
  The zero-paint case allocates one unused dummy row.
- Owns one R8 atlas texture with nearest sampling. Full upload on creation or
  invalidation; dirty scanlines thereafter. Acknowledges atlas dirtiness only
  after successful draw. The CPU atlas must have exactly one dirty-row consumer.
- Checks the retained plan, dimensions and GPU limits before uploading. Checks
  driver errors before clearing the framebuffer. Failure invalidates the plan
  and resident sizes; the next supported draw requests complete resubmission.
- Sends the 64-bit animation clock as two unsigned 32-bit uniforms. A frame with
  only a time change uploads no instance, style, paint or atlas payload.
- Draws two instanced passes, backgrounds first and row-major ink second.

## Host usage

The session and atlas are created by the application, after protocol negotiation.
The `esc_chx_font` adapter can provide normalized masks from the selected font;
procedural Braille, block and box glyphs use the same atlas.

```c
#include <escapade/escapade_chx_gl.h>

/* Existing session, atlas, current GL context and a platform loader. */
char log[2048];
esc_chx_gl *p = esc_chx_gl_create(session, atlas, 8, 12,
                                  host_gl_loader, false, log, sizeof log);
if (!p) { /* inspect log; select software fallback */ }

/* Bind a complete linear color framebuffer of grid dimensions * cell size. */
const uint8_t fg[3] = {240, 240, 240}, bg[3] = {12, 18, 26};
esc_chx_gl_stats stats;
esc_chx_status status = esc_chx_gl_draw(p, fg, bg, elapsed_ms, false, &stats);
if (status != ESC_CHX_OK) { /* do not publish this framebuffer */ }
/* Host handles cursor, postprocessing, and final linear-to-sRGB encoding. */
esc_chx_gl_destroy(p); /* original context must still be current */
```

`gles=true` selects ES 300 shaders. The presenter borrows the session and atlas;
release them only after destroying the presenter. The cell metrics must match the
atlas's configuration. Reset the atlas after font changes; recreate the presenter
and atlas after metric changes. On context loss, call `esc_chx_gl_abandon` to free
CPU storage without invoking stale GL entry points, and create a new presenter
once the context is restored.

The target must be a linear framebuffer with exactly the expected dimensions.
The presenter clears the whole target and leaves GL state modified: active
program, VAO, buffers, texture units 0..2, pixel-unpack state, viewport, blend and
raster state. It does not change the FBO binding. The caller must establish
any other required state (clip distances, sample masks, draw buffers, etc.).
Output is premultiplied linear RGBA; do not present it directly as sRGB. The
existing production renderers use an sRGB scene attachment in linear mode;
that integration needs an explicit color-space contract, not a hopeful cast.

Unsupported rich effects return `ESC_CHX_UNSUPPORTED` before GL calls. A host
can render that frame with `esc_chx_render`, then composite the whole result.
GL errors return `ESC_CHX_STATE`; the host must discard a failed target because
errors after drawing starts may leave partial pixels. Pending GL errors at entry
are treated as errors, not silently ignored. No automatic retry inside a draw.
The presenter itself performs no draw-time CPU allocations; the driver and the
font source may allocate. Single context/thread, no reentry.

## Verification

Native build used GCC 14.2, Release, `-march=native`, strict C11 warnings as
errors. Optional Mesa EGL tests actually run the C presenter (not just the
Python reference shader driver) under desktop GL 4.5 and GLES 3.2 using
llvmpipe. A separate root build uses Lite+KB with the real embedded ObelMono
font provider and the RC1 headers. The dependency source overrides use the
supplied source archives, not necessarily the exact upstream pinned revisions.

```sh
cmake -S extensions/charade_x -B build-chx -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DESC_CHX_CHARADE_INCLUDE=/path/to/charade/include \
  -DESC_CHX_VECTORS=/path/to/charade/research/protocol-vectors \
  -DESC_CHX_GPU_TEST=ON
cmake --build build-chx -j
ctest --test-dir build-chx --output-on-failure
```

Root with `ESC_BUILD_CHX=ON`, `ESC_BUILD_TESTS=ON`, `ESC_FONT_BACKEND=LITE`,
`ESC_LITE_KB=ON`, `ESC_KB_INCLUDE_DIR=...`, `ESC_BUILD_GL_RENDERER=OFF` and the
same CHX options adds the real-font presenter test. The production GL renderer
is disabled in this verification build; the presenter uses EGL runtime entry
points and does not require GL development headers. Optional tests require
Linux, Mesa EGL/GL/GLES runtime, Python and NumPy.

The C tests exercise four animation phases (including reduced motion and an
elapsed clock near UINT64_MAX), a style edit that grows the resource table, a
second style append within capacity with a new Braille glyph, a preexisting GL
error and full recovery, an atlas reset, and rejection of unsupported glow.
They compare linear float framebuffer reads converted to straight sRGB RGBA8
against the software oracle with a 1 LSB tolerance. Each of the synthetic and
real-font tests makes nine comparisons per API over 96x72 pixels: 248,832
pixel positions total. Desktop GL exact; GLES at most 1 LSB.

| Workload (12x6 cells, 128x64 atlas) | Instances | Styles | Paints | Atlas |
| --- | ---: | ---: | ---: | ---: |
| Initial frame | 1152 B | 640 B | 384 B | 8192 B |
| Animation only | 0 | 0 | 0 | 0 |
| Style append with table growth | 16 B | 720 B | 0 | 0 |
| Style append and new Braille | 16 B | 80 B | 0 | 1536 B |
| Explicit invalidation/retry | 1152 B | 800 B | 384 B | 8192 B |

These are actual upload payload sizes checked by the tests, not GPU latency,
PCIe traffic or a claim of a physical GPU benchmark. The frame is still drawn
in full on animation-only frames. Driver calls and uniforms are not counted.

Root Lite+KB: 16/16 suites; standalone native: 10/10 (rerun after final edits);
Clang ASan/UBSan: 8/8 CPU tests with leak detection; presenter fixture and test
pass under sanitizers with Mesa leak detection disabled. No Emscripten or
physical GPU verification. Full FreeType/HarfBuzz untested.

## What remains for E4

Connect the presenter to native and browser frame lifecycle (a separate rich
frame source; do not run it through the ANSI parser). Settle the sRGB scene
attachment and postprocess contract; draw cursor and host overlays; expose a
host API and interactive capture/demo; handle software fallback and context loss
in the production path. Then test actual WebGL2 in a browser, and Jetson native
GL. Glow, advanced blending, and decorations remain E5; pixel damage is E6.
