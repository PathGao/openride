#!/usr/bin/env bash
# Install the development tools into .toolchain/ (docs/DEVELOPMENT.md). Re-runnable: finished parts are skipped,
# downloads are kept in .toolchain/dl/ and checked against the SHA-256 below. Official sources only.
#   Tools/setup.sh                         host sim android hw cad
#   Tools/setup.sh host sim                only those parts
#   Tools/setup.sh sifli                   SiFli SDK for device builds (Windows: runs Tools/setup.ps1)
#   OPENRIDE_TOOLCHAIN=DIR Tools/setup.sh  install somewhere else (default: <repo>/.toolchain)
# Parts: host (firmware/core tests), sim (UI simulator), android, hw (KiCad, Freerouting), cad (enclosure),
#        fonts (only to regenerate firmware/ui/fonts), sifli.
# Windows (Git Bash) downloads everything. Linux uses the distribution's compiler, CMake, Ninja, SDL2, JDK 17 and
# KiCad 9 and says which package is missing.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
T="${OPENRIDE_TOOLCHAIN:-$REPO/.toolchain}"
mkdir -p "$T/dl"
T="$(cd "$T" && pwd)"
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) WIN=1 ;; *) WIN= ;; esac
SDK_COMMIT=99eaaa974101ae3a4bb38e258b13938905896a02   # SiFli-SDK release/v2.5, v2.5.2 (FIRMWARE §1)
JDK=jdk-17.0.21.1+2

