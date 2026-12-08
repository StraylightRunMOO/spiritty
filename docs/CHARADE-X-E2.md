# ESCapade × CHARADE-X — E2 retained resource tables

Status: tested standalone retained preparation and shared GLSL, not yet the integrated
ESCapade GL/WebGL renderer. Based on the supplied ESCapade 1.0.0-rc3 ZIP and the
previous CHARADE-X E0/E1 overlay. No remote branch or commit was created. The
previously inspected upstream `refactor` commit is `ffc58e93a78d2dd657aa759b5d5e37a109662b7c`;
patch applicability is verified against the supplied archive, not a fresh checkout.
No change to CHARADE-X v1, Charade P5 headers, or ESCapade release version.

## Implementation

- `include/escapade/escapade_chx_retained.h` exposes an opaque retained plan.
- `bridge.c` implements generation/epoch/config-aware preparation, texture suffixes,
  exact dirty ranges, 64-cell block comparison, and glyph-atlas reference reuse
  when glyph, width, continuation state and provider flags are equal.
- `chx_retained.v.glsl` resolves resource IDs, inverse-sampling geometry and
  animation from the time uniform; shares the existing `chx.f.glsl`.
- One 16-byte integer slot per logical cell, including spaces/continuations.
  This is shared by the background and glyph passes; inactive ink slots are
  clipped. No unstable compaction or order-dependent reindexing is required.
- Style table: one 80-byte row per resource (5 RGBA32F texels). Paint table:
  one 128-byte row per resource (8 RGBA32F texels). Styles retain both fallback
  colors and paint IDs. Actual table sizes are independent of cell count.
- Full rebuild on epoch, dimensions, configuration, atlas/font generation or
  explicit invalidation. Same committed frame/config is constant-time. A new
  commit compares the compact snapshot in blocks; receiver damage-driven
  synchronization is not yet implemented.
- Full-grid supported-feature preflight on initial rebuild, changed-block
  preflight on subsequent commits. Blend/glow/decoration still cause complete
  software fallback if referenced. Unsupported but unreferenced styles can
  remain in resource tables. No silent simplification.
- Allocations only at plan creation (bounded by negotiated session limits).
  Plan storage approximately 32 bytes/max cell (snapshot 8, instance 16,
  worst-case range capacity 8), plus 80 bytes/max style, 128 bytes/max paint,
  and descriptor. GPU storage is only 16 bytes/cell plus actual resource
  rows or the host's texture allocation capacity. Existing session storage,
  glyph atlas, and framebuffer excluded. No claim of reduced conventional
  ESCapade shaping-cache allocation.

## Instance and texture ABI (local GPU interface, NOT a wire encoding)

The integer attribute `a_cell` is `uvec4`, bound with `glVertexAttribIPointer`
(4 unsigned ints, stride 16, offset 0) and divisor 1.

| Word | Meaning |
|---|---|
| 0 | Row-major cell index |
| 1 | Low 16 bits style ID; bits 16–17 owner width (1 or 2); bit 18 continuation |
| 2 | Low/high 16-bit atlas x/y |
| 3 | Low/high 16-bit atlas width/height; zero means no ink |

The owner box spans two columns for a wide glyph and its continuation;
background geometry remains one logical cell per instance. Ink is emitted
only for owners with nonempty coverage. Same ordered slot array is drawn
in each pass. Resource IDs and period fit exactly in float32 (period <= 3.6M).

`u_styles`: RGBA32F, width 5, height >= style_count. Row fields:
0: cos, sin, signed x scale, signed y scale;
1: baseline shift in cell heights, opacity, animation kind, period in ms;
2: premultiplied linear foreground RGBA; 3: background RGBA;
4: foreground paint ID, background paint ID (65535 = fallback), faint multiplier, reserved.
Colors and paint IDs already account for reverse rendition.

`u_paints`: RGBA32F, width 8, height >= max(1,paint_count). Row fields:
0: pixel coordinate box (x,y,w,h; ignored for glyph scope);
1: kind, stop count, direction cosine, direction sine;
2: normalized stop positions;
3–6: premultiplied linear RGBA stops; 7.x: scope (other components zero).

