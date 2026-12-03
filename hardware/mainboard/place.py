"""Placement score (P4), pin assignment (T2), placement optimiser (P2) and the Quilter upload set (P3).

    python place.py score [board]        score a board; writes out/placement-score.json, exit 1 if it misses the gate
    python place.py optimize [--seed N] [--keep-pins]
                                         T2 and P2 in turn on mainboard.kicad_pcb, then writes pinmap.json and the
                                         new positions (rebuild afterwards: build.sh syncs the nets)
    python place.py quilter <dir>        copy for Quilter "Placement Only": layer 3 off the board, the rest locked

Layers (P1): 1 = FIXED spots in gen.py (mechanical, RF, connectors, keys, light-edge LEDs); 2 = `near` parts, placed
off their anchor pin (decoupling, series resistors); 3 = everything else, kept inside its REGIONS box. A footprint
locked on the board is never moved: hand placement wins. Run with KiCad's python (build.sh does).

Score: HPWL (half-perimeter of every signal net's pads; GND and +3V3 are planes and left out), estimated crossings
(minimum spanning tree of each net, proper intersections between different nets), congestion (RUDY on a 2.5 mm grid,
and courtyard area over region area for each REGIONS box), and legality (courtyard overlaps, outside the outline or
0.3 mm edge band, inside a keep-out). The gate in placement-gate.json is what the slow build demands.
"""
import json
import math
import os
import random
import sys

sys.dont_write_bytecode = True
import numpy as np  # noqa: E402

import gen  # noqa: E402
import pins  # noqa: E402

PLANES = {"GND", "+3V3"}
W_CROSS = 3.0          # mm of HPWL one estimated crossing is worth
W_PULL = 1.0           # mm: a pulled-up signal on a pin that pulls down at reset (pins.PULLED_UP)
GATE = os.path.join(gen.HERE, "placement-gate.json")
ROTS = (0, 90, 180, 270)
EXEMPT = ("NetTie:", "mainboard:NPTH")   # sit on pads or inside a post spot on purpose


# ---------------------------------------------------------------- geometry
class Part:
    __slots__ = ("ref", "p", "fp", "side", "locked", "x", "y", "rot", "geo", "layer")


def load(path):
    """Board -> ({ref: Part}, {(ref, pad): net}) with courtyard box and pad offsets for each rotation."""
    import pcbnew as P
    b = P.LoadBoard(path)
    by_path = {gen.uid("sym", p["id"]): p for p in gen.PARTS}
    by_ref = {p["ref"]: p for p in gen.PARTS}
    parts, padnet = {}, {}
    for f in b.GetFootprints():
        q = Part()
        q.ref = f.GetReference()
        q.p = by_path.get(f.GetPath().AsString().split("/")[-1]) or by_ref.get(q.ref)
        q.fp = f.GetFPIDAsString()
        q.side = "B" if f.GetLayer() == P.B_Cu else "F"
        q.locked = f.IsLocked()
        q.x, q.y = P.ToMM(f.GetX()), P.ToMM(f.GetY())
        q.rot = round(f.GetOrientationDegrees()) % 360
        q.geo = {}
        rots = sorted(set(ROTS) | {q.rot}) if q.side == "F" else (q.rot,)
        for r in rots:
            f.SetOrientationDegrees(r)
            f.BuildCourtyardCaches()
            cy = f.GetCourtyard(P.F_CrtYd if q.side == "F" else P.B_CrtYd)
            bb = cy.BBox() if cy.OutlineCount() else f.GetBoundingBox(False)
            box = tuple(P.ToMM(v) for v in (bb.GetLeft(), bb.GetTop(), bb.GetRight(), bb.GetBottom()))
            box = (box[0] - q.x, box[1] - q.y, box[2] - q.x, box[3] - q.y)
            pads = {}
            for pd in f.Pads():
                if pd.GetNumber():
                    pads.setdefault(pd.GetNumber(), (P.ToMM(pd.GetX()) - q.x, P.ToMM(pd.GetY()) - q.y))
            ol = cy.Outline(0) if cy.OutlineCount() else None
            poly = [(P.ToMM(ol.CPoint(i).x) - q.x, P.ToMM(ol.CPoint(i).y) - q.y) for i in range(ol.PointCount())]                 if ol else None
            q.geo[r] = (box, pads, poly)
        f.SetOrientationDegrees(q.rot)
        for pd in f.Pads():
            if pd.GetNetname() and pd.GetNumber():
                padnet[q.ref, pd.GetNumber()] = pd.GetNetname()
        key = q.p["key"] if q.p else None
        q.layer = 1 if key in gen.FIXED else 2 if q.p and q.p["near"] else 3
        parts[q.ref] = q
    return parts, padnet


