"""Optional CadQuery assembly check, executed after plan.py."""

import json
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parents[1] / "enclosure"))
import enclosure as cad

parts = json.loads((here / "placement.json").read_text())["parts"]
model = cad.parts(cell=(44, 79, 9.1))
pcb = model["pcb"][0].val().BoundingBox()
for k in ("pcb", "cell", "panel", "K4", "key_-1_0", "gnss", "led0", "socket"):
    b = model[k][0].val().BoundingBox()
    print(k, *[round(v, 3) for v in (b.xmin, b.xmax, -b.ymax, -b.ymin, b.zmin, b.zmax)])
errors = []
for ref, p in parts.items():
    if p["z"] == 0 or ref == "J1":
        continue
    z = pcb.zmax if p["side"] == "F" else pcb.zmin - p["z"]
    solid = cad.block(p["x"], p["y"], z, p["w"], p["h"], p["z"]).val()
    a = solid.BoundingBox()
    for name, (member, _) in model.items():
        if name.startswith("led") or name in ("gnss", "pcb"):
            continue
        b = member.val().BoundingBox()
        if any(
            getattr(i, k + "max") <= getattr(j, k + "min") + 1e-6 for k in "xyz" for i, j in [(a, b), (b, a)]
        ):
            continue
        volume = solid.intersect(member.val()).Volume()
        if volume > 0.001:
            print(ref, name, round(volume, 4))
            errors.append((ref, name))
if errors:
    raise SystemExit(f"CAD intersections: {errors}")
print("CAD envelope check OK")
