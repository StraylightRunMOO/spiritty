# ESCapade / CHARADE-X integration — P5 client prototype

This optional module adds a negotiated CHARADE-X frame source, a compatibility
cell adapter, a retained software raster adapter and an instanced GL3.3 / ES3.0
shader prototype. It does not change the ANSI parser, existing terminal buffer,
font code, or renderer vtables. Requires the exact Charade P5 headers.

## Build independently (no ESCapade dependency fetches)

```sh
cmake -S extensions/charade_x -B build-chx \
  -DCMAKE_BUILD_TYPE=Release \
  -DESC_CHX_CHARADE_INCLUDE=/path/to/charade/include \
  -DESC_CHX_VECTORS=/path/to/charade/research/protocol-vectors
cmake --build build-chx -j
ctest --test-dir build-chx --output-on-failure
```

Add `-DESC_CHX_GPU_TEST=ON` to run the optional Linux EGL/Mesa shader test
(Python 3 and NumPy; requires GL/GLES drivers supporting a blendable RGBA32F
attachment). The fixture generates native float instance records and RGBA8
oracle output. The Python test uses real GL API calls through ctypes, not a
Python reimplementation of the shader. Its desktop context may expose a newer
GL version; the shader uses GLSL 330 core. ES uses GLSL ES 300, not a browser.

Alternatively add `-DESC_BUILD_CHX=ON` to the ESCapade root configure with the
same Charade paths. The root option is off by default. The root integration and
installation were not built here (upstream dependency fetches blocked). The
standalone module's target is `ESCapade::chx`; root installation is intended to
export the same target. This static library normally supplies the Charade
implementation TU; if linking another Charade implementation, configure
`ESC_CHX_EXTERNAL_CHARADE=ON` and `ESC_CHX_TESTS=OFF` and supply the implementation
in the final application. Do not link two copies of CHARADE_IMPLEMENTATION.
The C and C++17 public headers intentionally hide Charade's C11-only structs.

## Host connection

1. Choose local resource limits and capabilities. `esc_chx_offer` produces the
   32-byte offer; exchange and authenticate it on the application transport.
2. `esc_chx_create` intersects local/peer capabilities, allocates bounded banks,
   grids and optional raster workspace once. No allocation in feed/render/packet
   building (host callbacks may allocate). All calls on the creating/render
   thread or with host synchronization; no reentry. Do not advertise an effect
   you cannot render. If the software fallback is disabled, restrict features
   and validate actual supported styles before selecting the GPU path.
3. Route only negotiated binary or printable DCS stream bytes to `esc_chx_feed`.
   `esc_chx_finish` marks end of stream. On protocol failure, close stream;
   last committed frame remains readable. Reconnect with a new session. Do not
   sniff untrusted ANSI bytes for protocol selection. Do not send these frames
   to `esc_terminal_write`.
4. On commit, `esc_chx_frame_info` gives dimensions, sequence, epoch and cursor.
   Host tracks epoch start using a monotonic clock. Cursor and selection overlay
   are separate. No scrollback, input routing, OSC hyperlinks or mixed ANSI
   demultiplexing is added by this module.
5. Optional `esc_chx_copy_cells` produces a legacy `esc_cell_batch` for fallback
   rendering/accessibility. It intentionally drops rich effects and overline,
   custom underline color, unsupported decoration and URI metadata. It uses
   built-in xterm colors for indexed colors. Do not use this conversion for the
   production compact GPU path. The ordinary renderer's cursor highlighting is
   normally applied in terminal.c, so an external batch needs its own overlay.
6. `esc_chx_render` exports retained straight-sRGB RGBA8, top-left origin, to
   caller-owned persistent storage. Only the returned rectangle changed. All
   pointers must be disjoint. A failed provider leaves exported pixels untouched;
   the next render forces a complete retry. Keep the output buffer and callback
   context alive until rebound or session destruction; pass force=true on
   rebinding/freeing the previous storage and for externally modified pixels.
   Change font_generation when fonts or masks change. The provider supplies
   full logical cell-box coverage, not tight FreeType bitmaps. Pixel and scratch
   caps are host policy, independent of negotiated logical capacity. Cursor
   is drawn separately. Use the current committed epoch's elapsed time, not
   wall clock or packet sequence, for animation. Reduced motion fixes phase zero.

