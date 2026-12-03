"""Behaviour checks on the parts table that gen.py turns into the schematic and PCB.

Run with KiCad's python (build.sh does): python test_gen.py
"""
import itertools
import gen
import pins

# What each strap option must connect. Anything else merged through a fitted strap is a short.
EXPECT = {
    ("GNSS 天线", "贴片 18×18（2.8 寸壳）"): [("GNSS_FEED18", "GNSS_M")],
    ("GNSS 天线", "贴片 25×25（3.5 寸壳）"): [("GNSS_FEED25", "GNSS_M")],
    ("GNSS 天线", "U.FL"): [("GNSS_UFL", "GNSS_M")],
    ("光边贴法", "6 颗（每区 2 颗）"): [("LED_REXT", "GND")],
    ("光边贴法", "12 颗（每区 4 颗）"): [("LED_REXT", "GND")],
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


# module pad of each PA: SiFli-Wiki SF32LB57-DevKit-LCD「SF32LB57-MOD-WD 模组 GPIO 分配」; physical, not ours to choose
WIKI = {**{41 - i: 1 + i for i in range(18)}, 23: 20, 22: 21, 21: 25, 20: 26, 19: 27, 18: 28,
        **{17 - i: 29 + i for i in range(6)}, 11: 35, 10: 36, 55: 41, 56: 42, 9: 44, 8: 45, 7: 46, 6: 47, 0: 48,
        1: 49, **{54 - i: 57 + i for i in range(13)}}


def test_module_pins_follow_the_prototype_table():
    """Every PA the module brings out has exactly one function, at its Wiki pad; the flash pins stay open."""
    u1 = by_key("mcu")
    assert gen.PA_PIN == WIKI
    assert {pa: u1[str(WIKI[pa])] for pa in gen.PA} == gen.PA
    assert len(set(gen.PA.values())) == len(gen.PA) == 47 and set(gen.PA) == set(pins.EXPOSED)
    assert all(u1[str(WIKI[pa])] is None for pa in range(12, 18)) and u1["71"] is None
    assert (u1["22"], u1["53"], u1["38"], u1["39"]) == ("+3V3", "+3V3_WIFI", "AUD_N", "AUD_P")


def test_pin_assignment_keeps_every_pin_rule():
    """pinmap.json (written by place.py's assignment) obeys pins.py: IO MUX-fixed functions and straps where they must
    be, GPADC inputs on PA28-38, wake-up signals on PA33-42, nothing that must start off on a pin that pulls up at
    reset, and only harmless outputs on PA21, which drives itself high at power-up."""
    assert pins.violations(gen.PA) == []
    assert set(by_key("x32").values()) == {"XTAL32K_XI", "XTAL32K_XO"}


def test_pin_rules_reject_what_they_should():
    """Each rule in pins.py turns down the assignment it exists for (the rules are the search space of place.py)."""
    ok = dict(gen.PA)
    pa_of = {v: k for k, v in ok.items()}

    def swapped(a, b):
        m = dict(ok)
        m[pa_of[a]], m[pa_of[b]] = b, a
        return m
    assert pins.violations(swapped("SD_D0", "LCD_D0"))                      # IO MUX-fixed
    assert pins.violations(swapped("HW_ID", "LCD_D7"))                      # analog off the GPADC pins
    assert pins.violations(swapped("KEY3", "LCD_D7"))                       # wake-up off the WKUP pins
    pu = next(k for k in sorted(pins.PULL_UP_AT_RESET) if k not in pins.FIXED)
    m = dict(ok)
    m[pa_of["GNSS_EN"]], m[pu] = ok[pu], "GNSS_EN"
    assert pins.violations(m)                                               # enable on a reset pull-up
    m = dict(ok)
    m[pa_of["GNSS_TXD"]], m[21] = ok[21], "GNSS_TXD"
    assert pins.violations(m)                                               # a driven input on PA21
    assert pins.allowed("GNSS_RXD") >= {21}


def test_wifi_sdio_pins_only_strap_and_test():
    """PA00/PA01 are the Wi-Fi's SDIO D2/D3 inside the module and the boot straps (HW57 table 2-9-2): nothing on the
    board drives them, both sit on a test pad, their pull-ups are fitted only to force a boot mode."""
    nets = gen.nets()
    for n in ("BOOT", "SWD_SEL"):
        others = {PART[r]["sym"] for r, _ in nets[n] if PART[r]["key"] != "mcu"}
        assert others == {"Connector:TestPoint", "Device:R"}, (n, others)
        assert all(PART[r]["dnp"] for r, _ in nets[n] if PART[r]["sym"] == "Device:R"), n


def test_screen_bus_reaches_the_socket_through_one_33r():
    """Socket P_x lines (PROTOTYPE 3.4) each reach their LCD_x module pin through exactly one 33R; this 8-bit board
    grounds the upper byte at the socket."""
    sock = by_key("lcd")
    for s in gen.BUS:
        r = [p for p in gen.PARTS if p["sym"] == "Device:R" and set(p["nets"].values()) == {f"LCD_{s}", f"P_{s}"}]
        assert len(r) == 1 and r[0]["val"] == "33R" and not r[0]["dnp"], s
    for k, v in gen.SOCKET.items():
        assert sock[str(k)] == ("GND" if v in gen.UPPER else "KEY4_SW" if v == "TP_INT" else v), k
    assert gen.UPPER == {f"P_D{i}" for i in range(8, 16)}
    for n in ("LCD_TE", "LCD_RST", "BL_PWM", "LCD_ID", "TP_INT", "TP_RST", "I2C_SCL", "I2C_SDA", "SPK_P", "SPK_N",
              "+3V3", "LCD_VSYS"):
        assert n in gen.SOCKET.values(), n
    assert list(gen.SOCKET.values()).count("GND") == 7
    assert pulls()["LCD_CS"] == {"+3V3", "P_CS"}  # deselected while the module pins are still inputs


def test_hub_uart_crosses_over_with_flow_control():
    """SENSOR-HUB 6.4: hub P1.04 TX -> MCU RX, P1.05 RX <- MCU TX, P1.06 RTS -> MCU CTS, P1.07 CTS <- MCU RTS, each
    through a 0R; nRESET pulled up to the switched rail; all four UART lines on module PAs (pin matrix UART)."""
    hub, find = by_key("hub"), conducting("Device:R")
    pin = {n: str(p) for p, n in gen.E73_PINS.items()}
    assert tuple(find(hub[pin[n]]) for n in ("P1.04", "P1.05", "P1.06", "P1.07")) == \
        tuple(map(find, ("ANT_RXD", "ANT_TXD", "ANT_CTS", "ANT_RTS")))
    assert {"ANT_RXD", "ANT_TXD", "ANT_CTS", "ANT_RTS"} <= set(gen.PA.values())
    assert hub[pin["nRESET"]] == "ANT_nRST" and pulls()["ANT_nRST"] == {"ANT_VCC"}
    assert {hub[str(p)] for p, n in gen.E73_PINS.items() if n == "GND"} == {"GND"} and hub[pin["VDD"]] == "ANT_VCC"


def test_hub_swd_pads_sit_in_one_row_in_order():
    """First flash (SENSOR-HUB 7.1): SWDIO, SWCLK, GND, VDD as one straight row at one pitch, for a fixture."""
    hub = by_key("hub")
    pin = {n: str(p) for p, n in gen.E73_PINS.items()}
    want = [hub[pin["SWDIO"]], hub[pin["SWCLK"]], "GND", hub[pin["VDD"]]]
    assert [by_key(f"swd{i}")["1"] for i in range(4)] == want
    at = [gen.FIXED[f"swd{i}"][:2] for i in range(4)]
    steps = {(round(b[0] - a[0], 3), round(b[1] - a[1], 3)) for a, b in zip(at, at[1:])}
    assert len(steps) == 1 and min(abs(v) for v in next(iter(steps))) == 0, at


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
            "KEY5": "+3V3", "TCA_P05": "GND", "GNSS_RST": None, "AMP_EN": "GND", "LED_DRV_EN": "GND", "TP_RST": "GND",
            "LCD_RST": "GND", "SD_PWR_EN": "GND", "TCA_P14": "GND", "BB_MODE": "GND", "TCA_P16": "GND",
            "TCA_P17": "GND"}
    tca, pull = by_key("tca"), pulls()
    ports = {tca[str(gen.TCA_PIN[f"P{a}{b}"])] for a in "01" for b in range(8)}
    assert ports == set(want)
    for net, rail in want.items():
        if rail:  # GNSS RESET_N: the LC29H pulls it up to V_BCKP inside
            assert rail in pull.get(net, ()), net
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
    tca = by_key("tca")  # KEY5 sits on the expander (pin budget): a press wakes the chip through its INT on SYS_INT
    assert "KEY5" in tca.values() and "KEY5" not in gen.PA.values() and tca["1"] == "SYS_INT"
    assert [p["val"] for p in gen.PARTS if p["sym"] == "Device:R" and set(p["nets"].values()) == {"PWR_KEY", "GND"}] \
        == ["10k"]  # HW57 4.7.1 #3


