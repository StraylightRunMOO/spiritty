# ESCapade Lite font profile (E3 follow-up)

`ESC_FONT_BACKEND=FULL` remains the root default, preserving the existing FreeType + HarfBuzz configuration. `ESC_FONT_BACKEND=LITE` selects a trusted embedded-font rasterizer with direct grid mapping. `ESC_BUILD_FONTS=OFF` still selects the existing headless configuration. Lite does not fetch/link FreeType or HarfBuzz; the terminal still uses utf8proc for segmentation and width. Telnetty is populated only for the ImGui demo.

The Lite implementation uses the unmodified Dear ImGui stb_truetype 1.26 variant from the supplied dependency snapshot. See `third_party/stb/NOTICE.md`. Do not expose this parser to arbitrary fonts. `esc_font_set_add` returns false in Lite (including valid caller-provided files); use `esc_font_set_default`. Immutable built-in bytes are referenced rather than copied into every font set. Each set remains thread-confined. The optional `ESC_LITE_REGULAR_ONLY=ON` embeds only Regular; bold and italic use Regular coverage. The default four-face mode preserves distinct font faces. Font assets are not included in this patch; existing checkout assets are required.

One glyph per visible scalar/owner. 511 cached cmap entries per face: 95 printable ASCII, 128 box drawing, 32 block elements, 256 Braille. Other single scalars use stb cmap; missing coverage uses .notdef. Multi-scalar graphemes are displayed as U+FFFD (or .notdef), without altering the actual logical terminal cells; no contextual Arabic/Indic shaping, bidi, ligatures, mark positioning, variation-selector or emoji-ZWJ shaping. No promise that Lite's metrics/bitmaps match Full. Existing atlas and packed row cache are reused. Cold rasterization can allocate through stb. This is not an allocation-free or adversarial-OOM-hardened parser; the conventional atlas's existing exhaustion fallback and reset policy remain. The CHX owner adapter rejects exhausted atlas state. Style-only changes still repack row instances in the conventional path. Animation-only E2 retained path is separate.

## Standalone real-font tests (no terminal dependencies)

From E3 checkout after applying the incremental patch:

```
cmake -S extensions/font_lite -B build-lite -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-march=native \
  -DESC_LITE_CHX_TEST=ON \
  -DESC_CHX_CHARADE_INCLUDE=/absolute/charade/include \
  -DESC_CHX_VECTORS=/absolute/charade/research/protocol-vectors \
  -DESC_CHX_GPU_TEST=ON
cmake --build build-lite -j
ctest --test-dir build-lite --output-on-failure
./build-lite/esc_lite_bench
```

Disable `ESC_LITE_CHX_TEST` to test only conventional real-font preparation. Add `ESC_LITE_REGULAR_ONLY=ON` for single-face mode. EGL test uses Mesa software graphics, existing E2 synthetic shader fixtures (not a real-font GPU pixel oracle). `ESC_CHX_GPU_TEST=OFF` avoids EGL test.

Root build: use normal ESCapade options and `-DESC_FONT_BACKEND=LITE` (do not disable `ESC_BUILD_FONTS`); point FetchContent at local dependencies. `ESC_BUILD_GL_RENDERER=OFF` permits headless validation without GL dev headers. Full root build and Emscripten still need separate validation. Existing contextual Arabic/fallback font tests are FULL-only. Lite-specific real-font suite remains standalone.
