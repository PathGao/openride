"""Parametric openride enclosure. `OPENRIDE_CASE=28|35 python enclosure.py OUTDIR` writes STEP, STL and GLB.

Inner shell (waterproof): front shell, back cover with face seal and Garmin quarter-turn, key plungers, lens,
clear light windows. Outer parts (not sealed, swappable): light block and mood nameplate.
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
# ---------------------------------------------------------------- body outline (front frame)
BOARD_PTS = B.outline()
TOP_Y = max(p[1] for p in BOARD_PTS)
TH = max(abs(x) for x, y in BOARD_PTS if abs(y - TOP_Y) < 1e-6)     # half width of the flat top
W = max(max(abs(x) for x, _ in BOARD_PTS), SCREEN[0] / 2)            # long case: as wide as its panel
BOT_Y = BODY_BOT if BODY_BOT is not None else min(p[1] for p in BOARD_PTS)
SHOULDER_Y = TOP_Y - (W - TH)                                         # 45-degree shoulders, as on the board
BODY_PTS = [(-TH, TOP_Y), (TH, TOP_Y), (W, SHOULDER_Y), (W, BOT_Y), (-W, BOT_Y), (-W, SHOULDER_Y)]
BODY_W = 2 * W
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
Z_FRONT = Z_FRONT_IN + FRONT_T
Z_KEY = Z_BOARD_F - KEY_ACT_Z
Z_USB = Z_BOARD_F - USB_H / 2
LED_H = 1.0              # side-view LED height (待核 U23); F side: light leaves level with the parts behind the board
Z_LED = (Z_BOARD_F - LED_H / 2) if B.led(0)["side"] == "F" else (Z_BOARD_B + LED_H / 2)
Z_NP = Z_FRONT + NP_T                    # nameplate and light-block front face
LE_Z0 = Z_LED - WIN_H / 2 - WIN_LAP - 0.6   # light-block rim bottom: below the LED windows

# screws: the seal runs on the wall centre line; inserts sit outside it
SEAL_D = FIT + WALL / 2                                       # board edge to seal centre line
SCREW_D = SEAL_D + SEAL_GROOVE_W / 2 + SEAL_TO_INSERT + INSERT_D / 2   # board edge to end-screw centre
END_WALL = SCREW_D - FIT + SCREW_HEAD_D / 2 + 0.6
END_EXT = END_WALL - WALL                                     # outline stretch at both ends
SIDE_BOSS_X = BATTERY[0] / 2 + FIT
SEAL_SIDE_X = SIDE_BOSS_X + SEAL_GROOVE_W / 2 + 0.45
SIDE_SCREW_X = SEAL_SIDE_X + SEAL_GROOVE_W / 2 + SEAL_TO_INSERT + INSERT_D / 2
SEAL_JOG = INSERT_D / 2 + SEAL_TO_INSERT + SEAL_GROOVE_W / 2
SCREWS = ([(0.0, TOP_Y + SCREW_D)] + [(sx * SCREW_BOTTOM_X, BOT_Y - SCREW_D) for sx in (-1, 1)]
          + [(sx * SIDE_SCREW_X, y) for sx in (-1, 1) for y in SIDE_SCREWS_Y])

AP_W, AP_H = ACTIVE[0] + 2 * APERTURE_MARGIN, ACTIVE[1] + 2 * APERTURE_MARGIN
LENS_W, LENS_H = AP_W + 2 * LENS_MARGIN, AP_H + 2 * LENS_MARGIN
NP_Y0 = ACTIVE_Y + LENS_H / 2 + 0.6        # nameplate ridge starts just above the lens recess
ZONES = {"left": (0, 1, 2, 3), "top": (4, 5, 6, 7), "right": (8, 9, 10, 11)}   # light.md section 1 lamp numbers

# light block (params: outer parts). Outline offsets from the body: OUT_D shell outer face, D_W the window edge.
OUT_D = FIT + WALL
D_W = OUT_D - LE_BAND
Y_OT = TOP_Y + END_EXT + OUT_D               # shell outer top face
Y_WT = TOP_Y + END_EXT + D_W                 # window top edge
X_RIB = TH + D_W * math.tan(math.pi / 8)     # window top corners: the ribs start there, so the top zone is |x| < X_RIB
LE_Y0 = SHOULDER_Y + END_EXT - LE_SKIRT      # block base, LE_SKIRT down the straight sides
RIM_IN, RIM_OUT = OUT_D + LE_GAP, OUT_D + LE_GAP + LE_T


# ---------------------------------------------------------------- 2D helpers
def stretched(top=0.0, bot=0.0):
    """Body outline with everything above y 0 moved up by `top` and everything below moved down by `bot`."""
    return [(x, y + top if y > 0 else y - bot) for x, y in BODY_PTS]


def wire(d=0.0, top=0.0, bot=0.0):
    w = cq.Wire.makePolygon([V(x, y, 0) for x, y in stretched(top, bot)], close=True)
    return w.offset2D(d, "arc")[0] if d else w


OUT = dict(d=OUT_D, top=END_EXT, bot=END_EXT)   # inner-shell outer outline
STR = dict(top=END_EXT, bot=END_EXT)


def face(w, holes=()):
    return cq.Face.makeFromWires(w, list(holes))


def prism(f, z0, z1):
    return cq.Workplane().add(cq.Solid.extrudeLinear(f, V(0, 0, z1 - z0)).translate(V(0, 0, z0)))


def ring(d_out, d_in, z0, z1):
    return prism(face(wire(d_out, **STR), [wire(d_in, **STR)]), z0, z1)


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


def inside(pt, poly):
    x, y = pt
    c = False
    for i in range(len(poly)):
        (x0, y0), (x1, y1) = poly[i - 1], poly[i]
        if (y0 > y) != (y1 > y) and x < x0 + (y - y0) * (x1 - x0) / (y1 - y0):
            c = not c
    return c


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
    """Where LED i's light leaves the shell wall into the light block, and the outward normal."""
    f, n, _ = edge_frame(B.led(i)["at"])
    wall = FIT + WALL + END_EXT * max(n[1], 0) + LE_GAP
    return (f[0] + n[0] * wall, f[1] + n[1] * wall, Z_LED), n