def test_long_case_k4_on_the_adapter_is_this_boards_k4():
    """The long case's K4 switch sits on the a35 tail and grounds socket pin 29 (SOCKET name TP_INT, no touch panel):
    on this board that pin is K4's switch net, so the press meets the same pull-up, 1k and wake pin as K4 here."""
    sock, pull = by_key("lcd"), pulls()
    pin29 = sock[str(next(k for k, v in gen.SOCKET.items() if v == "TP_INT"))]
    assert pin29 == "KEY4_SW" and set(by_key("k4").values()) == {pin29, "GND"}
    assert pull[pin29] == {"KEY4"} and pull["KEY4"] == {"+3V3", pin29}
    assert next(k for k, v in gen.PA.items() if v == "KEY4") in pins.WAKE


def test_board_ids():
    """PROTOTYPE 12.3: HW_ID 1M over 390k = this board (v0.3); LCD_ID only pulled up here, the adapter pulls down."""
    rs = {p["val"] for p in gen.PARTS if p["sym"] == "Device:R" and not p["dnp"] and "HW_ID" in p["nets"].values()}
    assert rs == {"1M", "390k"} and pulls()["HW_ID"] == {"+3V3", "GND"}
    assert pulls()["LCD_ID"] == {"+3V3"}


def test_coprocessors_power_off_straight_from_the_module():
    """R1: GNSS, the sensor hub and the Wi-Fi each sit behind their own load switch whose enable is a PA with a pull-down (off
    at power-up, and off again whenever the module resets), and each supply pin sees only that switch's output."""
    pull = pulls()
    find = conducting("Device:R", "Device:FerriteBead_Small")
    for en, out, mod, pin in (("GNSS_EN", "+3V3_GNSS", "gnss", "23"), ("ANT_PWR_EN", "+3V3_ANT", "hub", "9"),
                              ("WIFI_PWR_EN", "+3V3_WIFI", "mcu", "53")):
        sw = [p for p in gen.PARTS if p["sym"] == "mainboard:TPS22917" and p["nets"]["3"] == en]
        assert len(sw) == 1 and sw[0]["nets"]["5"] == out, en
        assert en in gen.PA.values() and pull.get(en) == {"GND"}, en
        assert find(by_key(mod)[pin]) == find(out), mod


