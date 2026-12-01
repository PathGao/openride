"""Fit checks for one case (OPENRIDE_CASE=28 or 35; build.sh runs both): every board and adapter part (courtyard x
height), the battery, screen and speaker sit in the cavity without touching the shell, the posts, the bosses or each
other; plungers stop just short of their switches; LED light reaches the light block through clear windows, the two
opaque ribs keep the three zones apart and each zone lights evenly enough; the light block's slots take the 凵 plate
and ribs with the set clearance and its snaps drop into their notches with the set interference; nothing solid or
metal sits over the D52M antenna keepout and the module's FPC antenna keeps its distances; the ambient light sensor
and the barometer vent see out; the speaker outlet leaves the front chamber downward and the back chamber is sealed
and big enough; the seal rings the cavity with every screw outside it. Run: python test_fit.py"""
import math

import cadquery as cq

import board as B
import enclosure as E
from params import (ANT_CLEAR_BAT, ANT_CLEAR_GNSS, BATTERY, FIT, KEY_GAP, LE_CAP, LE_GAP, LE_RIB_T, LE_SLOT, LE_T,
                    LE_UNIFORM, MOUNT_NECK_D, MOUNT_TAB_SPAN, NP_THIN, OUTLET, SCREW_HEAD_D, SCREW_PITCH_MAX,
                    SEAL_CORD, SEAL_GROOVE_D, SEAL_GROOVE_W, SNAP_D, SNAP_EPS_MAX, SPK_BACK_MIN, VENT)

EPS = 1e-3  # mm3
P = E.parts()
ITEMS = {n: s for n, _, s in E.placed(P)}
SHELL = ("front_shell", "back_cover", *[f"plunger_{k}" for k in B.KEY_NETS])
INSIDE = ("board", "adapter", "battery", "screen", "speaker", "fpc_antenna",
          *[n for n in ITEMS if n.startswith(("part_", "adp_"))])


def overlap(a, b):
    i = a.intersect(b)
    return i.val().Volume() if i.solids().vals() else 0.0


def ray(p0, d, length, dia=0.3):
    return E.cyl(dia, p0, d, length)


def test_inside_parts_clear_shell_and_each_other():
    bb = {n: ITEMS[n].val().BoundingBox() for n in INSIDE}
    for n in INSIDE:
        for m in SHELL:
            assert overlap(ITEMS[n], ITEMS[m]) < EPS, f"{n} hits {m}"
    names = list(INSIDE)
    for i, n in enumerate(names):
        for m in names[i + 1:]:
            a, b = bb[n], bb[m]
            if a.xmax < b.xmin or b.xmax < a.xmin or a.ymax < b.ymin or b.ymax < a.ymin or a.zmax < b.zmin or b.zmax < a.zmin:
                continue
            if {n, m} & {"board"} and (n.startswith("part_") or m.startswith("part_")):
                continue  # parts sit on the board by construction
            if {n, m} & {"adapter"} and (n.startswith("adp_") or m.startswith("adp_")):
                continue
            assert overlap(ITEMS[n], ITEMS[m]) < EPS, f"{n} hits {m}"


def test_shell_and_outer_parts_do_not_overlap():
    names = [n for n in ITEMS if n not in INSIDE]
    for i, n in enumerate(names):
        for m in names[i + 1:]:
            assert overlap(ITEMS[n], ITEMS[m]) < EPS, f"{n} hits {m}"


def test_inside_parts_in_cavity():
    cav = E.prism(E.face(E.wire(FIT)), E.Z_SEAM, E.Z_FRONT_IN)
    for n in INSIDE:
        v = ITEMS[n].val().Volume()
        assert abs(overlap(ITEMS[n], cav) - v) < EPS, f"{n} sticks out of the cavity"


def test_battery_only_behind_the_screen():
    b = ITEMS["battery"].val().BoundingBox()
    s = ITEMS["screen"].val().BoundingBox()
    assert b.ymax <= s.ymax and b.ymin >= s.ymin, "battery foil under the GNSS forehead or the antenna end"
    assert abs(b.zlen - BATTERY[2]) < 1e-6


