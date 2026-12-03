#!/usr/bin/env bash
# Export the JLCPCB order files from the boards as committed: no regeneration, no routing, so the same commit always
# gives the same files. The release workflow runs this on hw-v* tags; run it locally the same way:
#   bash hardware/export_fab.sh            # a28, a35 and the devkit bridge
#   bash hardware/export_fab.sh a28        # one board
# Output goes to each board's fab/ (order files) and out/ (ERC/DRC reports, schematic PDF); both are git-ignored.
# ERC 0 and DRC 0 (violations and unconnected, with schematic parity) gate every export.
set -euo pipefail
cd "$(dirname "$0")"
HW="$PWD"
TC="${OPENRIDE_TOOLCHAIN:-$(cd .. && pwd)/.toolchain}"
[ -f "$TC/env.sh" ] && . "$TC/env.sh"
export KICAD_SHARE="${KICAD_SHARE:-$(dirname "$(command -v kicad-cli)")/../share/kicad}"
PY="$(dirname "$(command -v kicad-cli)")/python.exe"; [ -x "$PY" ] || PY=python3  # Linux: the distribution Python has pcbnew
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT

# mainboard: known here so its slow build can call this once it is routed; it joins the default list then
dir_of() { case $1 in a28|a35) echo "$HW/adapter/$1" ;; devkit-bridge) echo "$HW/devkit-bridge" ;; mainboard) echo "$HW/mainboard" ;; *) echo "unknown board: $1" >&2; exit 2 ;; esac; }
copper() { [ "$1" = mainboard ] && echo F.Cu,In1.Cu,In2.Cu,B.Cu || echo F.Cu,B.Cu; }

export_board() {
  local n=$1 d; d="$(dir_of "$n")"
  (
    cd "$d"
    rm -rf fab out && mkdir -p fab/gerber out
    kicad-cli sch erc --severity-all --exit-code-violations -o out/erc.rpt "$n.kicad_sch"
    kicad-cli pcb drc --severity-all --schematic-parity --exit-code-violations -o out/drc.rpt "$n.kicad_pcb"
    kicad-cli sch export pdf -o "out/$n-schematic.pdf" "$n.kicad_sch"
    kicad-cli pcb export gerbers -o fab/gerber/ -l "$(copper "$n")",F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts --no-protel-ext "$n.kicad_pcb"
    kicad-cli pcb export drill -o fab/gerber/ --format excellon --excellon-separate-th --generate-map --map-format gerberx2 "$n.kicad_pcb"
    kicad-cli pcb export pos -o "$tmp/$n-pos.csv" --format csv --units mm --side both --exclude-dnp --use-drill-file-origin "$n.kicad_pcb"
    kicad-cli sch export bom -o "$tmp/$n-bom.csv" --fields 'Value,Reference,Footprint,LCSC,${DNP}' --labels 'Comment,Designator,Footprint,LCSC,DNP' --group-by 'Value,Footprint,LCSC,${DNP}' --ref-range-delimiter '' "$n.kicad_sch"
    "$PY" "$HW/adapter/jlc.py" "$tmp/$n-bom.csv" "$tmp/$n-pos.csv" fab "$n"
    (cd fab/gerber && "$PY" -c "import zipfile,glob,sys;z=zipfile.ZipFile(sys.argv[1],'w',zipfile.ZIP_DEFLATED);[z.write(f) for f in sorted(glob.glob('*'))]" "../$n-gerber.zip")
    echo "$n: $(grep -E 'Found' out/drc.rpt | tr '\n' ' ')"
  )
}

boards=("$@"); [ ${#boards[@]} -gt 0 ] || boards=(a28 a35 devkit-bridge)
for b in "${boards[@]}"; do export_board "$b"; done
