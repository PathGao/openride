#!/usr/bin/env bash
# Regenerate, place and check the mainboard: bash hardware/mainboard/build.sh. Routing is paused until the panel
# datasheets are in (PROTOTYPE §12): the gate is test_gen, ERC 0, the netlist check, and a placement DRC whose only
# allowed findings are the unrouted connections (drc_summary.py --placement).
set -euo pipefail
cd "$(dirname "$0")"
. "${OPENRIDE_TOOLCHAIN:-$(cd ../.. && pwd)/.toolchain}/env.sh"
export KICAD_SHARE="$(dirname "$(command -v kicad-cli)")/../share/kicad"
PY="$(dirname "$(command -v kicad-cli)")/python.exe"; [ -x "$PY" ] || PY=python3  # Linux: the distribution Python has pcbnew

"$PY" test_gen.py
"$PY" check_docs.py  # PROTOTYPE 3.1, 3.2, 3.4 say what gen.py wires
"$PY" gen.py sch
"$PY" gen.py fp
mkdir -p out
rm -f out/ties.json
kicad-cli sch erc --severity-all --exit-code-violations -o out/erc.rpt mainboard.kicad_sch
kicad-cli sch export netlist --format kicadsexpr -o out/mainboard.net mainboard.kicad_sch
"$PY" gen.py check out/mainboard.net
"$PY" gen.py pcb out/mainboard.net

kicad-cli sch export pdf -o out/mainboard-schematic.pdf mainboard.kicad_sch
kicad-cli sch export bom -o out/mainboard-bom.csv --fields 'Reference,Value,Footprint,LCSC,${DNP},${QUANTITY}' \
  --labels 'Designator,Value,Footprint,LCSC,DNP,Qty' --group-by 'Value,Footprint,LCSC,${DNP}' --ref-range-delimiter '' mainboard.kicad_sch
rm -f out/drc.rpt  # a failed run must not leave the last report for drc_summary to pass
kicad-cli pcb drc --severity-all --schematic-parity -o out/drc.rpt mainboard.kicad_pcb
echo "ERC: $(tail -n 3 out/erc.rpt | tr '\n' ' ')"
"$PY" drc_summary.py out/drc.rpt --placement