def test_plungers_stop_short_of_switches():
    for k in B.KEY_NETS:
        (px, py, _), a = E.key_frame(k)
        bb = ITEMS[f"plunger_{k}"].val().BoundingBox()
        tip = {(1, 0, 0): bb.xmax, (-1, 0, 0): -bb.xmin, (0, 1, 0): bb.ymax}[a]
        sw = B.key(k)["courtyard"]
        act = {(1, 0, 0): min(x for x, _ in sw), (-1, 0, 0): -max(x for x, _ in sw), (0, 1, 0): min(y for _, y in sw)}[a]
        assert abs(act - tip - KEY_GAP) < 0.01, f"{k}: tip {tip:.2f}, actuator {act:.2f}"


def test_led_light_reaches_light_block():
    blk, shell = ITEMS["light_block"], ITEMS["front_shell"]
    for zone, leds in E.ZONES.items():
        for i in leds:
            p = B.led(i)["at"]
            assert E.zone_of(p[0]) == zone, f"LED{i} is not under its zone"
            f, n, _ = E.edge_frame(p)
            wall_out = FIT + E.WALL + E.END_EXT * max(n[1], 0)   # board edge to shell outer face
            start = (f[0] + n[0] * 0.5, f[1] + n[1] * 0.5, E.Z_LED)
            path = ray(start, (n[0], n[1], 0), wall_out - 0.6)
            assert overlap(path, shell) < EPS, f"LED{i}: no window in the shell"
            # out of the window: nothing opaque, then the block (top zone: across the plate slot's air gap)
            into = ray((f[0] + n[0] * (wall_out + 0.05), f[1] + n[1] * (wall_out + 0.05), E.Z_LED), (n[0], n[1], 0),
                       LE_GAP + LE_T - 0.3)
            assert overlap(into, shell) < EPS, f"LED{i}: shell in front of the window"
            assert overlap(into, blk) > 0.3 * into.val().Volume(), f"LED{i}: light block not in front of the window"
            assert overlap(ITEMS[f"window_{zone}"], path.union(ray(start, (n[0], n[1], 0), 1.5, 0.3))) > 0, \
                f"LED{i}: clear strip not over the window"


def test_ribs_separate_zones():
    """light.md 1: three zones lit apart. The opaque rib (inner-shell print) fills the block's rim cross-section at
    x = +-X_RIB up to LE_CAP under its outer and front faces; the block has a slot there, no material."""
    for sx in (-1, 1):
        x = sx * E.X_RIB
        probe = E.span(x - LE_RIB_T / 2 + 0.05, x + LE_RIB_T / 2 - 0.05, E.Y_OT + LE_GAP + 0.05,
                       E.Y_OT + LE_GAP + LE_T - LE_CAP - 0.05, E.LE_Z0 + 0.05, E.Z_NP - LE_CAP - 0.05)
        assert abs(overlap(probe, ITEMS["front_shell"]) - probe.val().Volume()) < 0.01, f"rib at x {x:.1f} not solid"
        assert overlap(probe, ITEMS["light_block"]) < EPS, f"block material in the rib slot at x {x:.1f}"


def test_light_uniform_in_each_zone():
    """PROTOTYPE 13.4: every zone meets its floor. The top zone is why it has four LEDs: its two outer ones alone
    leave the middle clearly darker. The shoulders are limited by how far their LEDs reach (D52M below, rib above),
    not by how many there are."""
    u = E.uniformity()
    assert all(u[z] >= LE_UNIFORM[z] for z in u), u
    two = E.uniformity({4, 7})["top"]
    assert u["top"] >= 1.2 * two, (u["top"], two)