def zone_window(zone):
    """(centre on the board edge, outward normal, tangent, length) of the light window for a zone."""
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
    """{ref: solid} of every board part with a height, from its courtyard hull and the height tables. The GNSS
    patch footprint takes both sizes: the solid is the case's PATCH square."""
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


# ---------------------------------------------------------------- inner shell
def front_shell():
    s = prism(face(wire(**OUT)), Z_SEAM, Z_FRONT).faces(">Z").edges().fillet(EDGE_R)
    s = s.cut(prism(face(wire(FIT)), Z_SEAM - 1, Z_FRONT_IN))
    # board B face rests on ribs in the forehead and, in the short case, on the speaker box at the bottom
    for x, y in RIBS:
        s = s.union(box(RIB, RIB, Z_BOARD_B, Z_FRONT_IN + 0.01, x, y))
    s = s.union(speaker_box())
    # screen window: aperture through, lens recess
    s = s.cut(box(AP_W, AP_H, Z_FRONT_IN - 1, Z_FRONT + 1, 0, ACTIVE_Y))
    s = s.cut(rrect(LENS_W, LENS_H, LENS_R, Z_FRONT - LENS_T - 0.2, Z_FRONT + 1, 0, ACTIVE_Y))
    # panel FPC: pocket where it wraps round the board edge (short case)
    s = s.cut(fpc_wrap(0.3))
    # nameplate ridge with an undercut slot for the nameplate tongue
    half_w = W + OUT_D - LE_FLANGE - 0.3
    ridge = box(2 * half_w, 2.0, Z_FRONT - 0.01, Z_NP, 0, NP_Y0 + 1.0)
    s = s.union(ridge.cut(box(2 * half_w + 1, 1.0, Z_FRONT - 1, Z_FRONT + NP_TONGUE_T + 0.1, 0, NP_Y0 + 1.5)))
    # light-block locators: the 凵 (plate between the two ribs) on the top face; snap notches in the side walls
    s = s.union(locators())
    for sx in (-1, 1):
        s = s.cut(notch(sx))
    # side screw bosses beside the battery, then heat-set insert holes, all outside the seal line
    bw = W + FIT - SIDE_BOSS_X + 0.01
    for sx in (-1, 1):
        for y in SIDE_SCREWS_Y:
            s = s.union(box(bw, SIDE_BOSS_L, Z_SEAM, Z_BAT_TOP, sx * (SIDE_BOSS_X + bw / 2), y))
    for x, y in SCREWS:
        s = s.cut(cyl(INSERT_D, (x, y, Z_SEAM - 0.1), (0, 0, 1), INSERT_L + 0.1))
    # USB-C opening
    ux, uy = B.usb()["at"]
    side = -1 if ux < 0 else 1
    oy, oz, orr = USB_OPEN
    s = s.cut(cq.Workplane("YZ").workplane(offset=side * W - 5).center(uy, Z_USB)
              .rect(oy, oz).extrude(10).edges("|X").fillet(orr))
    # keys: boss, bore and counterbore; a guide web halfway along a long free shaft
    for k in B.KEY_NETS:
        p, a = key_frame(k)
        out = tuple(p[i] - a[i] * KEY_BOSS_H for i in range(3))
        s = s.union(cyl(KEY_BOSS_D, out, a, KEY_BOSS_H + 0.5))
        s = s.cut(cyl(KEY_BORE, out, a, KEY_BOSS_H + key_wall(k) + 1).translate(tuple(-a[i] * 0.5 for i in range(3))))
        s = s.cut(cyl(KEY_CAP_D + 0.4, out, a, KEY_CAP_DEPTH + KEY_PRESS + 0.01).translate(tuple(-a[i] * 0.01 for i in range(3))))
        if key_reach(k) - key_wall(k) > KEY_GUIDE[2]:
            s = s.union(key_guide(k))
    # light windows: slot through the wall, pocket for the clear strip on the inside
    for z in ZONES:
        c, n, t, L = zone_window(z)
        f = (c[0] + n[0] * FIT, c[1] + n[1] * FIT)       # on the cavity face
        s = s.cut(oriented_box((f[0] + n[0] * 10, f[1] + n[1] * 10), t, n, L, 20, Z_LED - WIN_H / 2, Z_LED + WIN_H / 2))
        lap = WIN_LAP + 0.1
        s = s.cut(oriented_box((f[0] + n[0] * (WIN_T / 2 - 0.5), f[1] + n[1] * (WIN_T / 2 - 0.5)), t, n,
                               L + 2 * lap, WIN_T + 1, Z_LED - WIN_H / 2 - lap, Z_LED + WIN_H / 2 + lap))
    # ambient light: hole, clear disc pocket, light-shield tube down to the board (short) or the adapter (long)
    ax, ay = B.als()["at"]
    z0 = als_base()
    s = s.union(cyl(ALS_TUBE[1], (ax, ay, z0 + RIM_FOAM), (0, 0, 1), Z_FRONT_IN - z0 - RIM_FOAM + 0.01)
                .cut(cyl(ALS_TUBE[0], (ax, ay, z0), (0, 0, 1), Z_FRONT_IN)))
    s = s.cut(cyl(ALS_HOLE, (ax, ay, Z_FRONT_IN - 1), (0, 0, 1), FRONT_T + 2))
    s = s.cut(cyl(ALS_WIN_D + 0.2, (ax, ay, Z_FRONT_IN - 1), (0, 0, 1), 1 + ALS_WIN_T))
    # barometer vent: hole and membrane pocket, under the nameplate, away from the speaker chambers
    vx, vy, vd, vp = VENT
    s = s.cut(cyl(vd, (vx, vy, Z_FRONT_IN - 1), (0, 0, 1), FRONT_T + 2))
    s = s.cut(cyl(vp, (vx, vy, Z_FRONT_IN - 1), (0, 0, 1), 1.3))
    # speaker: membrane pocket and tilted outlet slots
    mx, my, md = MEMBRANE_POCKET
    s = s.cut(box(mx, my, Z_FRONT_IN - 1, Z_FRONT_IN + md, *SPEAKER_XY))
    for o in outlets():
        s = s.cut(o)
    return s


