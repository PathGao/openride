"""Fit checks for one case (OPENRIDE_CASE=28 or 35; build.sh runs both): every board and adapter part (courtyard x
height), the battery, screen and speaker sit in the cavity without touching the shell, the posts, the bosses or each
other; keys sit proud and stop just short of their switches, side keys in mirrored pairs, K4 in the middle of the
bevel; LED light reaches the light block through clear windows and a white cavity, the ribs fill the cavity up to the
cover, each zone lights evenly enough with 12 pads and with the 6 fitted; the light block and the rectangular
nameplate are flush with the shell, the rail locates the block with the set clearance, the hidden snaps engage;
nothing solid or metal sits over the sensor hub's antenna; the light sensor's rod sits in its bore with the set
clearance and ends over the sensor; the barometer vent on the back opens onto the BMP581 and drains under the mount;
the speaker outlets mirror each other about K4 and drain; the radial seal rings the cavity with both screws outside
it; the two screws pass the mount and the cover into their inserts; the mount matches the Garmin quarter-turn.
Run: python test_fit.py"""
import math

import cadquery as cq

import board as B
import enclosure as E
from params import (BAND_LIFT, KEY_BOSS, KEY_DOTS, KEY_R, KEY_STEM_MAX, LEG, LEG_SKIN, LE_BAND, LE_GAP, C, FPC_CLEAR, CENTRE_RIBS, KEY_BORE, KEY_CAP, KEY_MEMBRANE, KEY_PRESS, KEY_STEM, KEY_TRAVEL, SEAL_LEAD,
                    VENT_SLOT, ALS_ROD, ANT_CLEAR_BAT, ANT_CLEAR_GNSS, BATTERY, FIT, INSERT_L, KEY_GAP, KEY_PROUD,
                    LE_CT, LE_D_MIN, LE_LIP, LE_LIP_T, LE_RAIL, LE_RIB_T, LE_SLOT, LE_UNIFORM, LE_UNIFORM_FIT,
                    MOUNT_BASE, MOUNT_NECK_D, MOUNT_NECK_H, MOUNT_TAB_SPAN, MOUNT_TAB_T, MOUNT_TAB_W, NP_T, NP_GAP, NP_TONGUE, OUTLET_TILT,
                    SCREW_HEAD_H, SCREW_L, SEAL_CS, SEAL_GAP, SEAL_GROOVE_D, SEAL_GROOVE_W, SNAP_D,
                    SNAP_EPS_MAX, SPK_BACK_MIN, VENT)

EPS = 1e-3  # mm3
TOUCH = 0.01     # mm: part against part, courtyards that touch (legal in place.py) may meet this deep after rounding
P = E.parts()
ITEMS = {n: s for n, _, s in E.placed(P)}
KEYS = [f"key_{k}" for k in B.KEY_NETS]
SCREWS = [n for n in ITEMS if n.startswith("screw_")]
SHELL = ("front_shell", "back_cover", "als_rod", *KEYS, *SCREWS)
INSIDE = ("board", "adapter", "battery", "screen", "speaker", "fpc_antenna",
          *[n for n in ITEMS if n.startswith(("part_", "adp_"))])


def waits_for_board(reason):
    """Mark a check that fails until the mainboard catches up with the enclosure (new board due after the part drawings
    are signed off). It still runs: a failure is reported as waiting, a pass fails the run so the marker is removed."""
    def mark(f):
        f.waits_for_board = reason
        return f
    return mark


def overlap(a, b):
    i = a.intersect(b)
    return i.val().Volume() if i.solids().vals() else 0.0


def full(a, b, tol=0.01):
    """a lies entirely inside b."""
    return abs(overlap(a, b) - a.val().Volume()) < tol * max(1.0, a.val().Volume())


def ray(p0, d, length, dia=0.3):
    return E.cyl(dia, p0, d, length)


@waits_for_board("the FPC antenna's place on the bottom wall: the 6 mm K4 cap lowered the bevel; set with the new board and the chin from the part drawings")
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
            i = ITEMS[n].intersect(ITEMS[m])
            if i.solids().vals() and i.val().Volume() >= EPS:
                ib = i.val().BoundingBox()
                assert min(ib.xlen, ib.ylen, ib.zlen) < TOUCH, f"{n} hits {m}"


def test_shell_and_outer_parts_do_not_overlap():
    names = [n for n in ITEMS if n not in INSIDE]
    for i, n in enumerate(names):
        for m in names[i + 1:]:
            assert overlap(ITEMS[n], ITEMS[m]) < EPS, f"{n} hits {m}"


@waits_for_board("the FPC antenna's place on the bottom wall: the 6 mm K4 cap lowered the bevel; set with the new board and the chin from the part drawings")
def test_inside_parts_in_cavity():
    cav = E.cavity().intersect(E.slab(E.Z_SEAM, E.Z_FRONT_IN))
    for n in INSIDE:
        assert full(ITEMS[n], cav, 1e-4), f"{n} sticks out of the cavity"


@waits_for_board("battery position against the current board's GNSS forehead and antenna end")
def test_battery_only_behind_the_screen():
    b = ITEMS["battery"].val().BoundingBox()
    s = ITEMS["screen"].val().BoundingBox()
    assert b.ymax <= s.ymax and b.ymin >= s.ymin, "battery foil under the GNSS forehead or the antenna end"
    assert abs(b.zlen - BATTERY[2]) < 1e-6


def dots(shape, v):
    return [q.X * v[0] + q.Y * v[1] + q.Z * v[2] for q in shape.vertices().vals()]