def test_modules_only_see_their_switched_rail():
    """A sensor hub or AIC8800 pin tied to an always-on rail would back-feed it while its switch is off."""
    hub = by_key("hub")
    assert set(hub.values()) & {"+3V3", "VSYS", "VBUS", "BAT"} == set()
    mod = set(hub.values()) - {"GND", None, hub["9"]}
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
    0x20 (A2-A0 low), IS31FL3218 0x54 fixed. The adapter's light sensor is not chosen yet."""
    imu = next(p for p in gen.PARTS if p["val"] == "LSM6DSV16X")["nets"]["1"]
    baro = next(p for p in gen.PARTS if p["val"] == "BMP581")["nets"]["5"]
    tca = by_key("tca")
    assert (tca["21"], tca["2"], tca["3"]) == ("GND", "GND", "GND")
    addrs = [0x6A if imu == "GND" else 0x6B, 0x46 if baro == "GND" else 0x47, 0x55, 0x6B, 0x30, 0x20, 0x54]
    assert len(addrs) == len(set(addrs)), addrs
    on_bus = [p for p in gen.PARTS if "I2C_SDA" in p["nets"].values()
              and p["sym"] not in ("Device:R", "Connector:TestPoint") and p["key"] not in ("mcu", "lcd")]
    assert len(on_bus) == len(addrs), [p["ref"] for p in on_bus]  # new device: add its address