def corners(q):
    """Courtyard corners: the box for 0/90/180/270, else the 0-degree rectangle turned (KiCad angles run clockwise
    on screen, y down)."""
    if q.rot % 90 == 0:
        x0, y0, x1, y1 = box_of(q)
        return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    (x0, y0, x1, y1) = q.geo[0][0]
    c, s = math.cos(math.radians(-q.rot)), math.sin(math.radians(-q.rot))
    return [(q.x + px * c - py * s, q.y + px * s + py * c) for px, py in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))]


def collide(a, b, tol=0.1):
    """Overlap of two parts' courtyards: boxes first; then the real outlines when either is not a plain rectangle
    (KiCad polygon intersection, more than tol squared of area), separating axes for rectangles at odd angles."""
    if not overlap(box_of(a), box_of(b), tol):
        return False
    if a.rot % 90 == 0 and b.rot % 90 == 0:
        pa_, pb_ = a.geo[a.rot][2], b.geo[b.rot][2]
        if pa_ and pb_ and (len(pa_) > 4 or len(pb_) > 4):
            import pcbnew as P

            def sps(q, pts):
                s = P.SHAPE_POLY_SET()
                s.NewOutline()
                for x, y in pts:
                    s.Append(P.FromMM(q.x + x), P.FromMM(q.y + y))
                return s
            i = sps(a, pa_)
            i.BooleanIntersection(sps(b, pb_))
            return i.Area() > P.FromMM(tol) ** 2
        return True
    pa, pb = corners(a), corners(b)
    for poly in (pa, pb):
        for i in range(4):
            (x0, y0), (x1, y1) = poly[i], poly[(i + 1) % 4]
            nx, ny = y1 - y0, x0 - x1
            n = math.hypot(nx, ny)
            ra = [(px * nx + py * ny) / n for px, py in pa]
            rb = [(px * nx + py * ny) / n for px, py in pb]
            if max(ra) <= min(rb) + tol or max(rb) <= min(ra) + tol:
                return False
    return True


def box_of(q, x=None, y=None, rot=None):
    (x0, y0, x1, y1) = q.geo[q.rot if rot is None else rot][0]
    x, y = (q.x if x is None else x), (q.y if y is None else y)
    return x + x0, y + y0, x + x1, y + y1


def pad_xy(q, pad):
    dx, dy = q.geo[q.rot][1][pad]
    return q.x + dx, q.y + dy


def on_board(bx):
    x0, y0, x1, y1 = bx
    return all(gen.inside(px, py) and gen.edge_dist(px, py) >= 0.3 for px, py in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)))


def overlap(a, b, tol=0.1):
    """Courtyard boxes intersect by more than tol (spot searches land on float edges; KiCad's DRC lets these pass)."""
    return a[0] < b[2] - tol and a[2] > b[0] + tol and a[1] < b[3] - tol and a[3] > b[1] + tol


# ---------------------------------------------------------------- score
def nets_of(padnet):
    out = {}
    for (ref, pad), n in padnet.items():
        if n not in PLANES and not n.startswith("unconnected-"):
            out.setdefault(n, []).append((ref, pad))
    return {n: v for n, v in out.items() if len(v) > 1}


