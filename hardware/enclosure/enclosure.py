"""Parametric OpenRide enclosure. `OPENRIDE_CASE=28|35 python enclosure.py OUTDIR` writes STEP, STL and GLB.

Inner shell (waterproof): front shell (bevelled bottom edge with K4 and the speaker outlets), back cover with a radial
seal on its spigot and the barometer vent, keys, lens, clear light windows, the light sensor's rod.
Outer parts (not sealed, swappable): light block over the whole forehead and the rectangular mood nameplate in its
window, both flush with the shell; the back cover carries the Garmin quarter-turn cradle and two flush screws.
Numbers come from params.py (one case at a time), board and adapter geometry from their PCBs through board.py.
"""
import collections
import math
import os
import re
import struct
import sys

import cadquery as cq

import board as B
from params import *  # noqa: F403  (one flat parameter file by design)

V = cq.Vector
SQ2 = math.sqrt(2)
# ---------------------------------------------------------------- body outline (front frame)
BOARD_PTS = B.outline()
TOP_Y = max(p[1] for p in BOARD_PTS)
TH = max(abs(x) for x, y in BOARD_PTS if abs(y - TOP_Y) < 1e-6)     # half width of the flat top
W = max(max(abs(x) for x, _ in BOARD_PTS), SCREEN[0] / 2)            # long case: as wide as its panel
BOARD_BOT = min(p[1] for p in BOARD_PTS)
_WB = max(x for x, _ in BOARD_PTS)
_SH_B = min(y for x, y in BOARD_PTS if abs(x - _WB) < 1e-6 and y > min(y_ for _, y_ in BOARD_PTS) + 1)
SLOPE = (TOP_Y - _SH_B) / (_WB - TH)   # shoulder drop per mm out, as on the board
SHOULDER_Y = TOP_Y - (W - TH) * SLOPE
_L = math.hypot(1, SLOPE)
SH_N = (SLOPE / _L, 1 / _L)          # right shoulder's outward unit normal (the left one mirrors x)
SH_UP = (-1 / _L, SLOPE / _L)        # along the right shoulder, up and in
SCREEN_Y = TOP_Y - FOREHEAD - SCREEN[1] / 2
ACTIVE_Y = TOP_Y - FOREHEAD - ACTIVE_TOP - ACTIVE[1] / 2   # window and lens follow the active area, not the module
BOARD_T = B.thickness()

# z stack, back to front
Z_SEAM = BACK_T
Z_BAT = Z_SEAM + FOAM
Z_BAT_TOP = Z_BAT + BATTERY[2]
Z_BOARD_F = Z_BAT_TOP + FRONT_PARTS_H
Z_BOARD_B = Z_BOARD_F + BOARD_T
Z_ADP = Z_BOARD_F - ADAPTER_GAP            # adapter part side (faces the board); its back is one board thickness lower
Z_ADP_BACK = Z_ADP - B.adapter_thickness()
B_H = {k: h for k, h, _ in B_HEIGHTS}
Z_FRONT_IN = Z_BOARD_B + B_H["GNSS_Patch"] + FIT  # the patch sets the depth
Z_FRONT = Z_FRONT_IN + FRONT_T             # one front plane: shell, nameplate and light block
Z_NPF = Z_FRONT - NP_T                     # nameplate pocket floor: the sealed forehead wall's outer face
Z_KEY = Z_BOARD_F - KEY_ACT_Z
Z_USB = Z_BOARD_F - USB_H / 2
LED_H = 1.0              # side-view LED height (待核 U23); F side: light leaves level with the parts behind the board
Z_LED = (Z_BOARD_F - LED_H / 2) if B.led(0)["side"] == "F" else (Z_BOARD_B + LED_H / 2)
LE_Z0 = Z_LED - WIN_H / 2 - WIN_LAP - 0.3  # light cavity floor (shell ledge), just below the window strips
Z_CAV1 = Z_FRONT - LE_CT                   # light cavity ceiling: the cover's inner face
Z_SPIGOT = Z_SEAM + SPIGOT_H

# bottom edge: a bevel facing the rider (normal BEVEL degrees from -y toward +z), from the front face down to just
# below K4's cap. The body grows below the board and the adapter tail until the bevel's wall clears what is behind it.
ADP_BOT = min(y for _, y in B.adapter_outline())
K4_ADP = B.key_on_adapter("K4")
Z_K4 = (Z_ADP + KEY_ACT_Z) if K4_ADP else Z_KEY        # an adapter's parts face the mainboard (+z)
SB, CB = math.sin(math.radians(BEVEL)), math.cos(math.radians(BEVEL))
_depth = KEY_CAP[2] - KEY_PROUD + KEY_PRESS + KEY_MEMBRANE
BEV_Z0 = Z_K4 + SB * _depth - (KEY_CAP[1] / 2 + KEY_CLEAR + KEY_MOUTH) * CB - 0.3
_pts = [(BOARD_BOT, Z_BOARD_B, FIT + WALL), (ADP_BOT, Z_ADP + 2.0, FIT + WALL)]   # board corner, tail corner
_y_req = min(py - (clr + SB * (pz - BEV_Z0)) / CB for py, pz, clr in _pts)
BOT_Y = min(BOARD_BOT, ADP_BOT, _y_req + FIT + WALL)
BODY_PTS = [(-TH, TOP_Y), (TH, TOP_Y), (W, SHOULDER_Y), (W, BOT_Y), (-W, BOT_Y), (-W, SHOULDER_Y)]

# offsets from the body outline (front view)
OUT_D = FIT + WALL                         # side and bottom walls' outer face
D_RW = FIT + WALL_LE                       # recessed forehead wall's outer face (the light cavity's inner wall)
D_OUT = OUT_D + LE_EXTRA                   # forehead outer face: light block's outer side
D_CAV0 = D_RW + LE_GAP                     # light block inner faces
D_NP = D_OUT - LE_BAND                     # band's inner edge on the front (inside the board edge when negative)
LE_Y0 = SHOULDER_Y                         # lit part of the light block starts at the shoulder base
X_RIB = TH                                 # zone ribs at the forehead's top corners
SCREW_X = W + OUT_D - SCREW_SKIN - INSERT_D / 2
SCREWS = [(sx * SCREW_X, SCREW_Y) for sx in (-1, 1)]

AP_W, AP_H = ACTIVE[0] + 2 * APERTURE_MARGIN, ACTIVE[1] + 2 * APERTURE_MARGIN
LENS_W, LENS_H = AP_W + 2 * LENS_MARGIN, AP_H + 2 * LENS_MARGIN
NP_Y0 = LE_Y0                              # nameplate: the pure trapezoid inside the band (user 2026-12-02)

ZONES = {"left": (0, 1, 2, 3), "top": (4, 5, 6, 7), "right": (8, 9, 10, 11)}   # light.md section 1 lamp numbers
FITTED = {i for i in range(12) if not B.led(i)["dnp"]}


# ---------------------------------------------------------------- 2D helpers
def wire(d=0.0):
    """Body outline offset by d (rounded corners when d > 0)."""
    w = cq.Wire.makePolygon([V(x, y, 0) for x, y in BODY_PTS], close=True)
    return w.offset2D(d, "arc")[0] if d else w


def shoulder_corner():
    """y where the outer outline's shoulder meets its straight side."""
    c = SH_N[0] * TH + SH_N[1] * TOP_Y + D_OUT
    return (c - SH_N[0] * (W + OUT_D)) / SH_N[1]


def outer_wire():
    """Outer face of shell and light block, front view: side and bottom walls at OUT_D, the forehead (shoulders and
    top) at D_OUT so the light block fits flush; corners rounded CORNER_R."""
    xt, yt = TH + D_OUT * (1 - SH_N[1]) / SH_N[0], TOP_Y + D_OUT
    xo, ys, yb = W + OUT_D, shoulder_corner(), BOT_Y - OUT_D
    f = face(cq.Wire.makePolygon([V(*p, 0) for p in [(-xt, yt), (xt, yt), (xo, ys), (xo, yb), (-xo, yb), (-xo, ys)]],
                                 close=True))
    f = f.fillet2D(CORNER_R[0], [v for v in f.Vertices() if v.Y > yb + 1])
    f = f.fillet2D(CORNER_R[1], [v for v in f.Vertices() if v.Y < yb + 0.01])
    return f.outerWire()


def ci_wire(d=0.0):
    """Light block cover's inner face (outer face less LE_CT), offset further by d."""
    return outer_wire().offset2D(-LE_CT + d, "arc")[0]


def face(w, holes=()):
    return cq.Face.makeFromWires(w, list(holes))


def prism(f, z0, z1):
    return cq.Workplane().add(cq.Solid.extrudeLinear(f, V(0, 0, z1 - z0)).translate(V(0, 0, z0)))


def band(d_out, d_in, z0, z1):
    """Ring between two body-outline offsets."""
    return prism(face(wire(d_out), [wire(d_in)]), z0, z1)


def rrect(w, h, r, z0, z1, x=0.0, y=0.0):
    b = cq.Workplane("XY").workplane(offset=z0).center(x, y).rect(w, h).extrude(z1 - z0)
    return b.edges("|Z").fillet(r) if r > 0 else b


def box(w, h, z0, z1, x=0.0, y=0.0):
    return rrect(w, h, 0, z0, z1, x, y)