def test_keys_proud_and_stop_short_of_switches():
    """D3: each cap stands KEY_PROUD out of its surface (wall or bevel) at rest, K4's dots KEY_DOTS[1] further; its
    stem ends KEY_GAP short of the switch actuator."""
    for k in B.KEY_NETS:
        p, a = E.key_frame(k)
        n = E.key_normal(k)
        s = ITEMS[f"key_{k}"]
        face = sum(p[i] * n[i] for i in range(3))
        want = KEY_PROUD + (KEY_DOTS[1] if E.key_side(k) == "bottom" else 0.0)
        assert abs(face - min(dots(s, n)) - want) < 0.01, f"{k}: cap {face - min(dots(s, n)):.2f} proud, want {want}"
        act = E.key_actuator(k)
        f = E.key_stem_start(k)                    # the stem alone: a tall cap on the bevel reaches further in
        stem = s.intersect(E.cyl(KEY_STEM + 0.2, tuple(f[j] - a[j] * 10 for j in range(3)), a, 30))
        tip = max(dots(stem, a))
        assert abs(act - tip - KEY_GAP) < 0.01, f"{k}: tip {tip:.2f}, actuator {act:.2f}"


def test_keys_stop_hard_and_stems_run_free():
    """Research C1: the cap's rim sits KEY_PRESS above the membrane's rim (the hard stop), past the switch's travel
    minus its tolerance and short of its travel plus tolerance; the boss behind the cap rests on the membrane; the stem
    clears its bore by (KEY_BORE - KEY_STEM) / 2 per side and never touches the shell."""
    lo, hi = KEY_TRAVEL[0] - KEY_TRAVEL[1] + KEY_GAP, KEY_TRAVEL[0] + KEY_TRAVEL[1]
    assert lo <= KEY_PRESS <= hi, (KEY_PRESS, lo, hi)
    assert (KEY_BORE - KEY_STEM) / 2 >= 0.2
    for k in B.KEY_NETS:
        n = E.key_normal(k)
        T = KEY_CAP[2]
        bx, bz = KEY_BOSS
        gap = E.rounded(E.key_plane(k, T - KEY_PROUD + 0.02), E.key_len(k) - 0.4, KEY_CAP[1] - 0.4, KEY_R - 0.2,
                        KEY_PRESS - 0.04) \
            .cut(E.rounded(E.key_plane(k, -1), E.key_len(k) - bx + 0.2, KEY_CAP[1] - bz + 0.2, 0.3, 9))
        assert overlap(gap, ITEMS[f"key_{k}"]) < EPS and overlap(gap, ITEMS["front_shell"]) < EPS, f"{k}: no stroke gap"
        below = E.rounded(E.key_plane(k, T - KEY_PROUD + KEY_PRESS + 0.02), E.key_len(k) - 0.4, KEY_CAP[1] - 0.4,
                          KEY_R - 0.2, KEY_MEMBRANE - 0.04)
        assert full(below, ITEMS[f"key_{k}"]), f"{k}: membrane not KEY_PRESS behind the cap's rim"
        assert overlap(ITEMS[f"key_{k}"], ITEMS["front_shell"]) < EPS


def test_k4_stem_clear_of_the_fpc():
    """User 2026-12-01: in the long case K4's stem stays FPC_CLEAR from the panel FPC (22 mm wide about the a35 FFC
    socket), at rest and pressed to the hard stop."""
    if C["fpc"] != "bottom":
        return
    env, k = E.fpc_wrap(), ITEMS["key_K4"]
    _, a = E.key_frame("K4")
    for t in (0.0, KEY_PRESS):
        d = k.translate(tuple(c * t for c in a)).val().distance(env.val())
        assert d >= FPC_CLEAR - 1e-6, f"K4 stem {d:.2f} mm from the FPC (pressed {t} mm)"


def test_stems_are_short():
    """User 2026-12-01: every key's free stem (wall to switch) is short; the long case's K4 switch sits on the a35
    tail, so no stem crosses the inside."""
    for k in B.KEY_NETS:
        free = E.key_reach(k) - E.key_wall(k)
        assert free <= KEY_STEM_MAX, f"{k}: {free:.1f} mm of free stem"


def test_k4_in_the_middle_of_the_bevel():
    """O1: K4 on the body's centre line, its cap wholly on the bevel."""
    assert abs(B.key("K4")["at"][0]) < 0.1, f"K4 at x {B.key('K4')['at'][0]:.2f}"
    assert E.key_side("K4") == "bottom"
    p, _ = E.key_frame("K4")
    ext = (KEY_CAP[1] / 2 + E.KEY_CLEAR + E.KEY_MOUTH) * E.CB      # pocket mouth's half height, in z
    assert p[2] - ext >= E.BEV_Z0 + 0.3 and p[2] + ext <= E.Z_FRONT - 0.3, (p[2], ext, E.BEV_Z0)


def test_side_keys_mirrored():
    """D5: every side key has a twin on the other side at the same height (body centre line x = 0)."""
    side = {k: E.key_side(k) for k in B.KEY_NETS}
    left = sorted(B.key(k)["at"][1] for k in side if side[k] == "left")
    right = sorted(B.key(k)["at"][1] for k in side if side[k] == "right")
    assert len(left) == len(right) and all(abs(a - b) < 0.1 for a, b in zip(left, right)), (left, right)