def mst(pts):
    """Prim's tree over a few points -> [(x0, y0, x1, y1)]."""
    if len(pts) < 2:
        return []
    left, done, segs = list(pts[1:]), [pts[0]], []
    while left:
        best = min(((a, b) for a in done for b in left), key=lambda ab: abs(ab[0][0] - ab[1][0]) + abs(ab[0][1] - ab[1][1]))
        segs.append((*best[0], *best[1]))
        done.append(best[1])
        left.remove(best[1])
    return segs


def crossings(qs, qn, ss, sn):
    """Proper intersections between segments qs (k x 4) and ss (m x 4) whose nets differ."""
    if not len(qs) or not len(ss):
        return 0
    q = np.asarray(qs, float)[:, None, :]
    s = np.asarray(ss, float)[None, :, :]

    def orient(ax, ay, bx, by, cx, cy):
        return np.sign((bx - ax) * (cy - ay) - (by - ay) * (cx - ax))
    d1 = orient(q[..., 0], q[..., 1], q[..., 2], q[..., 3], s[..., 0], s[..., 1])
    d2 = orient(q[..., 0], q[..., 1], q[..., 2], q[..., 3], s[..., 2], s[..., 3])
    d3 = orient(s[..., 0], s[..., 1], s[..., 2], s[..., 3], q[..., 0], q[..., 1])
    d4 = orient(s[..., 0], s[..., 1], s[..., 2], s[..., 3], q[..., 2], q[..., 3])
    hit = (d1 * d2 < 0) & (d3 * d4 < 0) & (np.asarray(qn)[:, None] != np.asarray(sn)[None, :])
    return int(hit.sum())


def rudy(segs_by_net, boxes_by_net, cell=2.5):
    x0, y0, w, h = gen.BOARD
    nx, ny = int(w / cell) + 1, int(h / cell) + 1
    grid = np.zeros((ny, nx))
    for n, (bx0, by0, bx1, by1) in boxes_by_net.items():
        bw, bh = max(bx1 - bx0, cell), max(by1 - by0, cell)
        i0, i1 = int((by0 - y0) / cell), int((by1 - y0) / cell) + 1
        j0, j1 = int((bx0 - x0) / cell), int((bx1 - x0) / cell) + 1
        grid[max(i0, 0):i1, max(j0, 0):j1] += (bw + bh) / (bw * bh)
    return grid


def score(parts, padnet):
    nets = nets_of(padnet)
    pts = {n: [pad_xy(parts[r], pd) for r, pd in v if r in parts and pd in parts[r].geo[parts[r].rot][1]]
           for n, v in nets.items()}
    hp = sum(max(x for x, _ in p) - min(x for x, _ in p) + max(y for _, y in p) - min(y for _, y in p)
             for p in pts.values() if p)
    segs, ids = [], []
    for i, (n, p) in enumerate(sorted(pts.items())):
        for s in mst(p):
            segs.append(s)
            ids.append(i)
    x = crossings(segs, ids, segs, ids) // 2
    boxes = {n: (min(a for a, _ in p), min(b for _, b in p), max(a for a, _ in p), max(b for _, b in p))
             for n, p in pts.items() if p}
    grid = rudy(None, boxes)
    regions = {}
    for g, (rx0, ry0, rx1, ry1) in gen.REGIONS.items():
        if g in ("fid", "hole"):
            continue
        area = sum((bx[2] - bx[0]) * (bx[3] - bx[1]) for q in parts.values() if q.p and q.p["grp"] == g
                   and q.layer != 1 for bx in [box_of(q)])  # what the region box has to hold
        regions[g] = round(area / ((rx1 - rx0) * (ry1 - ry0)), 2)
    illegal = legality(parts)
    return {"hpwl_mm": round(hp, 1), "crossings": x, "rudy_max": round(float(grid.max()), 2),
            "rudy_p95": round(float(np.percentile(grid[grid > 0], 95)), 2), "region_fill": regions,
            "illegal": illegal, "parts": len(parts), "nets": len(nets)}


