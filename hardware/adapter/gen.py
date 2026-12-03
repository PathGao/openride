"""Generate a screen adapter board: schematic, then the placed PCB (build.sh routes it). `gen.py a28 sch` etc.

Two boards, one per panel, both plugging into the mainboard's universal screen socket (DF12 40P, PROTOTYPE 3.4):
  a28  KD028QVRMD073 2.8-inch, 45P 0.3 mm FPC, ST7789, backlight 6 LEDs in series (19.2 V 20 mA): TPS61169 boost
  a35  KD035HVRPD288 3.5-inch, 40P 0.5 mm FPC, ST7365, backlight 6 LEDs in parallel (2.9 V 120 mA): linear sink
and the devkit bridge (written to ../devkit-bridge/, whose build.sh runs this with `bridge`): SiFli SF32LB57-DevKit-LCD
40P DPI FPC -> the same universal socket, so either adapter plugs into the devkit as into the mainboard.
Every panel pin is 「待规格书核对」 until the datasheets arrive: edit PANELS below and rerun build.sh.
Run with KiCad's bundled python. The socket pin table is imported from the mainboard (one source).
"""
import json, os, re, sys, uuid

HERE = os.path.dirname(os.path.abspath(__file__))
KICAD = os.environ["KICAD_SHARE"]  # .../share/kicad
import importlib.util  # noqa: E402
_spec = importlib.util.spec_from_file_location("mbgen", os.path.join(HERE, "..", "mainboard", "gen.py"))
mb = importlib.util.module_from_spec(_spec)  # SOCKET, LR, LC: the mainboard is the source of the connector definition
_spec.loader.exec_module(mb)

VARIANT = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] in ("a28", "a35", "bridge") else "a28"
NAME = "devkit-bridge" if VARIANT == "bridge" else VARIANT
OUTDIR = os.path.join(HERE, "..", "devkit-bridge") if VARIANT == "bridge" else os.path.join(HERE, VARIANT)
NS = uuid.UUID("6f1c2b8e-3d4a-4e7b-9a51-0b7c0d2e9f10")


def uid(*k):
    return str(uuid.uuid5(NS, "/".join(map(str, (VARIANT,) + k))))


# Adapter frame: x as on the mainboard F side, y = 300 - mainboard y. The adapter is flipped about its horizontal axis
# onto the mainboard F side, so its parts face the mainboard; with that flip the KiCad DF12E header (pin 1 at y +1.8)
# lands pin for pin on the DF12C receptacle (pin 1 at y -1.8): header pin k = socket pin k.
Y0 = 300.0
J1_AT = (mb.FIXED["lcd"][0], Y0 - mb.FIXED["lcd"][1])
J1_ROT = mb.FIXED["lcd"][2]   # socket and header turn together, so the adapter sits on the bridge as on the mainboard
ALS_AT = (mb.FIXED["alshole"][0], Y0 - mb.FIXED["alshole"][1])   # a28: over the mainboard's light window
K4_X = mb.FIXED["k4"][0]   # body centre line, where the mainboard's K4 sits

# ---------------------------------------------------------------- panels (all 待规格书核对)
# ST7789-style naming. IM pins: 8080 16-bit IM[2:0] = 001, 8-bit 000, 4-line SPI 110 (ST7789 IM table, 待核).
PANEL28 = {1: ("GND", "GND"), 2: ("LED-K", "LED_K"), 3: ("LED-A", "LED_A"), 4: ("NC", None), 5: ("GND", "GND"),
           6: ("IM0", "IM0"), 7: ("IM1", "IM12"), 8: ("IM2", "IM12"), 9: ("RESX", "LCD_RST"), 10: ("CSX", "P_CS"),
           11: ("DCX/SCL", "P_DC"), 12: ("WRX/D-C", "P_WR"), 13: ("RDX", "+3V3"), 14: ("SDA", "P_SDA"),
           15: ("TE", "LCD_TE"), 16: ("VDDI", "+3V3"), 17: ("VDD", "+3V3"), 18: ("GND", "GND"),
           **{19 + i: (f"DB{i}", f"P_D{i}" if i < 8 else "GND") for i in range(16)},  # 8-bit board (UPPER28)
           35: ("VSYNC", "GND"), 36: ("HSYNC", "GND"), 37: ("DOTCLK", "GND"), 38: ("ENABLE", "GND"), 39: ("GND", "GND"),
           40: ("XL", None), 41: ("XR", None), 42: ("YU", None), 43: ("YD", None), 44: ("NC", None), 45: ("GND", "GND")}
PANEL35 = {1: ("LED-K", "LED_K"), 2: ("LED-K", "LED_K"), 3: ("LED-A", "LCD_VSYS"), 4: ("LED-A", "LCD_VSYS"),
           5: ("GND", "GND"), 6: ("VDD", "+3V3"), 7: ("VDDI", "+3V3"), 8: ("IM0", "IM0"), 9: ("IM1", "IM12"),
           10: ("IM2", "IM12"), 11: ("RESX", "LCD_RST"), 12: ("CSX", "P_CS"), 13: ("DCX/SCL", "P_DC"),
           14: ("WRX/D-C", "P_WR"), 15: ("RDX", "+3V3"), 16: ("SDA", "P_SDA"), 17: ("SDO", None), 18: ("TE", "LCD_TE"),
           **{19 + i: (f"DB{i}", f"P_D{i}") for i in range(16)},
           35: ("GND", "GND"), 36: ("NC", None), 37: ("NC", None), 38: ("NC", None), 39: ("NC", None), 40: ("GND", "GND")}
R0402, R0603, R0805 = mb.R0402, "Resistor_SMD:R_0603_1608Metric", "Resistor_SMD:R_0805_2012Metric"
C0402, C0603, C0805 = mb.C0402, mb.C0603, mb.C0805
LCSC = lambda v: mb.LR.get(v) or mb.LC.get(v) or ""