def test_locators_sit_in_their_slots_with_clearance():
    """凵: plate and ribs go into the block's slots with LE_SLOT per side and no interference; shifted by
    LE_SLOT + 0.05 they touch the block (the clearance is no larger than set)."""
    blk = ITEMS["light_block"]
    for loc, dirs in [*((r, ((1, 0), (-1, 0))) for r in E.ribs()), (E.plate(), ((0, 1),))]:  # plate ends: rib slots
        assert overlap(loc, blk) < EPS, "locator hits the block"
        bb = loc.val().BoundingBox()
        z0, z1 = max(bb.zmin, E.LE_Z0) + 0.05, min(bb.zmax, E.Z_NP) - 0.05
        d = LE_SLOT + 0.05
        for dx, dy in dirs:
            grown = E.span(bb.xmin + min(dx, 0) * d, bb.xmax + max(dx, 0) * d, bb.ymin, bb.ymax + max(dy, 0) * d,
                           z0, z1)
            assert overlap(grown, blk) > 0, f"slot gap over {LE_SLOT} mm toward {dx, dy}"


def test_snaps_engage_notches():
    """Each hook sits in its notch (no interference when fitted) and would overlap the uncut wall by SNAP_D: the
    beam deflection while pressing on. Bending strain stays under the printed-PETG limit."""
    wall = E.prism(E.face(E.wire(**E.OUT)), E.Z_SEAM, E.Z_FRONT)
    for sx in (-1, 1):
        t = E.snap_tooth(sx)
        assert overlap(t, ITEMS["front_shell"]) < EPS, "hook hits the shell"
        inter = t.intersect(wall).val().BoundingBox()
        assert abs(inter.xlen - SNAP_D) < 0.02, f"hook interference {inter.xlen:.2f}, want {SNAP_D}"
    eps, _ = E.snap_strain()
    assert eps <= SNAP_EPS_MAX, f"snap strain {eps:.4f}"


def test_antenna_clearance_free_of_plastic_and_metal():
    """No shell structure, speaker or battery in the column over the D52M antenna keepout; the module's FPC antenna
    stays ANT_CLEAR_BAT from the battery and ANT_CLEAR_GNSS from the patch (PROTOTYPE 2.7)."""
    zones = {k: v for k, v in B.keepouts().items() if "天线净空" in k}
    assert len(zones) == 1, sorted(zones)
    for k, pts in zones.items():
        col = E.prism(E.face(cq.Wire.makePolygon([cq.Vector(x, y, 0) for x, y in pts], close=True)), E.Z_SEAM, E.Z_FRONT_IN)
        for n in ("front_shell", "back_cover", "speaker", "battery"):
            assert overlap(col, ITEMS[n]) < EPS, f"{n} in {k}"
    a, bat = ITEMS["fpc_antenna"].val().BoundingBox(), ITEMS["battery"].val().BoundingBox()
    assert bat.ymin - a.ymax >= ANT_CLEAR_BAT, f"FPC antenna {bat.ymin - a.ymax:.1f} mm from the battery"
    assert B.patch()["at"][1] - E.PATCH / 2 - a.ymax >= ANT_CLEAR_GNSS, "FPC antenna too close to the GNSS patch"


def test_part_without_courtyard_is_refused():
    real = B.parts
    B.parts = lambda: [{"fp": "Package_X", "ref": "U99", "side": "F", "courtyard": []}]
    try:
        E.board_parts()
    except AssertionError as e:
        assert "U99" in str(e)
    else:
        raise AssertionError("a part with a height and no courtyard was skipped")
    finally:
        B.parts = real


def test_screen_fpc_wraps_clear_of_shell_and_parts():
    """The panel FPC reaches the adapter's connector (short case round the board edge, long case straight down past
    the board): nothing solid in its path (bend radius ~1.5 mm, length 待核 with the datasheet)."""
    env = E.fpc_wrap()
    for n in (*SHELL, "battery"):
        assert overlap(env, ITEMS[n]) < EPS, f"FPC path hits {n}"
    for n in ITEMS:
        if n.startswith("part_"):
            assert overlap(env, ITEMS[n]) < EPS, f"FPC path hits {n}"