def legality(parts):
    out = []
    obst = gen.obstacles()
    live = [q for q in parts.values() if not q.fp.startswith(EXEMPT)]
    for i, a in enumerate(live):
        ba = box_of(a)
        if a.fp.startswith(("mainboard:GNSS_Patch",)):
            continue
        if a.layer != 1 and not on_board(ba):  # FIXED parts may overhang on purpose (keys, USB-C, LEDs)
            out.append(f"{a.ref} off the board or in the 0.3 mm edge band")
        for o in obst[a.side]:
            if overlap(ba, o) and a.layer != 1:
                out.append(f"{a.ref} in a keep-out or post spot")
                break
        for b_ in live[i + 1:]:
            if b_.side == a.side and collide(a, b_):
                out.append(f"{a.ref} overlaps {b_.ref}")
    return out


# ---------------------------------------------------------------- optimiser
class Model:
    """Positions, pad nets for a pin map, and the cost pieces the two annealers change."""

    def __init__(self, parts, pa):
        self.parts = parts
        self.pa = dict(pa)
        self.mcu = next(q for q in parts.values() if q.p and q.p["key"] == "mcu")
        self.base = {(p["ref"], str(k)): v for p in gen.PARTS for k, v in p["nets"].items() if v}
        self.obst = gen.obstacles()

    def padnet(self):
        pn = dict(self.base)
        for pa, sig in self.pa.items():  # every exposed PA is in the map, so this rewrites all of them
            pn[self.mcu.ref, str(gen.PA_PIN[pa])] = sig
        return pn

    def free(self, q, bx):
        if not on_board(bx):
            return False
        if any(overlap(bx, o) for o in self.obst[q.side]):
            return False
        return not any(o is not q and o.side == q.side and not o.fp.startswith(EXEMPT) and overlap(bx, box_of(o))
                       for o in self.parts.values())

    def spot(self, q, tx, ty, rot):
        """Nearest legal spot to (tx, ty), rings of 0.2 mm, like gen.pcb()."""
        for k in range(150):
            rad = 0.2 * k
            n = max(1, int(2 * math.pi * rad / 0.2))
            for j in range(n):
                a = 2 * math.pi * j / n
                x, y = tx + rad * math.cos(a), ty + rad * math.sin(a)
                if self.free(q, box_of(q, x, y, rot)):
                    return x, y
        return tx, ty


def place_fixed_and_near(m):
    """Layer 1 to its FIXED spot and layer 2 off its anchor pin (unless locked); new parts of layer 3 into their
    region. Order as gen.pcb(): fixed, then near, then the rest."""
    keyed = {q.p["key"]: q for q in m.parts.values() if q.p and q.p["key"]}
    for q in m.parts.values():  # B side (patch, speaker pads): exact spot, turned as on the board
        if q.layer == 1 and not q.locked and q.side == "B":
            q.x, q.y = gen.FIXED[q.p["key"]][:2]
    ones = [q for q in m.parts.values() if q.layer == 1 and not q.locked and q.side == "F"]
    for q in ones:
        q.x, q.y, q.rot = -999, -999, gen.FIXED[q.p["key"]][2]
    for q in sorted(ones, key=lambda q: q.p["key"] not in gen.NO_LEGALIZE):  # as gen.pcb(): exact spots first,
        x, y, r, _ = gen.FIXED[q.p["key"]]                                    # the rest to the nearest free spot
        q.x, q.y, q.rot = (x, y, r) if q.p["key"] in gen.NO_LEGALIZE else (*m.spot(q, x, y, r), r)
    pn = m.padnet()
    for q in m.parts.values():
        if q.layer != 2 or q.locked:
            continue
        key, pin, dist, rot = q.p["near"]
        anchor = keyed[key]
        sig = [n for n in q.p["nets"].values() if n in m.pa.values()]
        if anchor is m.mcu and sig:  # a series part follows its signal's pin through the pin map
            pin = next(pd for (r, pd), n in pn.items() if r == m.mcu.ref and n == sig[0])
        px, py = pad_xy(anchor, pin)
        d = math.hypot(px - anchor.x, py - anchor.y) or 1
        ux, uy = (px - anchor.x) / d, (py - anchor.y) / d
        if anchor is m.mcu:
            ux, uy = (math.copysign(1, ux), 0) if abs(ux) > abs(uy) else (0, math.copysign(1, uy))
        if rot is None:
            rot = round(math.degrees(math.atan2(-uy, ux)) / 90) * 90 % 360
        q.x, q.y, q.rot = -999, -999, rot  # out of the way while it looks for a spot
        q.x, q.y = m.spot(q, px + ux * dist, py + uy * dist, rot)
    for q in m.parts.values():
        if q.layer == 3 and not q.locked and not m.free(q, box_of(q)):
            rx0, ry0, rx1, ry1 = gen.REGIONS[q.p["grp"]]
            x, y = q.x, q.y
            q.x, q.y = -999, -999
            q.x, q.y = m.spot(q, (rx0 + rx1) / 2, (ry0 + ry1) / 2, q.rot)


