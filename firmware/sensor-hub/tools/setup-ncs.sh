#!/usr/bin/env bash
# Installs the nRF Connect SDK toolchain and the sdk-ant workspace under .toolchain/ncs (docs/SENSOR-HUB.md §5).
# Official sources only: nrfutil from files.nordicsemi.com, the toolchain bundle through nrfutil sdk-manager,
# sdk-ant and sdk-nrf from GitHub through west. Safe to run again: every step skips what is already there.
#   bash firmware/sensor-hub/tools/setup-ncs.sh [path/to/.toolchain]
set -euo pipefail

SDK_ANT_REV=v2.1.1          # pins sdk-nrf v3.2.4 in its west.yml
NCS_VER=v3.2.4
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
T="${1:-${OPENRIDE_TOOLCHAIN:-$ROOT/.toolchain}}"
N="$T/ncs"
mkdir -p "$N/bin"
export NRFUTIL_HOME="$N/nrfutil-home"

case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) TRIPLE=x86_64-pc-windows-msvc; EXE=nrfutil.exe ;;
  Darwin) TRIPLE=universal-apple-darwin; EXE=nrfutil ;;
  *) TRIPLE=x86_64-unknown-linux-gnu; EXE=nrfutil ;;
esac
NRFUTIL="$N/bin/$EXE"
if [ ! -x "$NRFUTIL" ]; then
  curl -fL --retry 3 -o "$NRFUTIL.part" \
    "https://files.nordicsemi.com/ui/api/v1/download?repoKey=swtools&path=external/nrfutil/executables/$TRIPLE/$EXE&isNativeBrowsing=false"
  mv "$NRFUTIL.part" "$NRFUTIL"
  chmod +x "$NRFUTIL"
fi

"$NRFUTIL" install sdk-manager --force >/dev/null
"$NRFUTIL" sdk-manager config install-dir set "$N/sdk-manager"
"$NRFUTIL" sdk-manager toolchain install --ncs-version "$NCS_VER"

run() { "$NRFUTIL" sdk-manager toolchain launch --ncs-version "$NCS_VER" -- "$@"; }

WS="$N/ws"
if [ ! -d "$WS/.west" ]; then
  run west init -m https://github.com/ant-nrfconnect/sdk-ant --mr "$SDK_ANT_REV" "$WS"
fi
(cd "$WS" && run west update --narrow -o=--depth=1)
echo "NCS $NCS_VER + sdk-ant $SDK_ANT_REV ready in $WS"
