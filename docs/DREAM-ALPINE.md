# Dream Alpine image

The default playground currently downloads the SDK-version-matched stock
Alpine 3.24.4 EROFS using unkernel's hash-verifying fetchDistro(), then
copies Charade binaries into the guest's ephemeral writable overlay. Neither
the root filesystem nor the kernel is committed to this Git repository.
The built static site contains a copy of each.

This optional builder bakes the same binaries, Zsh and two offline plugins
into a separate EROFS root. The ordinary stock image remains the fallback.
It preserves unkernel's distro identity, init and terminal service, changes
only the unprivileged user login shell, and uses a separate image id. The
custom image has no optimized KWDISTRO prefetch header. Keep the guest
network disabled. Do not deploy before testing and redistribution review.

## Inputs

- Stock `ts/public/distros/alpine.erofs` from tools/build_playground.sh.
- Static AArch64 demo ELFs from `ts/public/guest`.
- Trusted signed Alpine **v3.24 aarch64** APK bundle: zsh,
  zsh-autosuggestions, zsh-syntax-highlighting and all needed dependencies.
  Resolve the bundle against the matching Alpine main/community repositories
  in a disposable Alpine build environment, not against edge. For example,
  in an Alpine v3.24 environment with both repositories enabled:
  `apk fetch --arch aarch64 --recursive --output /out zsh zsh-autosuggestions zsh-syntax-highlighting`.
  Inspect versions, preserve original APKs and create SHA256SUMS with
  `(cd /out && sha256sum *.apk > SHA256SUMS)`. Review the lock and source
  provenance before reuse. This is a recipe, not a supplied package lock.
- Linux disposable builder with root, erofs-utils supporting extraction
  with xattrs and the upstream image compression, binutils, native AArch64
  or working AArch64 binfmt emulation. A chroot is not a security sandbox.

```sh
sudo bash tools/build_dream_image.sh \
    ts/public/distros/alpine.erofs /path/to/locked-apks \
    ts/public/guest /tmp/alpine-dream.erofs
# For local browser testing only (keep the original image separately):
cp /tmp/alpine-dream.erofs ts/public/distros/alpine.erofs
npm run build --prefix ts
npm run preview --prefix ts -- --host 127.0.0.1
```

The pinned SDK can boot custom EROFS images labelled kwroot, with its normal
init and terminal server. Use a fresh nonpersistent boot. The playground uses one bounded full-image GET per boot and a read-only
memory-backed disk; HTTP ranges are no longer required. No rootfs, APKs or binaries added
to Git by this change. No claim of byte-identical builds or verified package
versions. The release builder should archive exact inputs, corresponding
source and notices, publish a checksum, and ideally adopt unkernel's
upstream image-layout tooling for larger images.

## Pages publishing and mobile support

The Alpine Dream workflow builds the custom Zsh image, tests the static
bundle under /spiritty/ and exercises both desktop and emulated mobile PTY
input. It retains the exact signed APK inputs and image checksum reports.
After the applicable corresponding-source and package license review,
dispatch Alpine Dream from master with publish=true. Only a successful
test job uploads ts/dist and deploys it. The ordinary Alpine playground
workflow remains the stock-image fallback; deploying either replaces the
same Pages site. Exact inputs are retained for review, not asserted to be
a reproducible release lock or complete corresponding source.

The standalone WASM demo does not require WebAssembly JSPI. The pinned
unkernel Linux kernel does; Safari 27 and other JSPI-capable browsers
can attempt boot, whereas Safari 26 and earlier cannot. An actual iPhone
device acceptance test is still required for the software keyboard.

The shell sizes its PTY to the viewport, including the reduced visual
viewport when the keyboard opens. OFFWORLD and other fixed-grid apps
retain a 100x40 terminal and pan on narrow screens. Tap Keyboard or tap
the shell to type; use the accessory buttons for Esc, Tab, Ctrl and arrows.
Ctrl is a one-shot modifier for ASCII letters. No keyboard is forced open
by the asynchronous VM boot; mobile browsers require a trusted gesture.

## Acceptance

- Offline boot on a nonisolated browser origin, no external guest network.
- `echo $SHELL` and `ps` show Zsh for the ordinary user; root remains sh.
- Prompt, completion, history, autosuggestions, syntax colors, right prompt,
  UTF-8, mouse/selection and clipboard work in ESCapade.
- Every baked Charade demo launches and returns to Zsh; no redundant
  transfer of separately staged demos when already present.
- Record compressed bytes, cold/warm boot-to-prompt, RSS/guest memory,
  and screenshot from real browser. Keep stock image as regression control.
- Verify Alpine package source and license obligations before public release.