def als_base():
    """z the light-shield tube closes on: the board B face over the mainboard's light window, else the adapter."""
    return Z_BOARD_B if B.als_hole() else Z_ADP


def speaker_box():
    """Back-chamber rim (closes on the board or the adapter through foam) and the frame that holds the speaker."""
    x0, x1, ytop, w = SPK_RIM
    ybot = BOT_Y - FIT
    z0 = (Z_BOARD_B if SPK_BASE == "board" else Z_ADP) + RIM_FOAM
    outer = box(x1 - x0, ytop - ybot + 1, z0, Z_FRONT_IN + 0.01, (x0 + x1) / 2, (ytop + ybot - 1) / 2)
    inner = box(x1 - x0 - 2 * w, ytop - w - ybot + 2, z0 - 1, Z_FRONT_IN + 1, (x0 + x1) / 2, (ytop - w + ybot - 2) / 2)
    rim = outer.cut(inner).intersect(prism(face(wire(FIT)), z0, Z_FRONT_IN + 0.02))
    sx, sy, _ = SPEAKER
    fz0 = Z_FRONT_IN - SPK_GASKET - 1.0
    frame = box(sx + 0.4 + 2 * SPK_FRAME, sy + 0.4 + 2 * SPK_FRAME, fz0, Z_FRONT_IN + 0.01, *SPEAKER_XY) \
        .cut(box(sx + 0.4, sy + 0.4, fz0 - 1, Z_FRONT_IN + 1, *SPEAKER_XY))
    return rim.union(frame)


