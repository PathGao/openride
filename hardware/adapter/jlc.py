"""Convert kicad-cli BOM and position CSVs to JLCPCB SMT upload format.

Usage: jlc.py bom.csv pos.csv outdir [name]. DNP parts are left out of both files. The mainboard uses it too.
JLC's own rotation offsets per footprint are not applied here: check the
preview on the JLC order page.
"""
import csv, os, sys

bom_in, pos_in, out = sys.argv[1:4]
name = sys.argv[4] if len(sys.argv) > 4 else "adapter"
os.makedirs(out, exist_ok=True)

with open(bom_in, encoding="utf-8-sig") as f:
    rows = [r for r in csv.DictReader(f) if not r["DNP"]]
with open(os.path.join(out, f"{name}-bom-jlc.csv"), "w", newline="", encoding="utf-8-sig") as f:
    w = csv.writer(f)
    w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
    for r in rows:
        w.writerow([r["Comment"], r["Designator"], r["Footprint"].split(":")[-1], r["LCSC"]])

with open(pos_in, encoding="utf-8-sig") as f:
    rows = list(csv.DictReader(f))
with open(os.path.join(out, f"{name}-cpl-jlc.csv"), "w", newline="", encoding="utf-8-sig") as f:
    w = csv.writer(f)
    w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
    for r in rows:
        w.writerow([r["Ref"], r["PosX"] + "mm", r["PosY"] + "mm", r["Side"].capitalize(), f"{float(r['Rot']) % 360:g}"])
