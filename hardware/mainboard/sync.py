"""Bring an existing mainboard.kicad_pcb in line with gen.py's parts table without touching the layout.

    python sync.py [netlist] [board.kicad_pcb]    (build.sh runs it with KiCad's python after the netlist check)

The board file is source data for placement and copper (PROTOTYPE 12, hardware/README.md). gen.py owns the parts and
their nets. Sync, by part identity (gen.py `id`, stored as the footprint's symbol path):
  - part gone from the table: footprint removed; its tracks stay and are re-netted like any other
  - new part: footprint added off the board, right of the outline, for place.py (or a human) to place
  - footprint changed: new footprint at the old position, rotation, side and lock state
  - same footprint: kept as is; ref, value, fields, DNP and pad nets updated
  - tracks, vias and copper zones: kept. One whose net no longer exists takes the net of a pad it touches, else no net.
  - rule areas gen.py draws (antenna keep-outs, the FFC strip): replaced by gen.py's; hand-drawn ones stay.
"""
import os
import sys

sys.dont_write_bytecode = True
import gen  # noqa: E402

STAGING = (160.0, 100.0)  # new parts land here, in rows, outside the outline (x 99.75-150.25)


def sync(path, parts=None, nets=None, verbose=True):
    """Update the board at `path` in place; returns {"added", "removed", "replaced", "updated", "renetted"}."""
    import pcbnew as P
    parts = gen.PARTS if parts is None else parts
    want_nets = gen.nets() if nets is None else nets
    b = P.LoadBoard(path)
    padnet = {(r, pin): n for n, nodes in want_nets.items() for r, pin in nodes}

    netobj = {"": b.FindNet(0)}
    have = {n.GetNetname(): n for n in b.GetNetsByName().values() if n.GetNetCode() > 0}
    for n in want_nets:
        if n not in have:
            have[n] = P.NETINFO_ITEM(b, n)
            b.Add(have[n])
        netobj[n] = have[n]

    by_path = {gen.uid("sym", p["id"]): p for p in parts}
    by_ref = {p["ref"]: p for p in parts}
    claimed, report = {}, {"added": [], "removed": [], "replaced": [], "updated": 0, "renetted": 0}
    for f in list(b.GetFootprints()):
        path_ = f.GetPath().AsString().split("/")[-1]
        p = by_path.get(path_)
        if p is None:  # migration from boards whose symbol paths were ref-based: same ref and footprint
            q = by_ref.get(f.GetReference())
            if q and q["fp"] == f.GetFPIDAsString() and gen.uid("sym", q["id"]) not in claimed:
                p = q
        if p is None or gen.uid("sym", p["id"]) in claimed:
            report["removed"].append(f.GetReference())
            b.Remove(f)
            continue
        claimed[gen.uid("sym", p["id"])] = f

    stage = [0]

    def staged():
        k = stage[0]
        stage[0] += 1
        return P.VECTOR2I_MM(STAGING[0] + 6.0 * (k % 8), STAGING[1] + 6.0 * (k // 8))

    for p in parts:
        f = claimed.get(gen.uid("sym", p["id"]))
        if f is None:
            f = gen.load_fp(P, p["fp"])
            f.SetPosition(staged())
            b.Add(f)
            gen.dress(P, f, p, netobj, padnet)
            report["added"].append(p["ref"])
        elif f.GetFPIDAsString() != p["fp"]:
            g = gen.load_fp(P, p["fp"])
            if f.GetLayer() != g.GetLayer():
                g.Flip(g.GetPosition(), P.FLIP_DIRECTION_TOP_BOTTOM)
            g.SetOrientation(f.GetOrientation())
            g.SetPosition(f.GetPosition())
            g.SetLocked(f.IsLocked())
            b.Remove(f)
            b.Add(g)
            gen.dress(P, g, p, netobj, padnet)
            report["replaced"].append(p["ref"])
        else:
            gen.dress(P, f, p, netobj, padnet, fresh=False)
            report["updated"] += 1

    live = set(want_nets)
    pads = [pd for f in b.GetFootprints() for pd in f.Pads()]
    for t in b.GetTracks():
        if t.GetNetname() in live or t.GetNetCode() == 0:
            continue
        hit = [pd for pd in pads if pd.GetNetCode() > 0 and any(
            pd.HitTest(pt) for pt in ((t.GetStart(), t.GetEnd()) if t.Type() != P.PCB_VIA_T else (t.GetPosition(),)))]
        t.SetNet(hit[0].GetNet() if hit else netobj[""])
        report["renetted"] += 1
    zones = list(b.Zones())
    zone_nets = {z.GetNetname() for z in zones if not z.GetIsRuleArea()}
    for n in zone_nets - live:
        print(f"warning: a copper zone is on net {n}, which gen.py no longer has")
    used = {pd.GetNetname() for pd in pads} | {t.GetNetname() for t in b.GetTracks()} | zone_nets
    for name, n in list(have.items()):
        if name not in used:
            b.RemoveNative(n) if hasattr(b, "RemoveNative") else b.Remove(n)
    # gen.py's keep-outs follow gen.py: existing ones are reshaped in place, by name first (removing zones from a
    # loaded board crashes KiCad 9.0.9's python on save); rule areas drawn by hand stay
    owned = [z for z in zones if z.GetIsRuleArea() and gen.owned_rule_area(z.GetZoneName())]
    specs = gen.rule_area_specs()
    named = {z.GetZoneName(): z for z in owned}
    rest = [z for z in owned if z.GetZoneName() not in {sp[0] for sp in specs}]
    for spec in specs:
        z = named.get(spec[0]) or (rest.pop(0) if rest else None)
        if z is None:
            z = P.ZONE(b)
            b.Add(z)
        gen.shape_rule_area(P, b, z, spec)
    for z in rest:
        print(f"warning: keep-out {z.GetZoneName()} is no longer in gen.py; delete it in KiCad")
    import shutil
    import tempfile
    tmp = tempfile.mkdtemp(dir=os.path.dirname(os.path.abspath(path)))  # a crash while saving must not truncate the board
    P.SaveBoard(os.path.join(tmp, "b.kicad_pcb"), b)
    os.replace(os.path.join(tmp, "b.kicad_pcb"), path)
    shutil.rmtree(tmp)
    if os.path.dirname(os.path.abspath(path)) == gen.HERE:
        gen.project()  # SaveBoard rewrites the .kicad_pro next to the board with default net classes
    if verbose:
        print(f"sync: {report['updated']} kept, added {report['added'] or '-'}, removed {report['removed'] or '-'}, "
              f"footprint changed {report['replaced'] or '-'}, {report['renetted']} tracks re-netted")
    return report


if __name__ == "__main__":
    # the exported netlist, not gen.nets(): it also names the unconnected pins, which DRC's parity check compares
    netlist = gen.read_netlist(sys.argv[1] if len(sys.argv) > 1 else os.path.join(gen.HERE, "out", gen.NAME + ".net"))
    sync(sys.argv[2] if len(sys.argv) > 2 else os.path.join(gen.HERE, gen.NAME + ".kicad_pcb"), nets=netlist)