def span(x0, x1, y0, y1, z0, z1):
    return box(abs(x1 - x0), abs(y1 - y0), min(z0, z1), max(z0, z1), (x0 + x1) / 2, (y0 + y1) / 2)


def cyl(d, p0, axis, length):
    """Cylinder of diameter d from point p0 along unit axis vector for length."""
    return cq.Workplane(cq.Plane(origin=p0, xDir=_perp(axis), normal=axis)).circle(d / 2).extrude(length)


def _perp(a):
    return (0, 0, 1) if abs(a[2]) < 0.9 else (1, 0, 0)


def oriented_box(c, t, n, lt, ln, z0, z1):
    """Box centred on 2D point c, lt long along unit tangent t, ln along normal n, from z0 to z1."""
    pl = cq.Plane(origin=(c[0], c[1], z0), xDir=(t[0], t[1], 0), normal=(0, 0, 1))
    return cq.Workplane(pl).rect(lt, ln).extrude(z1 - z0)


def half_plane_y(y0, z0, z1, up=True):
    return box(400, 400, z0, z1, 0, y0 + 200 if up else y0 - 200)


def hull(pts):
    pts = sorted(set((round(x, 4), round(y, 4)) for x, y in pts))
    if len(pts) < 3:
        return pts

    def half(ps):
        h = []
        for p in ps:
            while len(h) >= 2 and (h[-1][0] - h[-2][0]) * (p[1] - h[-2][1]) - (h[-1][1] - h[-2][1]) * (p[0] - h[-2][0]) <= 0:
                h.pop()
            h.append(p)
        return h[:-1]
    return half(pts) + half(pts[::-1])


def polygon(w, n=400):
    """A closed wire as a list of points (for sampling, not for solids)."""
    return [(p.x, p.y) for p in (w.positionAt(i / n) for i in range(n))]


def wire_pts(pts):
    return cq.Wire.makePolygon([V(x, y, 0) for x, y in pts], close=True)


# ---------------------------------------------------------------- board-derived geometry
def edge_frame(p, pts=BOARD_PTS):
    """(foot on the nearest outline edge, outward unit normal, unit tangent) for a point inside it."""
    best = None
    n = len(pts)
    for i in range(n):
        a, b = pts[i], pts[(i + 1) % n]
        dx, dy = b[0] - a[0], b[1] - a[1]
        L = math.hypot(dx, dy)
        t = (dx / L, dy / L)
        s = max(0, min(L, (p[0] - a[0]) * t[0] + (p[1] - a[1]) * t[1]))
        f = (a[0] + t[0] * s, a[1] + t[1] * s)
        d = math.dist(p, f)
        if best is None or d < best[0]:
            best = (d, f, t)
    _, f, t = best
    cx, cy = sum(q[0] for q in pts) / n, sum(q[1] for q in pts) / n
    nrm = (t[1], -t[0])
    if (f[0] - cx) * nrm[0] + (f[1] - cy) * nrm[1] < 0:
        nrm = (-nrm[0], -nrm[1])
    return f, nrm, t


def led_entry(i):
    """Where LED i's light enters the light cavity (outer face of its clear strip), and the outward normal."""
    f, n, _ = edge_frame(B.led(i)["at"])
    d = D_RW - WIN_POCKET + WIN_T
    return (f[0] + n[0] * d, f[1] + n[1] * d, Z_LED), n


def zone_window(zone):
    """(centre on the body edge, outward normal, tangent, length) of the light window for a zone: all four pads."""
    ps = [B.led(i)["at"] for i in ZONES[zone]]
    f0, n, t = edge_frame(ps[0])
    f1, _, _ = edge_frame(ps[-1])
    return ((f0[0] + f1[0]) / 2, (f0[1] + f1[1]) / 2), n, t, math.dist(f0, f1) + WIN_PAD


def key_side(name):
    n = edge_frame(B.key(name)["at"])[1]
    return "bottom" if n[1] < -0.9 else "left" if n[0] < 0 else "right"


def part_height(p, table=None):
    table = table or (F_HEIGHTS if p["side"] == "F" else B_HEIGHTS)
    return next((h for k, h, _ in table if k in p["fp"]), DEFAULT_H)


def board_parts():
    """{ref: solid} of every board part with a height (DNP pads included: they may be fitted), from its courtyard
    hull and the height tables. The GNSS patch footprint takes both sizes: the solid is the case's PATCH square."""
    out = {}
    for p in B.parts():
        h = part_height(p)
        if h <= 0:
            continue
        assert len(p["courtyard"]) >= 3, f"{p['ref']} has no courtyard: the fit test would not see it"
        z0, z1 = (Z_BOARD_F - h, Z_BOARD_F) if p["side"] == "F" else (Z_BOARD_B, Z_BOARD_B + h)
        if "GNSS_Patch" in p["fp"]:
            out[p["ref"]] = box(PATCH, PATCH, z0, z1, *p["at"])
            continue
        w = cq.Wire.makePolygon([V(x, y, 0) for x, y in hull(p["courtyard"])], close=True)
        out[p["ref"]] = prism(face(w), z0, z1)
    return out


def adapter_parts():
    """{ref: solid} of the screen adapter's parts: on its part side, toward the mainboard (+z)."""
    out = {}
    for p in B.adapter_parts():
        h = part_height(p, ADP_HEIGHTS)
        if h <= 0:
            continue
        w = cq.Wire.makePolygon([V(x, y, 0) for x, y in hull(p["courtyard"])], close=True)
        out[p["ref"]] = prism(face(w), Z_ADP, Z_ADP + h)
    return out


def patch_box():
    x, y = B.patch()["at"]
    return x - PATCH / 2, y - PATCH / 2, x + PATCH / 2, y + PATCH / 2


def antenna_columns():
    """[(name, polygon)] that must stay free of plastic and metal: the sensor hub's antenna strip (from its
    footprint) and every keep-out zone named 天线净空 on the board."""
    x0, y0, x1, y1 = B.hub_antenna()
    out = [("E73 天线（封装）", [(x0, y0), (x1, y0), (x1, y1), (x0, y1)])]
    return out + [(k, v) for k, v in B.keepouts().items() if "天线净空" in k]


# ---------------------------------------------------------------- seal and screws
def seal_region():
    """Shell inner face in the seal zone: the cavity minus the two screw bosses, corners rounded SEAL_BEND_R so the
    cord bends gently. The spigot's outer face is this offset by -SEAL_GAP."""
    f = face(wire(FIT))
    for x, y in SCREWS:
        f = f.cut(cq.Face.makeFromWires(cq.Wire.makeCircle(INSERT_D / 2 + BOSS_WALL, V(x, y, 0), V(0, 0, 1))))
    w = f.Faces()[0].outerWire()
    return w.offset2D(-SEAL_BEND_R, "arc")[0].offset2D(SEAL_BEND_R, "arc")[0]


def seal_off(d):
    return seal_region().offset2D(d, "arc")[0]


def seal_groove():
    z0 = Z_SEAM + SEAL_GROOVE_Z
    return prism(face(seal_off(1.0), [seal_off(-SEAL_GAP - SEAL_GROOVE_D)]), z0, z0 + SEAL_GROOVE_W)


def seal_lead():
    """Lead-in on the shell's mouth (three steps approximating SEAL_LEAD's 20-degree chamfer)."""
    r, h = SEAL_LEAD
    out = None
    for i in range(3):
        st = prism(face(seal_off(r * (3 - i) / 3)), Z_SEAM - 0.01, Z_SEAM + h * (i + 1) / 3)
        out = st if out is None else out.union(st)
    return out


def centre_ribs():
    """Ribs on the spigot's top land that centre the cover in the shell, CENTRE_RIBS[2] per side, off the seal band."""
    n, length, clr = CENTRE_RIBS
    w = seal_off(-SEAL_GAP)
    band = prism(face(seal_off(-clr), [seal_off(-SEAL_GAP - 0.2)]), Z_SEAM + SEAL_GROOVE_Z + SEAL_GROOVE_W + 0.3, Z_SPIGOT)
    out = None
    for i in range(n):
        q = w.positionAt((i + 0.5) / n)
        b = band.intersect(cyl(length, (q.x, q.y, 0), (0, 0, 1), 99))
        if b.solids().vals():
            out = b if out is None else out.union(b)
    return out


def seal_cord():
    """The squeezed cord as it sits in the groove (for the assembly view): fills the groove depth plus the gap."""
    z0 = Z_SEAM + SEAL_GROOVE_Z + (SEAL_GROOVE_W - SEAL_CS) / 2
    return prism(face(seal_off(0), [seal_off(-SEAL_GAP - SEAL_GROOVE_D)]), z0, z0 + SEAL_CS * 0.8)


def seal_numbers():
    """Radial seal: squeeze and groove fill at nominal and +-0.1 mm gap (print tolerance), and why a face seal with
    two central screws would not work: the cover's ends as cantilevers under the cord's line load."""
    sq = {g: 1 - (SEAL_GROOVE_D + g) / SEAL_CS for g in (SEAL_GAP - 0.1, SEAL_GAP, SEAL_GAP + 0.1)}
    fill = math.pi / 4 * SEAL_CS ** 2 / (SEAL_GROOVE_W * SEAL_GROOVE_D)
    w_cover = 2 * (W + OUT_D)
    L = Y_TOP_OUT - SCREW_Y                      # longest end beyond the screw line
    q = 0.8                                      # N/mm: 1 mm silicone cord at 25 % squeeze, 50 Shore A (推测)
    F = q * (w_cover + 2 * L)                    # cord across the end and along both sides of it
    E_ASA = 2000.0
    lift = {}
    for t in (BACK_T, 5.0):
        I = w_cover * t ** 3 / 12
        lift[t] = F * L ** 3 / (8 * E_ASA * I)   # cantilever under a uniform load (spread along the end): w L^3 / 8EI
    return {"squeeze": sq, "fill": fill, "face_lift": lift, "face_load": F, "cord_len": seal_off(-SEAL_GAP - SEAL_GROOVE_D / 2).Length()}


