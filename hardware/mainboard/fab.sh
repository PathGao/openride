#!/usr/bin/env bash
# JLCPCB production files for the routed mainboard into fab/: Gerber (4 copper layers), Excellon drill, SMT BOM and
# placement (CPL). Run it once the board is routed and DRC is clean (build.sh stops at placement while routing is
# paused). Process notes for the order page: docs/BOM.md.
set -euo pipefail
cd "$(dirname "$0")"
PY="$(dirname "$(command -v kicad-cli)")/python.exe"; [ -x "$PY" ] || PY=python3  # Linux: the distribution Python has pcbnew
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
rm -rf fab && mkdir -p fab/gerber
kicad-cli pcb export gerbers -o fab/gerber/ --no-protel-ext \
  -l F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts mainboard.kicad_pcb
kicad-cli pcb export drill -o fab/gerber/ --format excellon --excellon-separate-th --generate-map --map-format gerberx2 \
  mainboard.kicad_pcb
kicad-cli pcb export pos -o "$tmp/pos.csv" --format csv --units mm --side both --exclude-dnp --use-drill-file-origin \
  mainboard.kicad_pcb
kicad-cli sch export bom -o "$tmp/bom.csv" --fields 'Value,Reference,Footprint,LCSC,${DNP}' \
  --labels 'Comment,Designator,Footprint,LCSC,DNP' --group-by 'Value,Footprint,LCSC,${DNP}' --ref-range-delimiter '' \
  --exclude-dnp mainboard.kicad_sch
"$PY" ../adapter/jlc.py "$tmp/bom.csv" "$tmp/pos.csv" fab mainboard
(cd fab/gerber && "$PY" -c "import zipfile,glob;z=zipfile.ZipFile('../mainboard-gerber.zip','w',zipfile.ZIP_DEFLATED);[z.write(f) for f in sorted(glob.glob('*'))]")
echo "fab: $(ls fab/gerber | wc -l) gerber/drill files, $(($(wc -l < fab/mainboard-bom-jlc.csv) - 1)) BOM lines, $(($(wc -l < fab/mainboard-cpl-jlc.csv) - 1)) placements"
