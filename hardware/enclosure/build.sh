#!/usr/bin/env bash
# Regenerate and check the enclosure: bash hardware/enclosure/build.sh (a few minutes).
# Fit checks, then the GLB with a trimesh load-back, STEP/STL with a read-back check, review renders, then the projected
# three views and the outline check against reference/<case>.json, all into out/.
set -euo pipefail
cd "$(dirname "$0")"
. "${OPENRIDE_TOOLCHAIN:-$(cd ../.. && pwd)/.toolchain}/env.sh"
export UV_PROJECT_ENVIRONMENT="$CAD_VENV" UV_CACHE_DIR="$OPENRIDE_TOOLCHAIN/cad/uv-cache"
uv sync --locked -q
uv run --locked python test_drawing.py
uv run --locked python test_studio.py
for case in 35; do  # 3.5-inch long case; the 2.8-inch short case is paused (DESIGN 2026-12-02)
  export OPENRIDE_CASE=$case
  uv run --locked python test_fit.py
  uv run --locked python enclosure.py "out/$case"
  uv run --locked python render.py "out/$case"
  uv run --locked python drawing.py "out/$case"
done
