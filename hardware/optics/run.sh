#!/usr/bin/env bash
# Light-edge optics: behaviour tests, then the sweep into out/ (bash hardware/optics/run.sh [--quick]).
# Full run about 25 minutes on 16 cores; --quick uses 1/8 of the photons to check the pipeline.
set -euo pipefail
cd "$(dirname "$0")"
. "${OPENRIDE_TOOLCHAIN:-/d/Code_Projects/openride/.toolchain}/env.sh"
export UV_PROJECT_ENVIRONMENT="$OPENRIDE_TOOLCHAIN/optics/.venv" UV_CACHE_DIR="$OPENRIDE_TOOLCHAIN/cad/uv-cache"
uv sync --locked -q
uv run --locked python test_mc.py
uv run --locked python sweep.py "$@"
