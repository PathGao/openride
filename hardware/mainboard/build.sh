#!/usr/bin/env bash
# Mainboard build in two tiers (hardware/README.md):
#   bash hardware/mainboard/build.sh        fast, about 20-30 s: tests, doc check, schematic, ERC, netlist check,
#                                           sync onto the board, placement score against placement-gate.json
#   bash hardware/mainboard/build.sh slow   fast first, then schematic PDF, BOM, DRC; once the board is routed
#                                           (DRC finds nothing unconnected) also the order files (../export_fab.sh)
# A board whose placement misses the gate never reaches the slow tier. Routing is paused until the panel datasheets
# are in (PROTOTYPE §12), so DRC allows only unconnected items (drc_summary.py --placement) until then.
set -euo pipefail
cd "$(dirname "$0")"
. "${OPENRIDE_TOOLCHAIN:-$(cd ../.. && pwd)/.toolchain}/env.sh"
export KICAD_SHARE="$(dirname "$(command -v kicad-cli)")/../share/kicad"
PY="$(dirname "$(command -v kicad-cli)")/python.exe"; [ -x "$PY" ] || PY=python3  # Linux: the distribution Python has pcbnew

"$PY" test_gen.py
"$PY" test_place.py
"$PY" check_docs.py  # PROTOTYPE 3.1, 3.2, 3.4 say what gen.py wires
"$PY" gen.py sch
"$PY" gen.py fp
mkdir -p out
kicad-cli sch erc --severity-all --exit-code-violations -o out/erc.rpt mainboard.kicad_sch
echo "ERC: $(tail -n 3 out/erc.rpt | tr '\n' ' ')"
kicad-cli sch export netlist --format kicadsexpr -o out/mainboard.net mainboard.kicad_sch
"$PY" gen.py check out/mainboard.net
# the board file is source data once it exists (placement, hand routing): sync it, never regenerate it
if [ -f mainboard.kicad_pcb ]; then "$PY" sync.py out/mainboard.net; else "$PY" gen.py pcb out/mainboard.net; fi
"$PY" test_sync.py
"$PY" place.py score
[ "${1:-}" = slow ] || exit 0

kicad-cli sch export pdf -o out/mainboard-schematic.pdf mainboard.kicad_sch
kicad-cli sch export bom -o out/mainboard-bom.csv --fields 'Reference,Value,Footprint,LCSC,${DNP},${QUANTITY}' \
  --labels 'Designator,Value,Footprint,LCSC,DNP,Qty' --group-by 'Value,Footprint,LCSC,${DNP}' --ref-range-delimiter '' mainboard.kicad_sch
rm -f out/drc.rpt  # a failed run must not leave the last report for drc_summary to pass
kicad-cli pcb drc --severity-all --schematic-parity -o out/drc.rpt mainboard.kicad_pcb
if "$PY" drc_summary.py out/drc.rpt; then bash ../export_fab.sh mainboard; else "$PY" drc_summary.py out/drc.rpt --placement; fi