# Devkit bridge: devkit FPC1 pin -> (devkit net, socket net). The devkit side comes from SiFli's project
# (mainboard/sf32lb57_mod.json, devkit_fpc40); the pin matrix carries the 8080 bus on any PA (Wiki: FreeIO). D0-D15
# in FPC order, skipping PA43/PA44 (the devkit's SWD); LCD_ID on PA28 = GPADC CH0; BL on PA11, touch INT on PA20,
# both resets on the devkit's AW9523B as the devkit's own panels use them. The FPC carries 5 V only: an LDO makes
# +3V3 for the panel logic and the light sensor, 5 V feeds the adapter backlight (both drivers take it).
DK = json.load(open(os.path.join(HERE, "..", "mainboard", "sf32lb57_mod.json"), encoding="utf-8"))["devkit_fpc40"]
DK_TO_SOCKET = {**{f"PA_{pa}": f"P_D{i}" for i, pa in enumerate((24, 25, 26, 27, 29, 30, 31, 32, 33, 37, 38, 39, 40,
                                                                  41, 42, 45))},
                "PA_52": "P_WR", "PA_53": "P_CS", "PA_54": "P_DC", "PA_46": "LCD_TE", "PA_28": "LCD_ID",
                "PA_11": "BL_PWM", "PA_20": "TP_INT", "I2C_SDA": "I2C_SDA", "I2C_SCL": "I2C_SCL",
                "IOEX_LCD_RST": "LCD_RST", "IOEX_CTP_RST": "TP_RST", "5V": "VIN_5V", "GND": "GND"}
DEVKIT40 = {int(p): (n or "NC", DK_TO_SOCKET.get(n)) for p, n in DK.items()}

# The board per variant: panel connector, LCD_ID pull-down (mainboard pull-up 1M: 100k = 0.30 V, 220k = 0.60 V),
# outline (adapter frame) and where the panel FFC lands.
V = {
    # a28 ends 0.25 mm inside the mainboard bottom (mainboard BOT): its FFC connector, 16.1 mm along y because the FFC
    # wraps round the mainboard's left edge, runs from just under the mainboard's battery connector (y 183.54) to the
    # bottom, and is what sets the short chin. Right edge 127.8: clear of the mainboard's bottom post at x 128-132.
    "a28": dict(panel=PANEL28, title="2.8 寸 KD028QVRMD073", id="100k",
                fpc=("FPC 45P 0.3mm AFH26-S45FIA-1H", "Connector_FFC-FPC:Hirose_FH26-45S-0.3SHW_2Rows-45Pins-1MP_P0.60mm_Horizontal",
                     "C5139800", (107.8, 108.1, 180)),
                outline=[(104.3, 100.0), (127.8, 100.0), (127.8, 116.4), (104.3, 116.4)]),
    # a35: below the mainboard (y < 99.8 here) only what the long case cannot put elsewhere: the panel FFC connector
    # with K4 straight under it on the centre line, and right of the connector the light sensor and speaker contacts,
    # which face the rider below the panel's bottom edge (y 93.7 here), where the mainboard does not reach.
    "a35": dict(panel=PANEL35, title="3.5 寸 KD035HVRPD288", id="220k",
                fpc=("FPC 40P 0.5mm FH12-40S-0.5SH(55)", "Connector_FFC-FPC:Hirose_FH12-40S-0.5SH_1x40-1MP_P0.50mm_Horizontal",
                     "C202114", (114.0, 91.5, 180)),
                outline=[(104.3, 115.3), (124.4, 115.3), (124.4, 99.6), (145.0, 99.6), (145.0, 82.65), (100.6, 82.65),
                         (100.6, 99.6), (104.3, 99.6)]),
    # bridge frame: socket J1 at (120, 120) as on the mainboard F side; an adapter plugged in covers x 102.8-129.7,
    # y 116.6 and below (a35 the most), so every other part sits above it, the devkit FFC entering at the top edge
    "bridge": dict(panel=DEVKIT40, title="开发板桥接板 SF32LB57-DevKit-LCD", id=None,
                   fpc=("FPC 40P 0.5mm FH12-40S-0.5SH(55)",
                        "Connector_FFC-FPC:Hirose_FH12-40S-0.5SH_1x40-1MP_P0.50mm_Horizontal", "C202114",
                        (120.0, 105.0, 180)),
                   outline=[(100.0, 100.0), (140.0, 100.0), (140.0, 124.0), (100.0, 124.0)]),
}[VARIANT]

# socket lines this board leaves open: touch (neither panel has it), speaker (only the long case has it here). a35
# uses TP_INT for the long case's K4: its switch grounds the line, which the mainboard wires to its own K4 (gen.py ON_BOARD).
# The 2.8-inch board is 8-bit only (DB8-DB15 grounded on the panel side): with all 16 lines the bus has to squeeze
# past the boost converter between the header and the 0.3 mm FPC and Freerouting never closes it; the mainboard drives
# 8 bits anyway. The 3.5-inch board and the devkit bridge keep 16.
UPPER28 = {f"P_D{8 + i}" for i in range(8)}
UNUSED = {"SPK_P", "SPK_N"} if VARIANT == "bridge" else \
    {"TP_RST"} | ({"TP_INT", "SPK_P", "SPK_N"} | UPPER28 if VARIANT == "a28" else set())

# 0R straps: interface mode on the panel's IM pins and its SDA pin. The mainboard's pin matrix carries the SPI
# signals on the same socket lines (SPI clock on P_DC = panel DCX, D/C on P_WR = panel WRX, data on P_D0).
# IM1 and IM2 are equal in all three modes, so they share one strap pair (fewer parts and nets to route).
# R6/R7 IM0 high/low, R8/R9 IM1-2 high/low, R10 SDA to D0, R11 SDA low; R5 is the LCD_ID pull-down.
STRAPS = {"接口": {"8080 16 位": {"R6", "R9", "R11"}, "8080 8 位": {"R7", "R9", "R11"},
                  "SPI 4 线": {"R7", "R8", "R10"}}}
DEFAULT = {"接口": "8080 8 位"}  # mainboard v0.3 drives 8 bits and grounds the upper byte (PROTOTYPE 3.4)
if VARIANT == "bridge":
    STRAPS, DEFAULT = {}, {}
if VARIANT == "a28":
    del STRAPS["接口"]["8080 16 位"]
STRAP_PARTS = {} if VARIANT == "bridge" else {"R6": ("IM0", "+3V3"), "R7": ("IM0", "GND"), "R8": ("IM12", "+3V3"),
               "R9": ("IM12", "GND"), "R10": ("P_SDA", "P_D0"), "R11": ("P_SDA", "GND")}
