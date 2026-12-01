"""Behaviour checks on the parts table that gen.py turns into the schematic and PCB.

Run with KiCad's python (build.sh does): python test_gen.py
"""
import itertools
import gen

# What each strap option must connect. Anything else merged through a fitted strap is a short.
EXPECT = {
    ("GNSS 天线", "贴片 18×18（2.8 寸壳）"): [("GNSS_FEED18", "GNSS_M")],
    ("GNSS 天线", "贴片 25×25（3.5 寸壳）"): [("GNSS_FEED25", "GNSS_M")],
    ("GNSS 天线", "U.FL"): [("GNSS_UFL", "GNSS_M")],
}
PART = {p["ref"]: p for p in gen.PARTS}
STRAP_NETS = {n for r in gen.STRAP_REFS for n in PART[r]["nets"].values()}


def joined(pairs):
    """find(net) -> representative net after joining every (a, b) pair."""
    root = {}

    def find(n):
        while root.get(n, n) != n:
            n = root[n]
        return n
    for a, b in pairs:
        root[find(a)] = find(b)
    return find


def partition(pairs):
    find = joined(pairs)
    return {frozenset(m for m in STRAP_NETS if find(m) == find(n)) for n in STRAP_NETS}


def choices():
    groups = list(gen.STRAPS)
    for opts in itertools.product(*(gen.STRAPS[g] for g in groups)):
        yield dict(zip(groups, opts))


def test_every_strap_choice_wires_as_intended():
    assert set(EXPECT) == {(g, o) for g, opts in gen.STRAPS.items() for o in opts}
    for c in choices():
        wired = partition((PART[r]["nets"]["1"], PART[r]["nets"]["2"]) for r in gen.fitted(c))
        assert wired == partition(p for g, o in c.items() for p in EXPECT[g, o]), c


def test_default_fits_exactly_the_default_straps():
    fitted = {r for r in gen.STRAP_REFS if not PART[r]["dnp"]}
    assert fitted == gen.fitted(gen.DEFAULT)
    assert set(gen.DEFAULT) == set(gen.STRAPS)


def test_every_net_reaches_two_pins():
    lonely = {n: v for n, v in gen.nets().items() if len(v) < 2}
    assert not lonely, lonely


def test_refs_unique_and_pins_exist():
    refs = [p["ref"] for p in gen.PARTS]
    assert len(refs) == len(set(refs))
    for p in gen.PARTS:
        assert set(p["nets"]) == set(gen.pins_of(p["sym"])), p["ref"]


def by_key(key):
    return next(p for p in gen.PARTS if p["key"] == key)["nets"]


def conducting(*syms):
    """find(net) after joining the two ends of every fitted part of these symbols"""
    return joined((p["nets"]["1"], p["nets"]["2"]) for p in gen.PARTS if not p["dnp"] and p["sym"] in syms)


def pulls():
    """{net: {nets it reaches through one fitted resistor}}"""
    out = {}
    for p in gen.PARTS:
        if p["sym"] == "Device:R" and not p["dnp"]:
            a, b = p["nets"]["1"], p["nets"]["2"]
            out.setdefault(a, set()).add(b)
            out.setdefault(b, set()).add(a)
    return out


# PROTOTYPE §3.1, the table firmware reads: PA -> net
TABLE = {0: "BOOT", 1: "SWD_SEL", 6: "SD_D2", 7: "SD_D3", 8: "SD_CLK", 9: "SD_CMD", 10: "SD_D0", 11: "SD_D1",
         18: "DBG_RXD", 19: "DBG_TXD", 20: "GNSS_RXD", 21: "GNSS_TXD", 22: "XTAL32K_XI", 23: "XTAL32K_XO",
         24: "ANT_TXD", 25: "ANT_RXD", 26: "ANT_RTS", 27: "GNSS_PPS", 28: "LCD_ID", 29: "HW_ID", 30: "I2C_SCL",
         31: "I2C_SDA", 32: "ANT_PWR_EN", 33: "KEY2", 34: "PWR_KEY", 35: "USB_DP", 36: "USB_DM", 37: "KEY3",
         38: "KEY4", 39: "KEY5", 40: "IMU_INT1", 41: "SYS_INT", 42: "LCD_D0", 43: "LCD_D1", 44: "LCD_D2",
         45: "LCD_D3", 46: "LCD_D4", 47: "LCD_D5", 48: "LCD_D6", 49: "LCD_D7", 50: "LCD_WR", 51: "LCD_DC",
         52: "LCD_CS", 53: "LCD_TE", 54: "BL_PWM", 55: "GNSS_EN", 56: "WIFI_PWR_EN"}
