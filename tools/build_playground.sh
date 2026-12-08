#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
charade="${1:?usage: bash tools/build_playground.sh /path/to/charade}"
charade="$(cd "$charade" && pwd)"
rev=a5ca70cf9ad4772804f97db5ac5104bd52efe217
test "$(git -C "$charade" rev-parse HEAD)" = "$rev" || { echo "Expected Charade $rev" >&2; exit 1; }
version=0.3.0-261202-b033dc7
npm install --prefix "$root/ts" --no-save --package-lock=false --ignore-scripts "unkernel@$version"
cmake -S "$charade" -B "$root/build-guest" \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_EXE_LINKER_FLAGS=-static \
  -DCMAKE_BUILD_TYPE=Release -DCHARADE_NATIVE=OFF \
  -DCHARADE_BUILD_TESTS=OFF -DCHARADE_BUILD_BENCHMARKS=OFF
targets=(lab components motion dashboard layout editor counter)
for i in "${!targets[@]}"; do targets[$i]="charade_${targets[$i]}"; done
cmake --build "$root/build-guest" -j2 --target "${targets[@]}"
# Downstream example uses exactly the same pinned Charade headers.
aarch64-linux-gnu-gcc -std=c11 -pedantic -Wall -Wextra -Werror -O2 -static \
  -D_POSIX_C_SOURCE=200809L -I"$charade/include" \
  "$root/tools/guest/charade_offworld.c" -lm -o "$root/build-guest/charade_offworld"
targets+=(charade_offworld)
mkdir -p "$root/ts/public/guest"
install -m 644 "$root/tools/dream-rootfs/ashrc" "$root/ts/public/guest/dream-shrc"
for target in "${targets[@]}"; do
  bin="$root/build-guest/$target"
  aarch64-linux-gnu-readelf -h "$bin" | grep -q 'AArch64'
  if aarch64-linux-gnu-readelf -l "$bin" | grep 'INTERP'; then
    echo "Guest binary is dynamically linked: $bin" >&2; exit 1
  fi
  install -m 644 "$bin" "$root/ts/public/guest/$target"
done
node "$root/ts/tools/stage-unkernel.mjs" "$charade" "$version"