if VARIANT == "a28":
    del STRAP_PARTS["R6"]   # IM0 high is only the 16-bit mode


def fitted(choice):
    return set().union(*(STRAPS[g][o] for g, o in choice.items()))


# ---------------------------------------------------------------- parts: ref, symbol, value, footprint, LCSC, nets, pcb (x, y, rot)
# small 0402 parts: a28 under the header and in the column right of it (the 4th, C5, beside the light sensor); a35
# in rows under the header and beside the sink
ROWS = [(119.8, 105.6, 0), (119.8, 107.3, 0), (122.0, 106.0, 0), (125.0, 107.4, 0), (122.0, 107.7, 0)] + \
    [(x, y, 90) for y in (109.6, 111.7, 113.8) for x in (125.0, 126.4)]
SLOTS = ROWS if VARIANT == "a28" else [(x, y, 0) for y in (98.0, 99.4, 100.8, 102.2, 103.6, 105.0, 106.4)
                                        for x in (112.0, 114.2, 116.4, 118.6, 120.8, 123.0)]
PARTS = [] if VARIANT == "bridge" else [
    ("J1", "adapter:Socket_Header_40P", "DF12(3.0)-40DP-0.5V", "Connector_Hirose:Hirose_DF12_DF12E3.0-40DP-0.5V_2x20_P0.50mm_Vertical",
     "", {str(k): (None if n in UNUSED else n) for k, n in mb.SOCKET.items()}, (*J1_AT, J1_ROT)),
    ("J2", "adapter:Panel_FPC", V["fpc"][0], V["fpc"][1], V["fpc"][2],
     {**{str(p): n for p, (_, n) in V["panel"].items()}, "MP": "GND"}, V["fpc"][3]),
    ("U2", "adapter:ALS", "环境光传感器（未选型）", "mainboard:ALS_placeholder_2x2", "",
     {"VDD": "+3V3", "GND": "GND", "SCL": "I2C_SCL", "SDA": "I2C_SDA", "INT": None, "NC": None},
     (*ALS_AT, 0) if VARIANT == "a28" else (129.6, 90.8, 0)),  # a35: right of the FFC connector, below the panel
]
small = [] if VARIANT == "bridge" else [("R5", "Device:R", V["id"], R0402, LCSC(V["id"]), {"1": "LCD_ID", "2": "GND"}),
         ("C3", "Device:C", "100nF", C0402, LCSC("100nF"), {"1": "+3V3", "2": "GND"}),
         ("C4", "Device:C", "100nF", C0402, LCSC("100nF"), {"1": "+3V3", "2": "GND"}),
         ("C5", "Device:C", "100nF", C0402, LCSC("100nF"), {"1": "+3V3", "2": "GND"})]  # C5 at the light sensor
small += [(r, "Device:R", "0R", R0402, LCSC("0R"), {"1": a, "2": b}) for r, (a, b) in STRAP_PARTS.items()]
if VARIANT == "bridge":
    # receptacle as on the mainboard (the adapters' header plugs in pin for pin), FPC to the devkit, LDO, pulls as on
    # the mainboard (LCD_ID 1M up, BL_PWM 100k down, CS 10k up, touch INT 100k up); devkit I2C has its own pull-ups
    PARTS += [
        ("J1", "adapter:Socket_Header_40P", "DF12(3.0)-40DS-0.5V（屏座）",
         "Connector_Hirose:Hirose_DF12_DF12C3.0-40DS-0.5V_2x20_P0.50mm_Vertical", "",
         {str(k): (None if n in UNUSED else n) for k, n in mb.SOCKET.items()}, (120.0, 120.0, J1_ROT)),
        ("J2", "adapter:Panel_FPC", V["fpc"][0], V["fpc"][1], V["fpc"][2],
         {**{str(p): n for p, (_, n) in V["panel"].items()}, "MP": "GND"}, V["fpc"][3]),
        ("U1", "adapter:LDO_SOT23-5", "ME6211C33M5G-N", "Package_TO_SOT_SMD:SOT-23-5", "C82942",
         {"1": "VIN_5V", "3": "VIN_5V", "2": "GND", "5": "+3V3", "4": None}, (107.0, 110.5, 0)),
        ("C1", "Device:C", "1uF", C0402, LCSC("1uF"), {"1": "VIN_5V", "2": "GND"}, (103.6, 110.5, 90)),
        ("C2", "Device:C", "10uF", C0603, LCSC("10uF"), {"1": "+3V3", "2": "GND"}, (110.4, 110.5, 90)),
        ("C3", "Device:C", "100nF", C0402, LCSC("100nF"), {"1": "+3V3", "2": "GND"}, (125.5, 113.0, 0)),
        ("R1", "Device:R", "0R", R0603, LCSC("0R"), {"1": "VIN_5V", "2": "LCD_VSYS"}, (134.0, 110.5, 90)),
        ("C4", "Device:C", "10uF", C0603, LCSC("10uF"), {"1": "LCD_VSYS", "2": "GND"}, (136.6, 110.5, 90)),
        ("R2", "Device:R", "1M", R0402, LCSC("1M"), {"1": "+3V3", "2": "LCD_ID"}, (113.0, 113.0, 0)),
        ("C5", "Device:C", "100nF", C0402, LCSC("100nF"), {"1": "LCD_ID", "2": "GND"}, (115.0, 113.0, 0)),
        ("R3", "Device:R", "100k", R0402, LCSC("100k"), {"1": "BL_PWM", "2": "GND"}, (117.0, 113.0, 0)),
        ("R4", "Device:R", "10k", R0402, LCSC("10k"), {"1": "P_CS", "2": "+3V3"}, (119.0, 113.0, 0)),
        ("R5", "Device:R", "100k", R0402, LCSC("100k"), {"1": "TP_INT", "2": "+3V3"}, (121.0, 113.0, 0)),
        ("C6", "Device:C", "100nF", C0402, LCSC("100nF"), {"1": "+3V3", "2": "GND"}, (123.0, 113.0, 0)),
        ("TP1", "Connector:TestPoint", "+3V3", "TestPoint:TestPoint_Pad_D1.0mm", "", {"1": "+3V3"}, (102.5, 115.0, 0)),
        ("TP2", "Connector:TestPoint", "LCD_VSYS", "TestPoint:TestPoint_Pad_D1.0mm", "", {"1": "LCD_VSYS"},
         (137.5, 115.0, 0)),
        ("TP3", "Connector:TestPoint", "GND", "TestPoint:TestPoint_Pad_D1.0mm", "", {"1": "GND"}, (137.5, 121.5, 0)),
    ]
