"""Behaviour test for sync.py: hand layout on the board survives a schematic change.

    python test_sync.py      (build.sh fast runs it with KiCad's python)

Works on a copy of mainboard.kicad_pcb in a temporary directory: draws a track by hand, moves and locks a part, then
changes the parts table (a resistor value, a footprint, a part removed, a part added) and syncs.
"""
import copy
import os
import shutil
import sys
import tempfile

sys.dont_write_bytecode = True
import gen  # noqa: E402
import sync  # noqa: E402


def by_key(parts, key):
    return next(p for p in parts if p["key"] == key)


def two_pin(parts, val, fp=gen.R0402):
    return next(p for p in parts if p["val"] == val and p["fp"] == fp and len(p["nets"]) == 2 and not p["near"])


def test_hand_layout_survives_a_schematic_change():
    import pcbnew as P
    tmp = tempfile.mkdtemp()
    try:
        path = os.path.join(tmp, "board.kicad_pcb")
        shutil.copy(os.path.join(gen.HERE, gen.NAME + ".kicad_pcb"), path)
        parts = copy.deepcopy(gen.PARTS)
        pullup = next(p for p in parts if p["val"] == "1M" and set(p["nets"].values()) == {"+3V3", "HW_ID"})
        reshaped = two_pin(parts, "100k")
        gone = next(p for p in parts if p["dnp"] and p["val"] == "0R" and "VBATS" in p["nets"].values())
        moved = two_pin(parts, "10k")

        b = P.LoadBoard(path)
        f = b.FindFootprintByReference(pullup["ref"])
        pad = next(pd for pd in f.Pads() if pd.GetNetname() == "HW_ID")
        t = P.PCB_TRACK(b)  # the hand-drawn track: from the pull-up's HW_ID pad 3 mm to the right
        t.SetStart(pad.GetPosition())
        t.SetEnd(pad.GetPosition() + P.VECTOR2I_MM(3, 0))
        t.SetWidth(P.FromMM(0.15))
        t.SetLayer(P.F_Cu)
        t.SetNet(pad.GetNet())
        b.Add(t)
        m = b.FindFootprintByReference(moved["ref"])
        m.SetPosition(P.VECTOR2I_MM(130.0, 150.0))
        m.SetLocked(True)
        for z in [z for z in b.Zones() if z.GetIsRuleArea()]:  # a board from before a keep-out was renamed or moved
            z.SetZoneName("D52M 天线净空（旧）") if "天线净空" in z.GetZoneName() else None
        r = b.FindFootprintByReference(reshaped["ref"])
        r_at, r_rot = r.GetPosition(), r.GetOrientationDegrees()
        P.SaveBoard(path, b)

        pullup["val"] = "2M"                                    # value change
        reshaped["fp"] = "Resistor_SMD:R_0603_1608Metric"       # footprint change
        parts.remove(gone)                                      # part removed
        new = dict(copy.deepcopy(moved), ref="R999", id="test/new-part", key=None, near=None, val="47k")
        parts.append(new)                                       # part added
        rep = sync.sync(path, parts, gen.nets(parts), verbose=False)

        b = P.LoadBoard(path)
        tracks = [x for x in b.GetTracks() if x.GetNetname() == "HW_ID"]
        assert len(tracks) == 1, "hand-drawn track lost"
        assert tracks[0].GetStart() == pad.GetPosition() and P.ToMM(tracks[0].GetLength()) == 3.0
        assert b.FindFootprintByReference(pullup["ref"]).GetValue() == "2M"
        m = b.FindFootprintByReference(moved["ref"])
        assert m.IsLocked() and m.GetPosition() == P.VECTOR2I_MM(130.0, 150.0), "hand placement lost"
        r = b.FindFootprintByReference(reshaped["ref"])
        assert r.GetFPIDAsString() == reshaped["fp"] and r.GetPosition() == r_at and r.GetOrientationDegrees() == r_rot
        assert b.FindFootprintByReference(gone["ref"]) is None and rep["removed"] == [gone["ref"]]
        n = b.FindFootprintByReference("R999")
        assert n is not None and P.ToMM(n.GetX()) > 150.25 and rep["added"] == ["R999"], "new part not staged"
        assert {pd.GetNetname() for pd in n.Pads()} == set(new["nets"].values())
        assert rep["replaced"] == [reshaped["ref"]]
        areas = {z.GetZoneName() for z in b.Zones() if z.GetIsRuleArea()}
        assert set(gen.KEEPOUT) <= areas and gen.FPC_STRIP[0] in areas and "D52M 天线净空（旧）" not in areas
    finally:
        shutil.rmtree(tmp)


def test_renumbered_refs_keep_their_place():
    """Inserting a part early in the table renumbers every later ref; identity, not ref, carries the placement."""
    import pcbnew as P
    tmp = tempfile.mkdtemp()
    try:
        path = os.path.join(tmp, "renumbered.kicad_pcb")
        shutil.copy(os.path.join(gen.HERE, gen.NAME + ".kicad_pcb"), path)
        parts = copy.deepcopy(gen.PARTS)
        b = P.LoadBoard(path)
        before = {p["id"]: b.FindFootprintByReference(p["ref"]).GetPosition() for p in parts if p["ref"].startswith("C")}
        for p in parts:  # what one more capacitor at the top of the table does to the numbering
            if p["ref"].startswith("C"):
                p["ref"] = f"C{int(p['ref'][1:]) + 1}"
        parts.insert(0, dict(copy.deepcopy(parts[1]), ref="C1", id="test/first-cap", sym="Device:C", val="1nF",
                             fp=gen.C0402, nets={"1": "+3V3", "2": "GND"}, key=None, near=None))
        sync.sync(path, parts, gen.nets(parts), verbose=False)
        b = P.LoadBoard(path)
        after = {p["id"]: b.FindFootprintByReference(p["ref"]).GetPosition() for p in parts if p["id"] in before}
        assert after == before
    finally:
        shutil.rmtree(tmp)


def test_first_board_places_every_part():
    """No board yet: gen.py lays one out from FIXED, near and REGIONS (anchors before the parts placed off them),
    with every part on it."""
    import pcbnew as P
    tmp = tempfile.mkdtemp()
    try:
        path = os.path.join(tmp, "first.kicad_pcb")
        gen.pcb(os.path.join(gen.HERE, "out", gen.NAME + ".net"), path)
        b = P.LoadBoard(path)
        assert {f.GetReference() for f in b.GetFootprints()} == {p["ref"] for p in gen.PARTS}
    finally:
        shutil.rmtree(tmp)


if __name__ == "__main__":
    import subprocess
    for name in [n for n in globals() if n.startswith("test_")]:
        # one process per test: after a board is saved and its directory removed, LoadBoard in the same process
        # hands back a bare SwigPyObject (KiCad 9.0.9)
        subprocess.run([sys.executable, "-c", f"import test_sync; test_sync.{name}()"], check=True,
                       cwd=os.path.dirname(os.path.abspath(__file__)))
        print("ok", name)