def fanout(m, pn, nets):
    """{signal: (mcu pad xy, [target xy])}: where each movable signal has to go. A series part placed off the
    module pin moves with the pin, so the signal's target is what that part leads on to."""
    near_mcu = [q for q in m.parts.values() if q.layer == 2 and q.p["near"][0] == "mcu"]
    out = {}
    movable = [s for s in m.pa.values() if s not in pins.FIXED.values()]
    for s in movable:
        targets = []
        for r, pd in nets.get(s, []):
            if r == m.mcu.ref:
                continue
            q = m.parts[r]
            if q in near_mcu:
                other = next(n for n in q.p["nets"].values() if n != s)
                targets += [pad_xy(m.parts[r2], p2) for r2, p2 in nets.get(other, []) if r2 != r]
            else:
                targets.append(pad_xy(q, pd))
        out[s] = targets
    return out


def assign_pins(m, rng, iters=20000):
    """T2: anneal swaps of movable signals between allowed pins. Cost = HPWL of each signal's pad and targets +
    W_CROSS x crossings among the fan-out lines (pad to target centroid) + W_PULL for a pull mismatch."""
    pn = m.padnet()
    nets = {}
    for (r, pd), n in pn.items():
        nets.setdefault(n, []).append((r, pd))
    tg = fanout(m, pn, nets)
    sig_pa = {v: k for k, v in m.pa.items()}
    movable = sorted(tg)
    xy = {pa: pad_xy(m.mcu, str(gen.PA_PIN[pa])) for pa in m.pa}
    cen = {s: (sum(x for x, _ in t) / len(t), sum(y for _, y in t) / len(t)) if t else None for s, t in tg.items()}

    def own(s, pa):
        t = tg[s] + [xy[pa]]
        c = max(x for x, _ in t) - min(x for x, _ in t) + max(y for _, y in t) - min(y for _, y in t)
        return c + (W_PULL if s in pins.PULLED_UP and pa not in pins.PULL_UP_AT_RESET else 0)

    def line(s, pa):
        return (*xy[pa], *cen[s]) if cen[s] else None

    def cost_all(a):
        ls = [(line(s, a[s]), i) for i, s in enumerate(movable) if cen[s]]
        segs, ids = [l for l, _ in ls], [i for _, i in ls]
        return sum(own(s, a[s]) for s in movable) + W_CROSS * crossings(segs, ids, segs, ids) / 2

    cur = {s: sig_pa[s] for s in movable}
    c = cost_all(cur)
    best, cbest = dict(cur), c
    for it in range(iters):
        t = 8.0 * (0.002 / 8.0) ** (it / iters)
        s1, s2 = rng.sample(movable, 2)
        p1, p2 = cur[s1], cur[s2]
        if p2 not in pins.allowed(s1) or p1 not in pins.allowed(s2):
            continue
        cur[s1], cur[s2] = p2, p1
        c2 = cost_all(cur)
        if c2 <= c or rng.random() < math.exp((c - c2) / t):
            c = c2
            if c < cbest:
                best, cbest = dict(cur), c
        else:
            cur[s1], cur[s2] = p1, p2
    for s, pa in best.items():
        m.pa[pa] = s
    return cbest


