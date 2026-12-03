"""Behaviour checks on both adapter boards and the devkit bridge: every interface strap choice wires as intended and
shorts nothing, the header carries exactly the mainboard socket nets, the panel ID and backlight parts are the
variant's own, and the bridge lands every socket line on the devkit FPC pin that carries it.

Run with KiCad's python (build.sh does): python test_adapters.py
"""
import importlib.util
import itertools
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
EXPECT = {  # ST7789 IM[2:0]: 16-bit 8080 001, 8-bit 000, 4-line SPI 110; IM1 and IM2 share the net IM12
    "8080 16 位": [("IM0", "+3V3"), ("IM12", "GND"), ("P_SDA", "GND")],
    "8080 8 位": [("IM0", "GND"), ("IM12", "GND"), ("P_SDA", "GND")],
    "SPI 4 线": [("IM0", "GND"), ("IM12", "+3V3"), ("P_SDA", "P_D0")],
}


def load(variant):
    sys.argv = ["gen.py", variant]
    spec = importlib.util.spec_from_file_location(f"adapter_{variant}", os.path.join(HERE, "gen.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


A = {v: load(v) for v in ("a28", "a35")}
BR = load("bridge")


def partition(pairs, nets):
    root = {n: n for n in nets}

    def find(n):
        while root[n] != n:
            n = root[n]
        return n
    for a, b in pairs:
        root[find(a)] = find(b)
    return {frozenset(m for m in nets if find(m) == find(n)) for n in nets}


def choices(g):
    for opts in itertools.product(*(g.STRAPS[k] for k in g.STRAPS)):
        yield dict(zip(g.STRAPS, opts))


def test_every_strap_choice_wires_as_intended():
    for g in A.values():
        zero = {ref: nets for ref, _, val, _, _, nets, _ in g.PARTS if val == "0R"}
        assert set(zero) == set(g.STRAP_PARTS), "every 0R is a strap"
        nets = {n for v in zero.values() for n in v.values()}
        for c in choices(g):
            wired = partition(((zero[r]["1"], zero[r]["2"]) for r in g.fitted(c)), nets)
            assert wired == partition((p for o in c.values() for p in EXPECT[o]), nets), (g.VARIANT, c)
        assert g.DEFAULT in list(choices(g))
        assert g.DNP == set(zero) - g.fitted(g.DEFAULT)


def test_header_carries_the_socket_pin_for_pin():
    """PROTOTYPE 3.4: adapter header pin k is mainboard socket pin k (the flip lands DF12E pin k on DF12C pin k)."""
    for g in A.values():
        j1 = next(p[5] for p in g.PARTS if p[0] == "J1")
        assert {k: n for k, n in j1.items() if n} == {str(k): n for k, n in g.mb.SOCKET.items() if n not in g.UNUSED}
        assert {g.mb.SOCKET[int(k)] for k, n in j1.items() if not n} == g.UNUSED <= \
            {"TP_INT", "TP_RST", "SPK_P", "SPK_N"} | ({f"P_D{8 + i}" for i in range(8)} if g.VARIANT == "a28" else set())


def test_panel_bus_lands_on_the_socket_lines():
    """Data lines (a28 8 bits with DB8-DB15 grounded, a35 16 bits), strobes and controls reach the panel connector;
    RDX tied high (never read)."""
    for g in A.values():
        panel = {n for _, n in g.V["panel"].values()}
        bits = 8 if g.VARIANT == "a28" else 16
        if bits == 8:
            assert all(n == "GND" for s, n in g.V["panel"].values() if s in {f"DB{8 + i}" for i in range(8)})
        need = {f"P_D{i}" for i in range(bits)} | {"P_WR", "P_CS", "P_DC", "LCD_TE", "LCD_RST", "P_SDA", "IM0", "IM12",
                                                 "+3V3", "GND", "LED_K"}
        assert need <= panel, (g.VARIANT, need - panel)
        assert next(n for s, n in g.V["panel"].values() if s == "RDX") == "+3V3"


def test_panel_ids_differ_and_the_adapter_only_pulls_down():
    """LCD_ID = 3.3 V x Rdown / (1M + Rdown): a28 0.30 V, a35 0.60 V, no adapter 3.3 V."""
    ids = {g.VARIANT: next(p[2] for p in g.PARTS if p[0] == "R5") for g in A.values()}
    assert ids == {"a28": "100k", "a35": "220k"}
    for g in A.values():
        assert set(next(p[5] for p in g.PARTS if p[0] == "R5").values()) == {"LCD_ID", "GND"}


def test_backlight_is_the_panels_own():
    """Backlight driver on the adapter (PROTOTYPE 3.4): a28 boosts VSYS for 6 LEDs in series (TPS61169, 11R sets
    17.1-20.0 mA); a35 sinks 6 parallel LEDs straight from VSYS (1R sense, 0.118 V reference from BL_PWM)."""
    p28 = {p[0]: (p[2], p[5]) for p in A["a28"].PARTS}
    assert p28["U1"][0] == "TPS61169DCKR" and p28["U1"][1]["4"] == "BL_PWM" and p28["U1"][1]["5"] == "LCD_VSYS"
    assert p28["R1"] == ("11R 1%", {"1": "LED_K", "2": "GND"})
    p35 = {p[0]: (p[2], p[5]) for p in A["a35"].PARTS}
    assert p35["Q1"][1]["3"] == "LED_K" and p35["R1"][1] == {"1": "BL_S", "2": "GND"}
    assert p35["U1"][1]["3"] == "BL_REF" and p35["U1"][1]["4"] == "BL_S"
    vref = 3.3 * 1 / (27 + 1)
    assert 0.110 < vref / 1.0 < 0.125  # A through the 1R sense: the panel's 120 mA
    assert "LCD_VSYS" in {n for _, n in A["a35"].V["panel"].values()}


def test_light_sensor_and_speaker_where_the_case_needs_them():
    """S3: both adapters carry the ambient light sensor on the socket I2C; a28's sits over the mainboard light
    window; a35's and the long case's speaker contacts sit on the part past the board edge."""
    bottom = lambda g: g.mb.BOARD[1] + g.mb.BOARD[3]
    for g in A.values():
        als = next(p[6] for p in g.PARTS if p[0] == "U2")
        if g.VARIANT == "a28":
            assert (als[0], g.Y0 - als[1]) == g.mb.FIXED["alshole"][:2]
        else:  # past the board edge and below the 3.5-inch panel, facing the rider
            panel = g.mb.SCREENS["3.5 寸 KD035（长壳）"][3]
            assert g.Y0 - als[1] > max(bottom(g), panel)
            assert g.Y0 - next(p[6] for p in g.PARTS if p[0] == "J3")[1] > max(bottom(g), panel)


def test_short_chin_ends_with_the_a28():
    """The a28 stays on the mainboard (the short case's body ends at the board) and the board ends with it: its bottom
    edge is within 0.5 mm of the mainboard's."""
    g = A["a28"]
    low = g.Y0 - min(y for _, y in g.V["outline"])
    assert low <= g.mb.BOT and g.mb.BOT - low <= 0.5, (low, g.mb.BOT)


def test_only_k4_hangs_below_the_a35_ffc_connector():
    """Long case: below the panel FFC connector J2 the a35 carries only K4 (switch and its ESD); the light sensor and
    speaker contacts sit beside J2, so the tail ends at K4's edge."""
    g = A["a35"]
    at = {p[0]: p[6] for p in g.PARTS}
    j2_low = at["J2"][1] - 4.94  # J2 courtyard edge toward the tail (FH12-40S, turned 180)
    assert {r for r, (x, y, _) in at.items() if y < j2_low} == {"SW1", "D1"}
    assert abs(min(y for _, y in g.V["outline"]) - (at["SW1"][1] - 2.35 + 0.3)) < 1e-9


def test_long_case_k4_sits_on_the_a35_tail():
    """Long-case K4 (user 2026-12-01): a35 has the mainboard's side-push switch between socket TP_INT (the mainboard's
    K4 line) and GND, with ESD across it, at the tail's bottom edge on the body centre line (mainboard K4 x),
    actuator 0.3 mm past the edge as the mainboard keys (switch origin to actuator 2.35 mm, rot 180 points it down)."""
    g = A["a35"]
    sw = [p for p in g.PARTS if p[1] == "Switch:SW_Push"]
    assert len(sw) == 1 and set(sw[0][5].values()) == {"TP_INT", "GND"} and sw[0][3] == g.mb.SIDE_KEY_FP
    esd = [p for p in g.PARTS if p[1] == "Device:D_TVS" and set(p[5].values()) == {"TP_INT", "GND"}]
    assert len(esd) == 1 and esd[0][3] == g.mb.KEY_TVS[1]
    x, y, rot = sw[0][6]
    assert x == g.mb.FIXED["k4"][0] and rot == 180
    assert abs(y - 2.35 - (min(py for _, py in g.V["outline"]) - 0.3)) < 1e-9
    assert all(not any(n == "TP_INT" for n in p[5].values()) for p in A["a28"].PARTS)


def test_bridge_socket_lines_reach_the_devkit_pin_that_carries_them():
    """Every socket line except the speaker reaches the bridge FPC pin whose devkit net is the intended PA (devkit
    FPC1 table from SiFli's project); LCD_ID sits on a GPADC pin, the devkit's SWD pins stay free, 5 V feeds the
    backlight and the LDO, the LDO alone makes +3V3."""
    parts = {p[0]: p for p in BR.PARTS}
    j1, j2 = parts["J1"][5], parts["J2"][5]
    assert {BR.mb.SOCKET[int(k)] for k, n in j1.items() if not n} == BR.UNUSED == {"SPK_P", "SPK_N"}
    fpc_net = {k: n for k, n in j2.items() if n}
    devkit = {int(k): v for k, v in BR.DK.items()}
    for k, n in j1.items():
        if n and n not in ("GND", "+3V3", "LCD_VSYS"):
            pins = [int(p) for p, m in fpc_net.items() if m == n and p != "MP"]
            assert len(pins) == 1, (n, pins)
    pa = {BR.DK_TO_SOCKET[devkit[p]]: devkit[p] for p in devkit if devkit[p] in BR.DK_TO_SOCKET}
    assert pa["LCD_ID"] in {f"PA_{i}" for i in range(28, 34)}
    assert not {"PA_43", "PA_44"} & set(pa.values())
    assert len({pa[f"P_D{i}"] for i in range(16)}) == 16
    r1, u1 = parts["R1"][5], parts["U1"][5]
    assert set(r1.values()) == {"VIN_5V", "LCD_VSYS"} and u1["1"] == "VIN_5V" and u1["5"] == "+3V3"
    assert [p[0] for p in BR.PARTS if "+3V3" in p[5].values() and p[1] == "adapter:LDO_SOT23-5"] == ["U1"]
    assert BR.STRAPS == {} and BR.DNP == set()


def test_every_part_sits_on_its_board():
    """Each part's centre is inside the board outline (KiCad's DRC does not check footprints against the edge)."""
    def inside(pt, poly):
        x, y = pt
        c = False
        for i in range(len(poly)):
            (x0, y0), (x1, y1) = poly[i - 1], poly[i]
            if (y0 > y) != (y1 > y) and x < x0 + (y - y0) * (x1 - x0) / (y1 - y0):
                c = not c
        return c
    for g in (*A.values(), BR):
        for ref, *_, at in g.PARTS:
            assert inside(at[:2], g.V["outline"]), (g.VARIANT, ref, at)

if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_"):
            fn()
            print("ok", name)