# module pad of each PA: SiFli-Wiki SF32LB57-DevKit-LCD「SF32LB57-MOD-WD 模组 GPIO 分配」; physical, not ours to choose
WIKI = {**{41 - i: 1 + i for i in range(18)}, 23: 20, 22: 21, 21: 25, 20: 26, 19: 27, 18: 28,
        **{17 - i: 29 + i for i in range(6)}, 11: 35, 10: 36, 55: 41, 56: 42, 9: 44, 8: 45, 7: 46, 6: 47, 0: 48,
        1: 49, **{54 - i: 57 + i for i in range(13)}}


def test_module_pins_follow_the_prototype_table():
    """Every PA the module brings out has exactly one function, at its Wiki pad; the flash pins stay open."""
    u1 = by_key("mcu")
    assert gen.PA_PIN == WIKI
    assert {pa: u1[str(WIKI[pa])] for pa in TABLE} == TABLE
    assert len(set(TABLE.values())) == len(TABLE) == 47
    assert all(u1[str(WIKI[pa])] is None for pa in range(12, 18)) and u1["71"] is None
    assert (u1["22"], u1["53"], u1["38"], u1["39"]) == ("+3V3", "+3V3_WIFI", "AUD_N", "AUD_P")


def test_fixed_function_pins():
    """IO MUX-fixed functions (DS5702 table 5-2, HW57 2.3, 2.8, 2.9): SD1 on PA06-11 in function 2's order, USB on
    PA35/36, the long-press key on PA34, debug UART PA18/19, the 32 kHz crystal on PA22/23; GPADC inputs only on
    PA28-PA38; everything that must wake the chip on a WKUP pin (PA33-PA42)."""
    sd1 = {6: "SD_D2", 7: "SD_D3", 8: "SD_CLK", 9: "SD_CMD", 10: "SD_D0", 11: "SD_D1"}
    assert all(gen.PA[k] == v for k, v in sd1.items())
    assert (gen.PA[35], gen.PA[36], gen.PA[34], gen.PA[18], gen.PA[19]) == \
        ("USB_DP", "USB_DM", "PWR_KEY", "DBG_RXD", "DBG_TXD")
    assert (gen.PA[22], gen.PA[23]) == ("XTAL32K_XI", "XTAL32K_XO")
    assert set(by_key("x32").values()) == {"XTAL32K_XI", "XTAL32K_XO"}
    pa_of = {v: k for k, v in gen.PA.items()}
    for adc in ("HW_ID", "LCD_ID"):
        assert 28 <= pa_of[adc] <= 38, adc
    for wake in ("KEY2", "KEY3", "KEY4", "KEY5", "PWR_KEY", "IMU_INT1", "SYS_INT"):
        assert 33 <= pa_of[wake] <= 42, wake


def test_wifi_sdio_pins_only_strap_and_test():
    """PA00/PA01 are the Wi-Fi's SDIO D2/D3 inside the module and the boot straps (HW57 table 2-9-2): nothing on the
    board drives them, both sit on a test pad, their pull-ups are fitted only to force a boot mode."""
    nets = gen.nets()
    for n in ("BOOT", "SWD_SEL"):
        others = {PART[r]["sym"] for r, _ in nets[n] if PART[r]["key"] != "mcu"}
        assert others == {"Connector:TestPoint", "Device:R"}, (n, others)
        assert all(PART[r]["dnp"] for r, _ in nets[n] if PART[r]["sym"] == "Device:R"), n


# package side outward normals at rot 0: pins 1-18 left, 19-36 bottom, 37-54 right, 55-72 top (y down)
SIDES = [(1, 18, (-1, 0)), (19, 36, (0, 1)), (37, 54, (1, 0)), (55, 72, (0, -1))]


def normal(pin, rot):
    n = next(v for a, b, v in SIDES if a <= pin <= b)
    c, s = {0: (1, 0), 90: (0, -1), 180: (-1, 0), 270: (0, 1)}[rot]  # KiCad rotation, y down
    return n[0] * c - n[1] * s, n[0] * s + n[1] * c


