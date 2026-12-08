# Procedural grid glyphs and experimental KB shaping

Incremental patch against the E3 Lite + embedded font + font fallback baseline.
No wire or compact-instance ABI changes.

## Grid coverage

`src/grid_glyph.h` exposes a checked, allocation-free R8 mask generator for
U+2500–257F, U+2580–259F and U+2800–28FF. Caller supplies dimensions (1–1024),
stride and capacity; no writes on invalid arguments. Masks use 4x4 subpixel
sampling, deterministic uniform shaded-block coverage, elliptical Braille dots,
and explicit stroke topology (including doubles, dashes, arcs and diagonals).
At very small sizes distinct strokes may collapse. This is a geometric reference
not font hinting. Ordinary Lite caches these masks as synthetic glyphs; CHX
owner-box preparation uses the same generator. Cache generation changes with
size. Conventional Full rendering is not converted to procedural masks.
The legacy conventional atlas exhaustion policy is not redesigned here.

## Optional KB

Configure `-DESC_FONT_BACKEND=LITE -DESC_LITE_KB=ON
-DESC_KB_INCLUDE_DIR=/absolute/path/to/header-directory` using the supplied
kb_text_shape.h 2.33. OFF remains the default. No downloads or new bundled
font assets. The wrapper uses lazy per-face contexts with private trusted font
copies; the font set is thread-confined. The supplied upstream implementation
emits GCC stringop-overflow and null-dereference warnings at optimization;
only those two warning classes are demoted from errors in its dedicated TU.
Wrapper and other project code remain strict. No claim of upstream OOM safety.

Only isolated multi-scalar graphemes are shaped (bounded to 16 scalars and
16 output glyphs); direct grid and simple scalar paths bypass the shaper.
ZWJ/variation-selector sequences and unsupported clusters fall back visibly.
No cross-cell contextual shaping, programming ligatures, bidi or color emoji.
Layout/ownership is unchanged. Cold shaping can allocate. Trusted embedded
static fonts only; no external font bytes. The rasterizer remains the existing
vendored stb version. Keep shaping tables for KB; subset-lite strips them.

## Reproduce

Apply this patch after the font-fallback patch. Example offline root build
(replace paths with actual source directories; no GL backend enabled):

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS=-march=native -DESC_WARNINGS_AS_ERRORS=ON \
  -DESC_FONT_BACKEND=LITE -DESC_BUILD_TESTS=ON -DESC_BUILD_CHX=ON \
  -DESC_BUILD_GL_RENDERER=OFF -DESC_BUILD_EXAMPLES=OFF \
  -DESC_CHX_CHARADE_INCLUDE=/path/to/charade/include \
  -DESC_CHX_VECTORS=/path/to/charade/research/protocol-vectors \
  -DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=/path/to/json \
  -DFETCHCONTENT_SOURCE_DIR_HALYARD=/path/to/halyard \
  -DFETCHCONTENT_SOURCE_DIR_MEMENTO=/path/to/memento \
  -DFETCHCONTENT_SOURCE_DIR_UTF8PROC=/path/to/utf8proc \
  -DESC_LITE_KB=ON -DESC_KB_INCLUDE_DIR=/path/to/kb-header
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Memento 3.1.1 and utf8proc 2.12.0 were supplied locally, not guaranteed
identical to upstream pins. Turn KB OFF for direct mode. Use Clang with
`-fsanitize=address,undefined -fno-omit-frame-pointer` for C and C++ flags
and executable linker flags for sanitizer runs.

`python tools/font_assets.py subset-lite INPUT.ttf OUTPUT.ttf --profile grid --procedural`
removes the 416 geometric codepoints from the Lite font payload. Retains
ASCII, available Powerline and fallback. This is not a font-free runtime.
`tools/grid_glyph_specimen.py --help` describes the C mask specimen tool.

## Measurements and verification

Native direct 12/12, native KB 13/13, Clang ASan/UBSan KB 13/13
(final rerun passed after the last validation tweaks).
JetBrains regular-only procedural subset root direct 12/12 before final tweaks.
33,280 dimension/glyph cases, 2,260 independent edge comparisons over five
sizes (excluding diagonal/dashed edges), all 256 Braille bit patterns and
block/stride checks. Real-font CHX provider, combining mark shaping and
zero ASCII shaping calls covered. Full backend, browser/WASM, production GL
and physical GPU are not verified by this run.

Regular font subset bytes, raw / gzip-9:
- JetBrains grid: 10080 / 6432; grid-plus: 39388 / 20883.
- ObelMono grid: 12216 / 7689; grid-plus: 45704 / 25316.
These exclude code, textures, metadata and optional symbols; not WASM sizes.

ASCII benchmark: Intel Xeon Platinum 8573C, GCC 14.2, strict C11,
-O3 -march=native, warmed 240x80, median 9 batches of 128, 19,200 instances.
Direct and KB builds have identical checksums and zero shaping calls. One
run per build, not interleaved; do not infer sparse latency improvements.
No GPU or upload timing. See accompanying CSV.