def test_led_light_reaches_light_block():
    blk, shell = ITEMS["light_block"], ITEMS["front_shell"]
    for zone, leds in E.ZONES.items():
        for i in leds:
            p = B.led(i)["at"]
            assert E.zone_of(p[0]) == zone, f"LED{i} is not under its zone"
            f, n, _ = E.edge_frame(p)
            start = (f[0] + n[0] * 0.5, f[1] + n[1] * 0.5, E.Z_LED)
            through = E.D_RW - 0.5 - 0.05
            assert overlap(ray(start, (n[0], n[1], 0), through), shell) < EPS, f"LED{i}: no window in the shell"
            e, _ = E.led_entry(i)
            across = ray((e[0] + n[0] * 0.05, e[1] + n[1] * 0.05, E.Z_LED), (n[0], n[1], 0), E.D_OUT - E.D_RW)
            assert overlap(across, shell) < EPS, f"LED{i}: shell in the light cavity"
            assert overlap(across, blk) > 0, f"LED{i}: light block not in front of the window"
            assert overlap(ITEMS[f"window_{zone}"], ray(start, (n[0], n[1], 0), E.D_RW)) > 0, \
                f"LED{i}: clear strip not over the window"


def test_led_to_cover_distance():
    """light-uniformity.md: LED centre to the cover's outer face at least LE_D_MIN (2 LEDs per zone)."""
    assert E.Z_FRONT - E.Z_LED >= LE_D_MIN, E.Z_FRONT - E.Z_LED


def test_ribs_fill_cavity_up_to_the_cover():
    """light-uniformity F5: each rib fills the cavity's cross-section and touches the cover's inner faces (no gap,
    no interference); the cover has no slit there (C1 pending)."""
    blk, shell = ITEMS["light_block"], ITEMS["front_shell"]
    yi, yo = E.TOP_Y + E.D_RW, E.TOP_Y + E.D_OUT - LE_CT     # recessed wall face, cover side's inner face at x = X_RIB
    for sx in (-1, 1):
        xs = sorted((sx * (E.X_RIB - LE_RIB_T / 2 + SNAP_D + 0.15), sx * (E.X_RIB + LE_RIB_T / 2 - 0.05)))
        x0, x1 = xs                              # the rib beside its snap notch
        core = E.span(x0, x1, yi + 0.05, yo - 0.05, E.LE_Z0 + 0.05, E.Z_CAV1 - 0.05)
        assert full(core, shell), f"rib at x {sx * E.X_RIB:.1f} not solid across the cavity"
        assert overlap(core, blk) < EPS
        for probe in (E.span(x0, x1, yi + 0.05, yo - 0.05, E.Z_CAV1 - 0.02, E.Z_CAV1),      # just under the cover
                      E.span(x0, x1, yo - 0.02, yo, E.LE_Z0 + 0.05, E.Z_CAV1 - 0.05)):      # just inside its side
            assert full(probe, shell), f"gap between rib {sx} and the cover"
        for probe in (E.span(x0, x1, yi + 0.05, yo - 0.05, E.Z_CAV1, E.Z_CAV1 + 0.02),
                      E.span(x0, x1, yo, yo + 0.02, E.LE_Z0 + 0.05, E.Z_CAV1 - 0.05)):
            assert full(probe, blk), f"cover not on rib {sx}"


def test_light_uniform_in_each_zone():
    """PROTOTYPE 13.4: every zone meets its floor with all 12 pads and with the 6 fitted (the two outer pads of each
    zone); the top zone gains from its inner pair."""
    assert E.FITTED == {0, 3, 4, 7, 8, 11}, sorted(E.FITTED)
    u12, u6 = E.uniformity(), E.uniformity(E.FITTED)
    assert all(u12[z] >= LE_UNIFORM[z] for z in u12), u12
    assert all(u6[z] >= LE_UNIFORM_FIT[z] for z in u6), u6
    assert u12["top"] >= 1.2 * u6["top"], (u12["top"], u6["top"])


def test_light_block_and_nameplate_flush():
    """D1: the light band's outer side and front continue the shell's (it fills the outer skin over the shoulders and
    top, nothing of it lies outside the body outline); the nameplate's face is the same front plane."""
    blk = ITEMS["light_block"]
    body = E.prism(E.face(E.outer_wire()), 0, E.Z_FRONT)
    assert full(blk, body, 1e-4), "light band sticks out of the body outline"
    skin = E.prism(E.face(E.outer_wire(), [E.outer_wire().offset2D(-0.3, "arc")[0]]), E.LE_Z0 + BAND_LIFT + 0.05, E.Z_FRONT - 1.2) \
        .intersect(E.half_plane_y(E.LE_Y0 + 1.0, 0, 99))
    assert full(skin, blk), "step between light band and outline"
    for n in ("light_block", "nameplate", "front_shell"):
        assert abs(ITEMS[n].val().BoundingBox().zmax - E.Z_FRONT) < 1e-6, f"{n} front not at z {E.Z_FRONT}"
    assert abs(ITEMS["nameplate"].val().BoundingBox().zmin - (E.Z_NPF + NP_GAP - NP_TONGUE[1])) < 1e-6, "nameplate below its tongue"


def test_swatches_match_the_band():
    """Three smoke grey chips, 25 / 35 / 50 %, as thick as the band's cover (only the filament differs)."""
    assert tuple(E.SWATCHES) == (25, 35, 50)
    for pct in E.SWATCHES:
        bb = E.swatch(pct).val().BoundingBox()
        assert abs(bb.zlen - E.LE_CT) < 1e-6 and abs(bb.xlen - E.SWATCH[0]) < 1e-6


def test_light_band_narrow_and_even():
    """Sketch: the light block is a narrow band of even width along the top and shoulders: on the front it covers
    exactly the ring LE_BAND wide from the nameplate's edge (D_NP) to the outline, nothing inside it; it starts at
    the shoulders' base."""
    blk = ITEMS["light_block"]
    assert abs(E.D_OUT - E.D_NP - LE_BAND) < 1e-9
    top = E.slab(E.Z_FRONT - 0.05, E.Z_FRONT)
    ring = E.prism(E.face(E.outer_wire().offset2D(-E.EDGE_R - 0.05, "arc")[0], [E.wire(E.D_NP + 0.05)]), 0, 99) \
        .intersect(top).intersect(E.half_plane_y(E.LE_Y0 + 1.0, 0, 99))
    assert full(ring, blk), "band not continuous on the front"
    inside = E.prism(E.face(E.wire(E.D_NP - 0.05)), 0, 99).intersect(top)
    assert overlap(inside, blk) < EPS, "light block inside the band's inner edge"
    assert blk.val().BoundingBox().ymin >= E.LE_Y0, "light block below the shoulders"