def test_window_follows_active_area():
    """Outline drawing: active area 3.31 mm below the module top, centred left-right. The aperture shows all of it."""
    ap = E.box(E.AP_W - 0.01, E.AP_H - 0.01, E.Z_FRONT_IN, E.Z_FRONT, 0, E.ACTIVE_Y)
    active = E.box(E.ACTIVE[0], E.ACTIVE[1], E.Z_FRONT_IN, E.Z_FRONT, 0, E.SCREEN_Y + E.SCREEN[1] / 2 - E.ACTIVE_TOP - E.ACTIVE[1] / 2)
    assert abs(overlap(active, ITEMS["front_shell"])) < EPS, "front wall covers part of the active area"
    assert overlap(ap, ITEMS["front_shell"]) < EPS


def test_als_and_vent_see_out():
    stack = [ITEMS[n] for n in ("front_shell", "nameplate", "light_block")]
    ax, ay = B.als()["at"]
    for name, (x, y), z0 in (("ALS", (ax, ay), E.als_base() + 0.8), ("vent", VENT[:2], E.Z_FRONT_IN - 0.2)):
        r = ray((x, y, z0), (0, 0, 1), E.Z_NP + 3 - z0, 1.0)
        for s in stack:
            assert overlap(r, s) < EPS, f"{name} blocked"
    # the light-shield tube rings the sensor all the way from board to front wall
    tube = E.cyl(10, (ax, ay, E.Z_FRONT_IN - 0.6), (0, 0, 1), 0.5)
    ring = tube.intersect(ITEMS["front_shell"])
    assert ring.solids().vals() and len(ring.faces("%CYLINDER").vals()) >= 2, "no light shield round the ALS"


