#!/usr/bin/env bash
# Regenerate, route, check and export the devkit bridge board: bash hardware/devkit-bridge/build.sh
# The generator and build steps are the screen adapters' (hardware/adapter/gen.py variant "bridge", adapter/build.sh).
exec bash "$(dirname "$0")/../adapter/build.sh" bridge