Y_TOP_OUT = TOP_Y + D_OUT
Y_BOT_OUT = BOT_Y - OUT_D


# ---------------------------------------------------------------- inner shell
def bevel_y(z, d=0.0):
    """y of the bevel plane at height z, moved d inward (d = WALL: the inner face)."""
    return Y_BOT_OUT + d / CB + (z - BEV_Z0) * SB / CB


def bevel_cut(d=0.0):
    """Everything beyond the bevel plane moved d inward."""
    pl = cq.Plane(origin=(0, Y_BOT_OUT + d / CB, BEV_Z0), xDir=(1, 0, 0), normal=(0, -CB, SB))
    return cq.Workplane(pl).rect(400, 400).extrude(100)


def minus(s, c):
    return s if c is None else s.cut(c)


def cavity(z1=None):
    """Inside of the shell from the seam up to the front wall (or z1): the board outline plus FIT, short of the bevel."""
    return minus(prism(face(wire(FIT)), Z_SEAM - 1, Z_FRONT_IN if z1 is None else z1), bevel_cut(WALL))


def front_shell():
    s = prism(face(outer_wire()), Z_SEAM, Z_FRONT).faces(">Z").edges().fillet(EDGE_R)
    s = minus(s, bevel_cut())
    s = s.cut(cavity())
    s = s.cut(seal_lead().cut(prism(face(wire(FIT + 0.05)), 0, 99).cut(prism(face(seal_region()), 0, 99))))
    # light band seat over the shoulders and top: outside the recessed wall from the cavity floor up; nameplate pocket
    # inside it, its lower edge under a lip of the front shell
    s = s.cut(prism(face(wire(D_OUT + 2), [wire(D_RW)]), LE_Z0, Z_FRONT + 1).intersect(half_plane_y(LE_Y0, 0, 99)))
    s = s.cut(nameplate_pocket()).cut(np_tongue(0.1))
    # board B face rests on ribs in the forehead and, in the short case, on the speaker box at the bottom
    for x, y in RIBS:
        s = s.union(box(RIB, RIB, Z_BOARD_B, Z_FRONT_IN + 0.01, x, y))
    s = s.union(speaker_box())
    # screen window: aperture through, lens recess
    s = s.cut(box(AP_W, AP_H, Z_FRONT_IN - 1, Z_FRONT + 1, 0, ACTIVE_Y))
    s = s.cut(rrect(LENS_W, LENS_H, LENS_R, Z_FRONT - LENS_T - 0.2, Z_FRONT + 1, 0, ACTIVE_Y))
    # panel FPC: pocket where it wraps round the board edge (short case)
    s = s.cut(fpc_wrap(0.3))
    # light cavity: ribs (zone walls, touching the cover), floor rail, snap notches in the ribs, side snap bumps
    for r in ribs():
        s = s.union(r)
    s = s.union(rail())
    for sx in (-1, 1):
        s = s.cut(snap_notch(sx)).cut(leg_pocket(sx))
    # screw bosses (outside the seal path) with heat-set insert holes
    s = s.union(prism(face(wire(FIT + 0.05)), Z_SEAM, Z_SEAM + BOSS_H).cut(prism(face(seal_region()), 0, 99)))
    for x, y in SCREWS:
        s = s.cut(cyl(INSERT_D, (x, y, Z_SEAM - 0.1), (0, 0, 1), INSERT_L + 0.1))
    # USB-C opening
    ux, uy = B.usb()["at"]
    side = -1 if ux < 0 else 1
    oy, oz, orr = USB_OPEN
    s = s.cut(cq.Workplane("YZ").workplane(offset=side * W - 5).center(uy, Z_USB)
              .rect(oy, oz).extrude(10).edges("|X").fillet(orr))
    # keys: pocket for cap and membrane, bore for the stem
    for k in B.KEY_NETS:
        s = s.cut(key_pocket(k))
        _, a = key_frame(k)
        f = key_stem_start(k)
        s = s.cut(cyl(KEY_BORE, tuple(f[i] - a[i] for i in range(3)), a, key_wall(k) + 2))
    # light windows: slot through the recessed wall, locating pocket for the clear strip on its outer face
    for z in ZONES:
        c, n, t, L = zone_window(z)
        f = (c[0] + n[0] * FIT, c[1] + n[1] * FIT)       # on the cavity face
        s = s.cut(oriented_box((f[0] + n[0] * 5, f[1] + n[1] * 5), t, n, L, 10.2, Z_LED - WIN_H / 2, Z_LED + WIN_H / 2))
        g = (c[0] + n[0] * (D_RW + 0.5 - WIN_POCKET), c[1] + n[1] * (D_RW + 0.5 - WIN_POCKET))
        s = s.cut(oriented_box(g, t, n, L + 2 * WIN_LAP + 0.2, 1.0, Z_LED - WIN_H / 2 - WIN_LAP - 0.1,
                               Z_LED + WIN_H / 2 + WIN_LAP + 0.1))
    # ambient light: opaque sleeve round the rod, then the rod's bore through it and the front wall (the window)
    s = s.union(als_rod(ALS_ROD[0] + 2 * ALS_ROD[1] + 2 * ALS_SLEEVE, z_top=Z_FRONT_IN + 0.01,
                        z_end=max(als_end(), Z_ADP + 2.3)).intersect(cavity()))   # sleeve stops over the tail's parts
    s = s.cut(als_rod(ALS_ROD[0] + 2 * ALS_ROD[1], z_top=Z_FRONT + 1, z_end=als_end() - 1))
    # speakers: slots through the side walls in front of them
    for o in outlets():
        s = s.cut(o)
    return s


def slab(z0, z1):
    return box(400, 400, z0, z1)


def als_sensor():
    """Light sensor die centre (x, y, z): the ALS footprint on the screen adapter, its top above the part side."""
    ax, ay = B.als()["at"]
    return ax, ay, Z_ADP + dict((k, h) for k, h, _ in ADP_HEIGHTS)["ALS"]


def als_end():
    """z of the rod's lower end: just over the mainboard's light window (short case) or over the sensor (long)."""
    return (Z_BOARD_B + 0.2) if B.als_hole() else (als_sensor()[2] + 0.4)


def als_axis():
    """(window centre on the front plane, unit axis): the window sits in the middle of the bezel, the rod's lower end
    right over the sensor, so light running straight down the rod falls on it."""
    sx, sy, _ = als_sensor()
    t = (0.0, sy, Z_FRONT)                              # window at the sensor's height: the rod leans only sideways
    v = (sx - t[0], sy - t[1], als_end() - t[2])
    n = math.sqrt(sum(c * c for c in v))
    return t, tuple(c / n for c in v)


def als_rod(d=ALS_ROD[0], z_top=Z_FRONT, z_end=None):
    """Straight rod of diameter d along the sensor axis, cut flat (parallel to the front) at z_top and z_end."""
    t, u = als_axis()
    z_end = als_end() if z_end is None else z_end
    L = (Z_FRONT + 4 - z_end) / -u[2]
    p0 = tuple(t[i] - u[i] * 2 / -u[2] for i in range(3))
    return cyl(d, p0, u, L).intersect(slab(z_end, z_top))