def anneal_layer3(m, rng, iters=12000):
    """P2: move, nudge or turn one layer-3 part at a time inside its region; cost = HPWL of its nets + W_CROSS x
    change in crossings of their spanning trees."""
    pn = m.padnet()
    nets = {}
    for (r, pd), n in pn.items():
        if n not in PLANES:
            nets.setdefault(n, []).append((r, pd))
    nets = {n: v for n, v in nets.items() if len(v) > 1 and all(r in m.parts for r, _ in v)}
    of_part = {}
    for n, v in nets.items():
        for r, _ in v:
            of_part.setdefault(r, set()).add(n)
    names = sorted(nets)
    idx = {n: i for i, n in enumerate(names)}

    def net_segs(n):
        return mst([pad_xy(m.parts[r], pd) for r, pd in nets[n]])

    def net_hp(n):
        p = [pad_xy(m.parts[r], pd) for r, pd in nets[n]]
        return max(x for x, _ in p) - min(x for x, _ in p) + max(y for _, y in p) - min(y for _, y in p)
    segs = {n: net_segs(n) for n in names}

    def flat(skip):
        s, i = [], []
        for n in names:
            if n not in skip:
                s += segs[n]
                i += [idx[n]] * len(segs[n])
        return s, i

    def local(ns):
        """HPWL of nets ns + W_CROSS x crossings of their segments with everything (and among themselves)."""
        others, oid = flat(ns)
        mine, mid = [], []
        for n in ns:
            mine += segs[n]
            mid += [idx[n]] * len(segs[n])
        return sum(net_hp(n) for n in ns) + W_CROSS * (crossings(mine, mid, others, oid)
                                                       + crossings(mine, mid, mine, mid) / 2)
    movers = [q for q in m.parts.values() if q.layer == 3 and not q.locked and q.side == "F" and of_part.get(q.ref)
              and not q.fp.startswith(EXEMPT)]
    accepted = 0
    for it in range(iters if movers else 0):
        t = 4.0 * (0.01 / 4.0) ** (it / iters)
        q = rng.choice(movers)
        rx0, ry0, rx1, ry1 = gen.REGIONS[q.p["grp"]]
        ns = of_part[q.ref]
        before = local(ns)
        old = (q.x, q.y, q.rot)
        r = rng.random()
        if r < 0.15:
            nx, ny, nr = rng.uniform(rx0, rx1), rng.uniform(ry0, ry1), q.rot
        elif r < 0.25:
            nx, ny, nr = q.x, q.y, rng.choice(ROTS)
        else:
            sig = 0.3 + 3.0 * t / 4.0
            nx, ny, nr = q.x + rng.gauss(0, sig), q.y + rng.gauss(0, sig), q.rot
        if not (rx0 - 1 <= nx <= rx1 + 1 and ry0 - 1 <= ny <= ry1 + 1):
            continue
        q.x, q.y, q.rot = -999, -999, nr
        if not m.free(q, box_of(q, nx, ny, nr)):
            q.x, q.y, q.rot = old
            continue
        q.x, q.y = nx, ny
        saved = {n: segs[n] for n in ns}
        for n in ns:
            segs[n] = net_segs(n)
        after = local(ns)
        if after <= before or rng.random() < math.exp((before - after) / t):
            accepted += 1
        else:
            q.x, q.y, q.rot = old
            segs.update(saved)
    return accepted