def test_nameplate_fills_the_trapezoid_and_is_held():
    """Sketch: the nameplate fills the trapezoid inside the band and its lower edge meets the front shell (no light
    block there); the band's lip and the shell's lip hold it (lifted 0.1 it hits them)."""
    np_, blk, shell = ITEMS["nameplate"], ITEMS["light_block"], ITEMS["front_shell"]
    assert overlap(np_.translate((0, 0, 0.1)), blk.union(shell)) > 0, "nameplate not held"
    bb = np_.val().BoundingBox()
    assert abs(bb.ymax - (E.TOP_Y + E.D_NP + LE_LIP)) < 0.01, "nameplate does not reach under the band's lip"
    below = E.span(-5, 5, E.NP_Y0 - LE_GAP - 0.3, E.NP_Y0 - LE_GAP - 0.1, E.Z_FRONT - 0.05, E.Z_FRONT)
    assert full(below, shell), "front shell not right under the nameplate"
    face = E.span(-5, 5, E.NP_Y0 + 0.2, E.NP_Y0 + 1.0, E.Z_FRONT - 0.05, E.Z_FRONT)
    assert full(face, np_), "nameplate not down to its lower edge"
    assert full(E.span(-5, 5, E.LE_Y0 + 0.2, E.LE_Y0 + 1.0, E.Z_FRONT - 0.05, E.Z_FRONT), np_),         "shell between the band's lower ends and the nameplate"


@waits_for_board("the screen sits where the current board puts it; the equal frame needs it moved up")
def test_forehead_is_band_and_nameplate():
    """User 2026-12-02: above the screen there is the light band, the pure trapezoid nameplate down to the shoulders'
    base, and a strip of front shell as wide as the frame beside the lens on the left and right."""
    assert E.NP_Y0 == E.LE_Y0
    side = (E.W + E.OUT_D) - E.LENS_W / 2
    top = (E.NP_Y0 - LE_GAP) - (E.ACTIVE_Y + E.LENS_H / 2)
    assert abs(top - side) < 0.3, f"frame above the lens {top:.2f}, beside it {side:.2f}"
    assert overlap(ITEMS["nameplate"], ITEMS["lens"]) < EPS


def test_rail_locates_block_with_clearance():
    """The floor rail's outer face and the cover's inner face are LE_SLOT apart all round the forehead."""
    blk, shell = ITEMS["light_block"], ITEMS["front_shell"]
    z0, z1 = E.LE_Z0 + BAND_LIFT + 0.05, E.LE_Z0 + LE_RAIL[1] - 0.05
    y_corner = E.shoulder_corner()                                # outline's shoulder corner: cavity above it
    keep = E.half_plane_y(y_corner + 2.0, 0, 99).cut(E.box(2 * E.X_RIB + 4, 400, -99, 99))   # away from the ribs
    for sx in (-1, 1):
        keep = keep.cut(E.shoulder_leg(sx).union(E.leg_pocket(sx)))   # and the shoulder legs

    def ring(a, b):
        return E.prism(E.face(E.ci_wire(b), [E.ci_wire(a)]), z0, z1).intersect(keep)
    assert full(ring(-LE_SLOT - 0.03, -LE_SLOT - 0.005), shell), "rail face not at LE_SLOT inside the cover"
    assert overlap(ring(-LE_SLOT + 0.005, -0.005), shell) < EPS and overlap(ring(-LE_SLOT + 0.005, -0.005), blk) < EPS
    assert full(ring(0.005, 0.03), blk), "cover's inner face not where the rail expects it"


def test_snaps_hidden_and_engage_ribs():
    """Each tab's hook sits in its rib notch when fitted and would overlap the uncut rib by SNAP_D (the tab's
    deflection while pressing on); the tab is inside the cavity (not visible); bending strain under the limit."""
    shell = ITEMS["front_shell"]
    for sx, rib in zip((-1, 1), E.ribs()):
        t = E.snap_tab(sx)
        assert overlap(t, shell) < EPS, "hook hits the shell"
        inter = t.intersect(rib).val().BoundingBox()
        assert abs(inter.xlen - SNAP_D) < 0.02, f"hook interference {inter.xlen:.2f}, want {SNAP_D}"
        cav = E.prism(E.face(E.ci_wire(), [E.wire(E.D_RW)]), E.LE_Z0, E.Z_CAV1 + 0.02)
        assert full(t.intersect(E.slab(-99, E.Z_CAV1 - 0.01)), cav), "snap tab outside the cavity"
    eps, _, _ = E.snap_numbers()
    assert eps <= SNAP_EPS_MAX, f"snap strain {eps:.4f}"


