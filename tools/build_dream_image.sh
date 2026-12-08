#!/usr/bin/env bash
# Optional development image. Run only in a disposable Linux builder with
# trusted inputs; chroot executes signed Alpine package code as root.
set -euo pipefail
if [[ $# != 4 ]]; then
    echo "usage: sudo bash tools/build_dream_image.sh BASE.erofs APK_DIR DEMO_BIN_DIR OUTPUT.erofs" >&2
    exit 2
fi
[[ $EUID == 0 ]] || { echo "Run in a disposable root-capable builder" >&2; exit 1; }
repo="$(cd "$(dirname "$0")/.." && pwd)"
base="$(realpath "$1")"
apks="$(realpath "$2")"
demos="$(realpath "$3")"
out="$(realpath -m "$4")"
[[ "$base" != "$out" && ! -e "$out" ]] || { echo "Refusing to overwrite an image" >&2; exit 1; }
[[ -f "$apks/SHA256SUMS" ]] || { echo "Missing APK lock manifest" >&2; exit 1; }
(cd "$apks" && sha256sum --strict --check SHA256SUMS)
shopt -s nullglob
packages=("$apks/"*.apk)
(( ${#packages[@]} > 0 )) || { echo "No APKs" >&2; exit 1; }
# Require every package being installed to occur exactly once in the lock.
for p in "${packages[@]}"; do
    n="$(basename "$p")"
    [[ $(awk -v n="$n" '$2 == n || $2 == "*" n {c++} END {print c+0}' "$apks/SHA256SUMS") == 1 ]] || {
        echo "Unlocked APK: $n" >&2; exit 1;
    }
done
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
root="$work/root"
mkdir "$root"
fsck.erofs --extract="$root" --xattrs "$base"
# Verify unkernel distro metadata before altering it.
[[ "$(cat "$root/usr/lib/kw-distro")" == alpine ]]
[[ -x "$root/sbin/init" || -x "$root/usr/local/sbin/kw-init" ]]
[[ "$(awk -F: '$1=="user"{print $3 ":" $4 ":" $6}' "$root/etc/passwd")" == "1000:1000:/home/user" ]]
# Native AArch64 or a disposable host with aarch64 binfmt registered.
chroot "$root" /bin/sh -c 'test "$(uname -m)" = aarch64'
mkdir "$root/tmp/dream-apks"
cp -- "${packages[@]}" "$root/tmp/dream-apks/"
# No repositories are contacted. apk must verify the existing Alpine keys.
chroot "$root" /bin/sh -c 'apk add --no-network --no-cache /tmp/dream-apks/*.apk'
rm -rf "$root/tmp/dream-apks"
# Remove checksum-specific file pins, following unkernel's Alpine builder.
sed -i 's/><.*//' "$root/etc/apk/world"
for p in zsh zsh-autosuggestions zsh-syntax-highlighting; do
    chroot "$root" /sbin/apk info -e "$p"
done
[[ -x "$root/bin/zsh" ]]
grep -qxF /bin/zsh "$root/etc/shells" || echo /bin/zsh >> "$root/etc/shells"
sed -i '/^user:/s@:[^:]*$@:/bin/zsh@' "$root/etc/passwd"
install -m 0644 -o 1000 -g 1000 "$repo/tools/dream-rootfs/zshrc" "$root/home/user/.zshrc"
chroot "$root" /bin/zsh -n /home/user/.zshrc
install -D -m 0644 "$repo/tools/dream-rootfs/ashrc" "$root/usr/local/share/escapade/dream-shrc"
mkdir -p "$root/usr/local/bin"
for name in lab components motion dashboard layout editor counter offworld; do
    bin="$demos/charade_$name"
    readelf -h "$bin" | grep 'AArch64' >/dev/null
    if readelf -l "$bin" | grep INTERP >/dev/null; then
        echo "Guest demo must be static: $bin" >&2; exit 1
    fi
    install -m 0755 "$bin" "$root/usr/local/bin/"
done
# Retain original distro name for the SDK; distinguish this image from stock.
# Image id is provenance, not a claim of byte-reproducible mkfs output.
{
    sha256sum "$base" | cut -d' ' -f1
    cat "$apks/SHA256SUMS"
    sha256sum "$repo/tools/dream-rootfs/zshrc" "$repo/tools/dream-rootfs/ashrc" | cut -d' ' -f1
    for name in lab components motion dashboard layout editor counter offworld; do
        sha256sum "$demos/charade_$name" | cut -d' ' -f1
    done
} > "$root/usr/lib/escapade-dream-inputs"
id="$(sha256sum "$root/usr/lib/escapade-dream-inputs" | cut -c1-24)"
printf 'alpine-dream-%s\n' "$id" > "$root/usr/lib/kw-image"
mkdir -p "$(dirname "$out")"
mkfs.erofs -L kwroot -zzstd,level=15 "$work/dream.erofs" "$root"
fsck.erofs --extract "$work/dream.erofs"
mv "$work/dream.erofs" "$out"
sha256sum "$out"
