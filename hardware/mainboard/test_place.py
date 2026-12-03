"""Behaviour tests for place.py: the score, the legality check, the pin assignment and the optimiser's limits.

    python test_place.py      (build.sh runs it with KiCad's python)
"""
import os
import random
import shutil
import sys
import tempfile

sys.dont_write_bytecode = True
import gen  # noqa: E402
import pins  # noqa: E402
import place  # noqa: E402

BOARD = os.path.join(gen.HERE, gen.NAME + ".kicad_pcb")


def test_crossings_count_only_different_nets():
    x = [(0, 0, 10, 10)]
    y = [(0, 10, 10, 0)]
    assert place.crossings(x, [0], y, [1]) == 1
    assert place.crossings(x, [0], y, [0]) == 0
    assert place.crossings(x, [0], [(20, 0, 30, 10)], [1]) == 0


def test_legality_catches_overlap_edge_and_keepout():
    parts, _ = place.load(BOARD)
    assert place.legality(parts) == []
    r = [q for q in parts.values() if q.layer == 3 and q.fp == gen.R0402]
    a, b = r[0], r[1]
    a.x, a.y = b.x + 0.3, b.y
    assert any(a.ref in s and b.ref in s for s in place.legality(parts))
    a.x, a.y = gen.BOARD[0] + 0.2, 150.0
    assert any(a.ref in s and "off the board" in s for s in place.legality(parts))
    (kx0, ky0, kx1, ky1), = gen.KEEPOUT.values()
    a.x, a.y = (kx0 + kx1) / 2, (ky0 + ky1) / 2
    assert any(a.ref in s and "keep-out" in s for s in place.legality(parts))


def test_odd_angle_parts_collide_by_outline_not_box():
    """Two LEDs at 45 degrees side by side: their boxes overlap, their courtyards do not."""
    parts, _ = place.load(BOARD)
    led = {q.p["key"]: q for q in parts.values() if q.p and (q.p["key"] or "").startswith("led")}
    a, b = led["led1"], led["led2"]
    assert place.overlap(place.box_of(a), place.box_of(b)) and not place.collide(a, b)
    b.x, b.y = a.x + 0.5, a.y + 0.5
    assert place.collide(a, b)


def test_pin_assignment_stays_legal_and_improves():
    """From a scrambled but legal pin map, the annealer ends inside pins.py's rules and no worse than it started."""
    parts, _ = place.load(BOARD)
    m = place.Model(parts, gen.PA)
    rng = random.Random(7)
    sig = {v: k for k, v in m.pa.items()}
    movable = [s for s in sig if s not in pins.FIXED.values()]
    for _ in range(400):  # random legal swaps
        s1, s2 = rng.sample(movable, 2)
        if sig[s2] in pins.allowed(s1) and sig[s1] in pins.allowed(s2):
            m.pa[sig[s1]], m.pa[sig[s2]] = s2, s1
            sig[s1], sig[s2] = sig[s2], sig[s1]
    assert pins.violations(m.pa) == [] and m.pa != gen.PA
    start = place.assign_pins(m, random.Random(1), iters=1)
    end = place.assign_pins(m, random.Random(1), iters=4000)
    assert pins.violations(m.pa) == [] and end < start, (start, end)


def test_committed_pin_map_is_a_local_optimum():
    """No single legal swap of two signals lowers the assignment cost of pinmap.json by more than 1 %."""
    parts, _ = place.load(BOARD)
    m = place.Model(parts, gen.PA)
    base = place.assign_pins(m, random.Random(1), iters=0)
    better = place.assign_pins(m, random.Random(3), iters=3000)
    assert better >= base * 0.99, (base, better)


def test_optimiser_never_moves_a_locked_part():
    parts, _ = place.load(BOARD)
    for q in parts.values():
        q.locked = q.locked or q.layer == 3
    at = {r: (q.x, q.y, q.rot) for r, q in parts.items()}
    m = place.Model(parts, gen.PA)
    place.anneal_layer3(m, random.Random(2), iters=300)
    assert {r: (q.x, q.y, q.rot) for r, q in parts.items()} == at


def test_fixed_parts_go_to_their_spot_on_either_side():
    """Layer 1 follows gen.FIXED on the B side too (speaker pads, patch), not only on F."""
    parts, _ = place.load(BOARD)
    spk = next(q for q in parts.values() if q.p and q.p["key"] == "spk")
    spk.x, spk.y = spk.x + 5, spk.y - 3
    m = place.Model(parts, gen.PA)
    place.place_fixed_and_near(m)
    assert (spk.side, round(spk.x, 3), round(spk.y, 3)) == ("B", *gen.FIXED["spk"][:2])


def test_optimiser_keeps_regions():
    parts, _ = place.load(BOARD)
    q3 = [q for q in parts.values() if q.layer == 3 and q.side == "F" and not q.fp.startswith(place.EXEMPT)]
    locked = q3[0]
    locked.locked = True
    at = (locked.x, locked.y, locked.rot)
    m = place.Model(parts, gen.PA)
    place.place_fixed_and_near(m)

    def in_region(q):
        rx0, ry0, rx1, ry1 = gen.REGIONS[q.p["grp"]]
        return rx0 - 1 <= q.x <= rx1 + 1 and ry0 - 1 <= q.y <= ry1 + 1
    inside = [q for q in q3[1:] if in_region(q)]
    place.anneal_layer3(m, random.Random(2), iters=1500)
    assert (locked.x, locked.y, locked.rot) == at
    assert len(inside) > len(q3) / 2 and all(in_region(q) for q in inside)
    assert place.legality(m.parts) == []


def test_board_file_outline_is_gens():
    """gen.py OUTLINE (what place.py checks against) and the board file's Edge.Cuts (what the enclosure reads) agree."""
    import pcbnew as P
    bb = P.LoadBoard(BOARD).GetBoardEdgesBoundingBox()
    x0, y0, w, h = gen.BOARD
    got = [P.ToMM(v) for v in (bb.GetLeft(), bb.GetTop(), bb.GetRight(), bb.GetBottom())]
    assert all(abs(g - e) <= 0.06 for g, e in zip(got, (x0, y0, x0 + w, y0 + h))), got  # 0.1 mm edge line


def test_quilter_set_puts_layer3_off_board_and_locks_the_rest():
    import subprocess
    tmp = tempfile.mkdtemp()
    try:
        subprocess.run([sys.executable, "place.py", "quilter", tmp], check=True, cwd=gen.HERE, capture_output=True)
        parts, _ = place.load(os.path.join(tmp, gen.NAME + ".kicad_pcb"))
        for q in parts.values():
            if q.layer == 3 and q.side == "F":
                assert q.x > gen.BOARD[0] + gen.BOARD[2] and not q.locked, q.ref
            else:
                assert q.locked, q.ref
        assert os.path.exists(os.path.join(tmp, gen.NAME + ".kicad_pro"))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    import subprocess
    for name in [n for n in globals() if n.startswith("test_")]:
        subprocess.run([sys.executable, "-c", f"import test_place; test_place.{name}()"], check=True,
                       cwd=os.path.dirname(os.path.abspath(__file__)))
        print("ok", name)
