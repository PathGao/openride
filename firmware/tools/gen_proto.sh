#!/bin/sh
# Regenerate nanopb C code from proto/ and refresh the nanopb runtime. Safe to rerun.
# Needs NANOPB_DIR (set by .toolchain/env.sh) pointing at the nanopb 0.4.9.3 binary package.
set -eu
: "${NANOPB_DIR:?source .toolchain/env.sh first}"
root="$(cd "$(dirname "$0")/../.." && pwd)"
out="$root/firmware/core/proto"
rm -rf "$out" && mkdir -p "$out"
cd "$root/proto"
"$NANOPB_DIR/generator-bin/nanopb_generator" -q -I . -D "$out" openride/link/*.proto openride/hub/*.proto   # hub: main <-> sensor hub (docs/SENSOR-HUB.md)
rt="$root/firmware/third_party/nanopb"
mkdir -p "$rt"
for f in pb.h pb_common.c pb_common.h pb_decode.c pb_decode.h pb_encode.c pb_encode.h LICENSE.txt; do
  cp "$NANOPB_DIR/$f" "$rt/$f"
done
grep -o 'nanopb-[0-9.]*' "$out/openride/link/link.pb.h" | head -1 > "$rt/VERSION"
