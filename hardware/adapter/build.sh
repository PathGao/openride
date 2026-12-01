#!/usr/bin/env bash
# Regenerate, route, check and export the boards hardware/adapter/gen.py makes. Run from anywhere:
#   bash hardware/adapter/build.sh          # both screen adapters (a28, a35)
#   bash hardware/adapter/build.sh bridge   # the devkit bridge (hardware/devkit-bridge/build.sh calls this)
# Needs FREEROUTING_JAR (freerouting 1.9.0 from github.com/freerouting/freerouting releases, kept in
# .toolchain/freerouting/). Its routes differ run to run; ERC 0 and DRC 0 (violations and unconnected) are the gate.
set -euo pipefail
cd "$(dirname "$0")"
. "${OPENRIDE_TOOLCHAIN:-$(cd ../.. && pwd)/.toolchain}/env.sh"
export KICAD_SHARE="$(dirname "$(command -v kicad-cli)")/../share/kicad"
PY="$(dirname "$(command -v kicad-cli)")/python.exe"; [ -x "$PY" ] || PY=python3  # Linux: the distribution Python has pcbnew
G="$PWD/gen.py" JLC="$PWD/jlc.py"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT

build() {  # variant, board name; runs in the board's directory
  local v=$1 n=$2
  "$PY" "$G" "$v" sch
  kicad-cli sch export netlist --format kicadsexpr -o "$tmp/$n.net" "$n.kicad_sch"
  "$PY" "$G" "$v" pcb "$tmp/$n.net"
  "$PY" "$G" "$v" dsn "$tmp/$n.dsn"
  mkdir -p out fab
  kicad-cli sch erc --severity-all --exit-code-violations -o out/erc.rpt "$n.kicad_sch"
  for try in 1 2 3; do  # Freerouting sometimes leaves a net open; a fresh run from the unrouted board usually closes it
    (cd "$tmp" && java -jar "$FREEROUTING_JAR" -de "$n.dsn" -do "$n.ses" -mp 300 -mt 0 >"fr-$n.log" 2>&1) || { cat "$tmp/fr-$n.log"; exit 1; }
    "$PY" "$G" "$v" pcb "$tmp/$n.net"
    "$PY" "$G" "$v" ses "$tmp/$n.ses"
    "$PY" "$G" "$v" zones
    kicad-cli pcb drc --severity-all --schematic-parity --exit-code-violations -o out/drc.rpt "$n.kicad_pcb" && break
    [ "$try" = 3 ] && exit 1
  done
  kicad-cli sch export pdf -o "out/$n-schematic.pdf" "$n.kicad_sch"
  rm -rf fab/gerber
  kicad-cli pcb export gerbers -o fab/gerber/ -l F.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts --no-protel-ext "$n.kicad_pcb"
  kicad-cli pcb export drill -o fab/gerber/ --format excellon --excellon-separate-th --generate-map --map-format gerberx2 "$n.kicad_pcb"
  kicad-cli pcb export pos -o "$tmp/pos.csv" --format csv --units mm --side both --exclude-dnp --use-drill-file-origin "$n.kicad_pcb"
  kicad-cli sch export bom -o "$tmp/bom.csv" --fields 'Value,Reference,Footprint,LCSC,${DNP}' --labels 'Comment,Designator,Footprint,LCSC,DNP' --group-by 'Value,Footprint,LCSC,${DNP}' --ref-range-delimiter '' "$n.kicad_sch"
  "$PY" "$JLC" "$tmp/bom.csv" "$tmp/pos.csv" fab "$n"
  (cd fab/gerber && rm -f "../$n-gerber.zip" && "$PY" -c "import zipfile,glob,sys;z=zipfile.ZipFile(sys.argv[1],'w',zipfile.ZIP_DEFLATED);[z.write(f) for f in sorted(glob.glob('*'))]" "../$n-gerber.zip")
  echo "$n ERC: $(tail -n 3 out/erc.rpt | tr '\n' ' ')"
  echo "$n DRC: $(grep -E 'Found|violations' out/drc.rpt | tr '\n' ' ')"
}

"$PY" test_adapters.py
if [ "${1:-}" = bridge ]; then
  (cd ../devkit-bridge && build bridge devkit-bridge)
else
  for v in a28 a35; do (cd "$v" && build "$v" "$v"); done
fi