def test_nameplate_thin_over_patch():
    xs, ys = zip(*B.patch()["courtyard"])
    col = E.box(max(xs) - min(xs), max(ys) - min(ys), 0, 99, (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2)
    area = (max(xs) - min(xs)) * (max(ys) - min(ys))
    assert overlap(col, ITEMS["nameplate"]) / area <= NP_THIN + 0.01


def test_speaker_outlet_and_chambers():
    L, w, offs, deg = OUTLET
    a = math.radians(deg)
    assert 10 <= deg <= 45, "outlet must slope down toward the rider (rain runs out)"
    axis = (0, -math.sin(a), math.cos(a))
    for dy in offs:
        p0 = (E.SPEAKER_XY[0], E.SPEAKER_XY[1] + dy, E.Z_FRONT_IN - 0.1)
        assert overlap(ray(p0, axis, (E.FRONT_T + 1) / math.cos(a)), ITEMS["front_shell"]) < EPS, "outlet blocked"
    lens = ITEMS["lens"].val().BoundingBox()
    exit_y = E.SPEAKER_XY[1] + max(offs) - E.FRONT_T * math.tan(a) + w
    assert exit_y < lens.ymin, "outlet under the lens"
    v = E.speaker_back_chamber().val().Volume() / 1000
    assert v >= SPK_BACK_MIN, f"back chamber {v:.2f} cm3"
    # the speaker sits over its spring contacts (SPEAKER_XY is typed in params, the pads come from the PCB)
    cx, cy = B.speaker_contacts()["at"]
    sx, sy, _ = E.SPEAKER
    assert abs(cx - E.SPEAKER_XY[0]) < sx / 2 - 1 and abs(cy - E.SPEAKER_XY[1]) < sy / 2 - 1, "speaker off its contacts"
    # the vent is outside both speaker chambers
    x0, x1, ytop, _ = E.SPK_RIM
    assert not (x0 <= VENT[0] <= x1 and VENT[1] <= ytop)


def test_seal_lands_on_shell_and_rings_cavity():
    shell, cover, g = ITEMS["front_shell"], ITEMS["back_cover"], E.seal_groove()
    groove = g.intersect(cq.Workplane().box(300, 300, SEAL_GROOVE_D, centered=(True, True, False))
                         .translate((0, 0, E.Z_SEAM - SEAL_GROOVE_D)))
    assert overlap(groove, cover) < EPS, "groove not cut into the cover"
    up = groove.translate((0, 0, SEAL_GROOVE_D))
    assert abs(overlap(up, shell) - up.val().Volume()) < 0.01, "seal groove under the cavity or outside the shell"
    inside = E.seal_inside(E.Z_SEAM - 1, E.Z_SEAM + 1)
    holes = [E.cyl(max(E.INSERT_D, SCREW_HEAD_D), (x, y, E.Z_SEAM - 1), (0, 0, 1), 2) for x, y in E.SCREWS]
    for (x, y), h in zip(E.SCREWS, holes):
        assert overlap(h, inside) < EPS, f"screw ({x:.1f}, {y:.1f}) inside the seal"
    opening = E.prism(E.face(E.wire(FIT + 0.5)), E.Z_SEAM, E.Z_SEAM + 0.2).cut(shell)
    for h in holes:
        opening = opening.cut(h)
    assert abs(overlap(opening, inside) - opening.val().Volume()) < 0.01, "cavity leaks past the seal"


def test_seal_squeeze_and_fill():
    """Face-seal cord: 15-35 % squeeze, and the squeezed cord fills under 90 % of the groove."""
    assert 0.15 <= 1 - SEAL_GROOVE_D / SEAL_CORD <= 0.35
    assert math.pi / 4 * SEAL_CORD ** 2 < 0.9 * SEAL_GROOVE_W * SEAL_GROOVE_D


def test_screws_clamp_seal_all_round():
    pts = sorted(E.SCREWS, key=lambda p: math.atan2(p[1], p[0]))
    gaps = [math.dist(pts[i], pts[i - 1]) for i in range(len(pts))]
    assert max(gaps) <= SCREW_PITCH_MAX, f"{max(gaps):.1f} mm of seal between two screws"


def test_usb_opening_faces_the_receptacle():
    ux, uy = B.usb()["at"]
    side = -1 if ux < 0 else 1
    r = ray((side * (E.W - 1), uy, E.Z_USB), (side, 0, 0), 10, 3.0)
    assert overlap(r, ITEMS["front_shell"]) < EPS


def test_mount_tabs_overhang_neck():
    zr = -E.MOUNT_PAD_H - E.MOUNT_PLATE[2]          # neck root on the plate
    m = E.mount().intersect(E.box(100, 100, zr - 20, zr - E.MOUNT_ROOT_R - 0.05)).val().BoundingBox()  # below the root fillet
    assert abs(m.xlen - MOUNT_TAB_SPAN) < 0.01 and abs(m.ylen - MOUNT_NECK_D) < 0.01


def test_mount_screws_reachable_and_sealed():
    """D5: the mount comes off with four screws. Each screw clears the neck (a driver reaches it), its head sits
    below the plate face (the cradle slides over), and its insert hole stops short of the cavity (no leak path)."""
    cover, mount = ITEMS["back_cover"], ITEMS["mount"]
    for x, y in E.mount_screws():
        assert math.hypot(x, y - E.MOUNT_Y) - SCREW_HEAD_D / 2 > MOUNT_NECK_D / 2 + 0.5, "screw under the neck"
        floor = E.cyl(E.INSERT_D, (x, y, E.Z_SEAM - E.MOUNT_FLOOR_MIN), (0, 0, 1), E.MOUNT_FLOOR_MIN)
        assert abs(overlap(floor, cover) - floor.val().Volume()) < 0.01, "insert hole too close to the cavity"
        head = E.cyl(SCREW_HEAD_D, (x, y, -E.MOUNT_PAD_H - E.MOUNT_PLATE[2]), (0, 0, 1), E.SCREW_HEAD_H)
        assert overlap(head, mount) < EPS, "screw head not sunk into the plate"
        shank = E.cyl(1.6, (x, y, -E.MOUNT_PAD_H), (0, 0, 1), E.INSERT_L - 0.2)
        assert overlap(shank, cover) < EPS, "no insert hole under the screw"


if __name__ == "__main__":
    bad = []
    for n, f in list(globals().items()):
        if n.startswith("test_"):
            try:
                f()
                print("ok", n)
            except Exception as e:  # noqa: BLE001  (report every failing check, then fail)
                bad.append(n)
                print("FAIL", n, e)
    print(f"case {E.CASE}: {len(bad)} failed")
    raise SystemExit(1 if bad else 0)