def als_factor(n=200000, seed=1, rod=None):
    """Sensor reading over a bare sensor's, for diffuse (Lambertian) light on the front: a Monte Carlo trace of the
    window, refraction into the rod, total internal reflection along it (rays that would leak into the sleeve are
    dropped), exit, the mainboard's light window (short case) and the photodiode. rod: (top, unit axis) to try another
    rod, e.g. a straight one over the sensor."""
    import numpy as np
    rng = np.random.default_rng(seed)
    t, u = (np.array(v, float) for v in (rod or als_axis()))
    r, nr = ALS_ROD[0] / 2, ALS_ROD[2]
    z_end, (sx, sy, sz) = als_end(), als_sensor()
    e1 = np.array([u[0], u[1], 0.0])
    e1 = e1 / np.linalg.norm(e1) if np.linalg.norm(e1) > 1e-9 else np.array([1.0, 0, 0])
    e2 = np.array([-e1[1], e1[0], 0.0])
    a = r / abs(u[2])                                   # the rod's section in the front plane is an ellipse
    rho, phi = np.sqrt(rng.random(n)), rng.random(n) * 2 * np.pi
    p = t + (rho * np.cos(phi))[:, None] * a * e1 + (rho * np.sin(phi))[:, None] * r * e2
    area = np.pi * a * r
    st, ph = np.sqrt(rng.random(n)), rng.random(n) * 2 * np.pi   # Lambertian sky, refracted through the flat top
    ct = np.sqrt(1 - st ** 2)
    stt = st / nr
    ctt = np.sqrt(1 - stt ** 2)
    rs = ((ct - nr * ctt) / (ct + nr * ctt)) ** 2
    rp = ((nr * ct - ctt) / (nr * ct + ctt)) ** 2
    w = 1 - (rs + rp) / 2
    d = np.stack([stt * np.cos(ph), stt * np.sin(ph), -ctt], 1)
    alive = np.ones(n, bool)
    out = np.zeros(n, bool)
    for _ in range(80):
        idx = np.nonzero(alive & ~out)[0]
        if not len(idx):
            break
        pp, dd = p[idx], d[idx]
        sb = np.where(dd[:, 2] < 0, (z_end - pp[:, 2]) / np.minimum(dd[:, 2], -1e-12), np.inf)
        stp = np.where(dd[:, 2] > 0, (Z_FRONT - pp[:, 2]) / np.maximum(dd[:, 2], 1e-12), np.inf)
        q = pp - t
        qp = q - (q @ u)[:, None] * u
        dp = dd - (dd @ u)[:, None] * u
        A = (dp * dp).sum(1)
        Bq = 2 * (qp * dp).sum(1)
        Cq = (qp * qp).sum(1) - r * r
        disc = np.maximum(Bq * Bq - 4 * A * Cq, 0)
        sw = np.where(A > 1e-12, (-Bq + np.sqrt(disc)) / (2 * np.maximum(A, 1e-12)), np.inf)
        sw = np.where(sw > 1e-7, sw, np.inf)
        s_ = np.minimum(np.minimum(sb, stp), sw)
        p[idx] = pp + dd * s_[:, None]
        hit_b = (sb <= sw) & (sb <= stp)
        hit_t = (stp < sb) & (stp <= sw)
        hit_w = ~hit_b & ~hit_t
        alive[idx[hit_t]] = False                        # back out of the window
        if hit_w.any():                                  # wall: TIR, or lost into the sleeve
            k = idx[hit_w]
            q = p[k] - t
            nrm = q - (q @ u)[:, None] * u
            nrm /= np.linalg.norm(nrm, axis=1, keepdims=True)
            ci = (d[k] * nrm).sum(1)
            tir = np.sqrt(np.maximum(1 - ci ** 2, 0)) * nr > 1
            alive[k[~tir]] = False
            d[k] = d[k] - 2 * ci[:, None] * nrm
        if hit_b.any():                                  # flat lower end: refract out, or reflect back up
            k = idx[hit_b]
            ci = -d[k][:, 2]
            si = np.sqrt(np.maximum(1 - ci ** 2, 0))
            tir = si * nr > 1
            d[k[tir], 2] *= -1
            k, ci, si = k[~tir], ci[~tir], si[~tir]
            so = si * nr
            co = np.sqrt(1 - so ** 2)
            rs = ((nr * ci - co) / (nr * ci + co)) ** 2
            rp = ((ci - nr * co) / (ci + nr * co)) ** 2
            w[k] *= 1 - (rs + rp) / 2
            h = d[k][:, :2] / np.maximum(si, 1e-12)[:, None] * so[:, None]
            d[k] = np.column_stack([h, -co])
            out[k] = True
    k = np.nonzero(out & alive)[0]
    pk, dk = p[k], d[k]

    def at(z):
        return pk + dk * ((z - pk[:, 2]) / dk[:, 2])[:, None]
    ok = np.ones(len(k), bool)
    hole = B.als_hole()
    if hole:                                             # through the mainboard's light window
        hx, hy = hole["at"]
        hr = float(re.search(r"NPTH_([\d.]+)mm", hole["fp"])[1]) / 2
        for z in (Z_BOARD_B, Z_BOARD_F):
            q = at(z)
            ok &= (q[:, 0] - hx) ** 2 + (q[:, 1] - hy) ** 2 <= hr * hr
    q = at(sz)
    ok &= (abs(q[:, 0] - sx) <= ALS_DIE / 2) & (abs(q[:, 1] - sy) <= ALS_DIE / 2)
    return float(w[k][ok].sum() * area / n / ALS_DIE ** 2)


def spk_frame(sx):
    """(x of the wall's inner face, outward sign, speaker's z range) for the speaker on side sx."""
    return sx * (W + FIT), sx, (Z_SPIGOT + SPK_Z0, Z_SPIGOT + SPK_Z0 + SPEAKER[1])


def spk_box(sx, x0, x1, grow_y=0.0, grow_z=0.0):
    """Box on side sx between distances x0 and x1 inside the wall's inner face, round the speaker in y and z."""
    xw, _, (z0, z1) = spk_frame(sx)
    a, b = xw - sx * x0, xw - sx * x1
    return span(min(a, b), max(a, b), SPK_Y - SPEAKER[0] / 2 - grow_y, SPK_Y + SPEAKER[0] / 2 + grow_y, z0 - grow_z,
                z1 + grow_z)


def speaker_depths():
    """Distances from the wall's inner face: membrane, front chamber, speaker, back air, holder's back wall."""
    m, g, t = SPK_MEMBRANE, SPK_GASKET, SPEAKER[2]
    air, ext, wall = SPK_BACK
    return m, m + g, m + g + t, m + g + t + air, m + g + t + air + wall


def speaker_box():
    """Holders for both speakers, one with the shell: a box from the side wall with a closed back chamber."""
    out = None
    air, ext, wall = SPK_BACK
    d_m, d_f, d_s, d_a, d_w = speaker_depths()
    for sx in (-1, 1):
        h = spk_box(sx, -0.5, d_w, ext + 0.2 + wall, 0.2 + wall).cut(spk_box(sx, d_f, d_a, ext + 0.2, 0.2))
        h = h.cut(spk_box(sx, -1, d_f, 0.2, 0.2))
        out = h if out is None else out.union(h)
    return out.intersect(cavity())


def speaker(sx=None):
    _, d_f, d_s, _, _ = speaker_depths()
    if sx is None:
        return speaker(-1).union(speaker(1))
    return spk_box(sx, d_f, d_s)


def front_chamber(sx):
    _, d_f, _, _, _ = speaker_depths()
    return spk_box(sx, SPK_MEMBRANE, d_f, 0.2, 0.2)


def spk_membrane(sx):
    return spk_box(sx, 0, SPK_MEMBRANE, 0.2, 0.2)


def speaker_back_chamber(sx=1):
    """Sealed air behind speaker sx: inside its holder between the speaker and the holder's back wall."""
    air, ext, wall = SPK_BACK
    _, d_f, _, d_a, _ = speaker_depths()
    return spk_box(sx, d_f, d_a, ext + 0.2, 0.2).cut(speaker(sx))


def outlet_frame(sx):
    """Centre of the outlet capsule on the side wall's outer face: the next place in the side keys' line below them."""
    ys = sorted(B.key(k)["at"][1] for k in B.KEY_NETS if key_side(k) == ("right" if sx > 0 else "left"))
    pitch = ys[1] - ys[0] if len(ys) > 1 else 20.0
    return sx * (W + OUT_D), ys[0] - pitch, Z_KEY


def outlet_openings(sx):
    """[(y, z)] centres of the holes in the capsule on side sx."""
    _, yc, zc = outlet_frame(sx)
    d, p = OUTLET_HOLE
    L, H, _ = KEY_CAP
    m, r = 0.3 + d / 2, KEY_R

    def inside(y, z):
        dy, dz = max(abs(y) - (L / 2 - r), 0), max(abs(z) - (H / 2 - r), 0)
        return abs(y) <= L / 2 - m and abs(z) <= H / 2 - m and math.hypot(dy, dz) <= r - m
    dz = p * math.sqrt(3) / 2
    pts = [(j * p + (i % 2) * p / 2, i * dz) for i in range(-4, 5) for j in range(-6, 7)]
    return [(yc + y, zc + z) for y, z in pts if inside(y, z)]


def outlets():
    """Per side: the capsule recess (a key cap's outline) and the openings through the wall behind it, running
    outward and OUTLET_TILT degrees down so water leaves."""
    a = math.radians(OUTLET_TILT)
    out = []
    for sx in (-1, 1):
        x, yc, zc = outlet_frame(sx)
        pl = cq.Plane(origin=(x - sx * OUTLET_RECESS, yc, zc), xDir=(0, 1, 0), normal=(sx, 0, 0))
        out.append(rounded(cq.Workplane(pl), KEY_CAP[0], KEY_CAP[1], KEY_R, OUTLET_RECESS + 1))
        n = (sx * math.cos(a), 0, -math.sin(a))
        for y, z in outlet_openings(sx):
            o = (x - sx * (WALL + 1.0), y, z + math.tan(a) * (WALL + 1.0 - OUTLET_RECESS))
            pl = cq.Plane(origin=o, xDir=(0, 1, 0), normal=n)
            out.append(cq.Workplane(pl).circle(OUTLET_HOLE[0] / 2).extrude(WALL + 1.5))
    return out


def vent_xy():
    """Vent position: VENT's x (between battery and seal), y of the BMP581 unless VENT gives one."""
    if VENT[1] is not None:
        return VENT[0], VENT[1]
    baro = next(p for p in B.parts() if "HLGA-10" in p["fp"])
    xs, ys = zip(*baro["courtyard"])
    return VENT[0], (min(ys) + max(ys)) / 2


def vent_hole():
    """Slot VENT[2] wide, VENT_SLOT long along y, through the cover."""
    return rrect(VENT[2], VENT_SLOT, VENT[2] / 2 - 0.01, -1, Z_SEAM + 1, *vent_xy())