A host MUST validate device texture limits, including height of resource
textures and vertex-stage texture availability, before selecting the GPU
path. Allocate a dummy paint row when no paints exist. Table sampling uses
texelFetch/nearest, no mipmaps. Use explicit highp sampler2D in GLES (without
it 65535 sentinel and period may be rounded). Atlas is R8, nearest, top-down.

`u_clock` is `(uint32_t)elapsed_ms, (uint32_t)(elapsed_ms >> 32)` in the epoch
clock domain. Integer modulo in eight base-256 steps avoids losing integer
precision with long runtimes. Final phase and shader geometry use float32;
near sampling boundaries different drivers can differ. Use reduced-motion
uniform to freeze phase at zero. No per-style clock uploads.

## Host submission contract

1. Create session and plan, and keep session alive longer than plan.
2. Call `esc_chx_retained_prepare(plan, &cfg, atlas_generation, &batch)`
   after commits, config changes, or whenever freshness is uncertain.
3. If `batch.full`, replace instance buffer and resource textures (or
   overwrite all rows), including resetting dimensions. Otherwise upload
   `ranges` via BufferSubData with offset `16 * first` and `16 * count` bytes;
   append resource rows from `style_first`, `paint_first`. Textures can be
   preallocated to host-chosen bounded capacities. If growing/reallocating a
   texture, upload ALL its rows, not only the newly appended suffix.
4. Bind viewport, `u_cols`, `u_cell`, atlas, style and paint texture units.
   Use a linear-light target, premultiplied source-over, no culling or depth.
   Draw `batch.cells` slots with `u_ink=false`, then with `u_ink=true`.
   Draw cursor/selection separately. Maintain actual epoch-local clock.
5. With no new commit or config change, the host can skip prepare and update
   only time/reduced-motion uniforms. No server traffic or instance upload.
6. Prepare is a submission contract, NOT a GPU acknowledgement. Consume all
   ranges/suffixes before another prepare; pointers are borrowed until next
   call. If upload fails or context is lost, invalidate the plan and rebuild.
   On preparation error, the batch is not published, internal scratch may
   be changed and previous borrowed arrays must NOT be reused. Previously
   uploaded GPU data is host-owned; a retry rebuilds completely. Atlas refs
   must remain stable until the caller changes generation, with no eviction
   while preparing or drawing a batch. No concurrent mutation/reentry.
7. Unsupported effects: use complete software renderer, not mixed per-glyph
   fallback that might alter compositing order.

## E2.0 hardening

`src/renderer_batch.h` validates cell count and positive dimensions, non-null
storage pointer, multiplication, signed GLsizei count and GLsizeiptr byte
bounds (includes worst-case 16 text instances/cell). Actual pointer extent
remains the caller's responsibility. Both GL and WebGL entry points and
shared text preparation use the checked arithmetic. Terminal flattening
validates byte multiplication and happens before begin_frame; a flatten
allocation failure no longer consumes dirty flags or clears the frame.
Native GL and terminal TUs compiled under strict C11, latter without optional
fonts. Shared text/WebGL TUs and end-to-end root build not compiled here:
pinned dependencies and toolchain headers are missing; direct GitHub clone
still fails DNS. The void renderer vtable still cannot report backend draw
or GPU allocation failure; complete failure propagation remains E2.0 followup.
Existing conventional text cache memory/eviction improvements remain open.

## Verification

- Native GCC 14.2 Release -march=native: 7/7 standalone suites including EGL.
- Portable GCC Release: 6/6 (EGL optional disabled).
- Clang 17 ASan+UBSan, leak detection: 6/6 (EGL optional disabled).
- C++17 public API smoke test.
- Existing E0/E1 bridge tests, old/P5 binary and DCS captures and truncation
  tests, renderer batch arithmetic cases, unsupported effect fallback.
- 1,000 randomized commits comparing a simulated GPU mirror updated only by
  dirty ranges with a forced full rebuild; includes epoch reset, injected
  provider failure/retry, unchanged sequence, style differences.