def outlets():
    """Outlet slots from the front chamber out through the front wall, sloping down toward the rider."""
    L, w, offs, deg = OUTLET
    a = math.radians(deg)
    axis = (0, -math.sin(a), math.cos(a))
    out = []
    for dy in offs:
        p0 = (SPEAKER_XY[0], SPEAKER_XY[1] + dy, Z_FRONT_IN - 0.5)
        pl = cq.Plane(origin=p0, xDir=(1, 0, 0), normal=axis)
        out.append(cq.Workplane(pl).rect(L, w).extrude((FRONT_T + 2) / math.cos(a)))
    return out


def speaker_back_chamber():
    """Sealed air behind the speaker: inside the rim, between its base and the front wall, minus frame and speaker."""
    x0, x1, ytop, w = SPK_RIM
    ybot = BOT_Y - FIT
    z0 = Z_BOARD_B if SPK_BASE == "board" else Z_ADP
    air = box(x1 - x0 - 2 * w, ytop - w - ybot, z0, Z_FRONT_IN, (x0 + x1) / 2, (ytop - w + ybot) / 2)
    air = air.intersect(prism(face(wire(FIT)), z0, Z_FRONT_IN))
    sx, sy, _ = SPEAKER
    front = box(sx + 0.4 + 2 * SPK_FRAME, sy + 0.4 + 2 * SPK_FRAME, Z_FRONT_IN - SPK_GASKET - 1.0, Z_FRONT_IN, *SPEAKER_XY)
    air = air.cut(front).cut(speaker())
    for n, s in adapter_parts().items():
        air = air.cut(s)
    return air


def speaker():
    sx, sy, sz = SPEAKER
    z1 = Z_FRONT_IN - SPK_GASKET
    return box(sx, sy, z1 - sz, z1, *SPEAKER_XY)


def ribs():
    """The two light-tight ribs, one piece with the shell: in the plane x = +-X_RIB from the window corner over
    the front face and up through the rim, LE_CAP short of the block's outer and front faces."""
    y1, z1 = Y_OT + LE_GAP + LE_T - LE_CAP, Z_NP - LE_CAP
    return [span(sx * X_RIB - LE_RIB_T / 2, sx * X_RIB + LE_RIB_T / 2, Y_WT, y1, LE_Z0, z1) for sx in (-1, 1)]


def plate():
    """Locating plate on the shell top face, front side, spanning the ribs: the bottom stroke of the 凵."""
    h, t = LE_PLATE
    return span(-X_RIB, X_RIB, Y_OT - 0.5, Y_OT + h, Z_FRONT - t, Z_FRONT)


def locators():
    out = plate()
    for r in ribs():
        out = out.union(r)
    return out


def slots():
    """Slots in the block for plate and ribs: each grown by LE_SLOT and open toward -z (the block goes on along -z)."""
    out = []
    for r in [*ribs(), plate()]:
        bb = r.val().BoundingBox()
        out.append(span(bb.xmin - LE_SLOT, bb.xmax + LE_SLOT, bb.ymin - LE_SLOT, bb.ymax + LE_SLOT, LE_Z0 - 5,
                        bb.zmax + LE_SLOT))
    return out


def snap_x(sx):
    return sx * (W + OUT_D)    # outer face of the straight side wall


def notch(sx):
    """Notch in the side wall below the shoulder that the snap hook drops into."""
    x = snap_x(sx)
    return span(x - sx * (SNAP_D + 0.1), x + sx * 0.5, LE_Y0 - 0.3, LE_Y0 + SNAP_W + 0.3,
                LE_Z0 - 0.2, LE_Z0 + SNAP_HOOK + 0.1)


def snap_tooth(sx):
    """Hook at the beam tip, pointing into the wall: 30-degree lead-in below, square catch on top."""
    x, r = snap_x(sx), SNAP_D / math.tan(math.radians(SNAP_RAMP))
    pts = [(x + sx * LE_GAP, LE_Z0), (x - sx * SNAP_D, LE_Z0 + r), (x - sx * SNAP_D, LE_Z0 + SNAP_HOOK),
           (x + sx * LE_GAP, LE_Z0 + SNAP_HOOK)]
    return (cq.Workplane("XZ", origin=(0, LE_Y0, 0)).polyline(pts).close().extrude(-SNAP_W))


def snap_strain():
    """(bending strain, fitting force N for both snaps) of the cantilever: eps = 1.5 t d / L^2, P = E w t^2 eps / 6L,
    W = P (mu + tan a) / (1 - mu tan a) (Bayer snap-fit guide, rectangular beam)."""
    L = Z_FRONT - (LE_Z0 + SNAP_HOOK / 2)
    eps = 1.5 * SNAP_T * SNAP_D / L ** 2
    P = E_BLOCK * SNAP_W * SNAP_T ** 2 * eps / (6 * L)
    ta = math.tan(math.radians(SNAP_RAMP))
    return eps, 2 * P * (MU + ta) / (1 - MU * ta)