def vent_pocket():
    return cyl(VENT[3] + 0.2, (*vent_xy(), -0.01), (0, 0, 1), VENT[4] + 0.01)


def _sbox(sx, r0, r1, u0, u1, z0, z1):
    """Box on shoulder sx: r0..r1 out from the board outline's shoulder line, u0..u1 up the shoulder from its lower
    corner, z0..z1."""
    n = (sx * SH_N[0], SH_N[1])
    t = (sx * SH_UP[0], SH_UP[1])
    b = (sx * W, SHOULDER_Y)
    u, r = (u0 + u1) / 2, (r0 + r1) / 2
    c = (b[0] + t[0] * u + n[0] * r, b[1] + t[1] * u + n[1] * r)
    return oriented_box(c, t, n, u1 - u0, r1 - r0, z0, z1)


LEG_U = (8.0, 8.0 + LEG[0])          # along the shoulder from the board outline's corner: past the outer corner's round


def leg_r():
    """Leg's inner and outer face, out from the shoulder line (the band's outer face is at D_OUT)."""
    ro = D_OUT - LEG_SKIN - 0.05
    return ro - LEG[1], ro


def leg_bump(sx, grow=0.0):
    _, ro = leg_r()
    u0, u1 = LEG_U
    zb = LE_Z0 - LEG[2]
    return _sbox(sx, ro - 0.01, ro + LEG[3] + grow, u0 + 0.3 - grow, u1 - 0.3 + grow, zb + 0.3 - grow, zb + 1.1 + grow)


def shoulder_leg(sx):
    """Leg at shoulder sx's lower end: from inside the band's cover down past the ledge, bump outward near its tip."""
    ri, ro = leg_r()
    u0, u1 = LEG_U
    leg = _sbox(sx, ri, D_OUT - 0.3, u0, u1, LE_Z0 + BAND_LIFT, LE_Z0 + BAND_LIFT + 1.0)     # root in the cover
    leg = leg.union(_sbox(sx, ri, ro, u0, u1, LE_Z0 - LEG[2], LE_Z0 + BAND_LIFT + 0.5))
    return leg.union(leg_bump(sx))


def leg_room(sx):
    """Room inside the leg for it to flex by the bump height."""
    ri, _ = leg_r()
    u0, u1 = LEG_U
    return _sbox(sx, ri - LEG[3], ri, u0, u1, LE_Z0 - LEG[2], LE_Z0)


def leg_pocket(sx):
    """Blind pocket in the shoulder's wall for leg sx (with room to flex), the bump's recess in its outer wall, and a
    notch through the cavity floor's rail."""
    ri, ro = leg_r()
    u0, u1 = LEG_U
    p = _sbox(sx, ri - LEG[3] - 0.15, ro + 0.05, u0 - 0.15, u1 + 0.15, LE_Z0 - LEG[2] - 0.2, LE_Z0 + 0.01)
    p = p.union(_sbox(sx, ri - 0.15, D_OUT - 0.15, u0 - 0.15, u1 + 0.15, LE_Z0, LE_Z0 + LE_RAIL[1] + 0.05))
    return p.union(leg_bump(sx, 0.05))


def nameplate_pocket(grow=0.0):
    """Nameplate area from Z_NPF up: inside the recessed wall, from NP_Y0 (just above the lens) up."""
    return prism(face(wire(D_RW + grow)), Z_NPF, Z_FRONT + 1).intersect(half_plane_y(NP_Y0 - grow, 0, 99))


def side_snap_numbers():
    """(strain, fitting force N for both): each leg a cantilever from its root in the cover to the bump, as wide as the
    leg is long; it flexes by the bump height while pressing on."""
    L_, t, depth, d = LEG
    L = depth + BAND_LIFT + 0.5 - 0.7          # root to the bump's middle
    eps = 1.5 * t * d / L ** 2
    P = E_BLOCK * L_ * t ** 2 * eps / (6 * L)
    ta = math.tan(math.radians(SNAP_RAMP))
    return eps, 2 * P * (MU + ta) / (1 - MU * ta)


def ribs():
    """Zone walls: in the planes x = +-X_RIB across the light cavity, from its floor to the cover's inner faces."""
    cav = prism(face(ci_wire(), [wire(D_RW)]), LE_Z0 - 0.01, Z_CAV1)
    return [span(sx * X_RIB - LE_RIB_T / 2, sx * X_RIB + LE_RIB_T / 2, TOP_Y - 5, TOP_Y + D_OUT, LE_Z0 - 0.01, Z_CAV1)
            .intersect(cav) for sx in (-1, 1)]


def rail():
    """Rail on the cavity floor just inside the cover's side wall: locates the block, LE_SLOT clear."""
    rw, rh = LE_RAIL
    r = prism(face(ci_wire(-LE_SLOT), [ci_wire(-LE_SLOT - rw)]), LE_Z0 - 0.01, LE_Z0 + rh)
    return r.intersect(prism(face(wire(D_OUT + 1), [wire(D_RW + 0.5)]), 0, 99))   # only where the cavity is


def snap_y():
    """Radial span of the snap tab on the top band: clear of the window strip and the rail."""
    y0 = TOP_Y + D_RW - WIN_POCKET + WIN_T + 0.3
    return y0, y0 + SNAP_W


def snap_x(sx):
    """x of the rib face the hook catches (top-zone side)."""
    return sx * (X_RIB - LE_RIB_T / 2)


def snap_z():
    """(tab tip z, hook top z)."""
    z0 = LE_Z0 + LE_RAIL[1] + 0.4
    return z0, z0 + SNAP_HOOK


def snap_notch(sx):
    y0, y1 = snap_y()
    z0, z1 = snap_z()
    x = snap_x(sx)
    return span(x - sx * 0.01, x + sx * (SNAP_D + 0.1), y0 - 0.2, y1 + 0.2, z0 - 0.1, z1 + 0.1)


def snap_tab(sx):
    """Tab hanging from the cover's front inside the top zone beside rib sx, hook toward the rib: SNAP_RAMP lead-in
    below, SNAP_RETURN return above (the block pulls off by hand). One profile, so the tab and hook share no seam."""
    y0, y1 = snap_y()
    z0, z1 = snap_z()
    x = snap_x(sx) - sx * LE_SLOT
    d = SNAP_D + LE_SLOT                        # reaches SNAP_D past the rib face
    r, q = d / math.tan(math.radians(SNAP_RAMP)), d / math.tan(math.radians(SNAP_RETURN))
    top = Z_CAV1 + LE_CT / 2                    # rooted inside the cover
    pts = [(x - sx * SNAP_T, top), (x - sx * SNAP_T, z0), (x, z0), (x + sx * d, z0 + r), (x + sx * d, z1 - q),
           (x, z1), (x, top)]
    return cq.Workplane("XZ", origin=(0, y0, 0)).polyline(pts).close().extrude(-(y1 - y0))


def snap_numbers():
    """(bending strain, fitting force N, pull-off force N for both snaps): eps = 1.5 t d / L^2, P = E w t^2 eps / 6L,
    W = P (mu + tan a) / (1 - mu tan a) (Bayer snap-fit guide, rectangular cantilever)."""
    L = Z_CAV1 - (snap_z()[0] + SNAP_HOOK / 2)
    eps = 1.5 * SNAP_T * SNAP_D / L ** 2
    P = E_BLOCK * SNAP_W * SNAP_T ** 2 * eps / (6 * L)

    def force(deg):
        ta = math.tan(math.radians(deg))
        return 2 * P * (MU + ta) / (1 - MU * ta)
    return eps, force(SNAP_RAMP), force(SNAP_RETURN)


def back_cover():
    """Flat plate (no boss outside), spigot with the cord groove, posts that press the board, two screw holes."""
    c = prism(face(outer_wire()), 0, Z_SEAM).faces("<Z").edges().fillet(EDGE_R)
    for i, (x, y) in enumerate(POSTS):
        c = c.union(box(POST, POST, Z_SEAM - 0.01, Z_BOARD_F, x, y))
        if i in POST_PIN[1]:  # locating pin into the board's NPTH hole, stops short of the B face
            c = c.union(cyl(POST_PIN[0], (x, y, Z_BOARD_F - 0.01), (0, 0, 1), BOARD_T - 0.2))
    c = c.union(prism(face(seal_off(-SEAL_GAP), [seal_off(-SEAL_GAP - SPIGOT_T)]), Z_SEAM - 0.01, Z_SPIGOT))
    c = c.cut(seal_groove()).union(centre_ribs())
    for x, y in SCREWS:
        c = c.cut(cyl(SCREW_CLEAR, (x, y, -1), (0, 0, 1), Z_SEAM + 2))
        c = c.cut(cyl(SCREW_HEAD_D + 0.2, (x, y, -1), (0, 0, 1), 1 + SCREW_HEAD_H + 0.1))   # head sunk flush
    c = c.union(mount())
    return c.cut(vent_hole()).cut(vent_pocket())     # barometer vent: membrane glued in the pocket outside


def screw(x, y):
    """M2 low-head screw as placed: head sunk flush in the back cover, shank through it into the insert."""
    z = 0.0
    return cyl(SCREW_HEAD_D, (x, y, z), (0, 0, 1), SCREW_HEAD_H).union(
        cyl(2.0, (x, y, z + SCREW_HEAD_H - 0.01), (0, 0, 1), SCREW_L + 0.01))