- Real BufferSubData/TexSubImage2D of one style-only slot and one resource row;
  verify atlas lookup not needed when font flags/glyph unchanged. Font/atlas
  generation change and explicit invalidation request full reupload.
- Mesa 25.0.7 llvmpipe GL 4.5/GLSL330 and GLES3.2/GLSL ES300, linear RGBA32F
  render target: four reference-packet and five retained renders per API.
  6,912 pixels/render, 124,416 total pixel positions including 69,120 retained.
  Observed zero RGBA8 channel mismatches; tolerance in script is <=1 LSB.
  Test includes near-UINT64_MAX phase, reduced motion, style append, partial
  opacity, gradients, wide owners, rotation and both mirror axes.
- No physical GPU, browser/WASM, actual font atlas, TSan, whole ESCapade suite
  or full package-install verification. Root shader install rule supplied.

## Benchmarks

Run from ESCapade root after applying the cumulative patch (or E2-only patch
if E1 is already applied):

```sh
cmake -S extensions/charade_x -B build-chx -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-march=native \
  -DESC_CHX_CHARADE_INCLUDE=/absolute/path/to/charade/include \
  -DESC_CHX_VECTORS=/absolute/path/to/charade/research/protocol-vectors \
  -DESC_CHX_GPU_TEST=ON
cmake --build build-chx -j
ctest --test-dir build-chx --output-on-failure
cc -std=c11 -pedantic -Wall -Wextra -Werror -O3 -march=native \
  -Iinclude -I/absolute/path/to/charade/include \
  extensions/charade_x/bench_retained.c build-chx/libescapade_chx.a -lm -o bench-e2
./bench-e2
```

Optional EGL test needs Python/NumPy and EGL+GL/GLES libraries. Set
ESC_CHX_GPU_TEST=OFF for CPU-only tests. Use the P5 Charade release.

`extensions/charade_x/e2-results.csv`: Intel Xeon Platinum 8573C, x86-64 VM,
GCC 14.2, -O3 -march=native, strict C11. Median of nine batches of 32 calls;
alternating order per frame. Clock-only retained check measured separately
in 100,000-call batches to avoid per-call timer overhead. Committed 240x80
screen, one animated style, one paint, cached synthetic atlas provider;
receiver commits outside timing. Dense fill changes every logical cell;
point workloads toggle glyphs at deterministic distinct positions. Output
slots checked against reference samples, pixel and randomized tests separate.

| workload | E1 CPU | E2 CPU | E2 instance/resource upload payload |
|---|---:|---:|---:|
| Animation only | 5.613 ms | 12.92 ns | 0 B |
| Full rebuild | 5.613 ms | 257.219 us | 307408 B |
| 1 point | 5.691 ms | 13.161 us | 16 B |
| 8 points | 5.711 ms | 18.738 us | 128 B |
| 64 points | 6.193 ms | 24.913 us | 1024 B |
| 512 points | 6.311 ms | 59.460 us | 8192 B |
| Dense fill | 8.142 ms | 414.053 us | 307200 B |

E1 generates 6,758,400 bytes for each full frame (two 176-byte packets/cell).
E2 clock uniform is 8 bytes of clock values (+ reduced-motion flag if changed),
not included in instance/resource payloads. Payload model excludes GL API
calls, texture allocation, atlas updates, uniforms, actual memory bus traffic.
Full rebuild uses the same E1 animation workload as baseline. Timing includes
packet preparation only, excludes receiver, font shaping, GPU upload and
execution. No physical GPU performance conclusions. Host can skip even the
12.92ns check if it already tracks frame sequence/config generation.

## Next steps

E3: actual owner-box atlas and shared shaping identity; test joining scripts,
combining graphemes, fallback and atlas-generation handling. E4: wire actual
GL/WebGL renderer and integrate checked frame status; query texture limits
and use real GL buffer/texture lifetime. E5: cached exact glow, decorations,
ordered non-normal blending. E6: receiver dirty runs, disjoint raster tiles,
instance-range coalescing, visibility/ink compaction experiments. E7: physical
GPU and browser comparisons on Jetson. The ordinary terminal instance-cache
allocation, hashing and failure-aware vtable need their own measured pass.