def test_each_bus_leaves_on_the_side_facing_its_device():
    """The pin-assignment rule (PROTOTYPE 3.1): every module pin of a bus sits on a module side whose outward
    normal points toward that part, so no bus wraps round the module."""
    cx, cy, rot, _ = gen.FIXED["mcu"]
    groups = {"lcd": [f"LCD_D{i}" for i in range(8)] + ["LCD_WR", "LCD_CS", "LCD_DC", "LCD_TE", "BL_PWM"],
              "sdn": ["SD_D0", "SD_D1", "SD_D2", "SD_D3", "SD_CLK", "SD_CMD"],
              "gnss": ["GNSS_RXD", "GNSS_TXD"], "d52": ["ANT_TXD", "ANT_RXD", "ANT_RTS"],
              "usb": ["USB_DP", "USB_DM"], "x32": ["XTAL32K_XI", "XTAL32K_XO"], "amp": ["AUD_P", "AUD_N"],
              "wsw": ["+3V3_WIFI"]}
    pin_of = {n: int(p) for p, n in by_key("mcu").items() if n}
    for key, nets in groups.items():
        dx, dy = gen.FIXED[key][0] - cx, gen.FIXED[key][1] - cy
        for n in nets:
            nx, ny = normal(pin_of[n], rot)
            assert nx * dx + ny * dy > 0, (n, key)


def test_screen_bus_reaches_the_socket_through_one_33r():
    """Socket P_x lines (PROTOTYPE 3.4) each reach their LCD_x module pin through exactly one 33R; this 8-bit board
    grounds the upper byte at the socket."""
    sock = by_key("lcd")
    for s in gen.BUS:
        r = [p for p in gen.PARTS if p["sym"] == "Device:R" and set(p["nets"].values()) == {f"LCD_{s}", f"P_{s}"}]
        assert len(r) == 1 and r[0]["val"] == "33R" and not r[0]["dnp"], s
    for k, v in gen.SOCKET.items():
        assert sock[str(k)] == ("GND" if v in gen.UPPER else v), k
    assert gen.UPPER == {f"P_D{i}" for i in range(8, 16)}
    for n in ("LCD_TE", "LCD_RST", "BL_PWM", "LCD_ID", "TP_INT", "TP_RST", "I2C_SCL", "I2C_SDA", "SPK_P", "SPK_N",
              "+3V3", "LCD_VSYS"):
        assert n in gen.SOCKET.values(), n
    assert list(gen.SOCKET.values()).count("GND") == 7


def test_ant_uart_crosses_over():
    """research/ant-plus.md 4.1: PORTSEL low = async UART, BR3/BR2/BR1 = 1-0-0 = 115200 bps (D52 DS table 14)."""
    d52 = by_key("d52")
    find = conducting("Device:R")
    assert tuple(map(find, (d52["RXD0"], d52["TXD0"], d52["RTS"], d52["SLEEP"]))) == \
        tuple(map(find, ("ANT_TXD", "ANT_RXD", "ANT_RTS", "ANT_SLEEP")))
    assert (d52["PORTSEL"], d52["BR2"], d52["BR1"]) == ("GND", "GND", "GND") and d52["BR3"] == d52["VCC"]


def test_wifi_controls_follow_the_devkit_and_default_to_ble():
    """Module pins 52/55/56 come from TCA9535 as on SiFli's devkit. At power-up (expander all inputs) the pulls give:
    RF switch high = antenna on the BLE radio (Wiki pin 56), WF-PWRKEY and HST-WAK-WF low."""
    u1, tca, pull = by_key("mcu"), by_key("tca"), pulls()
    assert (u1["56"], u1["55"], u1["52"]) == ("RF_SW", "WIFI_PWRKEY", "WIFI_WAKE")
    for net in ("RF_SW", "WIFI_PWRKEY", "WIFI_WAKE"):
        assert net in tca.values(), net
    assert pull["RF_SW"] == {"+3V3"} and pull["WIFI_PWRKEY"] == {"GND"} and pull["WIFI_WAKE"] == {"GND"}