def optimize(path, seed=1, rounds=3, keep_pins=False):
    import pcbnew as P
    rng = random.Random(seed)
    parts, _ = load(path)
    m = Model(parts, gen.PA)
    place_fixed_and_near(m)
    for k in range(rounds):
        c = assign_pins(m, rng, iters=0 if keep_pins else 20000)  # keep_pins: placement only, pinmap.json as is
        place_fixed_and_near(m)
        acc = anneal_layer3(m, rng)
        s = score(m.parts, m.padnet())
        print(f"round {k + 1}: pin cost {c:.0f}, {acc} moves kept, HPWL {s['hpwl_mm']} mm, {s['crossings']} crossings, "
              f"{len(s['illegal'])} illegal")
    assert not pins.violations(m.pa), pins.violations(m.pa)
    with open(os.path.join(gen.HERE, "pinmap.json"), "w", newline="\n") as f:
        json.dump({f"{k:02d}": v for k, v in sorted(m.pa.items())}, f, indent=1)
    b = P.LoadBoard(path)
    for f in b.GetFootprints():
        q = m.parts.get(f.GetReference())
        if q and not q.locked:
            f.SetOrientationDegrees(q.rot)
            f.SetPosition(P.VECTOR2I_MM(q.x, q.y))
            f.Reference().SetPosition(f.GetPosition())
    P.SaveBoard(path, b)
    if os.path.dirname(os.path.abspath(path)) == gen.HERE:
        gen.project()
    print("wrote pinmap.json and the board; rebuild (build.sh) to bring the nets in line")


def quilter(path, out):
    """Upload set for Quilter Placement Only: layer-3 parts in a grid right of the outline, everything else locked."""
    import pcbnew as P
    import shutil
    os.makedirs(out, exist_ok=True)
    b = P.LoadBoard(path)
    parts, _ = load(path)
    k = 0
    for f in b.GetFootprints():
        q = parts[f.GetReference()]
        if q.layer == 3 and not q.locked and q.side == "F":
            f.SetPosition(P.VECTOR2I_MM(160 + 5.0 * (k % 10), 100 + 5.0 * (k // 10)))
            f.SetLocked(False)
            k += 1
        else:
            f.SetLocked(True)
    P.SaveBoard(os.path.join(out, gen.NAME + ".kicad_pcb"), b)
    for name in os.listdir(gen.HERE):
        if name.endswith((".kicad_sch", ".kicad_sym")) or name in ("sym-lib-table", "fp-lib-table"):
            shutil.copy(os.path.join(gen.HERE, name), out)
    shutil.copy(os.path.join(gen.HERE, gen.NAME + ".kicad_pro"), out)
    lib = os.path.join(out, gen.NAME + ".pretty")
    shutil.rmtree(lib, ignore_errors=True)
    shutil.copytree(os.path.join(gen.HERE, gen.NAME + ".pretty"), lib)
    print(f"quilter: {k} layer-3 parts off the board, the rest locked -> {out}")
    return k


def main():
    cmd = sys.argv[1]
    board = next((a for a in sys.argv[2:] if a.endswith(".kicad_pcb")), os.path.join(gen.HERE, gen.NAME + ".kicad_pcb"))
    if cmd == "score":
        parts, padnet = load(board)
        s = score(parts, padnet)
        gate = json.load(open(GATE, encoding="utf-8"))
        bad = [f"HPWL {s['hpwl_mm']} > {gate['hpwl_mm']}"] * (s["hpwl_mm"] > gate["hpwl_mm"])
        bad += [f"crossings {s['crossings']} > {gate['crossings']}"] * (s["crossings"] > gate["crossings"])
        bad += s["illegal"]
        os.makedirs(os.path.join(gen.HERE, "out"), exist_ok=True)
        json.dump(s, open(os.path.join(gen.HERE, "out", "placement-score.json"), "w", encoding="utf-8"), indent=1,
                  ensure_ascii=False)
        fill = max(s["region_fill"].items(), key=lambda kv: kv[1])
        print(f"placement: HPWL {s['hpwl_mm']} mm, {s['crossings']} crossings, RUDY max {s['rudy_max']} "
              f"p95 {s['rudy_p95']}, fullest region {fill[0]} {fill[1]}, {len(s['illegal'])} illegal")
        for b_ in bad:
            print("  gate:", b_)
        sys.exit(1 if bad else 0)
    elif cmd == "optimize":
        seed = int(sys.argv[sys.argv.index("--seed") + 1]) if "--seed" in sys.argv else 1
        optimize(board, seed, keep_pins="--keep-pins" in sys.argv)
    elif cmd == "quilter":
        quilter(board, sys.argv[2])


if __name__ == "__main__":
    main()
