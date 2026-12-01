"""Extract the SF32LB57-MOD land pattern and pin names from SiFli's SF32LB57-DevKit-LCD EasyEDA Pro project.

    python -I sf32lb57_mod.py <SF32LB57-DevKit-LCD.epru> [<SiFli-Wiki SF32LB57-DevKit-LCD.md>]

The .epru is the unzipped .epro2 (one JSON record per line, documents start with DOCHEAD). It is read as data only.
Writes sf32lb57_mod.json next to this file; gen.py builds the footprint and symbol from it, the devkit bridge board
reads the 40P FPC pin table from it. Checks before writing: the symbol's pin names agree with the nets the devkit
PCB puts on the module (PA_xx) and, when the Wiki page is given, with its「模组 GPIO 分配」table.
"""
import collections
import json
import os
import re
import sys

MIL = 0.0254
SYMBOL = "PAD_MODULE_LCC72_P110_V100"


def load(path):
    """[{head, recs: {(type, id): body}}]; a later record with the same id replaces the earlier one."""
    docs = []
    for line in open(path, encoding="utf-8"):
        try:
            h, b = line.rstrip("\n").split("||", 1)
            h, b = json.loads(h), b.rstrip("|")
            b = json.loads(b) if b else None
        except ValueError:
            continue
        if h["type"] == "DOCHEAD":
            docs.append({"head": b, "recs": {}})
            continue
        k, old = (h["type"], h["id"]), docs[-1]["recs"].get((h["type"], h["id"]))
        if old is None or h["ticket"] >= old[0]:
            docs[-1]["recs"][k] = (h["ticket"], b)
    return docs


def recs(d, t):
    return [(k[1], v[1]) for k, v in d["recs"].items() if k[0] == t and v[1] is not None]


def attrs(d):
    out = collections.defaultdict(dict)
    for _, b in recs(d, "ATTR"):
        if b.get("parentId"):
            out[b["parentId"]][b["key"]] = b["value"]
    return out


def title(d):  # a document's own name (its top-level "Footprint" attribute can be a stale copy)
    return next((b["title"] for _, b in recs(d, "META") if "title" in b), None)


def norm(s):
    m = re.search(r"PA_?(\d\d)", s)
    return f"PA{m[1]}" if m else re.sub(r"[-_ ]", "", s).upper()


def main(epru, wiki=None):
    docs = load(epru)
    fps = {d["head"]["uuid"]: d for d in docs if d["head"].get("docType") == "FOOTPRINT"}
    # the land pattern the devkit PCB actually places the module on (the library also holds unused LGA variants)
    pcb = [d for d in docs if d["head"].get("docType") == "PCB"]
    used = {v.get("Footprint") for d in pcb for v in attrs(d).values() if "LCC72" in (title(fps.get(v.get("Footprint"))
                                                                                          or {"recs": {}}) or "")}
    assert len(used) == 1, used
    fp = fps[used.pop()]
    pads = []
    for _, b in recs(fp, "PAD"):
        w, h = b["defaultPad"]["width"] * MIL, b["defaultPad"]["height"] * MIL
        if b["padAngle"] % 180 == 90:
            w, h = h, w
        # EasyEDA y is up, KiCad y is down
        pads.append([b["num"], round(b["centerX"] * MIL, 3), round(-b["centerY"] * MIL, 3), round(w, 3), round(h, 3)])
    pads.sort(key=lambda p: int(p[0]))
    assert [p[0] for p in pads] == [str(i) for i in range(1, 73)], "expected the 72 castellated pads only"

    # the devkit PCB: nets on the module (U5) and on the 40P DPI FPC (FPC1)
    nets = []
    for d in pcb:
        a = attrs(d)
        by = collections.defaultdict(dict)
        for i, b in recs(d, "PAD_NET"):
            _, comp, pad, _ = json.loads(i)
            by[a[comp].get("Designator")][pad] = b["padNet"]
        u = [c for c, v in a.items() if fps.get(v.get("Footprint")) is fp]
        assert len(u) == 1
        nets.append((a[u[0]]["Designator"], by))
    assert all(n[1][n[0]] == nets[0][1][nets[0][0]] and n[1]["FPC1"] == nets[0][1]["FPC1"] for n in nets), \
        "devkit PCB versions disagree on the module or FPC1"
    ref, by = nets[0]
    mod_nets = {k: v for k, v in by[ref].items() if v}

    # pick the symbol revision that agrees with the PCB on every PA_xx net
    best = None
    for d in docs:
        if d["head"].get("docType") != "SYMBOL":
            continue
        a = attrs(d)
        names = {v["Pin Number"]: v.get("Pin Name") for v in a.values() if "Pin Number" in v}
        if len(names) != 72:
            continue
        bad = [p for p, n in mod_nets.items() if n.startswith("PA_") and norm(n) != norm(names.get(p, ""))]
        if best is None or len(bad) < len(best[1]):
            best = (names, bad)
    names, bad = best
    assert not bad, f"symbol pin names disagree with the devkit PCB on pins {bad}"

    if wiki:
        text = open(wiki, encoding="utf-8").read()
        sec = text.split("模组 GPIO 分配", 1)[1].split("\n### ", 1)[0]
        rows = {m[1]: m[2].strip() for m in re.finditer(r"^\|\s*(\d+)\s*\|\s*([^|]+)\|", sec, re.M)}
        assert set(rows) == {str(i) for i in range(1, 73)}, "Wiki table is not pins 1-72"
        diff = {p: (rows[p], names[p]) for p in rows if norm(rows[p]) != norm(names[p])}
        assert not diff, f"Wiki and symbol disagree: {diff}"

    out = {
        "source": "SiFli SF32LB57-DevKit-LCD EasyEDA Pro project (ProPrj_SF32LB57-DevKit-LCD_2026-11-04.epro2); "
                  "generated by sf32lb57_mod.py, do not edit",
        "footprint": title(fp),
        "pads": pads,          # [number, x, y, w, h] mm, KiCad frame (y down), top view, pin 1 top left
        "pins": {str(i): names[str(i)] for i in range(1, 73)},
        "devkit_module_nets": {str(i): mod_nets.get(str(i)) for i in range(1, 73)},
        "devkit_fpc40": {str(i): by["FPC1"].get(str(i)) or None for i in range(1, 41)},
        "wiki_checked": bool(wiki),
    }
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sf32lb57_mod.json")
    with open(path, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
    print(f"{path}: {title(fp)}, {len(pads)} pads, 72 pins, devkit nets match" + (", Wiki table matches" if wiki else ""))


if __name__ == "__main__":
    main(*sys.argv[1:3])