def test_expander_ports_rest_safe_at_power_up():
    """TCA9535 powers up with every port an input: each port has the pull that gives its safe state."""
    want = {"WIFI_PWRKEY": "GND", "WIFI_WAKE": "GND", "RF_SW": "+3V3", "ANT_nRST": "ANT_VCC",
            "ANT_nSUSPEND": "ANT_VCC", "GNSS_RST": None, "AMP_EN": "GND", "LED_DRV_EN": "GND", "TP_RST": "GND",
            "LCD_RST": "GND", "SD_PWR_EN": "GND", "TP_INT": "+3V3", "BB_MODE": "GND", "TCA_P16": "GND",
            "TCA_P17": "GND"}
    tca, pull = by_key("tca"), pulls()
    ports = {tca[str(gen.TCA_PIN[f"P{a}{b}"])] for a in "01" for b in range(8)}
    assert ports == set(want) | {"ANT_SLEEP"}
    for net, rail in want.items():
        if rail:  # GNSS RESET_N: the LC29H pulls it up to V_BCKP inside
            assert rail in pull.get(net, ()), net
    find = conducting("Device:R")  # ANT_SLEEP reaches the D52M through its 0R, where the pull-down sits
    assert "GND" in pull["ANT_M_SLEEP"] and find("ANT_SLEEP") == find("ANT_M_SLEEP")
    assert tca["1"] == "SYS_INT" and pull["SYS_INT"] == {"+3V3"}


def test_keys_idle_high_and_press_to_ground():
    """K2-K5 100k pull-ups, pressed = low; the power key reaches PA34 inverted and pulled down (released = low)."""
    pull = pulls()
    for k in (2, 3, 4, 5):
        sw = by_key(f"k{k}")
        assert set(sw.values()) == {f"KEY{k}_SW", "GND"} and pull.get(f"KEY{k}") == {"+3V3", f"KEY{k}_SW"}, k
        tvs = [p for p in gen.PARTS if p["sym"] == "Device:D_TVS" and set(p["nets"].values()) == {f"KEY{k}_SW", "GND"}]
        assert len(tvs) == 1 and not tvs[0]["dnp"], k
    assert set(by_key("k1").values()) == {"PWRKEY_N", "GND"} and "+3V3" in pulls().get("PWRKEY_N", ())
    assert pull.get("PWR_KEY") == {"GND"}


def test_board_ids():
    """PROTOTYPE 12.3: HW_ID 1M over 390k = this board (v0.3); LCD_ID only pulled up here, the adapter pulls down."""
    rs = {p["val"] for p in gen.PARTS if p["sym"] == "Device:R" and not p["dnp"] and "HW_ID" in p["nets"].values()}
    assert rs == {"1M", "390k"} and pulls()["HW_ID"] == {"+3V3", "GND"}
    assert pulls()["LCD_ID"] == {"+3V3"}


def test_coprocessors_power_off_straight_from_the_module():
    """R1: GNSS, D52M and the Wi-Fi each sit behind their own load switch whose enable is a PA with a pull-down (off
    at power-up, and off again whenever the module resets), and each supply pin sees only that switch's output."""
    pull = pulls()
    find = conducting("Device:R", "Device:FerriteBead_Small")
    for en, out, mod, pin in (("GNSS_EN", "+3V3_GNSS", "gnss", "23"), ("ANT_PWR_EN", "+3V3_ANT", "d52", "VCC"),
                              ("WIFI_PWR_EN", "+3V3_WIFI", "mcu", "53")):
        sw = [p for p in gen.PARTS if p["sym"] == "mainboard:TPS22917" and p["nets"]["3"] == en]
        assert len(sw) == 1 and sw[0]["nets"]["5"] == out, en
        assert en in gen.PA.values() and pull.get(en) == {"GND"}, en
        assert find(by_key(mod)[pin]) == find(out), mod


def test_modules_only_see_their_switched_rail():
    """A D52M or AIC8800 pin tied to an always-on rail would back-feed it while its switch is off."""
    d52 = by_key("d52")
    assert set(d52.values()) & {"+3V3", "VSYS", "VBUS", "BAT"} == set()
    mod = set(d52.values()) - {"GND", None, d52["VCC"]}
    for p in gen.PARTS:
        if p["sym"] == "Device:R" and not p["dnp"] and set(p["nets"].values()) & mod:
            assert not set(p["nets"].values()) & {"+3V3", "VSYS"}, p["ref"]
    # Same for the module pins wired to the AIC8800 (powered from WF_3V3). 2.4G-RFSW is not one: the RF switch
    # inside sits on the module's 3.3V (module schematic U6 via L6), so its pull-up to +3V3 is safe.
    u1, pull = by_key("mcu"), pulls()
    for pin in ("50", "51", "52", "55"):
        assert not pull.get(u1[pin], set()) & {"+3V3", "VSYS", "BAT", "VBUS"}, pin


