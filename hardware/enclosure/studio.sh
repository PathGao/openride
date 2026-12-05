#!/usr/bin/env bash
# Enclosure studio for one case: OPENRIDE_CASE=35 bash hardware/enclosure/studio.sh [PORT], then open http://127.0.0.1:8765.
# Diff a part between two versions: bash hardware/enclosure/studio.sh diff A B [PART]. See studio.py.
set -euo pipefail
cd "$(dirname "$0")"
. "${OPENRIDE_TOOLCHAIN:-$(cd ../.. && pwd)/.toolchain}/env.sh"
export UV_PROJECT_ENVIRONMENT="$CAD_VENV" UV_CACHE_DIR="$OPENRIDE_TOOLCHAIN/cad/uv-cache"
uv sync --locked -q
exec uv run --locked python studio.py "$@"
