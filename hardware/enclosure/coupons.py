"""Light window test coupons (openride-notes/light-window-research.md section 7.4): python coupons.py OUTDIR.
T1 linen-white step coupon, T2 clear step coupon, T3 waterproof box with six windows (clear inserts as their own
STL files, for a second material)."""
import os
import sys

import cadquery as cq

STEP = 20.0                      # each step 20 x 20 mm
T1 = (0.36, 0.48, 0.6, 0.72, 1.0, 2.5)
T2 = (0.6, 0.8, 1.0, 1.5)
BOX, BOX_H, BOX_T = 30.0, 15.0, 2.5
WIN_D = 4.0


def steps(ts):
    """Strip of square steps, the smooth face (bed side) at z = 0."""
    s = None
    for i, t in enumerate(ts):
        b = cq.Workplane().box(STEP, STEP, t, centered=(False, False, False)).translate((i * STEP, 0, 0))
        s = b if s is None else s.union(b)
    return s


def box():
    """Closed box printed front face down; six windows in the front face: B-0.6, B-0.48, B-0.6 bridged (window 5 mm
    off the bed), A butt, A stepped, A stepped with an interlock ring. Returns (box, [clear inserts])."""
    b = cq.Workplane().box(BOX, BOX, BOX_H, centered=(True, True, False))
    b = b.cut(cq.Workplane().box(BOX - 2 * BOX_T, BOX - 2 * BOX_T, BOX_H - 2 * BOX_T, centered=(True, True, False))
              .translate((0, 0, BOX_T)))
    pos = [(-8, 6), (0, 6), (8, 6), (-8, -6), (0, -6), (8, -6)]
    inserts = []

    def cyl(d, z0, h, x, y):
        return cq.Workplane().circle(d / 2).extrude(h).translate((x, y, z0))
    # B: the front skin thinned from inside to the window thickness
    for (x, y), t in zip(pos[:2], (0.6, 0.48)):
        b = b.cut(cyl(WIN_D, t, BOX_T, x, y))
    # B bridged: a boss inside, the window plate 5 mm above the bed over an open recess
    x, y = pos[2]
    b = b.union(cyl(WIN_D + 4, BOX_T - 0.01, 6.0 - BOX_T, x, y))
    b = b.cut(cyl(WIN_D + 2, -0.01, 5.0, x, y)).cut(cyl(WIN_D, 5.6, 2.0, x, y))
    # A: holes through the skin filled with clear inserts
    x, y = pos[3]
    b = b.cut(cyl(WIN_D, -0.01, BOX_T + 0.02, x, y))
    inserts.append(cyl(WIN_D, 0, BOX_T, x, y))
    for (x, y), steps_ in zip(pos[4:], ((WIN_D, WIN_D + 2), (WIN_D, WIN_D + 2, WIN_D + 4))):
        h = BOX_T / len(steps_)
        ins = None
        for i, d in enumerate(steps_):
            c = cyl(d, i * h - (0.01 if i == 0 else 0), h + 0.02, x, y)
            b = b.cut(c)
            part = cyl(d, i * h, h, x, y)
            ins = part if ins is None else ins.union(part)
        inserts.append(ins)
    return b, inserts


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    cq.exporters.export(steps(T1), os.path.join(out, "T1_white_steps.stl"))
    cq.exporters.export(steps(T2), os.path.join(out, "T2_clear_steps.stl"))
    b, ins = box()
    cq.exporters.export(b, os.path.join(out, "T3_box_white.stl"))
    cq.exporters.export(ins[0].union(ins[1]).union(ins[2]), os.path.join(out, "T3_box_clear_inserts.stl"))
    print("wrote", sorted(os.listdir(out)))