for (ref, sym, val, fp, lcsc, nets), at in zip(small, SLOTS):
    if ref == "C5" and VARIANT == "a35":
        at = (132.2, 90.8, 90)  # beside the sensor, outside its light-shield sleeve
    PARTS.append((ref, sym, val, fp, lcsc, nets, at))
if VARIANT == "a28":
    # TPS61169 boost from VSYS, 6 LEDs in series 19.2 V; 188-220 mV / 11R = 17.1-20.0 mA, never above 20 mA.
    # Output cap 2.2 uF 50 V (1 uF 0805 keeps ~0.5 uF at 19 V bias), 60 V diode (OVP 36-39 V, dft F8).
    PARTS += [
        # boost between the FFC connector and the header; nothing above the mainboard's K4 (x > 121.9, y < 103.9)
        ("U1", "adapter:TPS61169", "TPS61169DCKR", "Package_TO_SOT_SMD:SOT-353_SC-70-5", "C71045",
         {"5": "LCD_VSYS", "4": "BL_PWM", "2": "GND", "1": "BL_SW", "3": "LED_K"}, (113.0, 106.6, 0)),
        ("L1", "Device:L", "10uH SWPA4018S100MT", "Inductor_SMD:L_Sunlord_SWPA4018S", "C83442",
         {"1": "LCD_VSYS", "2": "BL_SW"}, (113.2, 102.5, 0)),
        ("D1", "Device:D_Schottky", "60V 0.5A 肖特基 SOD-123（如 MBR0560，待选）", "Diode_SMD:D_SOD-123", "",
         {"2": "BL_SW", "1": "LED_A"}, (118.3, 101.45, 0)),
        ("C1", "Device:C", "10uF", C0603, LCSC("10uF"), {"1": "LCD_VSYS", "2": "GND"}, (116.4, 106.0, 0)),
        ("C2", "Device:C", "2.2uF 50V X7R", C0805, "", {"1": "LED_A", "2": "GND"}, (118.3, 103.95, 0)),
        ("R1", "Device:R", "11R 1%", R0402, "", {"1": "LED_K", "2": "GND"}, (121.35, 101.4, 90)),
        ("C6", "Device:C", "10uF", C0603, LCSC("10uF"), {"1": "+3V3", "2": "GND"}, (116.4, 107.8, 0)),
        ("TP1", "Connector:TestPoint", "LED_A", "TestPoint:TestPoint_Pad_D1.0mm", "", {"1": "LED_A"}, (121.2, 103.95, 0)),
    ]
elif VARIANT == "a35":
    # Linear current sink for 6 parallel LEDs (2.9 V 120 mA) straight from VSYS: op-amp holds the sense resistor at
    # the reference; BL_PWM through 27k/1k gives 0.118 V -> 118 mA with 1R, 0 V when low (PWM dims). Headroom at a
    # 3.4 V pack: 3.4 - 3.2 (VF max, 待核) - 0.12 = 0.08 V left for the MOSFET, so the backlight dims near empty.
    # Worst-case MOSFET loss at 4.4 V: (4.4 - 2.9 - 0.12) x 0.118 = 0.16 W (SOT-23 fine).
    PARTS += [
        # op-amp supply from LCD_VSYS (2.7-5.5 V part; VSYS 3.0-4.5 V, devkit bridge 5 V): its +3V3 branch never
        # routed through the left column
        ("U1", "adapter:OPAMP_SOT23-5", "LMV321（RRIO 单运放，待选）", "Package_TO_SOT_SMD:SOT-23-5", "",
         {"1": "BL_G0", "2": "GND", "3": "BL_REF", "4": "BL_S", "5": "LCD_VSYS"}, (106.4, 112.8, 270)),
        ("Q1", "adapter:NMOS_GSD", "AO3400A", "Package_TO_SOT_SMD:SOT-23", "", {"1": "BL_G", "2": "BL_S", "3": "LED_K"},
         (106.4, 108.4, 90)),
        ("R1", "Device:R", "1R 1%", R0805, "", {"1": "BL_S", "2": "GND"}, (109.2, 108.4, 90)),
        ("R2", "Device:R", "100R", R0402, LCSC("100R"), {"1": "BL_G0", "2": "BL_G"}, (109.4, 113.2, 90)),
        ("R3", "Device:R", "27k", R0402, "", {"1": "BL_PWM", "2": "BL_REF"}, (106.4, 100.8, 0)),
        ("R4", "Device:R", "1k", R0402, LCSC("1k"), {"1": "BL_REF", "2": "GND"}, (106.4, 99.4, 0)),
        ("C1", "Device:C", "10uF", C0603, LCSC("10uF"), {"1": "LCD_VSYS", "2": "GND"}, (109.2, 103.4, 90)),
        ("C2", "Device:C", "100nF", C0402, LCSC("100nF"), {"1": "LCD_VSYS", "2": "GND"}, (106.4, 102.2, 0)),
        ("C6", "Device:C", "10uF", C0603, LCSC("10uF"), {"1": "+3V3", "2": "GND"}, (106.4, 98.0, 0)),
        ("TP1", "Connector:TestPoint", "BL_S", "TestPoint:TestPoint_Pad_D1.0mm", "", {"1": "BL_S"}, (109.6, 98.0, 0)),
        # spring-contact speaker for the long case, fed through the socket (SPK_P/SPK_N), facing the rider
        ("J3", "Connector_Generic:Conn_01x02", "扬声器弹片触点", "mainboard:Speaker_Pads_Spring", "",
         {"1": "SPK_P", "2": "SPK_N"}, (139.5, 88.6, 0)),
        # long-case K4 (user 2026-12-01): side-push switch as on the mainboard, actuator 0.3 mm past the tail's bottom
        # edge on the body centre line, straight under the FFC connector; ESD beside it. Pull-up, 1k and wake pin are
        # the mainboard K4's.
        ("SW1", "Switch:SW_Push", mb.SIDE_KEY, mb.SIDE_KEY_FP, "", {"1": "TP_INT", "2": "GND"},
         (K4_X, 82.65 - 0.3 + 2.35, 180)),
        ("D1", "Device:D_TVS", *mb.KEY_TVS, "", {"1": "TP_INT", "2": "GND"}, (129.6, 84.4, 0)),
    ]
