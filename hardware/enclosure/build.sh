#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tools="${OPENRIDE_TOOLCHAIN:-$(cd ../.. && pwd)/.toolchain}"
export UV_PROJECT_ENVIRONMENT="${UV_PROJECT_ENVIRONMENT:-$tools/cad}"
export UV_CACHE_DIR="${UV_CACHE_DIR:-$tools/uv}" MPLCONFIGDIR="${MPLCONFIGDIR:-$tools/mpl}"
uv run --locked python -B -m unittest -v test_fit
uv run --locked python -B enclosure.py
uv run --locked python -B review.py