def mount():
    """Garmin quarter-turn cradle on the back cover's outside (D6, printed in one with the cover): round platform,
    neck, cap with two tabs along x, detent groove on the outer face, rounded roots. Solid."""
    zn = -MOUNT_BASE[1]                         # platform face
    m = cyl(MOUNT_BASE[0], (0, MOUNT_Y, 0.01), (0, 0, -1), MOUNT_BASE[1] + 0.01)
    neck = cyl(MOUNT_NECK_D, (0, MOUNT_Y, zn + 0.01), (0, 0, -1), MOUNT_NECK_H + 0.01)
    zc = zn - MOUNT_NECK_H                      # tab underside
    cap = cyl(MOUNT_NECK_D, (0, MOUNT_Y, zc), (0, 0, -1), MOUNT_TAB_T)
    tabs = box(MOUNT_TAB_SPAN, MOUNT_TAB_W, zc - MOUNT_TAB_T, zc, 0, MOUNT_Y)         .intersect(cyl(MOUNT_TAB_SPAN, (0, MOUNT_Y, zc), (0, 0, -1), MOUNT_TAB_T))
    cap = cap.union(tabs).edges("<Z").chamfer(0.3)
    m = m.union(neck).union(cap)
    m = m.edges(cq.selectors.BoxSelector((-MOUNT_NECK_D / 2 - 0.1, MOUNT_Y - MOUNT_NECK_D / 2 - 0.1, zn - 0.05),
                                         (MOUNT_NECK_D / 2 + 0.1, MOUNT_Y + MOUNT_NECK_D / 2 + 0.1, zn + 0.05)))         .fillet(MOUNT_ROOT_R)
    r0, r1, w0, w1, dd = MOUNT_DETENT
    zo = zc - MOUNT_TAB_T                       # outer face
    for sx in (-1, 1):
        pts = [(sx * r0, MOUNT_Y - w0 / 2), (sx * r1, MOUNT_Y - w1 / 2), (sx * r1, MOUNT_Y + w1 / 2),
               (sx * r0, MOUNT_Y + w0 / 2)]
        m = m.cut(cq.Workplane("XY").workplane(offset=zo - 1).polyline(pts).close().extrude(1 + dd))
    r, R = MOUNT_BASE[0] / 2, MOUNT_ROOT_R      # concave round where the platform leaves the cover
    a = R * (1 - 1 / math.sqrt(2))
    root = (cq.Workplane("XZ").moveTo(r - 0.01, 0.01).lineTo(r + R, 0.01).lineTo(r + R, 0)
            .threePointArc((r + a, -a), (r, -R)).lineTo(r - 0.01, -R).close()
            .revolve(360, (0, 0, 0), (0, 1, 0)).translate((0, MOUNT_Y, 0)))
    return m.union(root)


def key_frame(name):
    """(point on the outer surface at the key's centre, inward stem axis) for a key. K4 sits on the bevel."""
    x, y = B.key(name)["at"]
    xo = W + OUT_D
    zc = Z_K4 + SB * key_pocket_depth()      # on the bevel the stem leaves the pocket floor lower
    return {"left": ((-xo, y, Z_KEY), (1, 0, 0)), "right": ((xo, y, Z_KEY), (-1, 0, 0)),
            "bottom": ((x, bevel_y(zc), zc), (0, 1, 0))}[key_side(name)]


def key_normal(name):
    """Inward normal of the surface the cap sits on: the stem axis, except on the bevel."""
    p, a = key_frame(name)
    if key_side(name) == "bottom":
        return (0, CB, -SB)
    return a


def key_stem_start(name):
    """Centre of the pocket floor, where the stem starts: on the switch's actuator line."""
    p, _ = key_frame(name)
    n = key_normal(name)
    return tuple(p[i] + n[i] * (key_pocket_depth() - 0.01) for i in range(3))


def key_wall(name):
    return WALL if key_normal(name) == key_frame(name)[1] else WALL / CB


def key_pocket_depth():
    """Surface to the pocket floor: cap inside the wall, the stroke to the stop, the membrane."""
    return KEY_CAP[2] - KEY_PROUD + KEY_PRESS + KEY_MEMBRANE


def key_len(name):
    return KEY_K4_L if key_side(name) == "bottom" else KEY_CAP[0]


def key_actuator(name):
    """Actuator face along the push axis: the switch courtyard edge facing the wall."""
    _, a = key_frame(name)
    return min(px * a[0] + py * a[1] for px, py in B.key(name)["courtyard"])


def key_reach(name):
    """Outer surface to the switch actuator, along the push axis."""
    p, a = key_frame(name)
    return key_actuator(name) - (p[0] * a[0] + p[1] * a[1])


def key_plane(name, depth):
    """Workplane on the cap's surface at `depth` along its inward normal, x along the wall, y across it."""
    p, _ = key_frame(name)
    n = key_normal(name)
    o = tuple(p[i] + n[i] * depth for i in range(3))
    t = (0, 1, 0) if n[0] else (1, 0, 0)
    return cq.Workplane(cq.Plane(origin=o, xDir=t, normal=n))


def rounded(wp, w, h, r, t):
    return wp.sketch().rect(w, h).vertices().fillet(r).finalize().extrude(t)


def key_pocket(name):
    """Pocket for cap and membrane, with a drain step round its mouth."""
    _, H, _ = KEY_CAP
    L, c, m = key_len(name), KEY_CLEAR, KEY_MOUTH
    return rounded(key_plane(name, -0.5), L + 2 * c, H + 2 * c, KEY_R + c, key_pocket_depth() + 0.5) \
        .union(rounded(key_plane(name, -0.5), L + 2 * (c + m), H + 2 * (c + m), KEY_R + c + m, 0.5 + m))


def key(name):
    """TPU key as placed: cap (proud KEY_PROUD) with a back boss resting on the membrane, the cap's rim KEY_PRESS above
    the membrane's bonded rim (the hard stop), the membrane on the pocket floor, the stem on the switch's actuator."""
    _, H, T = KEY_CAP
    L, c = key_len(name), KEY_CLEAR
    cap = rounded(key_plane(name, -KEY_PROUD), L, H, KEY_R, T)
    bx, bz = KEY_BOSS
    cap = cap.union(rounded(key_plane(name, T - KEY_PROUD - 0.01), L - bx, H - bz, 0.3, KEY_PRESS + 0.02))
    mem = rounded(key_plane(name, T - KEY_PROUD + KEY_PRESS), L + 2 * c - 0.1, H + 2 * c - 0.1, KEY_R + c - 0.05,
                  KEY_MEMBRANE)
    p, _ = key_frame(name)
    n = key_normal(name)
    t = (0, 1, 0) if n[0] else (1, 0, 0)
    face = tuple(p[i] - n[i] * KEY_PROUD for i in range(3))
    if key_side(name) == "bottom":                # K4: two raised dots, told apart from the dished side keys by feel
        d, h, u = KEY_DOTS
        for s in (-1, 1):
            c0 = tuple(face[i] + t[i] * s * u + n[i] * 0.01 for i in range(3))
            cap = cap.union(cyl(d, c0, tuple(-v for v in n), h + 0.01))
    else:                                         # side keys: a shallow dish across their height
        R = ((H / 2) ** 2 + KEY_DISH ** 2) / (2 * KEY_DISH)
        ax = tuple(face[i] - n[i] * (R - KEY_DISH) - t[i] * (L / 2 + 1) for i in range(3))
        cap = cap.cut(cyl(2 * R, ax, t, L + 2))
    _, a = key_frame(name)
    f = key_stem_start(name)
    start = f[0] * a[0] + f[1] * a[1]
    return cap.union(mem).union(cyl(KEY_STEM, f, a, key_actuator(name) - KEY_GAP - start))


def lens():
    return rrect(LENS_W - 0.2, LENS_H - 0.2, LENS_R - 0.1, 0, LENS_T)


def window_strip(zone):
    return box(zone_window(zone)[3] + 2 * WIN_LAP, WIN_H + 2 * WIN_LAP, 0, WIN_T)


def placed_window(zone):
    c, n, t, L = zone_window(zone)
    d = D_RW - WIN_POCKET + WIN_T / 2
    f = (c[0] + n[0] * d, c[1] + n[1] * d)
    pl = cq.Plane(origin=(f[0], f[1], Z_LED), xDir=(t[0], t[1], 0), normal=(n[0], n[1], 0))
    return cq.Workplane(pl).rect(L + 2 * WIN_LAP, WIN_H + 2 * WIN_LAP).extrude(WIN_T / 2, both=True)


def vent_membrane():
    return cyl(VENT[3], (*vent_xy(), 0), (0, 0, 1), VENT[4])


def fpc_antenna():
    """Module 2.4 GHz FPC antenna on the inside of the bottom end wall, above the seal spigot."""
    L, h, t = FPC_ANT
    y = BOT_Y - FIT
    return span(-L / 2, L / 2, y, y + t, Z_SPIGOT + 0.3, Z_SPIGOT + 0.3 + h)