def test_gnss_logic_pins_reach_the_mcu_only_through_level_shifters():
    """LC29H VOH min 2.1 V < SF32 VIH and its inputs max out at 3.08 V (Quectel HW design V1.3, table 6)."""
    find = conducting("Device:R", "Device:L")
    gnss = by_key("gnss")
    mcu = {find(n) for n in gen.PA.values()}
    for pin in ("3", "20", "21"):  # 1PPS, TXD1, RXD1
        assert find(gnss[pin]) not in mcu, pin
        shifter = [p for p in gen.PARTS if p["val"] == "SN74LVC1T45DBVR" and find(p["nets"]["4"]) == find(gnss[pin])]
        assert len(shifter) == 1 and not shifter[0]["dnp"] and shifter[0]["nets"]["6"] == gnss["7"], pin


def test_i2c_addresses_do_not_collide():
    """LSM6DSV16X SA0 low = 0x6A, BMP581 SDO low = 0x46; BQ27220 0x55, SGM41511 0x6B, MMC5603NJ 0x30 fixed, TCA9535
    0x20 (A2-A0 low). The LED driver and the adapter's light sensor are not chosen yet."""
    imu = next(p for p in gen.PARTS if p["val"] == "LSM6DSV16X")["nets"]["1"]
    baro = next(p for p in gen.PARTS if p["val"] == "BMP581")["nets"]["5"]
    tca = by_key("tca")
    assert (tca["21"], tca["2"], tca["3"]) == ("GND", "GND", "GND")
    addrs = [0x6A if imu == "GND" else 0x6B, 0x46 if baro == "GND" else 0x47, 0x55, 0x6B, 0x30, 0x20]
    assert len(addrs) == len(set(addrs)), addrs
    on_bus = [p for p in gen.PARTS if "I2C_SDA" in p["nets"].values()
              and p["sym"] not in ("Device:R", "Connector:TestPoint") and p["key"] not in ("mcu", "lcd")]
    assert len(on_bus) == len(addrs) + 1, [p["ref"] for p in on_bus]  # + LED driver; new device: add it


def test_speaker_amp_is_ac_coupled_and_off_at_reset():
    amp = by_key("amp")
    assert conducting("Device:R", "Device:L")(amp["INP"]) not in ("AUD_P", "AUD_N")
    caps = {frozenset(p["nets"].values()) for p in gen.PARTS if p["sym"] == "Device:C" and not p["dnp"]}
    assert {frozenset(("AUD_P", amp["INP"])), frozenset(("AUD_N", amp["INN"]))} <= caps
    assert amp["EN"] == "AMP_EN" and pulls()["AMP_EN"] == {"GND"}


def test_light_edge_channels_map_one_to_one():
    drv = by_key("ledd")
    outs = [drv[f"OUT{i}"] for i in range(1, 37)]
    leds = [p["nets"] for p in gen.PARTS if p["sym"] == "mainboard:LED_RGB_CA"]
    assert len(leds) == 12 and sorted(outs) == sorted(n[c] for n in leds for c in "RGB")
    assert outs == [by_key(f"led{n}")[c] for n in range(12) for c in "RGB"]
    assert drv["EN"] == "LED_DRV_EN" and pulls()["LED_DRV_EN"] == {"GND"}


def test_light_edge_lamps_sit_in_light_md_order():
    """light.md 1: lamps 0-3 up the front left shoulder, 4-7 left to right along the top, 8-11 down the right
    shoulder, 4 per zone. Front left is board +x (the F view is mirrored)."""
    at = [gen.FIXED[f"led{n}"] for n in range(12)]
    assert all(a[0] > b[0] for a, b in zip(at, at[1:]))
    assert all(a[1] > b[1] for a, b in zip(at[:4], at[1:4])) and all(a[1] < b[1] for a, b in zip(at[8:], at[9:]))
    assert len({a[1] for a in at[4:8]}) == 1 and all(a[1] < b[1] for a, b in zip(at[4:8], at[3:4] * 4))