say() { printf '\n== %s\n' "$*"; }
die() { printf 'setup: %s\n' "$*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }
# fetch URL SHA256 [NAME]: download into dl/ once, refuse a file whose hash differs
fetch() {
  local f="$T/dl/${3:-$(basename "$1")}"
  if [ -f "$f" ] && [ "$(sha256sum "$f" | cut -d' ' -f1)" = "$2" ]; then echo "$f"; return; fi
  local bar=-sS; [ -t 2 ] && bar=--progress-bar
  curl -fL --retry 5 --retry-all-errors --retry-delay 3 $bar -o "$f.part" "$1" >&2 || die "download failed: $1"
  [ "$(sha256sum "$f.part" | cut -d' ' -f1)" = "$2" ] || { rm -f "$f.part"; die "SHA-256 mismatch: $1"; }
  mv "$f.part" "$f"; echo "$f"
}
# unpack ARCHIVE DEST: extract beside DEST first, then move the entries in, so an interrupted run leaves nothing
# that looks finished. unzip exits 1 on warnings (nanopb's zip uses backslashes).
unpack() {
  local tmp="$2.part"; rm -rf "$tmp"; mkdir -p "$tmp" "$2"
  case "$1" in
    *.zip) unzip -q -o "$1" -d "$tmp" || [ $? -eq 1 ] ;;
    *) tar -xzf "$1" -C "$tmp" ;;
  esac
  mv "$tmp"/* "$2"/; rmdir "$tmp"
}

need_linux() {  # command apt-package
  have "$1" || die "$1 not found. Install it first, e.g. sudo apt install $2"
}

uv_tool() {
  if [ -x "$T/uv/uv" ] || [ -x "$T/uv/uv.exe" ]; then return; fi
  say "uv 0.13.9"
  if [ -n "$WIN" ]; then
    unpack "$(fetch https://github.com/astral-sh/uv/releases/download/0.13.9/uv-x86_64-pc-windows-msvc.zip \
      edd61f7f5728a56cc62455386661860bdfc7bab65872f39b0c25bdcc1d8e1beb)" "$T/uv"
  else
    unpack "$(fetch https://github.com/astral-sh/uv/releases/download/0.13.9/uv-x86_64-unknown-linux-gnu.tar.gz \
      a7fbaff2b9a271d85c1bdb540941090fd1ce011797b4abeb48e4dcd39c2471d5)" "$T/uv.tmp"
    mv "$T/uv.tmp/uv-x86_64-unknown-linux-gnu" "$T/uv"; rmdir "$T/uv.tmp"
  fi
}
export UV_PYTHON_INSTALL_DIR="$T/python" UV_CACHE_DIR="$T/uv-cache" UV_PYTHON_PREFERENCE=only-managed
UV() { "$T/uv/uv" "$@"; }

part_host() {
  uv_tool
  if [ -n "$WIN" ]; then
    if [ ! -d "$T/host/llvm-mingw-20261117-ucrt-x86_64" ]; then
      say "LLVM-MinGW 20261117"
      unpack "$(fetch https://github.com/mstorsjo/llvm-mingw/releases/download/20261117/llvm-mingw-20261117-ucrt-x86_64.zip \
        4d002e330a0f703625aa5ccbc37e96f8f824413e163bfc7336774aabd2c3a412)" "$T/host"
    fi
    if [ ! -d "$T/host/cmake-3.30.2-windows-x86_64" ]; then
      say "CMake 3.30.2"
      unpack "$(fetch https://github.com/Kitware/CMake/releases/download/v3.30.2/cmake-3.30.2-windows-x86_64.zip \
        48bf4b3dc2d668c578e0884cac7878e146b036ca6b5ce4f8b5572f861b004c25)" "$T/host"
    fi
    if [ ! -f "$T/host/ninja/ninja.exe" ]; then
      say "Ninja 1.13.2"
      unpack "$(fetch https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip \
        07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65)" "$T/host/ninja"
    fi
    if [ ! -d "$T/host/nanopb-0.4.9.3-windows-x86" ]; then
      say "nanopb 0.4.9.3"
      unpack "$(fetch https://jpa.kapsi.fi/nanopb/download/nanopb-0.4.9.3-windows-x86.zip \
        3aa1356eb2cc74f52d857b94b590fcd70071f0e12042c78c54979bb8b8c5bf76)" "$T/host"
    fi
  else
    need_linux cc build-essential; need_linux cmake cmake; need_linux ninja ninja-build
    if [ ! -d "$T/host/nanopb-0.4.9.3-linux-x86" ]; then
      say "nanopb 0.4.9.3"
      unpack "$(fetch https://jpa.kapsi.fi/nanopb/download/nanopb-0.4.9.3-linux-x86.tar.gz \
        2f5271feae60f0445ff92a3b7ffe8812114329af9b4bd1ca02fde4510a1217f0)" "$T/host"
    fi
  fi
  # an interrupted install leaves the venv without fitdecode, so test the import, not the folder
  local fitpy="$T/host/fit-venv/bin/python"; [ -n "$WIN" ] && fitpy="$T/host/fit-venv/Scripts/python.exe"
  if ! "$fitpy" -I -c 'import fitdecode' 2>/dev/null; then
    say "fitdecode 0.11.0 (reads FIT files back in tests)"
    UV venv -q --clear --python 3.12 "$T/host/fit-venv"
    UV pip install -q --python "$T/host/fit-venv" fitdecode==0.11.0
  fi
}

# The simulator compiles the SDK's LVGL 9.4 and cJSON: a sparse checkout of just those two, at the pinned commit.
sdk_sparse() {
  local sdk="$T/sifli/SiFli-SDK"
  if [ ! -d "$sdk/.git" ]; then
    say "SiFli-SDK (only external/lvgl_v9 and external/cJSON-1.7.17)"
    rm -rf "$sdk.part"   # cloned beside, so an interrupted run never leaves a clone without the sparse set
    git clone -q --filter=blob:none --no-checkout https://github.com/OpenSiFli/SiFli-SDK "$sdk.part"
    git -C "$sdk.part" sparse-checkout set external/lvgl_v9 external/cJSON-1.7.17
    mv "$sdk.part" "$sdk"
  elif [ "$(git -C "$sdk" rev-parse HEAD)" = "$SDK_COMMIT" ]; then
    return   # full SDK from the sifli part, or a finished sparse one
  fi
  git -C "$sdk" checkout -q "$SDK_COMMIT"
}

part_sim() {
  if [ -n "$WIN" ]; then
    if [ ! -d "$T/host/SDL2-2.32.10" ]; then
      say "SDL2 2.32.10"
      unpack "$(fetch https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-devel-2.32.10-mingw.tar.gz \
        83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2)" "$T/host"
    fi
  else
    [ -f /usr/include/SDL2/SDL.h ] || die "SDL2 headers not found: sudo apt install libsdl2-dev"
  fi
  sdk_sparse
  OPENRIDE_TOOLCHAIN="$T" bash "$REPO/firmware/tools/fetch_testmap.sh"
}

part_jdk() {
  if [ -n "$WIN" ]; then
    [ -d "$T/$JDK" ] && return
    say "Temurin JDK 17.0.21.1+2"
    unpack "$(fetch "https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%2B2/OpenJDK17U-jdk_x64_windows_hotspot_17.0.21.1_2.zip" \
      eafba0944f777abdc74d5aad16049c9b5a1275b6ce99e2939ba9f7f3e6f08c87)" "$T"
  else
    java -version 2>&1 | grep -Eq 'version "(1[7-9]|2[0-9])' || die "JDK 17 not found: sudo apt install openjdk-17-jdk-headless"
  fi
}

part_android() {
  part_jdk
  local sdk="$T/android-sdk" sdkm
  if [ -z "$WIN" ] && [ -n "${ANDROID_HOME:-}" ] && [ -d "$ANDROID_HOME/platforms" ]; then
    echo "using ANDROID_HOME=$ANDROID_HOME"; return
  fi
  if [ ! -d "$sdk/cmdline-tools/latest" ]; then
    say "Android command-line tools 13114758"
    local z tmp="$T/dl/cmdline-tools.tmp"
    if [ -n "$WIN" ]; then
      z="$(fetch https://dl.google.com/android/repository/commandlinetools-win-13114758_latest.zip 98b565cb657b012dae6794cefc0f66ae1efb4690c699b78a614b4a6a3505b003)"
    else
      z="$(fetch https://dl.google.com/android/repository/commandlinetools-linux-13114758_latest.zip 7ec965280a073311c339e571cd5de778b9975026cfcbe79f2b1cdcb1e15317ee)"
    fi
    unpack "$z" "$tmp"; mkdir -p "$sdk/cmdline-tools"; mv "$tmp/cmdline-tools" "$sdk/cmdline-tools/latest"; rmdir "$tmp"
  fi
  if [ -n "$WIN" ]; then sdkm="$sdk/cmdline-tools/latest/bin/sdkmanager.bat"; export JAVA_HOME="$T/$JDK"
  else sdkm="$sdk/cmdline-tools/latest/bin/sdkmanager"; fi
  if [ ! -f "$sdk/licenses/android-sdk-license" ]; then
    say "Android SDK licenses: read them and answer y yourself"
    "$sdkm" --sdk_root="$sdk" --licenses
  fi
  if [ ! -d "$sdk/platforms/android-35" ] || [ ! -d "$sdk/build-tools/34.0.0" ]; then
    say "Android SDK platform 35, build-tools 34.0.0, platform-tools"
    "$sdkm" --sdk_root="$sdk" "platforms;android-35" "build-tools;34.0.0" "platform-tools"
  fi
}

part_hw() {
  part_jdk
  if [ -n "$WIN" ]; then
    if [ ! -x "$T/kicad/bin/kicad-cli.exe" ]; then
      say "KiCad 9.0.9 (unpacked from the official installer, no registry entries)"
      local sz=7z
      have 7z || sz="/c/Program Files/7-Zip/7z.exe"
      [ -x "$sz" ] || have "$sz" || die "7-Zip is needed to unpack the KiCad installer: install it from https://www.7-zip.org"
      local exe; exe="$(fetch https://downloads.kicad.org/kicad/windows/explore/stable/download/kicad-9.0.9-x86_64.exe \
        7f1d315c232e43961ab96c5df8bdbb6b7c0324bf2287b1d573e9509f4c4e6132)"
      rm -rf "$T/kicad.part"
      "$sz" x -y -bso0 -bsp0 -o"$(cygpath -w "$T/kicad.part")" "$(cygpath -w "$exe")" bin etc lib share
      mv "$T/kicad.part" "$T/kicad"
    fi
  else
    kicad-cli version 2>/dev/null | grep -q '^9\.' \
      || die "KiCad 9 not found: sudo add-apt-repository ppa:kicad/kicad-9.0-releases && sudo apt install kicad"
  fi
  if [ ! -f "$T/freerouting/freerouting-1.9.0.jar" ]; then
    say "Freerouting 1.9.0"
    mkdir -p "$T/freerouting"
    cp "$(fetch https://github.com/freerouting/freerouting/releases/download/v1.9.0/freerouting-1.9.0.jar \
      9084a4888937a7f31f857ecc12aa7a37407f51160e4d2892dff9c9bb47ae3102)" "$T/freerouting/"
  fi
}

part_cad() {
  uv_tool
  say "CadQuery environment (hardware/enclosure/uv.lock)"
  (cd "$REPO/hardware/enclosure" && UV_PROJECT_ENVIRONMENT="$T/cad/.venv" UV sync --locked -q)
}

part_fonts() {
  have node && have npm || die "node and npm are needed for lv_font_conv: https://nodejs.org"
  if ! node "$T/host/lv_font_conv/node_modules/lv_font_conv/lv_font_conv.js" --help >/dev/null 2>&1; then
    say "lv_font_conv 1.5.3"
    npm install --silent --prefix "$T/host/lv_font_conv" lv_font_conv@1.5.3
  fi
  local d="$T/host/fonts"; mkdir -p "$d"
  cp "$(fetch https://github.com/notofonts/noto-cjk/raw/Sans2.004/Sans/SubsetOTF/SC/NotoSansSC-Medium.otf \
    7633f5a016d4dd95e685a69633d818aabc4644c4b08e26bd35b1b30c45ed5dda)" "$d/"
  cp "$(fetch https://github.com/notofonts/noto-cjk/raw/Sans2.004/LICENSE 6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2 noto-cjk-LICENSE)" "$d/LICENSE-noto-cjk.txt"
  local z; z="$(fetch https://github.com/googlefonts/roboto-3-classic/releases/download/v3.016/Roboto_v3.016.zip \
    1653dbe12f248da8fb0b9920db7b9496cd677ed3981154f6f15285c8bd4e334f)"
  unzip -q -o -j "$z" hinted/static/RobotoCondensed-Bold.ttf -d "$d"
  cp "$(fetch https://github.com/googlefonts/roboto-3-classic/raw/v3.016/OFL.txt 061402327a96aadb0bfb694a960ed289ecd38d383e396243831ab81feb109c41 roboto-OFL.txt)" "$d/LICENSE-roboto.txt"
}

part_sifli() {
  if [ -n "$WIN" ]; then
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$(cygpath -w "$REPO/Tools/setup.ps1")" -Toolchain "$(cygpath -w "$T")"
    return
  fi
  uv_tool; PATH="$T/uv:$PATH"
  local sdk="$T/sifli/SiFli-SDK"
  if [ -d "$sdk/.git" ]; then git -C "$sdk" sparse-checkout disable
  else git clone -q --filter=blob:none https://github.com/OpenSiFli/SiFli-SDK "$sdk"; fi
  git -C "$sdk" checkout -q "$SDK_COMMIT"
  git -C "$sdk" submodule update -q --init --recursive
  (export SIFLI_SDK_TOOLS_PATH="$T/sifli/tools"; cd "$sdk" && ./install.sh)
}

write_env() {
  cat >"$T/env.sh" <<'EOF'
# Written by Tools/setup.sh. Source it in every new shell: . .toolchain/env.sh
T="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export OPENRIDE_TOOLCHAIN="$T"
_p() { if [ -d "$1" ]; then PATH="$1:$PATH"; fi; }
_p "$T/uv"
export UV_PYTHON_INSTALL_DIR="$T/python" UV_CACHE_DIR="$T/uv-cache" UV_PYTHON_PREFERENCE=only-managed
# firmware/core tests and the simulator (FIRMWARE §16, §5.6)
_p "$T/host/ninja"; _p "$T/host/cmake-3.30.2-windows-x86_64/bin"; _p "$T/host/llvm-mingw-20261117-ucrt-x86_64/bin"
for d in "$T"/host/nanopb-0.4.9.3-*; do if [ -d "$d" ]; then export NANOPB_DIR="$d"; fi; done
for f in "$T/host/fit-venv/Scripts/python.exe" "$T/host/fit-venv/bin/python"; do if [ -x "$f" ]; then export FIT_PYTHON="$f"; fi; done
if [ -d "$T/host/SDL2-2.32.10" ]; then export SDL2_DIR="$T/host/SDL2-2.32.10/x86_64-w64-mingw32/lib/cmake/SDL2"; fi
# Android (ANDROID §17); the Gradle wrapper downloads Gradle into gradle-home
if [ -d "$T/jdk-17.0.21.1+2" ]; then export JAVA_HOME="$T/jdk-17.0.21.1+2"; _p "$JAVA_HOME/bin"; fi
if [ -d "$T/android-sdk" ]; then
  export ANDROID_HOME="$T/android-sdk" ANDROID_AVD_HOME="$T/avd"
  _p "$ANDROID_HOME/cmdline-tools/latest/bin"; _p "$ANDROID_HOME/platform-tools"; _p "$ANDROID_HOME/emulator"
fi
export GRADLE_USER_HOME="$T/gradle-home"
# hardware: KiCad 9.0.9, Freerouting, CadQuery venv
_p "$T/kicad/bin"
export FREEROUTING_JAR="$T/freerouting/freerouting-1.9.0.jar" CAD_VENV="$T/cad/.venv"
unset -f _p; unset T d f
EOF
}

parts=("$@"); [ ${#parts[@]} -gt 0 ] || parts=(host sim android hw cad)
for p in "${parts[@]}"; do
  case "$p" in
    host|sim|android|hw|cad|fonts|sifli) ;;
    *) die "unknown part: $p (host sim android hw cad fonts sifli)" ;;
  esac
done
write_env
for p in "${parts[@]}"; do "part_$p"; done
say "done. In every new shell: . \"$T/env.sh\""