# ---------------------------------------------------------------- outer parts
def light_block():
    """Smoked frosted band along the top and shoulders, flush with the shell (same outline, front plane and edge fillet):
    a cover over the light cavity with a lip over the nameplate's edge, a snap tab beside each rib, a leg at each
    shoulder's lower end; it stands BAND_LIFT off the ledge, so the seam drains the cavity."""
    blk = prism(face(outer_wire()), LE_Z0 + BAND_LIFT, Z_FRONT).faces(">Z").edges().fillet(EDGE_R)
    blk = blk.intersect(half_plane_y(LE_Y0 + LE_GAP, 0, 99))
    blk = blk.cut(prism(face(ci_wire()), LE_Z0 - 1, Z_CAV1))
    blk = blk.cut(prism(face(wire(D_CAV0)), LE_Z0 - 1, Z_NPF))                   # a plate over the sealed wall
    blk = blk.cut(prism(face(wire(D_NP + LE_LIP + LE_GAP)), LE_Z0 - 1, Z_FRONT - LE_LIP_T))   # lip over the nameplate
    blk = blk.cut(prism(face(wire(D_NP)), 0, 99))
    for sx in (-1, 1):
        blk = blk.union(snap_tab(sx)).union(shoulder_leg(sx))
    inner = prism(face(ci_wire()), 0, 99)       # the strips' clearance stays inside the cover's outer skin
    for z in ZONES:                             # the clear strips reach past the cavity at the shoulders' lower ends
        c, n, t, L = zone_window(z)
        d = D_RW - WIN_POCKET + WIN_T / 2
        pl = cq.Plane(origin=(c[0] + n[0] * d, c[1] + n[1] * d, Z_LED), xDir=(t[0], t[1], 0), normal=(n[0], n[1], 0))
        blk = blk.cut(cq.Workplane(pl).rect(L + 2 * WIN_LAP + 2 * LE_GAP, WIN_H + 2 * WIN_LAP + 2 * LE_GAP)
                      .extrude(WIN_T / 2 + LE_GAP, both=True).intersect(inner))
    return blk


def np_half_width():
    """Half the nameplate's width at its lower edge."""
    bb = nameplate_pocket(-LE_GAP).intersect(box(400, 0.2, 0, 99, 0, LE_Y0 + LE_GAP + 0.2)).val().BoundingBox()
    return bb.xlen / 2


def np_tongue(grow=0.0):
    """Tongue on the nameplate's back along its lower edge, reaching NP_TONGUE[0] under the front shell's strip
    (grow > 0: the strip's slot)."""
    reach, t, inset = NP_TONGUE
    hw = np_half_width() - inset + grow
    y0, y1 = LE_Y0 - reach - grow, LE_Y0 + 1.0 + grow
    return box(2 * hw, y1 - y0, Z_NPF + NP_GAP - t - grow, Z_NPF + NP_GAP + 0.3 + grow, 0, (y0 + y1) / 2)


def nameplate():
    """Mood nameplate (default design): the trapezoid inside the light band, flush with the front; its top and
    shoulder edges stepped under the band's lip, a tongue on its back at the lower edge in the slot under the front
    shell's strip, so the band holds it. It stands NP_GAP off the pocket floor on crush ribs. Non-conductive, no
    magnets: it sits over the GNSS patch."""
    np_ = nameplate_pocket(-LE_GAP).intersect(slab(Z_NPF + NP_GAP, Z_FRONT))
    np_ = np_.union(np_tongue())
    hw = np_half_width()
    w, n = NP_RIB
    ytop = TOP_Y + D_NP - 2.0
    for x in [-hw / 2 + i * hw / (n - 1) for i in range(n)]:
        np_ = np_.union(box(w, ytop - (LE_Y0 + 2.0), Z_NPF, Z_NPF + NP_GAP + 0.01, x, (ytop + LE_Y0 + 2.0) / 2))
    np_ = np_.cut(band(D_RW + 1, D_NP + LE_LIP, Z_NPF - 1, Z_FRONT + 1).intersect(half_plane_y(LE_Y0, 0, 99)))
    np_ = np_.cut(band(D_RW + 1, D_NP - LE_GAP, Z_FRONT - LE_LIP_T - 0.05, Z_FRONT + 1)
                  .intersect(half_plane_y(LE_Y0, 0, 99)))
    np_ = np_.cut(band(D_RW + 1, D_RW - LE_LIP - LE_GAP, Z_FRONT - LE_LIP_T - 0.05, Z_FRONT + 1)
                  .intersect(half_plane_y(LE_Y0, 0, 99, up=False)))
    if NP_TEXT:
        txt = cq.Workplane("XY").workplane(offset=Z_FRONT + NP_RELIEF).center(0, NP_TEXT_Y) \
            .text(NP_TEXT, NP_TEXT_SIZE, -NP_RELIEF + 0.01, kind="bold", halign="center", valign="center")
        np_ = np_.cut(txt)
    return np_


def zone_of(x):
    return "left" if x < -X_RIB else "right" if x > X_RIB else "top"


def uniformity(leds=None, end=2.0):
    """{zone: min / max} of front-face luminance along the visible band's centre line (params: light-uniformity
    model), each zone lit by its own LEDs only (the ribs are opaque), all at the same drive; `end` mm next to the
    ribs and the block's lower ends left out. `leds`: the pad numbers lit (default all 12)."""
    mid = polygon(wire((D_RW + D_OUT) / 2), 2000)
    out = {}
    for z, ids in ZONES.items():
        src = [led_entry(i)[0] for i in ids if leds is None or i in leds]
        if not src:
            continue
        e = []
        for x, y in mid:
            if y < LE_Y0 + end or abs(abs(x) - X_RIB) < end + LE_RIB_T / 2 or zone_of(x) != z:
                continue
            e.append(sum((Z_FRONT - sz) / d * math.exp(-d / LE_MFP) / d ** 2 for sx, sy, sz in src
                         for d in [math.dist((x, y, Z_FRONT), (sx, sy, sz))]))
        out[z] = min(e) / max(e)
    return out


def fpc_wrap(grow=0.0):
    """Envelope of the panel FPC. Short case: from the panel's back round the board edge onto the F side into the
    adapter's connector. Long case: straight down from the panel's bottom edge, past the board, into the adapter tail."""
    if C["fpc"] == "side":
        x0, y0, x1, y1 = B.fpc()
        edge = min(p[0] for p in BOARD_PTS) if x0 < 0 else max(p[0] for p in BOARD_PTS)
        sgn = -1 if x0 < 0 else 1
        z0, z1 = Z_ADP - 0.3 - grow, Z_FRONT_IN - SCREEN[2] + 0.3 + grow
        wrap = box(1.8 + grow, y1 - y0 + 2 * grow, z0, z1, edge + sgn * (1.8 + grow) / 2, (y0 + y1) / 2)
        flat = box(x1 - x0, y1 - y0, Z_ADP, Z_BOARD_F - 0.2, (x0 + x1) / 2, (y0 + y1) / 2)
        return wrap.union(flat)
    ref = next(p for p in B.adapter_parts() if "FFC" in p["fp"])
    xs, ys = zip(*ref["courtyard"])
    xc, hw = (min(xs) + max(xs)) / 2, C["fpc_w"] / 2      # FPC width 待规格书 (40 pins x 0.5 + 1)
    yb = SCREEN_Y - SCREEN[1] / 2
    return span(xc - hw - grow, xc + hw + grow, yb + grow, yb - 4.0 - grow,
                Z_ADP + part_height(ref, ADP_HEIGHTS), Z_FRONT_IN - SCREEN[2] + 0.3 + grow)


# ---------------------------------------------------------------- contents and assembly
def contents():
    bx, by, bz = BATTERY
    brd = prism(face(wire_pts(BOARD_PTS)), Z_BOARD_F, Z_BOARD_B)
    for p in B.parts():  # locating holes and the light window
        m = re.search(r"NPTH_([\d.]+)mm", p["fp"])
        if m:
            brd = brd.cut(cyl(float(m[1]), (*p["at"], Z_BOARD_F - 1), (0, 0, 1), BOARD_T + 2))
    adp = prism(face(wire_pts(B.adapter_outline())), Z_ADP_BACK, Z_ADP)
    return {
        "board": brd,
        "adapter": adp,
        "battery": box(bx, by, Z_BAT, Z_BAT + bz, 0, BATTERY_Y),
        "screen": box(SCREEN[0], SCREEN[1], Z_FRONT_IN - SCREEN[2], Z_FRONT_IN, 0, SCREEN_Y),
        "speaker": speaker(),
        "fpc_antenna": fpc_antenna(),
    }


def swatch(pct):
    """Test chip for the light band's smoke grey: LE_CT thick like the band's cover, its transmission engraved on it.
    Three chips (25, 35, 50 %) print with the first band and are compared in noon sun and at night (user 2026-12-01)."""
    a, t = SWATCH
    s = rrect(a, a, 2.0, 0, LE_CT)
    txt = cq.Workplane("XY").workplane(offset=LE_CT - 0.3).text(f"{pct}%", 5.0, 0.31, kind="bold", halign="center",
                                                                 valign="center")
    return s.cut(txt)


def parts():
    return {"front_shell": front_shell(), "back_cover": back_cover(), "lens": lens(),
            **{f"key_{k}": key(k) for k in B.KEY_NETS},
            "led_window_top": window_strip("top"), "led_window_shoulder": window_strip("left"),
            "als_rod": als_rod(), "vent_membrane": vent_membrane(), "seal_cord": seal_cord(),
            "spk_membrane_left": spk_membrane(-1), "spk_membrane_right": spk_membrane(1),
            "light_block": light_block(), "nameplate": nameplate()}