def seal_line():
    """Seal centre line: the wall centre line, jogging inward round each side screw boss."""
    f = face(wire(SEAL_D))
    for sx in (-1, 1):
        for y in SIDE_SCREWS_Y:
            f = f.cut(cq.Face.makeFromWires(cq.Wire.makePolygon(
                [V(sx * SEAL_SIDE_X, y - SEAL_JOG, 0), V(sx * (SEAL_SIDE_X + 10), y - SEAL_JOG, 0),
                 V(sx * (SEAL_SIDE_X + 10), y + SEAL_JOG, 0), V(sx * SEAL_SIDE_X, y + SEAL_JOG, 0)], close=True)))
    return f.Faces()[0].outerWire()


def seal_groove():
    w = seal_line()
    f = face(w.offset2D(SEAL_GROOVE_W / 2, "arc")[0], [w.offset2D(-SEAL_GROOVE_W / 2, "arc")[0]])
    return prism(f, Z_SEAM - SEAL_GROOVE_D, Z_SEAM + 1)


def seal_inside(z0, z1):
    """Region enclosed by the groove's inner edge, as a slab between z0 and z1."""
    return prism(face(seal_line().offset2D(-SEAL_GROOVE_W / 2, "arc")[0]), z0, z1)


def back_cover():
    c = prism(face(wire(**OUT)), 0, Z_SEAM).faces("<Z").edges().fillet(EDGE_R)
    c = c.cut(seal_groove())
    for x, y in SCREWS:
        c = c.cut(cyl(SCREW_CLEAR, (x, y, -1), (0, 0, 1), Z_SEAM + 2))
        c = c.cut(cyl(SCREW_HEAD_D, (x, y, -1), (0, 0, 1), 1 + SCREW_HEAD_H))
    for i, (x, y) in enumerate(POSTS):
        c = c.union(box(POST, POST, Z_SEAM - 0.01, Z_BOARD_F, x, y))
        if i in POST_PIN[1]:  # locating pin into the board's NPTH hole, stops short of the B face
            c = c.union(cyl(POST_PIN[0], (x, y, Z_BOARD_F - 0.01), (0, 0, 1), BOARD_T - 0.2))
    px, py, _ = MOUNT_PLATE
    c = c.union(box(px, py, -MOUNT_PAD_H, 0.01, 0, MOUNT_Y))   # pad for the mount's inserts (D5)
    for x, y in mount_screws():
        c = c.cut(cyl(INSERT_D, (x, y, -MOUNT_PAD_H - 0.1), (0, 0, 1), INSERT_L + 0.1))
    return c


def mount_screws():
    return [(x, MOUNT_Y + y) for x, y in MOUNT_SCREWS]


def mount():
    """Garmin quarter-turn male on a plate screwed to the back cover's pad (D5): plate, neck, cap with two tabs
    along x. Screw holes with counterbores for flush pan heads."""
    px, py, pt = MOUNT_PLATE
    zp = -MOUNT_PAD_H                      # plate top face (against the pad)
    plate = box(px, py, zp - pt, zp, 0, MOUNT_Y)
    for x, y in mount_screws():
        plate = plate.cut(cyl(SCREW_CLEAR, (x, y, zp - pt - 1), (0, 0, 1), pt + 2))
        plate = plate.cut(cyl(SCREW_HEAD_D + 0.4, (x, y, zp - pt - 1), (0, 0, 1), 1 + SCREW_HEAD_H + 0.1))
    neck = cyl(MOUNT_NECK_D, (0, MOUNT_Y, zp - pt + 0.01), (0, 0, -1), MOUNT_NECK_H + 0.01)
    z0 = zp - pt - MOUNT_NECK_H
    cap = cyl(MOUNT_NECK_D, (0, MOUNT_Y, z0), (0, 0, -1), MOUNT_TAB_T)
    half = math.radians(MOUNT_TAB_DEG / 2)
    r = MOUNT_TAB_SPAN / 2
    for sgn in (1, -1):
        pts = [(0, MOUNT_Y)] + [(sgn * r * 1.2 * math.cos(t), MOUNT_Y + r * 1.2 * math.sin(t)) for t in (-half, half)]
        wedge = cq.Workplane("XY").workplane(offset=z0 - MOUNT_TAB_T).polyline(pts).close().extrude(MOUNT_TAB_T)
        cap = cap.union(wedge.intersect(cyl(MOUNT_TAB_SPAN, (0, MOUNT_Y, z0), (0, 0, -1), MOUNT_TAB_T)))
    zr = zp - pt
    m = plate.union(neck).union(cap.edges("<Z").chamfer(0.3))
    return m.edges(cq.selectors.BoxSelector((-MOUNT_NECK_D / 2 - 0.1, MOUNT_Y - MOUNT_NECK_D / 2 - 0.1, zr - 0.05),
                                            (MOUNT_NECK_D / 2 + 0.1, MOUNT_Y + MOUNT_NECK_D / 2 + 0.1, zr + 0.05))) \
        .fillet(MOUNT_ROOT_R)


