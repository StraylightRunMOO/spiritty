# Alpine / ESCapade playground (integration branch)

Status: initial implementation, **not a published or validated browser release**.

The browser page is `ts/playground.html`. It uses the same ESCapade WASM renderer,
bundled ObelMono, Dream background #262334, keyboard/mouse input and C terminal
parser as the ordinary browser demo. It boots pinned Alpine through unkernel.
No Wisp service, guest network, persistent disk or account is needed. The default
guest configuration is one CPU and inline execution for non-isolated static hosts.
The fixed 100x40 terminal deliberately scrolls horizontally on small devices.

## Build

Use Ubuntu 24.04, Node 24, Emscripten 5.0.7, CMake, and
gcc-aarch64-linux-gnu plus libc6-dev-arm64-cross.

```sh
git clone https://github.com/StraylightRunMOO/charade.git ../charade
git -C ../charade checkout a5ca70cf9ad4772804f97db5ac5104bd52efe217
npm ci --prefix ts
bash tools/build_playground.sh ../charade
emcmake cmake -S . -B build-wasm -DESC_BUILD_WASM=ON \
  -DESC_BUILD_EXAMPLES=OFF -DESC_FONT_BACKEND=LITE -DCMAKE_BUILD_TYPE=Release
PATH="$PWD/ts/node_modules/.bin:$PATH" cmake --build build-wasm -j2
npm run build --prefix ts
npm run preview --prefix ts -- --host 127.0.0.1
```

Open http://127.0.0.1:4173/playground.html. The script pins unkernel to
0.3.0-261202-b033dc7, uses the SDK's hash-checked Alpine fetch, and stages
the SDK's assets together, rather than bundling the kernel into ESCapade.
The guest binaries are statically linked AArch64 GNU/Linux binaries (glibc,
not musl); they must pass real guest execution tests. No guest compiler or apk
installation is needed. The pristine Alpine EROFS is unchanged; a temporary
read-only 9p mount delivers the binaries into its ephemeral writable overlay
at /usr/local/bin. This is a prepackaged demo environment, not a rebuilt
Alpine filesystem image.

`charade_lab` is the interactive RC1 sample; the stock components,
motion, layout, dashboard, editor and counter are the existing examples.
Some are one-shot specimens and return to a shell. This is not yet fourteen
individually interactive Dream components or an interactive CHARADE-X gallery.

## Verification / deployment gates

- Build the real ESCapade WASM module and every guest ELF.
- Serve the production bundle without cross-origin isolation; verify that
  Alpine boots, the lab draws, keyboard input produces real guest output,
  uname -m is aarch64, and switching sessions never mixes old PTY output.
- Verify range requests and all relative URLs beneath a repository path.
- Verify the individual components and mobile input separately.
- Review redistribution of Linux, Alpine packages, static GNU toolchain
  runtime, and third-party libraries/fonts. Notices and source links are a
  staging aid, not a conclusion that corresponding-source obligations are met.
  Provide complete applicable corresponding source before public deployment.
- Configure Settings > Pages > Build and deployment > GitHub Actions after
  reviewing the integration branch; do not replace an existing Pages site
  until the build and licensing gates pass.

## E4/E5/E6 sequencing

The upstream feature branch ends at the standalone E4 presenter. Recover
and commit the native production integration patch first, then implement
the WebGL lifecycle (context loss, resize, linear framebuffer and whole-frame
fallback). Keep ANSI and CHARADE-X as explicitly selected sources. A guest
binary stream must use a separate pipe, not the shell PTY's ANSI parser.

E5.1: extend the retained shaders with decoration primitives and compare
to the scalar oracle, including transform, overlap, underline color and
wide-cell cases. E5.2: implement bounded local glow with cached glyph masks
and reference parity; do not introduce frame-global bloom as a substitute.
E5.3: implement ordered destination-dependent blending using legal GL/GLES
ping-pong targets; never sample from the draw attachment. Keep ordinary
source-over fast. E5.4: port the Dream specimens to the real extended
producer and integrate explicit rich-frame mode in the browser. Test
normal/reduced-motion animation and unsupported-style fallback. E6 can
then use precise expanded pixel damage including transformed and glowing
ink from both old and new frames. Keep E5 and E6 separate until full-frame
reference comparisons pass.

No E5 GPU changes are included in this branch yet.