## Instanced shader prototype

`esc_chx_gpu_build` produces ordered background and ink streams with eleven
vec4 attributes (176 bytes/instance). No allocation. A host glyph atlas provider
returns a stable R8 rectangle covering a normalized full logical glyph box;
for the wide glyph it covers the full two-cell box. Use nearest sampling and
no mipmaps. Glyphs that span multiple shaped glyphs must be composited into a
single mask by the provider. The existing ESCapade tight-glyph atlas does not
satisfy this contract without adaptation.

- GLSL bodies: `chx.v.glsl` and `chx.f.glsl`; prepend appropriate version and
  precision declarations (see `check_gpu.py`).
- Set viewport to batch w,h; clear an opaque linear-light attachment to
  batch.clear. Configure 11 float vec4 instanced attributes with stride 176,
  offsets 0,16,...,160, divisor 1. Set u_viewport and u_atlas (R8 texture).
- Disable face culling, depth/stencil/scissor tests unless explicitly clipping,
  dithering for differential tests; use source-over with factors ONE and
  ONE_MINUS_SRC_ALPHA, additive blend equation. Draw TRIANGLE_STRIP with four
  vertices per instance; all backgrounds before ordered ink owners. On sRGB
  attachments the API must perform exactly one correct transfer per direction;
  the test uses linear RGBA32F, then exports sRGB. Do not apply linear blending
  correction or Display-P3 transforms to this reference pass.
- Draw cursor/selection separately. Never reorder overlapping ink by style.
- Supports linear/radial/solid paint, glyph/region/viewport paint coordinates,
  alpha, normal source-over, transforms, faint/reverse/conceal, opacity and
  gradient animation. It conservatively rejects any glow, non-normal blend or
  decoration/underline/strike/overline on a used style *before* writing packets.
  Switch the **whole frame** to the software oracle; a mixed ordering fallback
  is not safe. Glow-only animation is only useful via the oracle. Base blink
  is not implemented by the P5 software oracle either.
- Host atlas failure or out-of-range references returns explicit error; discard
  scratch packets on errors. Reject viewport dimensions above 16384 for this
  prototype. GPU float vs C double sampling can differ at exact boundaries;
  the finite fixture is not an exhaustive equivalence proof.

The current GPU packet builder rebuilds all data per invocation; its purpose
is verifying pixel semantics and the GL/ES interface, not a production speedup.
For 240x80 dense text it writes 6,758,400 B of packet data. The existing GL and
WebGL C renderers have not been wired to this path; the EGL harness is the only
actual GPU submission code here. No physical GPU or browser performance claim.

## CPU packet benchmark (Linux/POSIX)

```sh
cc -std=c11 -pedantic -Wall -Wextra -Werror -O3 -march=native \
  -Iinclude -I/path/to/charade/include extensions/charade_x/bench_packets.c \
  build-chx/libescapade_chx.a -lm -o /tmp/bench-packets
/tmp/bench-packets
```

Build the library itself with `-DCMAKE_C_FLAGS=-march=native` for matched results.
Median of nine 32-call batches; no font shaping, GPU uploads, GPU execution,
network or allocations inside the measured loops. One dense 240x80 frame;
constant cached atlas callback. See integration report for measured results.

## E2 retained GPU preparation

See [the E2 implementation and host contract](../../docs/CHARADE-X-E2.md).
The optional EGL test executes both the old expanded-packet path and the
new indexed retained shader (including a real partial buffer/texture upload).
Use `escapade_chx_retained.h` for the 16-byte slot path. `bench_retained.c`
measures matched CPU preparation; `e2-results.csv` contains the raw results.
