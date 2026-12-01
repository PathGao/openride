#!/usr/bin/env bash
# Fetch public Mapsforge .map files for the map tests, the simulator and map_bench (MAPFORMAT §4, §15).
#   . .toolchain/env.sh && firmware/tools/fetch_testmap.sh          macau.map (2.4 MB): host test and simulator
#   firmware/tools/fetch_testmap.sh shanghai                          shanghai.map (29 MB): the city benchmark
# Files go to $OPENRIDE_TOOLCHAIN/maps/, never into the repository. Map data © OpenStreetMap contributors, ODbL;
# the files are made by the Mapsforge project (download.mapsforge.org).
set -euo pipefail
dir="${OPENRIDE_TOOLCHAIN:-$(cd "$(dirname "$0")/../../.toolchain" && pwd)}/maps"
mkdir -p "$dir"
for name in "${@:-macau}"; do
  out="$dir/$name.map"
  if [ -s "$out" ]; then echo "$out already there"; continue; fi
  curl -fL --retry 3 -o "$out.part" "https://download.mapsforge.org/maps/v5/asia/china/$name.map"
  if [ "$(head -c 20 "$out.part")" != "mapsforge binary OSM" ]; then rm -f "$out.part"; echo "$name: not a mapsforge file" >&2; exit 1; fi
  mv "$out.part" "$out"
  echo "$out"
done