def key_frame(name):
    """(point on the outer wall face, inward axis) for a key."""
    x, y = B.key(name)["at"]
    xo = W + OUT_D
    return {"left": ((-xo, y, Z_KEY), (1, 0, 0)), "right": ((xo, y, Z_KEY), (-1, 0, 0)),
            "bottom": ((x, BOT_Y - FIT - END_WALL, Z_KEY), (0, 1, 0))}[key_side(name)]


def key_wall(name):
    return END_WALL if key_side(name) == "bottom" else WALL


def key_actuator(name):
    """Actuator face along the push axis: the switch courtyard edge facing the wall."""
    _, a = key_frame(name)
    return min(px * a[0] + py * a[1] for px, py in B.key(name)["courtyard"])


def key_reach(name):
    """Outer wall face to the switch actuator, along the push axis."""
    p, a = key_frame(name)
    return key_actuator(name) - (p[0] * a[0] + p[1] * a[1])


def key_guide(name):
    """Web from the front wall that holds a long plunger halfway along its free length."""
    p, a = key_frame(name)
    d = key_wall(name) + (key_reach(name) - key_wall(name)) / 2
    c = (p[0] + a[0] * d, p[1] + a[1] * d)
    gw, gt, _ = KEY_GUIDE
    z0 = Z_KEY - KEY_BORE / 2 - 1.2
    web = box(gw if a[0] == 0 else gt, gt if a[0] == 0 else gw, z0, Z_FRONT_IN + 0.01, *c)
    return web.cut(cyl(KEY_BORE, (c[0] - a[0] * 5, c[1] - a[1] * 5, Z_KEY), a, 10))


def plunger(name):
    """Key plunger: cap in the counterbore, shaft through the wall (and guide) with one 2 x 1 O-ring groove."""
    bore_len = KEY_BOSS_H + key_wall(name) - KEY_CAP_DEPTH
    shaft = KEY_BOSS_H + key_reach(name) - KEY_GAP
    p = cyl(KEY_CAP_D, (0, 0, 0), (0, 0, 1), KEY_CAP_DEPTH).union(cyl(PLUNGER_SHAFT, (0, 0, 0), (0, 0, 1), shaft))
    gz = KEY_CAP_DEPTH + bore_len / 2 - PLUNGER_GROOVE_W / 2
    ring_ = cyl(PLUNGER_SHAFT + 1, (0, 0, gz), (0, 0, 1), PLUNGER_GROOVE_W) \
        .cut(cyl(PLUNGER_GROOVE_D, (0, 0, gz - 1), (0, 0, 1), PLUNGER_GROOVE_W + 2))
    return p.cut(ring_)


def placed_plunger(name):
    """Plunger in its bore (cap face flush with the boss), for the assembly and fit checks."""
    (px, py, pz), a = key_frame(name)
    out = (px - a[0] * KEY_BOSS_H, py - a[1] * KEY_BOSS_H, pz - a[2] * KEY_BOSS_H)
    rot = {(1, 0, 0): ((0, 1, 0), 90), (-1, 0, 0): ((0, 1, 0), -90), (0, 1, 0): ((1, 0, 0), -90)}[a]
    return plunger(name).rotate((0, 0, 0), rot[0], rot[1]).translate(out)


def lens():
    return rrect(LENS_W - 0.2, LENS_H - 0.2, LENS_R - 0.1, 0, LENS_T)


def window_strip(zone):
    return box(zone_window(zone)[3] + 2 * WIN_LAP, WIN_H + 2 * WIN_LAP, 0, WIN_T)


def placed_window(zone):
    c, n, t, L = zone_window(zone)
    f = (c[0] + n[0] * (FIT + WIN_T / 2), c[1] + n[1] * (FIT + WIN_T / 2))
    pl = cq.Plane(origin=(f[0], f[1], Z_LED), xDir=(t[0], t[1], 0), normal=(n[0], n[1], 0))
    return cq.Workplane(pl).rect(L + 2 * WIN_LAP, WIN_H + 2 * WIN_LAP).extrude(WIN_T / 2, both=True)