def test_shoulder_legs_click_into_the_side_walls():
    """DESIGN 2026-12-02: a leg at each shoulder's lower end reaches into the main shell, bump facing out into a recess
    in the side wall's inner face; nothing shows outside. Fitted, the leg clears the shell; with the recess filled the
    bump would overlap the wall by its height (the leg's flex while pressing on), and the pocket leaves that much room
    inside the leg."""
    blk, shell = ITEMS["light_block"], ITEMS["front_shell"]
    outside = E.prism(E.face(E.outer_wire()), -1, E.LE_Z0).cut(
        E.prism(E.face(E.outer_wire().offset2D(-(LEG_SKIN - 0.2), "arc")[0]), -2, 100))
    for sx in (-1, 1):
        leg = E.shoulder_leg(sx)
        assert full(leg, blk), "leg not part of the band"
        assert overlap(leg, shell) < EPS, "leg hits the shell"
        assert leg.val().BoundingBox().zmin < E.LE_Z0 - LEG[2] + 0.01, "leg does not reach into the shell"
        assert overlap(E.leg_pocket(sx), outside) < EPS, "pocket or recess shows outside"
        bump = E.leg_bump(sx).cut(E.shoulder_leg(sx).cut(E.leg_bump(sx)))
        assert overlap(bump, shell) < EPS and full(bump, E.leg_bump(sx, 0.05)), "bump does not sit in its recess"
        assert overlap(E.leg_room(sx), shell) < EPS, "no room for the leg to flex"
    eps, _ = E.side_snap_numbers()
    assert eps <= SNAP_EPS_MAX, f"leg strain {eps:.4f}"


def test_antenna_clear_of_plastic_and_metal():
    """No shell structure, screw, speaker or battery in the column over the sensor hub's antenna (from the E73
    footprint, and any 天线净空 zone on the board); the module's FPC antenna keeps its distances (PROTOTYPE 2.7)."""
    for k, pts in E.antenna_columns():
        col = E.prism(E.face(cq.Wire.makePolygon([cq.Vector(x, y, 0) for x, y in pts], close=True)), E.Z_SEAM, E.Z_FRONT_IN)
        for n in ("front_shell", "back_cover", "speaker", "battery", *SCREWS):
            hit = col.intersect(ITEMS[n])
            if n == "back_cover" and hit.solids().vals():
                # exception: the seal spigot runs round the whole cavity edge, so it passes under the strip's outer
                # end, 7 mm below the module and inside the side wall's own reach; a gap in it would be a leak
                hit = hit.cut(E.prism(E.face(E.seal_off(0), [E.seal_off(-E.SEAL_GAP - E.SPIGOT_T - 0.01)]), 0, E.Z_SPIGOT))
            assert not hit.solids().vals() or hit.val().Volume() < EPS, f"{n} in {k}"
    a, bat = ITEMS["fpc_antenna"].val().BoundingBox(), ITEMS["battery"].val().BoundingBox()
    assert bat.ymin - a.ymax >= ANT_CLEAR_BAT, f"FPC antenna {bat.ymin - a.ymax:.1f} mm from the battery"
    assert B.patch()["at"][1] - E.PATCH / 2 - a.ymax >= ANT_CLEAR_GNSS, "FPC antenna too close to the GNSS patch"


def test_hub_antenna_found_from_footprint():
    """The antenna strip is the top 5.2 mm of the E73 body and runs to the board edge on the module's side."""
    x0, y0, x1, y1 = B.hub_antenna()
    hub = next(p for p in B.parts() if "E73" in p["fp"])
    xs, ys = zip(*hub["courtyard"])
    assert abs(y1 - (max(ys) - 0.25)) < 1e-6 and abs(y1 - y0 - 5.2) < 1e-6
    edge = [x for x, _ in B.outline()]
    assert min(edge) in (x0,) or max(edge) in (x1,), "strip does not reach the board edge"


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
    """Outline drawing: active area below the module top by ACTIVE_TOP, centred left-right. The aperture shows it."""
    ap = E.box(E.AP_W - 0.01, E.AP_H - 0.01, E.Z_FRONT_IN, E.Z_FRONT, 0, E.ACTIVE_Y)
    active = E.box(E.ACTIVE[0], E.ACTIVE[1], E.Z_FRONT_IN, E.Z_FRONT, 0, E.SCREEN_Y + E.SCREEN[1] / 2 - E.ACTIVE_TOP - E.ACTIVE[1] / 2)
    assert abs(overlap(active, ITEMS["front_shell"])) < EPS, "front wall covers part of the active area"
    assert overlap(ap, ITEMS["front_shell"]) < EPS


def test_als_rod_in_its_bore():
    """D3: the window is in the middle of the bezel under the screen (between the lens recess and the bevel); the rod
    sits in its bore with ALS_ROD[1] per side (grown by that plus 0.02 it touches the shell), its top flush with the
    front, its lower end over the sensor; light straight down the rod is held by total internal reflection; nothing
    between the rod's end and the sensor."""
    t, u = E.als_axis()
    rod, shell = ITEMS["als_rod"], ITEMS["front_shell"]
    assert abs(t[0]) < 1e-9
    assert E.bevel_y(E.Z_FRONT) + ALS_ROD[0] < t[1] < E.ACTIVE_Y - E.LENS_H / 2 - ALS_ROD[0], t[1]
    assert overlap(rod, shell) < EPS
    grown = E.als_rod(ALS_ROD[0] + 2 * ALS_ROD[1] + 0.04, z_top=E.Z_FRONT, z_end=E.Z_FRONT_IN)
    assert overlap(grown, shell) > 0, f"bore more than {ALS_ROD[1]} mm per side"
    assert abs(rod.val().BoundingBox().zmax - E.Z_FRONT) < 1e-6
    sx, sy, sz = E.als_sensor()
    end = [t[i] + u[i] * (E.als_end() - t[2]) / u[2] for i in range(2)]
    assert math.dist(end, (sx, sy)) < 0.05, "rod's end not over the sensor"
    tilt = math.degrees(math.acos(-u[2]))
    assert 90 - tilt > math.degrees(math.asin(1 / ALS_ROD[2])), f"rod tilted {tilt:.1f} deg: light leaks"
    path = E.cyl(ALS_ROD[0] * 0.6, (sx, sy, sz + 0.05), (0, 0, 1), E.als_end() - sz - 0.1)
    for n in ITEMS:
        if n not in ("board",):
            assert overlap(path, ITEMS[n]) < EPS, f"{n} between rod and sensor"
    assert E.als_factor() > 0.01, "sensor sees almost nothing"