DNP = set(STRAP_PARTS) - fitted(DEFAULT)
NOBOM = ("TestPoint:", "mainboard:Speaker_Pads")


# ---------------------------------------------------------------- symbols
def eff(hide=False, justify=None):
    return (f'(effects (font (size 1.27 1.27))' + (f' (justify {justify})' if justify else '')
            + (' (hide yes)' if hide else '') + ')')


def pin_sx(x, y, a, name, num):
    return (f'(pin passive line (at {x} {y} {a}) (length 2.54) '
            f'(name "{name}" {eff()}) (number "{num}" {eff()}))')


def ic(name, left, right, ref="U", desc="", w=20.32):
    n = max(len(left), len(right))
    top = round((n - 1) / 2 * 2.54 / 1.27) * 1.27
    body = (f'(rectangle (start {-w / 2} {top + 2.54}) (end {w / 2} {round(top - n * 2.54, 2)}) '
            f'(stroke (width 0.254) (type default)) (fill (type background)))')
    pins = [pin_sx(-w / 2 - 2.54, round(top - i * 2.54, 2), 0, s, num) for i, (num, s) in enumerate(left)]
    pins += [pin_sx(w / 2 + 2.54, round(top - i * 2.54, 2), 180, s, num) for i, (num, s) in enumerate(right)]
    props = "".join(f'(property "{k}" "{v}" (at 0 {top + 5.08} 0) {eff(hide=k != "Reference")})'
                    for k, v in [("Reference", ref), ("Value", name), ("Footprint", ""), ("Datasheet", ""),
                                 ("Description", desc)])
    return (f'(symbol "{name}" (exclude_from_sim no) (in_bom yes) (on_board yes) {props} '
            f'(symbol "{name}_0_1" {body}) (symbol "{name}_1_1" {" ".join(pins)}))')


panel_pins = [(str(p), s if VARIANT == "bridge" else f"{s} 待核") for p, (s, _) in sorted(V["panel"].items())] \
    + [("MP", "MP")]