def als_window():
    return cyl(ALS_WIN_D, (0, 0, 0), (0, 0, 1), ALS_WIN_T)


def fpc_antenna():
    """Module 2.4 GHz FPC antenna on the inside of the bottom end wall."""
    L, h, t = FPC_ANT
    y = BOT_Y - FIT
    return span(-L / 2, L / 2, y, y + t, Z_SEAM + 0.5 if FPC_ANT_Z0 < Z_SEAM else FPC_ANT_Z0, FPC_ANT_Z0 + h)


# ---------------------------------------------------------------- outer parts
def light_block():
    """Smoked frosted block over the forehead trapezoid with the small trapezoid window. Rim round the shoulders and
    top, band over the shell front face, flange over the nameplate edge; slots for the 凵 locators; a cantilever
    snap at the lower end of each shoulder. Light enters the rim through the shell windows and scatters to the front."""
    keep = half_plane_y(LE_Y0, LE_Z0 - 5, Z_NP + 5)
    rim = ring(RIM_OUT, RIM_IN, LE_Z0, Z_NP)
    band = ring(RIM_IN, D_W, Z_FRONT, Z_NP)
    flange = ring(D_W + 0.01, D_W - LE_FLANGE, Z_NP - LE_FLANGE_T, Z_NP)
    blk = rim.union(band).union(flange).intersect(keep)
    for s in slots():
        blk = blk.cut(s)
    for sx in (-1, 1):
        x = snap_x(sx)
        # slit freeing the beam, then thin it from the inside down to the hook
        blk = blk.cut(span(x - sx, x + sx * (RIM_OUT - OUT_D + 1), LE_Y0 + SNAP_W, LE_Y0 + SNAP_W + SNAP_SLIT,
                           LE_Z0 - 1, Z_FRONT))
        blk = blk.cut(span(x - sx, x + sx * (RIM_OUT - OUT_D - SNAP_T), LE_Y0 - 1, LE_Y0 + SNAP_W,
                           LE_Z0 + SNAP_HOOK, Z_FRONT))
        blk = blk.union(snap_tooth(sx))
    return blk


def nameplate():
    """Mood nameplate: decorative, non-conductive, no magnets. Fills the block's window and the face down to the
    ridge above the lens; thin over the GNSS patch, hole over the barometer vent, tongue under the ridge, edge under
    the block's flange."""
    o = OUT_D - 0.2
    body = prism(face(wire(o, **STR)), Z_FRONT, Z_NP).intersect(half_plane_y(NP_Y0 + 3.1, 0, 99))
    tongue = prism(face(wire(o, **STR)), Z_FRONT, Z_FRONT + NP_TONGUE_T) \
        .intersect(half_plane_y(NP_Y0 + 2.1, 0, 99)).intersect(half_plane_y(NP_Y0 + 3.2, 0, 99, up=False))
    half_w = W + OUT_D - LE_FLANGE - 0.3 - 0.2
    np_ = body.union(tongue.intersect(box(2 * half_w, 10, 0, 99, 0, NP_Y0 + 2)))
    above = half_plane_y(LE_Y0 - 0.2, Z_FRONT - 1, Z_NP + 1)
    np_ = np_.cut(ring(OUT_D + 1, D_W - 0.2, Z_FRONT - 1, Z_NP + 1).intersect(above))
    np_ = np_.cut(ring(D_W, D_W - LE_FLANGE - 0.2, Z_NP - LE_FLANGE_T - 0.1, Z_NP + 1).intersect(above))
    x0, y0, x1, y1 = patch_box()
    np_ = np_.cut(span(x0 - 0.5, x1 + 0.5, y0 - 0.5, y1 + 0.5, Z_FRONT - 1, Z_NP - NP_THIN))
    np_ = np_.cut(cyl(NP_HOLE_VENT, (VENT[0], VENT[1], Z_FRONT - 1), (0, 0, 1), NP_T + 2))
    if NP_TEXT:
        txt = cq.Workplane("XY").workplane(offset=Z_NP - (0 if NP_RELIEF > 0 else -NP_RELIEF)).center(0, NP_TEXT_Y) \
            .text(NP_TEXT, NP_TEXT_SIZE, abs(NP_RELIEF), kind="bold", halign="center", valign="center")
        np_ = np_.union(txt) if NP_RELIEF > 0 else np_.cut(txt)
    return np_


def zone_of(x):
    return "left" if x < -X_RIB else "right" if x > X_RIB else "top"