def test_single_sided_assembly():
    """S3: every soldered part on the F side; the B side holds only the patch (pinned, hand or THT) and bare pads."""
    for key, (_, _, _, side) in gen.FIXED.items():
        if side == "B":
            p = next(q for q in gen.PARTS if q["key"] == key)
            assert p["fp"].startswith(("mainboard:GNSS_Patch", "mainboard:Speaker_Pads")), key
    assert not [p for p in gen.PARTS if "环境光" in p["val"] and "孔" not in p["val"]]  # the sensor is on the adapters


def test_battery_pack_protects_itself():
    """S2: no protection IC on the board, the pack's negative lead is ground, and the gauge senses the pack."""
    assert not [p for p in gen.PARTS if p["val"] in ("DW01A", "FS8205A")]
    assert by_key("bat2")["2"] == "GND" and "电池保护" not in gen.STRAPS


def test_gauge_senses_through_kelvin_taps():
    """BQ27220 SLUSCB7A p15: SRP/SRN Kelvin to the shunt pads, BAT Kelvin to the pack."""
    nets = gen.nets()
    gauge, shunt = by_key("gauge"), by_key("shunt")
    want = {"C1": shunt["1"], "C2": shunt["2"], "C3": by_key("bat2")["1"]}
    for ball, power in want.items():
        sense = gauge[ball]
        refs = {r for r, _ in nets[sense]}
        ties = [r for r in refs if PART[r]["fp"] == gen.NETTIE]
        assert len(ties) == 1 and set(PART[ties[0]]["nets"].values()) == {sense, power}, ball
        assert all(PART[r]["sym"] in ("Device:C", "Device:NetTie_2") or PART[r]["key"] == "gauge" for r in refs), ball
        key, pad = gen.TIES[ties[0]]
        assert by_key(key)[pad] == power, ball


def test_every_listed_net_has_a_test_point():
    tps = {p["nets"]["1"] for p in gen.PARTS if p["sym"] == "Connector:TestPoint"}
    assert set(gen.TEST_NETS) <= tps and "GND" in tps


def test_test_only_parts_are_marked_for_removal():
    """S5: the U.FL connector, its strap, the SAW bypass and the bring-up 0R cuts stay on v0.3 and are flagged for
    the release board; nothing else is."""
    for p in gen.PARTS:
        if "U.FL" in p["fp"] or p["key"] in ("gselufl", "sawbyp"):
            assert not p["release"], p["ref"]
    kept = {p["val"] for p in gen.PARTS if not p["release"]}
    assert kept <= {"U.FL GNSS", "0R"}, kept


def test_placeholder_parts_hang_off_a_cut():
    """dft F10: parts whose pads are only placeholders reach their supply through a fitted 0R or a load switch."""
    zero = {frozenset(p["nets"].values()) for p in gen.PARTS if p["sym"] == "Device:R" and p["val"] == "0R"
            and not p["dnp"]}
    rails = {"+3V3", "VSYS"}
    switched = {"+3V3_SD", "+3V3_GNSS", "+3V3_ANT", "+3V3_WIFI"}
    for p in gen.PARTS:
        if ("未选型" in p["val"] or "待核" in p["fp"]) and not p["dnp"] and p["fp"].startswith("mainboard:") \
                and "Patch" not in p["fp"]:
            for net in set(p["nets"].values()) - {"GND", None}:
                assert net not in rails, (p["ref"], net)
            supply = [n for n in p["nets"].values() if any(frozenset((n, r)) in zero for r in rails | switched)
                      or n in switched]
            assert supply, p["ref"]
    assert frozenset(("BB_OUT", "+3V3")) in zero


def test_antenna_keepouts_are_in_front_of_neither_panel():
    """Every antenna keep-out on the board lies outside both panel outlines."""
    for name, (x0, y0, x1, y1) in gen.KEEPOUT.items():
        for sname, (sx0, sy0, sx1, sy1) in gen.SCREENS.items():
            assert x1 <= sx0 or x0 >= sx1 or y1 <= sy0 or y0 >= sy1, (name, sname)


def test_patch_fits_above_each_panel():
    """18x18 above the 2.8-inch panel, 25x25 above the 3.5-inch one, inside the board top."""
    cx, cy = gen.PATCH_AT
    for size, screen in ((18, "2.8 寸 KD028（短壳）"), (25, "3.5 寸 KD035（长壳）")):
        assert cy + size / 2 <= gen.SCREENS[screen][1] and cy - size / 2 >= gen.BOARD[1], size


if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_"):
            fn()
            print("ok", name)