# user 2026-12-01: the body light grey-white, matte; the light block smoke grey, translucent
COLORS = {"front_shell": (0.86, 0.86, 0.84), "back_cover": (0.84, 0.84, 0.82), "mount": (0.80, 0.80, 0.78),
          "key": (0.78, 0.78, 0.76), "window": (0.75, 0.88, 0.95), "lens": (0.16, 0.2, 0.26),
          "light_block": (0.30, 0.30, 0.32), "nameplate": (0.9, 0.5, 0.15), "board": (0.1, 0.45, 0.2),
          "adapter": (0.1, 0.4, 0.3), "parts": (0.55, 0.6, 0.55), "battery": (0.7, 0.72, 0.75),
          "screen": (0.05, 0.05, 0.08), "speaker": (0.6, 0.55, 0.5), "fpc_antenna": (0.8, 0.6, 0.2),
          "seal": (0.9, 0.2, 0.2), "screw": (0.6, 0.6, 0.65), "membrane": (0.95, 0.95, 0.95)}


ALPHA = {"light_block": 0.65, "window": 0.5}   # GLB only: smoke grey band at ~35 % visible transmission, clear windows


def placed(p):
    """[(name, color key, solid in place)] for the whole device."""
    items = [("front_shell", "front_shell", p["front_shell"]), ("back_cover", "back_cover", p["back_cover"]),
             ("lens", "lens", p["lens"].translate((0, ACTIVE_Y, Z_FRONT - LENS_T))),
             ("light_block", "light_block", p["light_block"]), ("nameplate", "nameplate", p["nameplate"]),
             ("seal_cord", "seal", p["seal_cord"])]
    items += [(f"key_{k}", "key", p[f"key_{k}"]) for k in B.KEY_NETS]
    items += [(f"window_{z}", "window", placed_window(z)) for z in ZONES]
    items += [(f"screw_{i}", "screw", screw(x, y)) for i, (x, y) in enumerate(SCREWS)]
    items.append(("als_rod", "window", p["als_rod"]))
    items.append(("vent_membrane", "membrane", p["vent_membrane"]))
    items += [(n, "membrane", p[n]) for n in ("spk_membrane_left", "spk_membrane_right")]
    items += [(n, n, s) for n, s in contents().items()]
    items += [(f"part_{r}", "parts", s) for r, s in board_parts().items()]
    items += [(f"adp_{r}", "parts", s) for r, s in adapter_parts().items()]
    return items


def assembly(items):
    a = cq.Assembly(name=f"openride-{CASE}")
    for name, ck, s in items:
        a.add(s, name=name, color=cq.Color(*COLORS[ck]))
    return a


def explode_dz(name):
    """z offset per mm of explode, by layer: back cover down, contents in place, front shell up, outer parts higher."""
    if name in ("back_cover", "seal_cord", "vent_membrane"):
        return -1.0
    if name.startswith("screw_"):
        return -1.8
    if name in ("battery", "fpc_antenna"):
        return -0.4
    if name in ("front_shell", "lens", "als_rod") or name.startswith(("window_", "key_")):
        return 1.0
    if name == "nameplate":
        return 1.6
    if name == "light_block":
        return 2.2
    return 0.0


def check_export(shape, stem):
    """STEP reads back as one valid solid of the same volume; STL is closed (every edge on two triangles)."""
    assert shape.val().isValid() and len(shape.solids().vals()) == 1, stem
    back = cq.importers.importStep(stem + ".step").val()
    assert back.isValid() and abs(back.Volume() - shape.val().Volume()) < 1e-3 * shape.val().Volume(), stem
    with open(stem + ".stl", "rb") as f:
        data = f.read()
    n = struct.unpack("<I", data[80:84])[0]  # OCCT writes binary STL
    tris = [struct.unpack("<12f", data[84 + 50 * i:84 + 50 * i + 48])[3:] for i in range(n)]
    edges = collections.Counter()
    for t in tris:
        t = (t[0:3], t[3:6], t[6:9])
        for i in range(3):
            edges[tuple(sorted((t[i], t[(i + 1) % 3])))] += 1
    bad = sum(1 for c in edges.values() if c != 2)
    assert tris and bad == 0, f"{stem}.stl: {bad} open edges"
    print(f"ok {os.path.basename(stem)}: volume {shape.val().Volume():.0f} mm3, {len(tris)} triangles")


def write_glb(items, path):
    """One mesh per part, metres, glTF axes (x right, y up, z toward the viewer: same as ours) for three.js."""
    import numpy as np
    import trimesh
    sc = trimesh.Scene()
    for name, ck, s in items:
        v, t = s.val().tessellate(0.05, 0.2)
        m = trimesh.Trimesh(np.array([(p.x, p.y, p.z) for p in v]) / 1000, np.array(t), process=True)
        alpha = ALPHA.get(ck, 1.0)
        mat = trimesh.visual.material.PBRMaterial(name=ck, baseColorFactor=[*COLORS[ck], alpha], metallicFactor=0.0,
                                                  roughnessFactor=0.9, alphaMode="BLEND" if alpha < 1 else "OPAQUE")
        m.visual = trimesh.visual.TextureVisuals(material=mat)
        sc.add_geometry(m, node_name=name, geom_name=name)
    sc.export(path)
    back = trimesh.load(path)
    assert sorted(back.geometry) == sorted(n for n, _, _ in items), "GLB parts differ"
    open_meshes = [n for n, g in back.geometry.items() if not g.is_watertight]
    assert not open_meshes, f"GLB meshes not closed: {open_meshes}"
    print(f"ok assembly.glb: {len(back.geometry)} meshes, {os.path.getsize(path) // 1024} KB, "
          f"bounds {np.round(back.bounds * 1000, 1).tolist()} mm")


def fixed_stamp(path):
    """OCCT writes the export time into the STEP header; pin it so a rebuild only diffs on geometry."""
    with open(path, encoding="utf-8") as f:
        t = f.read()
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(re.sub(r"'\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d'", "'2026-01-01T00:00:00'", t, count=1))


def size():
    """Body width, height, thickness (back face to front face; the cradle not included)."""
    return 2 * (W + OUT_D), Y_TOP_OUT - Y_BOT_OUT, Z_FRONT


def chin():
    """Active area bottom edge to the body's bottom face."""
    return ACTIVE_Y - ACTIVE[1] / 2 - Y_BOT_OUT


def mount_height():
    return MOUNT_BASE[1] + MOUNT_NECK_H + MOUNT_TAB_T


def report():
    eps, fit_f, pull_f = snap_numbers()
    eps2, fit2 = side_snap_numbers()
    sn = seal_numbers()
    w, h, t = size()
    u12, u6 = uniformity(), uniformity(FITTED)
    return (f"{C['name']}: body {w:.1f} x {h:.1f} x {t:.1f} mm (light block and nameplate flush), cradle "
            f"+{mount_height():.2f}; chin {chin():.2f}, forehead "
            f"{Y_TOP_OUT - (ACTIVE_Y + ACTIVE[1] / 2):.2f}; board F z {Z_BOARD_F:.2f}, LED to front {Z_FRONT - Z_LED:.2f}; "
            f"{len(SCREWS)} screws at x +-{SCREW_X:.2f}; radial seal squeeze "
            + "/".join(f"{v * 100:.0f}" for v in sn["squeeze"].values())
            + f" % (gap -0.1/0/+0.1), fill {sn['fill'] * 100:.0f} %, cord {sn['cord_len']:.0f} mm; face seal with "
            f"these screws would lift {sn['face_lift'][BACK_T]:.1f} mm ({BACK_T} mm cover) / {sn['face_lift'][5.0]:.1f} mm "
            f"(5 mm) at the ends under {sn['face_load']:.0f} N; speaker back chamber "
            f"{speaker_back_chamber().val().Volume() / 1000:.2f} cm3 each; snap strain {eps * 100:.2f} %, on {fit_f:.1f} N, "
            f"off {pull_f:.1f} N; shoulder legs strain {eps2 * 100:.2f} %, on {fit2:.1f} N; head (band top to "
            f"nameplate bottom) {Y_TOP_OUT - NP_Y0:.1f}, band {LE_BAND:.1f} wide; light sensor reading {als_factor():.3f} of a bare sensor; light uniformity 12 pads " + ", ".join(f"{z} {v:.2f}" for z, v in u12.items())
            + f"; {len(FITTED)} fitted " + ", ".join(f"{z} {v:.2f}" for z, v in u6.items()))


def main(out):
    os.makedirs(out, exist_ok=True)
    p = parts()
    items = placed(p)
    write_glb(items, os.path.join(out, "assembly.glb"))  # before the STL export meshes the same shapes finer
    for n, s in p.items():
        cq.exporters.export(s, os.path.join(out, n + ".step"))
        fixed_stamp(os.path.join(out, n + ".step"))
        cq.exporters.export(s, os.path.join(out, n + ".stl"), tolerance=0.02, angularTolerance=0.1)
    assembly(items).export(os.path.join(out, "assembly.step"))
    fixed_stamp(os.path.join(out, "assembly.step"))
    for n, s in p.items():
        check_export(s, os.path.join(out, n))
    for pct in SWATCHES:                                  # smoke grey test chips, printed with the first light band
        sw = swatch(pct)
        stem = os.path.join(out, f"swatch_{pct}")
        cq.exporters.export(sw, stem + ".step")
        fixed_stamp(stem + ".step")
        cq.exporters.export(sw, stem + ".stl", tolerance=0.02, angularTolerance=0.1)
        check_export(sw, stem)
    print(report())


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join("out", CASE))