def uniformity(leds=None, end=2.0):
    """{zone: min / max} of front-face luminance along the block's centre line (params: light-uniformity model), each
    zone lit by its own LEDs only (the ribs are opaque), all at the same drive; `end` mm next to the ribs and the base
    left out."""
    mid = polygon(wire((RIM_OUT + D_W) / 2, **STR), 2000)
    out = {}
    for z, ids in ZONES.items():
        src = [led_entry(i)[0] for i in ids if leds is None or i in leds]
        if not src:
            continue
        e = []
        for x, y in mid:
            if y < LE_Y0 + end or abs(abs(x) - X_RIB) < end + LE_RIB_T / 2 or zone_of(x) != z:
                continue
            e.append(sum((Z_NP - sz) / d * math.exp(-d / LE_MFP) / d ** 2 for sx, sy, sz in src
                         for d in [math.dist((x, y, Z_NP), (sx, sy, sz))]))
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
    yb = SCREEN_Y - SCREEN[1] / 2
    return span(min(xs) + 1 - grow, max(xs) - 1 + grow, yb + grow, yb - 4.0 - grow,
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


def wire_pts(pts):
    return cq.Wire.makePolygon([V(x, y, 0) for x, y in pts], close=True)


def parts():
    return {"front_shell": front_shell(), "back_cover": back_cover(), "lens": lens(),
            "plunger_side": plunger("K1"), "plunger_bottom": plunger("K4"),
            "led_window_top": window_strip("top"), "led_window_shoulder": window_strip("left"),
            "als_window": als_window(), "light_block": light_block(), "nameplate": nameplate(), "mount": mount()}


COLORS = {"front_shell": (0.25, 0.25, 0.27), "back_cover": (0.18, 0.18, 0.2), "mount": (0.12, 0.12, 0.14), "plunger": (0.85, 0.35, 0.1),
          "window": (0.75, 0.88, 0.95), "lens": (0.16, 0.2, 0.26), "light_block": (0.3, 0.22, 0.18),
          "nameplate": (0.9, 0.5, 0.15), "board": (0.1, 0.45, 0.2), "adapter": (0.1, 0.4, 0.3),
          "parts": (0.55, 0.6, 0.55), "battery": (0.7, 0.72, 0.75), "screen": (0.05, 0.05, 0.08),
          "speaker": (0.6, 0.55, 0.5), "fpc_antenna": (0.8, 0.6, 0.2)}


def placed(p):
    """[(name, color key, solid in place)] for the whole device."""
    items = [("front_shell", "front_shell", p["front_shell"]), ("back_cover", "back_cover", p["back_cover"]),
             ("lens", "lens", p["lens"].translate((0, ACTIVE_Y, Z_FRONT - LENS_T))),
             ("light_block", "light_block", p["light_block"]), ("nameplate", "nameplate", p["nameplate"]),
             ("mount", "mount", p["mount"])]
    items += [(f"plunger_{k}", "plunger", placed_plunger(k)) for k in B.KEY_NETS]
    items += [(f"window_{z}", "window", placed_window(z)) for z in ZONES]
    ax, ay = B.als()["at"]
    items.append(("als_window", "window", p["als_window"].translate((ax, ay, Z_FRONT_IN))))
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
    if name == "back_cover":
        return -1.0
    if name == "mount":
        return -1.8
    if name in ("battery", "fpc_antenna"):
        return -0.4
    if name in ("front_shell", "lens", "als_window") or name.startswith(("window_", "plunger_")):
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
        mat = trimesh.visual.material.PBRMaterial(name=ck, baseColorFactor=[*COLORS[ck], 1.0], metallicFactor=0.0,
                                                  roughnessFactor=0.7)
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
    return BODY_W + 2 * OUT_D, Y_OT - (BOT_Y - FIT - END_WALL), Z_FRONT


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
    eps, force = snap_strain()
    u = uniformity()
    print(f"{C['name']}: inner shell {size()[0]:.1f} x {size()[1]:.1f} x {size()[2]:.1f} mm, light block +{LE_GAP + LE_T:.2f} "
          f"round the forehead, nameplate +{NP_T:.1f}, mount +{MOUNT_PAD_H + MOUNT_PLATE[2] + MOUNT_NECK_H + MOUNT_TAB_T:.2f}; board F z {Z_BOARD_F:.2f}, "
          f"{len(SCREWS)} screws, seal cord {seal_line().Length():.0f} mm, speaker back chamber "
          f"{speaker_back_chamber().val().Volume() / 1000:.2f} cm3, battery {BATTERY[0]:.0f} x {BATTERY[1]:.0f} x "
          f"{BATTERY[2]:.0f}; snap strain {eps * 100:.2f} %, fitting force {force:.1f} N; light uniformity "
          + ", ".join(f"{z} {v:.2f}" for z, v in u.items()))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join("out", CASE))