CUSTOM = {
    "Socket_Header_40P": ic("Socket_Header_40P", [(str(k), mb.SOCKET[k]) for k in range(1, 21)],
                            [(str(k), mb.SOCKET[k]) for k in range(21, 41)], "J",
                            "DF12 40P header, mates the mainboard screen socket pin for pin"),
    "Panel_FPC": ic("Panel_FPC", panel_pins[:len(panel_pins) // 2 + 1], panel_pins[len(panel_pins) // 2 + 1:], "J",
                    f"{V['title']} FPC" + ("" if VARIANT == "bridge" else ", pinout 待规格书核对")),
    "ALS": ic("ALS", [(n, n) for n in ("VDD", "GND", "NC")], [(n, n) for n in ("SCL", "SDA", "INT")],
              desc="ambient light sensor, model not chosen"),
    "TPS61169": ic("TPS61169", [("5", "VIN"), ("4", "CTRL"), ("2", "GND")], [("1", "SW"), ("3", "FB")],
                   desc="TI TPS61169 LED boost, 204 mV FB, 36-39 V OVP"),
    "OPAMP_SOT23-5": ic("OPAMP_SOT23-5", [("3", "IN+"), ("4", "IN-"), ("2", "V-")], [("1", "OUT"), ("5", "V+")],
                        desc="single RRIO op-amp, LMV321 pinout"),
    "NMOS_GSD": ic("NMOS_GSD", [("1", "G"), ("2", "S")], [("3", "D")], "Q", "N-MOSFET SOT-23 G-S-D"),
    "LDO_SOT23-5": ic("LDO_SOT23-5", [("1", "VIN"), ("3", "EN"), ("2", "GND")], [("5", "VOUT"), ("4", "NC")],
                      desc="3.3 V LDO, ME6211 pinout"),
}


def lib_block(lib, name):
    text = open(os.path.join(KICAD, "symbols", lib + ".kicad_sym"), encoding="utf-8").read()
    i = text.index(f'\t(symbol "{name}"\n') + 1
    d = 0
    for j in range(i, len(text)):
        d += {"(": 1, ")": -1}.get(text[j], 0)
        if d == 0:
            return text[i:j + 1].strip()


def symdef(lib_id):
    lib, name = lib_id.split(":")
    blk = CUSTOM[name] if lib == "adapter" else lib_block(lib, name)
    return blk, blk.replace(f'(symbol "{name}"', f'(symbol "{lib_id}"', 1)


PIN_RE = re.compile(r'\(pin \w+ \w+\s*\(at ([-\d.]+) ([-\d.]+) ([-\d.]+)\).*?\(number "([^"]*)"', re.S)


def pins_of(lib_id):
    return {m[3]: (float(m[0]), float(m[1]), int(float(m[2]))) for m in PIN_RE.findall(symdef(lib_id)[0])}


# ---------------------------------------------------------------- schematic
def g(v):
    return round(round(v / 1.27) * 1.27, 2)


def schematic():
    root = uid("root")
    out, used, pwr = [], set(), [0]
    OUTA = {0: (-1, 0, 180), 180: (1, 0, 0), 90: (0, 1, 270), 270: (0, -1, 90)}

    def inst(lib_id, ref, val, x, y, fp="", lcsc="", dnp=False, power=False, rot=0):
        used.add(lib_id)
        lx, ly = (x + 2.54, y - 1.27) if not power else (x, y)
        props = [("Reference", ref, (lx, ly), power), ("Value", val, (lx, ly + 2.54), power and val != "GND"),
                 ("Footprint", fp, (x, y), True), ("Datasheet", "", (x, y), True), ("Description", "", (x, y), True)]
        if lcsc:
            props.append(("LCSC", lcsc, (x, y), True))
        p = "".join(f'(property "{k}" "{v}" (at {px} {py} 0) {eff(h, "left")})' for k, v, (px, py), h in props)
        pins = "".join(f'(pin "{n}" (uuid "{uid("pin", ref, n)}"))' for n in pins_of(lib_id))
        bom = not power and not fp.startswith(NOBOM)
        out.append(f'(symbol (lib_id "{lib_id}") (at {x} {y} {rot}) (unit 1) (exclude_from_sim no) '
                   f'(in_bom {"yes" if bom else "no"}) (on_board {"no" if power else "yes"}) (dnp {"yes" if dnp else "no"}) '
                   f'(uuid "{uid("sym", ref)}") {p} {pins} (instances (project "{NAME}" (path "/{root}" (reference "{ref}") (unit 1)))))')

    def hook(x, y, a, net):
        if net is None:
            out.append(f'(no_connect (at {x} {y}) (uuid "{uid("nc", x, y)}"))')
            return
        dx, dy, la = OUTA[a]
        ex, ey = round(x + dx * 2.54, 2), round(y + dy * 2.54, 2)
        out.append(f'(wire (pts (xy {x} {y}) (xy {ex} {ey})) (stroke (width 0) (type default)) (uuid "{uid("w", x, y)}"))')
        if net in ("GND", "+3V3"):
            pwr[0] += 1
            r = {(0, 1): 0, (0, -1): 180, (1, 0): 90, (-1, 0): 270}[(dx, dy)]
            if net == "+3V3":
                r = (r + 180) % 360
            inst(f"power:{net}", f"#PWR{pwr[0]:02d}", net, ex, ey, power=True, rot=r)
        else:
            j = {0: "left", 180: "right", 90: "left", 270: "right"}[la]
            out.append(f'(label "{net}" (at {ex} {ey} {la}) {eff(justify=j + " bottom")} (uuid "{uid("l", x, y)}"))')

    x, y, row = 40, 40, 0
    for ref, lib_id, val, fp, lcsc, nets, _ in PARTS:
        pins = pins_of(lib_id)
        ys = [-py for _, py, _ in pins.values()] or [0]
        h = max(ys) - min(ys) + 20
        wcell = 60 if lib_id.startswith("adapter:") else 30
        if x + wcell > 400:
            x, y, row = 40, y + row, 0
        sx, sy = g(x + wcell / 2), g(y - min(ys) + 8)
        inst(lib_id, ref, val, sx, sy, fp, lcsc, ref in DNP)
        for num, (px, py, a) in pins.items():
            hook(round(sx + px, 2), round(sy - py, 2), a, nets[num])
        x += wcell
        row = max(row, h)
    for i, (net, xx) in enumerate([("+3V3", 360), ("GND", 380)]):
        pwr[0] += 1
        inst(f"power:{net}", f"#PWR{pwr[0]:02d}", net, g(xx), g(20), power=True)
        inst("power:PWR_FLAG", f"#FLG0{i + 1}", "PWR_FLAG", g(xx), g(20), power=True, rot=180 if net == "GND" else 0)
    if VARIANT == "bridge":
        notes = [f"{V['title']}：开发板 40P FPC（FPC1）→ 主板同款通用屏座，2.8/3.5 寸屏转接板插上即用（PROTOTYPE 6.3）。",
                 "J2 第 k 脚 = 开发板 FPC1 第 k 脚（脚表取自思澈开发板工程）；排线 A/B 型按两端触点面选，使 k 脚对 k 脚（待核）。",
                 "8080 总线经引脚矩阵：D0–D15 = PA24–27、29–33、37–42、45，WR/CS/DC/TE = PA52/53/54/46，LCD_ID = PA28（GPADC）。",
                 "FPC 只给 5 V：U1 LDO 出 3.3 V 给屏逻辑和环境光传感器，背光直接用 5 V（经 R1）。PA43/44 留给 SWD。"]
    else:
        opts = "\\n".join(f"  {o}：贴 {' '.join(sorted(r))}" for o, r in STRAPS["接口"].items())
        notes = [f"{V['title']} 转接板。屏脚序全部待规格书核对，核实前不要下单（PROTOTYPE 3.4、6.3）。",
                 "J1 插主板屏座（DF12 40P，转接板翻面对插，k 脚对 k 脚）。LCD_ID 下拉 " + V["id"] + "，主板 1M 上拉。",
                 "接口（0R 选一，默认 8080 8 位：主板 v0.3 只接低 8 位，其余不贴）：\\n" + opts]
        if VARIANT == "a35":
            notes.append("SW1 是长壳的 K4：尾巴下沿中线，按下把屏座第 29 脚（TP_INT）接地；主板把这脚接在自己 K4 的按键网络上。")
    for i, t in enumerate(notes):
        out.append(f'(text "{t}" (exclude_from_sim no) (at 40 {g(250 + 12 * i)} 0) {eff(justify="left bottom")} '
                   f'(uuid "{uid("t", i)}"))')
    libs = " ".join(symdef(l)[1] for l in sorted(used))
    kind, extra = ("", "") if VARIANT == "bridge" else ("屏幕转接板 ", "；屏脚序待规格书核对")
    tb = (f'(title_block (title "openride {kind}{V["title"]}") (date "2026-12-01") (rev "0.1") '
          f'(comment 1 "PROTOTYPE 3.4、6.3{extra}"))')
    sch = (f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0") (uuid "{root}") '
           f'(paper "A3") {tb} (lib_symbols {libs}) {" ".join(out)} '
           f'(sheet_instances (path "/" (page "1"))) (embedded_fonts no))')
    os.makedirs(OUTDIR, exist_ok=True)
    open(os.path.join(OUTDIR, NAME + ".kicad_sch"), "w", encoding="utf-8").write(sch)
    lib = "(kicad_symbol_lib (version 20241209) (generator \"gen.py\") " + " ".join(CUSTOM.values()) + ")"
    open(os.path.join(OUTDIR, "adapter.kicad_sym"), "w", encoding="utf-8").write(lib)
    libs = [("adapter", "${KIPRJMOD}/adapter.kicad_sym")] + [
        (l, "${KICAD9_SYMBOL_DIR}/" + l + ".kicad_sym") for l in ("Device", "Connector", "Connector_Generic", "power")
        + ("Switch",) * any(u.startswith("Switch:") for u in used)]
    open(os.path.join(OUTDIR, "sym-lib-table"), "w").write("(sym_lib_table (version 7)\n" + "".join(
        f'  (lib (name "{n}")(type "KiCad")(uri "{u}")(options "")(descr ""))\n' for n, u in libs) + ")\n")
    open(os.path.join(OUTDIR, "fp-lib-table"), "w").write(
        '(fp_lib_table (version 7)\n  (lib (name "mainboard")(type "KiCad")(uri "${KIPRJMOD}/'
        + ("../" if VARIANT == "bridge" else "../../") + 'mainboard/mainboard.pretty")'
        '(options "")(descr ""))\n)\n')


# ---------------------------------------------------------------- project (rules for DRC and routing)
def project():
    cls = lambda name, w, prio: {
        "name": name, "clearance": 0.127, "track_width": w, "via_diameter": 0.45, "via_drill": 0.2,
        "microvia_diameter": 0.3, "microvia_drill": 0.1, "diff_pair_width": 0.2, "diff_pair_gap": 0.25,
        "diff_pair_via_gap": 0.25, "wire_width": 6, "bus_width": 12, "line_style": 0, "priority": prio,
        "pcb_color": "rgba(0, 0, 0, 0.000)", "schematic_color": "rgba(0, 0, 0, 0.000)"}
    power = ["/BL_SW", "/LED_A", "/LED_K", "/LCD_VSYS", "/BL_S", "/SPK_P", "/SPK_N", "/VIN_5V"]
    pro = {
        "board": {"design_settings": {
            "defaults": {},
            "rules": {"min_clearance": 0.1, "min_track_width": 0.1, "min_via_diameter": 0.45,
                      "min_through_hole_diameter": 0.2, "min_via_annular_width": 0.1,
                      "min_hole_clearance": 0.25, "min_hole_to_hole": 0.25, "min_copper_edge_clearance": 0.2,
                      "min_silk_clearance": 0.0, "min_text_height": 0.6, "min_text_thickness": 0.1},
            "track_widths": [], "via_dimensions": [], "diff_pair_dimensions": [], "drc_exclusions": [],
            "rule_severities": {"lib_footprint_mismatch": "ignore"}}},
        "meta": {"filename": NAME + ".kicad_pro", "version": 3},
        "net_settings": {"meta": {"version": 4}, "classes": [cls("Default", 0.127, 2147483647), cls("Power", 0.3, 0)],
                         "net_colors": None, "netclass_assignments": None,
                         "netclass_patterns": [{"netclass": "Power", "pattern": p} for p in power]},
        "sheets": [[uid("root"), "Root"]],
        "text_variables": {},
    }
    json.dump(pro, open(os.path.join(OUTDIR, NAME + ".kicad_pro"), "w", encoding="utf-8"), indent=2, ensure_ascii=False)


# ---------------------------------------------------------------- pcb (placement; build.sh routes it)
def pcb(netlist):
    import pcbnew as P
    P.KIID.SeedGenerator(3)
    b = P.BOARD()
    nets, padnet = {}, {}
    for seg in open(netlist, encoding="utf-8").read().split("(net (code")[1:]:
        n = re.search(r'\(name "([^"]*)"', seg)[1]
        nets[n] = P.NETINFO_ITEM(b, n)
        b.Add(nets[n])
        for ref, pin in re.findall(r'\(node \(ref "([^"]+)"\) \(pin "([^"]+)"\)', seg):
            padnet[ref, pin] = n
    for ref, lib_id, val, fp, lcsc, _, (x, y, rot) in PARTS:
        lib, name = fp.split(":")
        path = os.path.join(HERE, "..", "mainboard", "mainboard.pretty") if lib == "mainboard" else \
            os.path.join(KICAD, "footprints", lib + ".pretty")
        f = P.FootprintLoad(path, name)
        f.SetReference(ref)
        f.SetValue(val)
        f.SetFPIDAsString(fp)
        f.SetPosition(P.VECTOR2I_MM(x, y))
        f.SetOrientationDegrees(rot)
        f.SetPath(P.KIID_PATH(f"/{uid('sym', ref)}"))
        f.SetSheetfile(NAME + ".kicad_sch")
        f.SetSheetname("Root")
        f.SetField("LCSC", lcsc)
        f.GetFieldByName("LCSC").SetVisible(False)
        f.SetDNP(ref in DNP)
        f.Value().SetVisible(False)
        f.SetExcludedFromBOM(fp.startswith(NOBOM))
        f.SetExcludedFromPosFiles(fp.startswith(NOBOM))
        f.Reference().SetLayer(P.F_Fab)  # small board: refs on fab, JLC places from the CPL file
        f.Reference().SetTextSize(P.VECTOR2I_MM(0.5, 0.5))
        f.Reference().SetTextThickness(P.FromMM(0.08))
        f.Reference().SetPosition(f.GetPosition())
        for item in f.GraphicalItems():
            if item.GetLayer() == P.F_SilkS:
                item.SetLayer(P.F_Fab)
        for pad in f.Pads():
            n = padnet.get((ref, pad.GetNumber()))
            if n:
                pad.SetNet(nets[n])
        b.Add(f)
    if VARIANT == "bridge":  # all GND pads are on F: stitching vias tie the B.Cu pour in (else it is all islands)
        for vx, vy in ((101.2, 101.2), (138.8, 101.2), (101.2, 122.8), (138.8, 122.8), (110.0, 122.8), (130.0, 122.8),
                       (101.2, 108.0), (138.8, 108.0)):
            v = P.PCB_VIA(b)
            v.SetPosition(P.VECTOR2I_MM(vx, vy))
            v.SetWidth(P.FromMM(0.45))
            v.SetDrill(P.FromMM(0.2))
            v.SetNet(nets["GND"])
            b.Add(v)
    s = P.PCB_SHAPE(b, P.SHAPE_T_POLY)
    s.SetPolyPoints([P.VECTOR2I_MM(px, py) for px, py in V["outline"]])
    s.SetLayer(P.Edge_Cuts)
    s.SetWidth(P.FromMM(0.1))
    s.SetFilled(False)
    b.Add(s)
    xs, ys = zip(*V["outline"])
    t = P.PCB_TEXT(b)
    t.SetText(f"openride {VARIANT} v0.1")
    t.SetPosition(P.VECTOR2I_MM((min(xs) + max(xs)) / 2, max(ys) - 0.8))
    t.SetLayer(P.B_Fab)
    t.SetMirrored(True)
    t.SetTextSize(P.VECTOR2I_MM(1.0, 1.0))
    t.SetTextThickness(P.FromMM(0.15))
    b.Add(t)
    ds = b.GetDesignSettings()
    ds.SetBoardThickness(P.FromMM(1.0))
    ds.SetAuxOrigin(P.VECTOR2I_MM(min(xs), max(ys)))  # pick-and-place origin: board lower left
    P.SaveBoard(os.path.join(OUTDIR, NAME + ".kicad_pcb"), b)
    project()


def stitch(b, gnd, step=1.0, spacing=3.0, keep=0.65):
    """GND vias wherever the routed board leaves room (all GND pads are on F, so without them the B pour is all
    islands): grid points `keep` mm clear of every pad, track and via and of the edge, at least `spacing` apart."""
    import pcbnew as P
    boxes = [pd.GetBoundingBox() for fp in b.GetFootprints() for pd in fp.Pads()]
    boxes += [t.GetBoundingBox() for t in b.GetTracks()]
    boxes = [[P.ToMM(v) for v in (x.GetLeft(), x.GetTop(), x.GetRight(), x.GetBottom())] for x in boxes]
    poly = V["outline"]

    def inside(x, y):
        c = False
        for i in range(len(poly)):
            (x0, y0), (x1, y1) = poly[i - 1], poly[i]
            if (y0 > y) != (y1 > y) and x < x0 + (y - y0) * (x1 - x0) / (y1 - y0):
                c = not c
        return c

    def edge(x, y):
        import math
        d = 1e9
        for i in range(len(poly)):
            (ax, ay), (bx, by) = poly[i - 1], poly[i]
            dx, dy = bx - ax, by - ay
            t = max(0, min(1, ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy)))
            d = min(d, math.hypot(x - ax - t * dx, y - ay - t * dy))
        return d
    xs, ys = [p[0] for p in poly], [p[1] for p in poly]
    put = []
    y = min(ys) + 1.0
    while y < max(ys):
        x = min(xs) + 1.0
        while x < max(xs):
            free = inside(x, y) and edge(x, y) > 0.8 and all(
                x < l - keep or x > r + keep or y < t - keep or y > bt + keep for l, t, r, bt in boxes)
            if free and all((x - px) ** 2 + (y - py) ** 2 >= spacing ** 2 for px, py in put):
                put.append((x, y))
            x += step
        y += step
    for x, y in put:
        v = P.PCB_VIA(b)
        v.SetPosition(P.VECTOR2I_MM(x, y))
        v.SetWidth(P.FromMM(0.45))
        v.SetDrill(P.FromMM(0.2))
        v.SetNet(gnd)
        b.Add(v)