def test_speaker_amp_is_ac_coupled_and_off_at_reset():
    amp = by_key("amp")
    assert conducting("Device:R", "Device:L")(amp["INP"]) not in ("AUD_P", "AUD_N")
    caps = {frozenset(p["nets"].values()) for p in gen.PARTS if p["sym"] == "Device:C" and not p["dnp"]}
    assert {frozenset(("AUD_P", amp["INP"])), frozenset(("AUD_N", amp["INN"]))} <= caps
    assert amp["EN"] == "AMP_EN" and pulls()["AMP_EN"] == {"GND"}


def test_light_edge_pads_pair_on_18_channels():
    """12 pads, 6 RGB channel groups: each group drives one fitted LED and the unfitted pad next to it in the same
    zone, so the 12-LED build needs no new driver. Fitted by default: the two outer pads of each zone."""
    drv = by_key("ledd")
    outs = [drv[f"OUT{i}"] for i in range(1, 19)]
    assert outs == [f"LED{k}_{c}" for k in range(6) for c in "RGB"]
    leds = {int(p["key"][3:]): p for p in gen.PARTS if p["sym"] == "mainboard:LED_RGB_CA"}
    assert sorted(leds) == list(range(12))
    for k in range(6):
        pair = [i for i, p in leds.items() if p["nets"]["R"] == f"LED{k}_R"]
        assert len(pair) == 2 and pair[1] - pair[0] == 1 and pair[0] // 4 == pair[1] // 4, (k, pair)
        assert sum(not leds[i]["dnp"] for i in pair) == 1, (k, pair)
        assert all(leds[i]["nets"][c] == f"LED{k}_{c}" for i in pair for c in "GB")
    assert sorted(i % 4 for i, p in leds.items() if not p["dnp"]) == [0, 0, 0, 3, 3, 3]
    assert drv["SDB"] == "LED_DRV_EN" and pulls()["LED_DRV_EN"] == {"GND"}


def test_light_edge_current_fits_driver_and_leds():
    """IS31FL3218 sinks at most 38 mA per channel, set by REXT; a channel drives 1 LED (6 fitted) or 2 (12 fitted).
    For every 光边贴法 option the fitted REXT keeps the channel under the driver limit and each LED under 20 mA."""
    rext = {o: next(PART[r]["val"] for r in refs) for o, refs in gen.STRAPS["光边贴法"].items()}
    for option, val in rext.items():
        per_channel = gen.channel_ma(val)
        per_led = per_channel / (2 if option.startswith("12") else 1)
        assert per_channel <= gen.DRV_MAX_MA and per_led <= gen.LED_MAX_MA, (option, per_channel, per_led)
    assert gen.channel_ma("2.0k") > gen.LED_MAX_MA  # the 12-LED REXT fitted with 6 LEDs would overdrive them


def test_led_driver_cannot_backfeed_3v3():
    """The driver's outputs clamp to its VCC, and the LED anodes sit on VSYS: VCC must come from VSYS too, so a dead
    3V3 rail is never fed through the LEDs (PROTOTYPE 2.7)."""
    find = conducting("Device:R")
    drv = by_key("ledd")
    leds = [p for p in gen.PARTS if p["sym"] == "mainboard:LED_RGB_CA"]
    assert find(drv["VCC"]) == find("VSYS") and all(find(p["nets"]["A"]) == find("VSYS") for p in leds)


def test_light_edge_lamps_sit_in_light_md_order():
    """light.md 1: pads 0-3 up the front left shoulder, 4-7 left to right along the top, 8-11 down the right
    shoulder, 4 per zone. Front left is board +x (the F view is mirrored)."""
    at = [gen.FIXED[f"led{n}"] for n in range(12)]
    assert all(a[0] > b[0] for a, b in zip(at, at[1:]))
    assert all(a[1] > b[1] for a, b in zip(at[:4], at[1:4])) and all(a[1] < b[1] for a, b in zip(at[8:], at[9:]))
    assert len({a[1] for a in at[4:8]}) == 1 and all(a[1] < b[1] for a, b in zip(at[4:8], at[3:4] * 4))


