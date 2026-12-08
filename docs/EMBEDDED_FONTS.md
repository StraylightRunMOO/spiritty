# ESCapade compile-time embedded fonts

Default remains ObelMono, four static faces. Selection is local, explicit and offline; no configure-time font download. Both root and standalone Lite builds share `cmake/EmbedFonts.cmake`. FULL accepts a complete four-face static TrueType family; regular-only is currently LITE only. `ESC_EMBED_FONT_*` are CMake file paths. The build-selected license notice is installed by the root project. Distribute the corresponding notices with the browser assets as well; the WASM output directory is not an install prefix.

## Browser or native Lite: single face

```sh
# For an Emscripten build prefix this invocation with emcmake and add
# -DESC_BUILD_WASM=ON -DESC_BUILD_GL_RENDERER=OFF.
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DESC_FONT_BACKEND=LITE -DESC_LITE_REGULAR_ONLY=ON \
  -DESC_EMBED_FONT_REGULAR=/absolute/path/Regular.ttf \
  -DESC_EMBED_FONT_LICENSE=/absolute/path/OFL.txt
```

In single-face mode bold/italic use regular coverage; synthetic styling is not implemented. To use distinct real faces set `ESC_LITE_REGULAR_ONLY=OFF` and specify `ESC_EMBED_FONT_BOLD`, `ESC_EMBED_FONT_ITALIC`, and `ESC_EMBED_FONT_BOLD_ITALIC` as well. The custom validation requires static uncompressed TrueType (glyf), 95 printable ASCII mappings of equal nonzero advance, U+FFFD, and equal ASCII advance in em units across selected faces. The report includes coverage of grid and basic Powerline symbols; it does not guarantee non-ASCII width, glyph appearance, vertical alignment, safe parsing, or font family consistency. Use trusted build assets only. FontTools is required for custom validation (not for unmodified default embedding).

## Offline font preparation

```sh
python -m pip install fonttools
python tools/font_assets.py audit /path/to/font.ttf
python tools/font_assets.py static '/path/to/GeistMono[wght].ttf' /tmp/regular.ttf wght=400
python tools/font_assets.py subset-lite /tmp/regular.ttf /tmp/grid.ttf --profile grid
```

`static` pins every variable axis (unspecified axes use defaults); it does not add runtime variable rasterization. `subset-lite` removes shaping and hinting tables and keeps either ASCII, box, block, Braille, seven basic Powerline symbols and replacement (`grid`), or additionally requested Latin, Greek, Cyrillic, combining marks and arrows/math ranges (`grid-plus`). Only present glyphs are retained. These subsets are inappropriate for FULL or a future shaping backend: retain original GSUB/GPOS tables for those. Respect the selected font's license and any reserved font names when distributing modified fonts. No font binaries are included in the patch.

## Verification on local source snapshot

- Default ObelMono four-face standalone: 10/10 CPU tests.
- DejaVu Sans Mono regular-only custom: 11/11 including EGL (synthetic shader fixtures, Mesa software driver).
- ObelMono grid subset: 10/10 CPU tests, 10/10 Clang ASan/UBSan, including real CHX owner-mask atlas.
- Missing glyph bug fixed: Lite uses U+FFFD when cmap lookup returns zero, rather than relying on potentially blank glyph zero.
- Synthetic TrueType variation test: wght 400..700, interpolated outline at 550 matches expected midpoint; static output has no fvar and usWeightClass=550. Raw variable font and proportional Lato rejected by embedding validation. No actual Geist file was available (network DNS blocked).
- Supplied kb_text_shape v2.33 and stb_truetype v1.28 compiled as strict C11 with third-party header treated as a system include. KB shaped `office`, decomposed e + acute, and Arabic salam to 6, 1 and 3 glyphs using DejaVu Sans Mono; not a conformance or comparative performance test. stb rendered A from existing ObelMono at 14 px. No production shaper/rasterizer switch in this patch. Both headers explicitly prohibit untrusted font input.
- Root native Lite configuration succeeds with uploaded utf8proc 2.12.0 (not original pin 2.9.0); build blocked by supplied Memento 2.0.0, lacking `memento_heap_release_caches`, `memento_heap_aligned_alloc`, `memento_heap_mfree`. Need exact pin 5d61027fe061675b2945d6c5ae9a8c465cb16ada (v3.1.1). Telnetty reports 1.2.1, but archive SHA differs from original pin; demo not built. Emscripten unavailable. No full-root regression or WASM size measurements claimed.

## Further work

Compare original Geist Mono, JetBrains Mono, Iosevka Term, Cascadia Mono and compact bitmap families against the original ObelMono. Use static instances or a variation-aware shaper *and* rasterizer. Measure actual raw/gzip/Brotli final WASM sizes, not just font payloads. Separate optional Nerd Font symbols into a fallback atlas with explicit width policy; implement procedural box/block/Braille geometry and contextual shaping separately. Full font validation and glyph metrics across weights remain outstanding.