def zones():
    """After routing: GND pour on both layers."""
    import pcbnew as P
    path = os.path.join(OUTDIR, NAME + ".kicad_pcb")
    b = P.LoadBoard(path)
    gnd = b.FindNet("GND")
    stitch(b, gnd)
    for layer in (P.F_Cu, P.B_Cu):
        z = P.ZONE(b)
        z.SetLayer(layer)
        z.SetNet(gnd)
        z.SetLocalClearance(P.FromMM(0.2))
        z.SetMinThickness(P.FromMM(0.2))
        z.SetPadConnection(P.ZONE_CONNECTION_FULL)
        z.SetIslandRemovalMode(P.ISLAND_REMOVAL_MODE_ALWAYS)
        o = z.Outline()
        o.NewOutline()
        for x, y in V["outline"]:
            o.Append(P.FromMM(x), P.FromMM(y))
        b.Add(z)
    b.BuildConnectivity()  # island removal needs it, or unconnected pieces stay in the pour
    P.ZONE_FILLER(b).Fill(b.Zones())
    P.SaveBoard(path, b)


if __name__ == "__main__":
    step = sys.argv[2]
    if step == "sch":
        schematic()
        project()
    elif step == "pcb":
        pcb(sys.argv[3])
    elif step == "dsn":  # Freerouting ignores the copper-to-edge rule: a 0.35 mm keep-out band along the outline
        import math
        import pcbnew as P
        b = P.LoadBoard(os.path.join(OUTDIR, NAME + ".kicad_pcb"))
        pts = V["outline"]
        for i in range(len(pts)):
            (ax, ay), (bx, by) = pts[i - 1], pts[i]
            L = math.hypot(bx - ax, by - ay)
            nx, ny = -(by - ay) / L * 0.35, (bx - ax) / L * 0.35
            z = P.ZONE(b)
            ls = P.LSET()
            ls.AddLayer(P.F_Cu)
            ls.AddLayer(P.B_Cu)
            z.SetLayerSet(ls)
            z.SetIsRuleArea(True)
            z.SetDoNotAllowTracks(True)
            z.SetDoNotAllowVias(True)
            z.SetDoNotAllowCopperPour(True)
            z.SetDoNotAllowPads(False)
            z.SetDoNotAllowFootprints(False)
            o = z.Outline()
            o.NewOutline()
            for px, py in ((ax - nx, ay - ny), (bx - nx, by - ny), (bx + nx, by + ny), (ax + nx, ay + ny)):
                o.Append(P.FromMM(px), P.FromMM(py))
            b.Add(z)
        assert P.ExportSpecctraDSN(b, sys.argv[3])
        text = open(sys.argv[3], encoding="utf-8").read()  # Freerouting 1.9 hangs on non-ASCII part values
        open(sys.argv[3], "w", encoding="ascii").write(re.sub(r"[^\x00-\x7f]+", "_", text))
    elif step == "ses":
        import pcbnew
        b = pcbnew.LoadBoard(os.path.join(OUTDIR, NAME + ".kicad_pcb"))
        pcbnew.ImportSpecctraSES(b, sys.argv[3])
        pcbnew.SaveBoard(os.path.join(OUTDIR, NAME + ".kicad_pcb"), b)
    elif step == "zones":
        zones()