def test_light_edge_pads_keep_the_zone_pitch():
    """light-uniformity.md: within a zone the pads sit at one pitch (an end pad pushed in by a shoulder corner takes
    the zone's pitch down with it, never below what the LED body needs); the top zone is symmetric about the board
    centre line."""
    at = [gen.FIXED[f"led{n}"][:2] for n in range(12)]
    for z in range(3):
        d = [((b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2) ** 0.5 for a, b in zip(at[4 * z:4 * z + 4], at[4 * z + 1:4 * z + 4])]
        assert max(d) - min(d) < 1e-3 and min(d) >= 3.5, (z, d)
    xs = [a[0] for a in at[4:8]]
    assert abs(sum(xs) / 4 - 125.0) < 1e-6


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
    """Every antenna keep-out on the board lies outside both panel outlines, and the hub's covers its whole antenna
    strip out to the board edge."""
    (x0, y0, x1, y1), = gen.KEEPOUT.values()
    hx, hy = gen.FIXED["hub"][:2]
    assert (x0, y0, x1, y1) == (hx - 6.0, hy - 8.6, gen.BOARD[0] + gen.BOARD[2], hy - 3.4) and gen.FIXED["hub"][2] == 0
    for name, (x0, y0, x1, y1) in gen.KEEPOUT.items():
        for sname, (sx0, sy0, sx1, sy1) in gen.SCREENS.items():
            assert x1 <= sx0 or x0 >= sx1 or y1 <= sy0 or y0 >= sy1, (name, sname)


def test_patch_fits_above_each_panel():
    """18x18 above the 2.8-inch panel, 25x25 above the 3.5-inch one, inside the board top."""
    cx, cy = gen.PATCH_AT
    for size, screen in ((18, "2.8 寸 KD028（短壳）"), (25, "3.5 寸 KD035（长壳）")):
        assert cy + size / 2 <= gen.SCREENS[screen][1] and cy - size / 2 >= gen.BOARD[1], size


def test_posts_sit_at_the_rectangle_corners_or_say_what_blocks_them():
    """Back-cover posts: centre POST_IN from every edge (inside the cover's seal spigot). Each corner of the board's
    rectangle (below the shoulders, at the bottom) has a post on its corner spot unless that spot's post box hits the
    E73 antenna strip or the 2.8-inch FFC strip; then a post stands in for it elsewhere. Locating holes on [1], [3]."""
    for x, y in gen.POSTS:
        assert gen.inside(x, y) and gen.edge_dist(x, y) >= gen.POST_IN - 1e-9, (x, y)
    x0, x1 = gen.BOARD[0] + gen.POST_IN, gen.BOARD[0] + gen.BOARD[2] - gen.POST_IN
    top = gen.OUTLINE[2][1] + gen.POST_IN
    blockers = [*gen.KEEPOUT.values(), gen.FPC_STRIP[1]]
    on, blocked = 0, 0
    for cx, cy in ((x0, top), (x1, top), (x0, gen.BOT - gen.POST_IN), (x1, gen.BOT - gen.POST_IN)):
        if any(abs(px - cx) < 0.5 and abs(py - cy) < 0.5 for px, py in gen.POSTS):
            on += 1
        else:
            assert any(cx - 2 < b[2] and cx + 2 > b[0] and cy - 2 < b[3] and cy + 2 > b[1] for b in blockers), (cx, cy)
            blocked += 1
    assert on + blocked == 4 and len(gen.POSTS) == 4 and on >= 2
    assert gen.FIXED["hole0"][:2] == gen.POSTS[1] and gen.FIXED["hole1"][:2] == gen.POSTS[3]


def test_light_window_on_the_centre_line_above_k4():
    """The 2.8-inch adapter's light sensor looks through the board on the body centre line (straight light rod), below
    the panel and above K4's switch."""
    hx, hy = gen.FIXED["alshole"][:2]
    kx, ky = gen.FIXED["k4"][:2]
    assert hx == kx == (gen.BOARD[0] + gen.BOARD[2] / 2)
    assert gen.SCREENS["2.8 寸 KD028（短壳）"][3] < hy - 1.3 and hy + 1.3 <= ky - 1.75  # hole and switch courtyards


if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_"):
            fn()
            print("ok", name)