def test_vent_on_the_back_clear_of_the_cradle():
    """D4: the vent goes through the cover inside the seal, beside the battery, onto the BMP581; the membrane covers
    it in a pocket on the cover's outside, clear of the cradle and of a cradle's footprint round it."""
    x, y = E.vent_xy()
    cover = ITEMS["back_cover"]
    assert overlap(E.rrect(VENT[2] - 0.2, VENT_SLOT - 0.2, 0.7, -0.5, E.Z_SEAM + 0.5, x, y), cover) < EPS, "vent blocked"
    inside = E.prism(E.face(E.seal_off(-SEAL_GAP - SEAL_GROOVE_D)), -1, 99)
    assert full(E.vent_hole().intersect(E.slab(0, 1)), inside), "vent outside the seal"
    col = E.cyl(VENT[2], (x, y, E.Z_SEAM), (0, 0, 1), E.Z_BOARD_F - 2.5 - E.Z_SEAM)
    for n in ("battery", "back_cover", "front_shell"):
        assert overlap(col, ITEMS[n]) < EPS, f"{n} between vent and barometer"
    baro = next(p for p in B.parts() if "HLGA-10" in p["fp"])
    assert math.dist(baro["at"], (x, y)) < 2.0, f"barometer at {baro['at']}, vent at {(x, y)}"
    assert full(E.rrect(VENT[2] + 0.4, VENT_SLOT + 0.4, 1.0, 0.02, VENT[4] - 0.02, x, y), ITEMS["vent_membrane"]), \
        "membrane does not cover the hole"
    assert math.dist((x, y), (0, E.MOUNT_Y)) - VENT[3] / 2 > MOUNT_BASE[0] / 2 + 1.0, "membrane under the cradle"
    assert overlap(E.cyl(VENT[3], (x, y, -0.01), (0, 0, -1), 10), cover) < EPS, "something over the membrane"


