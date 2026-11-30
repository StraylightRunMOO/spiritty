# Refactor merge validation

The merge reconciles local RC commit `5ee27a5` with remote refactor commit
`8d2782748b14a8651aaf7f6f0f8e6e77bce959be`, preserving both histories.

Remote terminal behavior now uses the ESCapade API: DECSTBM scroll regions
(including top-anchored history capture), scrollback navigation, palette/color
updates, bracketed paste, OSC 8 hit testing, OSC 52 clipboard request events,
xterm mouse reporting, and CJK/emoji widths. C++ and browser bindings expose the
controls, and browser/native input routes through the shared core. The remote
Unicode tests are retained alongside additional integration regressions.

The validated RC FreeType/HarfBuzz/ObelMono pipeline replaces the remote stb/IBM
Plex renderer. Its explicit allocator ownership and existing lifecycle fixes are
retained. The RC dependency/compiler pins are retained except for the remote
Telnetty C repository migration: `telnetty.h` is pinned to C release 1.2.1 at
`cea57bd22d9dd1686968886ce069de2eee775d0f`. Memento stays at v3.1.1.
The old namespace and duplicate font machinery are removed from the merged tree.

The URI table holds at most 256 distinct targets without retargeting old cells
when full. URI tags use the existing cell padding, preserving the 80-byte cell
layout and transactional resize. Clipboard queries are ignored; hosts receive
copied/borrowed request events through their normal callback APIs.

Validation on the existing Linux ARM64 host:

- Clang Release and GCC Release pass 171 C behavior tests, the C++17 facade,
  native GL and deterministic network replay. Both suspenders and thread network
  configurations use the migrated Telnetty C pin.
- Headless ASan/UBSan/LeakSanitizer checks pass. Both sanitizer-backed fuzz harnesses
  complete bounded 30-second runs; the terminal harness now exercises paste,
  viewport, palette, mouse and URI lookup APIs as well as writes/resizing.
- Clang-Tidy passes with warnings treated as errors. The path analyzer reports no
  maintained-source warnings; the previously reviewed upstream Memento finding
  remains visible, as described in the original RC validation.
- Regenerated WASM declarations, TypeScript typecheck and Vite production build pass.
- Browser checks pass for the original rendering/input suite plus structured
  clipboard events, bracketed paste, palette changes, hyperlink hit tests, history
  controls/wheel navigation, SGR mouse reports and replacing/restoring fonts.
- The actual GLFW/ImGui window passes keyboard-to-TCP, drag selection, clipboard
  copy/paste, resize and normal-close checks.
- Separate installed C and C++ consumers build, link and run.

Compact results are recorded in [merge-checks.txt](merge-checks.txt). The original
RC performance measurements predate this integration; no new speedup claim is
made. macOS, physical HiDPI checks and remote CI sign-off remain pending.
