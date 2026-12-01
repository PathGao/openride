#!/usr/bin/env bash
# Build the sensor hub hex for one target inside the NCS toolchain from setup-ncs.sh (docs/SENSOR-HUB.md §5).
#   bash firmware/sensor-hub/tools/build.sh <board> [module]      e.g.  nrf54l15dk/nrf54l10/cpuapp e73_2g4m54lp
# Output: firmware/build/hub-<board with / as _>[-module]/merged.hex (and zephyr/zephyr.hex).
set -euo pipefail
NCS_VER=v3.2.4
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
T="${OPENRIDE_TOOLCHAIN:-$ROOT/.toolchain}"
[ -d "$T/ncs" ] || T="$(cd "$ROOT/../../openride/.toolchain" 2>/dev/null && pwd)"   # worktrees share the main checkout's
N="$T/ncs"
export NRFUTIL_HOME="$N/nrfutil-home"
BOARD="$1"; MODULE="${2:-}"
OUT="$ROOT/firmware/build/hub-${BOARD//\//_}${MODULE:+-$MODULE}"
ARGS=()
[ -n "$MODULE" ] && ARGS+=(-DEXTRA_DTC_OVERLAY_FILE="boards/$MODULE.overlay" -DEXTRA_CONF_FILE="boards/$MODULE.conf")
cd "$N/ws"
"$N/bin/nrfutil"* sdk-manager toolchain launch --ncs-version "$NCS_VER" -- \
  west build -p auto -b "$BOARD" -d "$OUT" "$ROOT/firmware/sensor-hub/app" -- "${ARGS[@]}"