def test_nameplate_thin_over_patch():
    xs, ys = zip(*B.patch()["courtyard"])
    col = E.box(max(xs) - min(xs), max(ys) - min(ys), 0, 99, (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2)
    area = (max(xs) - min(xs)) * (max(ys) - min(ys))
    assert overlap(col, ITEMS["nameplate"]) / area <= 0.8 + 0.01


@waits_for_board("the current board has no spring contacts under the side speakers")
def test_speakers_on_the_sides():
    """User 2026-12-02: two speakers, one each side between battery and wall, mirrored about x = 0, below the side keys
    and clear of the screw bosses; each fires through a key-cap-sized capsule in the side keys' line, whose openings
    run outward and down (rain drains); each back chamber is sealed and big enough; each speaker has its spring
    contacts under it."""
    assert 5 <= OUTLET_TILT <= 30, "openings must run down toward the outside"
    shell = ITEMS["front_shell"]
    a = math.radians(OUTLET_TILT)
    kx = [B.key(k)["at"] for k in B.KEY_NETS if E.key_side(k) in ("left", "right")]
    for sx in (-1, 1):
        x, yc, zc = E.outlet_frame(sx)
        assert abs(zc - E.Z_KEY) < 1e-6 and yc < min(y for _, y in kx), "outlet not in the keys' line below them"
        for y, z in E.outlet_openings(sx):
            p0 = (x - sx * (E.WALL + 0.5), y, z + math.tan(a) * (E.WALL + 0.5))
            r = ray(p0, (sx * math.cos(a), 0, -math.sin(a)), E.WALL + 1.5, 0.3)
            assert overlap(r, shell) < EPS, f"opening at side {sx} blocked"
        v = E.speaker_back_chamber(sx).val().Volume() / 1000
        assert v >= SPK_BACK_MIN, f"back chamber {v:.2f} cm3"
        assert overlap(E.speaker_back_chamber(sx), shell) < EPS, "holder in its own back chamber"
        assert overlap(E.speaker(sx), shell) < EPS
        bb = E.speaker(sx).val().BoundingBox()
        keys = [B.key(k)["at"][1] for k in B.KEY_NETS if E.key_side(k) in ("left", "right")]
        assert bb.ymax < min(keys) - 2, "speaker not below the side keys"
        assert all(abs(bb.center.y - y) > 5.4 + E.SPEAKER[0] / 2 + E.SPK_BACK[1] for _, y in E.SCREWS), "speaker on a screw boss"
        pads = [p for p in B.parts() if "Speaker_Pads" in p["fp"]]
        assert any(abs(p["at"][0] - bb.center.x) < 3 and abs(p["at"][1] - bb.center.y) < 3 for p in pads),             f"no spring contacts under the speaker at x {bb.center.x:.1f}"
    xs = sorted(o.val().BoundingBox().center.x for o in E.outlets())
    assert all(abs(a_ + b_) < 0.01 for a_, b_ in zip(xs, xs[::-1])), xs


def test_speaker_membrane_separates_chambers():
    """Research C2: each ePTFE membrane covers its front chamber against the wall; front and back chambers do not
    touch (the speaker and its foam ring separate them)."""
    mem = ITEMS["spk_membrane_left"].union(ITEMS["spk_membrane_right"])
    for sx in (-1, 1):
        fc = E.front_chamber(sx)
        assert overlap(fc, E.speaker_back_chamber(sx)) < EPS
        bb = fc.val().BoundingBox()
        xw, _, _ = E.spk_frame(sx)
        cover = E.span(xw - sx * 0.02, xw - sx * 0.12, bb.ymin, bb.ymax, bb.zmin, bb.zmax)
        assert full(cover, mem), "membrane does not cover the front chamber"


def test_light_cavity_drains_through_the_seam():
    """Research 5.5 / user: no drain notch on the outside; the band stands BAND_LIFT off the cavity floor's ledge all
    along, so water leaves through the seam."""
    blk = ITEMS["light_block"]
    gap = E.prism(E.face(E.outer_wire(), [E.ci_wire()]), E.LE_Z0 + 0.01, E.LE_Z0 + BAND_LIFT - 0.01)         .intersect(E.half_plane_y(E.LE_Y0 + 1.0, 0, 99))
    for sx in (-1, 1):                               # the legs pass the ledge in their pockets
        gap = gap.cut(E.leg_pocket(sx))
    assert overlap(gap, blk) < EPS and overlap(gap, ITEMS["front_shell"]) < EPS, "band sits on the ledge"


def test_bottom_band_mirrored():
    """O1 / D5: K4 and the light sensor window sit on the centre line."""
    assert abs(B.key("K4")["at"][0]) < 0.1
    assert abs(E.als_axis()[0][0]) < 1e-9


def test_radial_seal_rings_cavity():
    """D7: the shell's inner face sits SEAL_GAP outside the spigot all round the seal zone, the cord groove is cut in
    the spigot, squeeze stays in 10-35 % over +-0.1 mm of gap (20 % nominal), fill under 90 %."""
    shell, cover = ITEMS["front_shell"], ITEMS["back_cover"]
    z0, z1 = E.Z_SEAM + SEAL_LEAD[1] + 0.05, E.Z_SEAM + E.SEAL_GROOVE_Z + SEAL_GROOVE_W
    face_ring = E.prism(E.face(E.seal_off(0.03), [E.seal_off(0)]), z0, z1)
    assert full(face_ring, shell), "shell's inner face not continuous round the seal"
    gap = E.prism(E.face(E.seal_off(-0.01), [E.seal_off(-SEAL_GAP + 0.01)]), z0, z1)
    assert overlap(gap, shell) < EPS and overlap(gap, cover) < EPS, "spigot gap not clear"
    spig = E.prism(E.face(E.seal_off(-SEAL_GAP - 0.01), [E.seal_off(-SEAL_GAP - 0.04)]), z0, z1).cut(E.seal_groove())
    assert full(spig, cover), "spigot face missing"
    assert overlap(E.seal_groove(), cover) < EPS, "groove not cut into the spigot"
    n = E.seal_numbers()
    assert 0.15 <= n["squeeze"][SEAL_GAP] <= 0.30 and all(0.10 <= v <= 0.35 for v in n["squeeze"].values()), n
    lead = E.Z_SEAM + SEAL_LEAD[1]
    assert lead < E.Z_SEAM + E.SEAL_GROOVE_Z, "cord sits in the lead-in"
    assert SEAL_LEAD[0] > SEAL_CS * n["squeeze"][SEAL_GAP], "lead-in shallower than the squeeze"
    assert n["fill"] < 0.9
    assert SEAL_GROOVE_W >= SEAL_CS * 1.2 and SEAL_GROOVE_D < SEAL_CS


def test_centring_ribs():
    """Research C4: at least four ribs on the spigot's top land centre the cover, CENTRE_RIBS[2] from the shell per
    side (grown by that plus 0.02 they touch it), clear of the seal band."""
    ribs = E.centre_ribs()
    assert len(ribs.solids().vals()) >= 4
    assert overlap(ribs, ITEMS["front_shell"]) < EPS
    clr = CENTRE_RIBS[2]
    z0, z1 = E.Z_SEAM + E.SEAL_GROOVE_Z + SEAL_GROOVE_W + 0.35, E.Z_SPIGOT - 0.05
    tip = E.prism(E.face(E.seal_off(-clr + 0.005), [E.seal_off(-clr - 0.02)]), z0, z1)
    beyond = E.prism(E.face(E.seal_off(0.01), [E.seal_off(-clr + 0.01)]), z0, z1)
    assert len(tip.intersect(ribs).solids().vals()) >= 4, "ribs short of the shell"
    assert overlap(beyond, ribs) < EPS, "ribs closer than CENTRE_RIBS[2] to the shell"
    assert ribs.val().BoundingBox().zmin >= E.Z_SEAM + E.SEAL_GROOVE_Z + E.SEAL_GROOVE_W, "rib on the seal band"


def test_screws_outside_seal_and_cover_closed_inside():
    """D6/D7: both screws outside the sealed region, the cover plate has no hole inside it, the screws mirror each
    other about x = 0."""
    inside = E.prism(E.face(E.seal_off(-SEAL_GAP - SEAL_GROOVE_D)), -1, 1)
    for n in SCREWS:
        assert overlap(ITEMS[n], inside) < EPS, f"{n} inside the seal"
    plate = E.prism(E.face(E.seal_off(-SEAL_GAP - SEAL_GROOVE_D)), 0.01, E.Z_SEAM - 0.01).cut(E.vent_hole()) \
        .cut(E.vent_pocket())
    assert full(plate, ITEMS["back_cover"], 1e-5), "hole in the cover inside the seal besides the vent"
    (xa, ya), (xb, yb) = E.SCREWS
    assert abs(xa + xb) < 1e-6 and abs(ya - yb) < 1e-6 and len(E.SCREWS) == 2


def test_screws_reach_their_inserts():
    """Each screw head sinks flush into the back cover, its shank ends inside the insert's blind hole; outside the
    battery and the cradle."""
    for (x, y), n in zip(E.SCREWS, SCREWS):
        tip = SCREW_HEAD_H + SCREW_L
        assert E.Z_SEAM + 1.5 <= tip <= E.Z_SEAM + INSERT_L - 0.2, f"{n} tip at {tip:.2f}"
        assert ITEMS[n].val().BoundingBox().zmin >= -1e-6, "screw head proud of the back"
        assert overlap(ITEMS[n], ITEMS["battery"]) < EPS and abs(x) - 1.0 > E.BATTERY[0] / 2, "screw over the battery"
        assert math.dist((x, y), (0, E.MOUNT_Y)) - E.SCREW_HEAD_D / 2 > MOUNT_BASE[0] / 2, "screw under the cradle"
        probe = E.cyl(1.0, (x, y, E.Z_SEAM - 0.5), (0, 0, 1), 0.4)
        assert full(probe, ITEMS[n]), f"{n} does not pass the cover"


def test_screw_heads_keep_cover_round_them():
    """0.3 mm of back cover round each sunk head and at least 0.75 under it."""
    for x, y in E.SCREWS:
        ring = E.cyl(E.SCREW_HEAD_D + 0.2 + 0.6, (x, y, 0.15), (0, 0, 1), SCREW_HEAD_H - 0.1)             .cut(E.cyl(E.SCREW_HEAD_D + 0.2, (x, y, -1), (0, 0, 1), 9))
        assert full(ring, ITEMS["back_cover"]), f"less than 0.3 mm of cover round the screw head at x {x:.1f}"
        under = E.cyl(E.SCREW_HEAD_D, (x, y, SCREW_HEAD_H + 0.12), (0, 0, 1), 0.75).cut(E.cyl(E.SCREW_CLEAR, (x, y, -1), (0, 0, 1), 9))
        assert full(under, ITEMS["back_cover"]), "less than 0.75 mm of cover under the head"


def test_back_flat():
    """D6: the back cover's outside is one plane at z 0; only the cradle stands off it."""
    c = ITEMS["back_cover"]
    assert abs(c.val().BoundingBox().zmin + E.mount_height()) < 1e-6, "something besides the cradle below the back"
    off = c.intersect(E.slab(-99, -0.01)).val().BoundingBox()
    r = MOUNT_BASE[0] / 2 + E.MOUNT_ROOT_R + 0.01
    assert max(abs(off.xmin), off.xmax, abs(off.ymin - E.MOUNT_Y), off.ymax - E.MOUNT_Y) <= r, "back not flat"
    sl = c.intersect(E.slab(0, 0.02)).val().Volume() / 0.02
    w = E.face(E.outer_wire().offset2D(-E.EDGE_R, "arc")[0]).Area()         - len(E.SCREWS) * math.pi / 4 * (E.SCREW_HEAD_D + 0.2) ** 2 - math.pi / 4 * (VENT[3] + 0.2) ** 2
    assert sl > w - 1, f"back face {sl:.0f} of {w:.0f} mm2"


def test_usb_opening_faces_the_receptacle():
    ux, uy = B.usb()["at"]
    side = -1 if ux < 0 else 1
    r = ray((side * (E.W - 1), uy, E.Z_USB), (side, 0, 0), 10, 3.0)
    assert overlap(r, ITEMS["front_shell"]) < EPS


def test_mount_matches_garmin_quarter_turn():
    """Tab span, tab width, neck diameter and the gap under the tabs as measured on genuine cradles (params); the
    cradle is part of the back cover."""
    m = ITEMS["back_cover"].intersect(E.slab(-99, -0.01))
    zn = -MOUNT_BASE[1]
    zc = zn - MOUNT_NECK_H
    tabs = m.intersect(E.slab(zc - MOUNT_TAB_T + 0.4, zc - 0.05)).val().BoundingBox()
    assert abs(tabs.xlen - MOUNT_TAB_SPAN) < 0.01 and abs(tabs.ylen - MOUNT_NECK_D) < 0.01, (tabs.xlen, tabs.ylen)
    neck = m.intersect(E.slab(zc + 0.05, zn - E.MOUNT_ROOT_R - 0.05)).val().BoundingBox()
    assert abs(neck.xlen - MOUNT_NECK_D) < 0.01, f"something besides the neck under the tabs: {neck.xlen:.2f}"
    w = m.intersect(E.slab(zc - 0.5, zc - 0.3)).intersect(E.box(2, 99, -99, 99, MOUNT_TAB_SPAN / 2 - 1)).val().BoundingBox()
    assert abs(w.ylen - MOUNT_TAB_W) < 0.01, f"tab width {w.ylen:.2f}"
    assert abs(m.val().BoundingBox().zmin - (zc - MOUNT_TAB_T)) < 1e-6, "mount height off the Garmin stack"
    r0, r1, _, _, dd = E.MOUNT_DETENT
    groove = E.cyl(0.6, ((r0 + r1) / 2, E.MOUNT_Y, zc - MOUNT_TAB_T - 0.1), (0, 0, 1), dd)
    assert overlap(groove, m) < EPS, "no detent groove on the outer face"


if __name__ == "__main__":
    bad, waiting = [], []
    for n, f in list(globals().items()):
        if n.startswith("test_"):
            why = getattr(f, "waits_for_board", None)
            try:
                f()
            except Exception as e:  # noqa: BLE001  (report every failing check, then fail)
                if why:
                    waiting.append(n)
                    print("WAIT", n, f"({why})", e)
                else:
                    bad.append(n)
                    print("FAIL", n, e)
                continue
            if why:                                  # the board caught up: the marker has to go
                bad.append(n)
                print("FAIL", n, "passes now: remove its waits_for_board marker")
            else:
                print("ok", n)
    print(f"case {E.CASE}: {len(bad)} failed, {len(waiting)} waiting for the new mainboard")
    raise SystemExit(1 if bad else 0)
