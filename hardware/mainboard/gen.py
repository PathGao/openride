"""Generate the mainboard (SF32LB57-MOD-WF module): hierarchical schematic, footprints, and the first PCB when there is
none yet (after that the board file is source data: sync.py keeps it in line, hardware/README.md).

Run with KiCad's bundled python (build.sh does this). One parts table below is the source for both the
schematic and the PCB: every pin gets a global label, so sheets connect by net name. Routing is paused until
the panel datasheets are in (docs/PROTOTYPE.md §12). Design notes: docs/PROTOTYPE.md §2, §3, §12.
"""
import json, os, re, sys, uuid

HERE = os.path.dirname(os.path.abspath(__file__))
KICAD = os.environ["KICAD_SHARE"]  # .../share/kicad
NAME = "mainboard"
NS = uuid.UUID("2b7e51c3-9a0d-4f61-8c3e-5d4a1f0b7e22")


def uid(*k):
    return str(uuid.uuid5(NS, "/".join(map(str, k))))


SHEETS = [("power", "电源"), ("mcu", "主控"), ("storage", "存储"), ("gnss", "定位"),
          ("sensors", "传感器"), ("ui", "屏座与按键"), ("radio", "ANT+ 与 Wi-Fi"), ("light", "光边与扬声器")]

R0402, C0402, C0603, C0805 = ("Resistor_SMD:R_0402_1005Metric", "Capacitor_SMD:C_0402_1005Metric",
                              "Capacitor_SMD:C_0603_1608Metric", "Capacitor_SMD:C_0805_2012Metric")
# LCSC numbers of JLC basic parts. A fitted part without one gets "待核" in the BOM (BOM.md lists them).
LR = {"0R": "C17168", "22R": "C25092", "33R": "C25105", "100R": "C25076", "1k": "C11702", "4.7k": "C25900",
      "5.1k": "C25905", "10k": "C25744", "15k": "C25756", "100k": "C25741", "390k": "C25782", "1M": "C26083"}
LC = {"100nF": "C1525", "1uF": "C52923", "10nF": "C15195", "4.7uF": "C23733", "10uF": "C19702", "1nF": "C1523",
      "33pF": "C1562", "2.2uF": "C12530", "22uF": "C59461", "10uF 25V": "C15850", "1uF 25V": "C15849"}
# all JLC basic library except 390k (extended, C25782); checked on jlcpcb.com 2026-12-01

NOBOM = ("TestPoint:", "mainboard:Speaker_Pads", "Fiducial:", "mainboard:NPTH",
         "NetTie:")  # bare copper or a hole, nothing to buy
PARTS = []  # dicts: sheet ref sym val fp lcsc nets dnp grp key near release
_n = {}


def add(sheet, prefix, sym, val, fp, lcsc, nets, dnp=False, grp=None, key=None, near=None, release=True):
    """key names a part with a fixed spot on the PCB (FIXED). near = (anchor key, pin, mm, rot): placed that far
    out from the anchor's pin. release=False marks a test-only part the release board leaves out (S5)."""
    _n[prefix] = _n.get(prefix, 0) + 1
    ref = f"{prefix}{_n[prefix]}"
    if not lcsc and not dnp and not fp.startswith(NOBOM):
        lcsc = "待核"
    PARTS.append(dict(sheet=sheet, ref=ref, sym=sym, val=val, fp=fp, lcsc=lcsc, key=key, near=near,
                      nets={str(k): v for k, v in nets.items()}, dnp=dnp, grp=grp or sheet, release=release))
    return ref


def R(sheet, val, a, b, dnp=False, grp=None, fp=R0402, lcsc=None, key=None, near=None, release=True):
    return add(sheet, "R", "Device:R", val, fp, LR.get(val, "") if lcsc is None else lcsc,
               {1: a, 2: b}, dnp, grp, key, near, release)


def C(sheet, val, a, b="GND", dnp=False, grp=None, fp=None, lcsc=None, key=None, near=None):
    fp = fp or (C0805 if val in ("10uF 25V", "2.2uF 50V") else C0603 if val in ("10uF", "22uF") or "25V" in val
                else C0402)
    return add(sheet, "C", "Device:C", val, fp, LC.get(val, "") if lcsc is None else lcsc, {1: a, 2: b}, dnp, grp,
               key, near)


def TP(sheet, net, grp="tp", fp="TestPoint:TestPoint_Pad_D1.0mm", key=None, label=None):
    return add(sheet, "TP", "Connector:TestPoint", label or net, fp, "", {1: net}, grp=grp, key=key)


# 0R straps: each group picks one option; DEFAULT is what gets fitted.
STRAPS = {}


def strap(group, option, sheet, a, b, grp=None, key=None, fp=R0402, release=True, val="0R"):
    r = R(sheet, val, a, b, grp=grp, key=key, fp=fp, release=release)
    STRAPS.setdefault(group, {}).setdefault(option, set()).add(r)
    return r


# ================================================================ mcu (主控模组)
S = "mcu"
# SiFli SF32LB57-MOD-WF (user 2026-12-01): SF32LB57GYD7N6 + 16 MB NOR + AIC8800 Wi-Fi (SDIO on PA00-PA05 inside),
# 48/40 MHz crystals, the BLE/Wi-Fi RF switch and an IPEX; 72 castellated pads, 24.0 x 22.5 mm. Land pattern and pin
# names: sf32lb57_mod.json, extracted from SiFli's devkit project by sf32lb57_mod.py (checked against the Wiki table).
MOD = json.load(open(os.path.join(HERE, "sf32lb57_mod.json"), encoding="utf-8"))
# PROTOTYPE §3.1, the table firmware reads: PA -> net. place.py's pin assignment (T2) writes pinmap.json inside the
# limits in pins.py (fixed IO MUX functions, boot straps, GPADC, wake-up, reset pulls); check_docs.py keeps §3.1 in
# step. PA00/PA01 carry the Wi-Fi SDIO D2/D3 inside the module: boot straps and test pads only.
PA = {int(k): v for k, v in json.load(open(os.path.join(HERE, "pinmap.json"), encoding="utf-8")).items()}
MOD_FLASH = range(12, 18)  # PA12-PA17 run to the module's own NOR: pads left open (Wiki: 开发板 NC)
MOD_OTHER = {"GND": "GND", "3.3V": "+3V3", "VBATS": "VBATS", "DAC1N": "AUD_N", "DAC1P": "AUD_P",
             "WF-UART-TXD": "WIFI_DBG_TX", "WF-UART-RXD": "WIFI_DBG_RX", "HST_WAK_WF": "WIFI_WAKE",
             "WF_3V3": "+3V3_WIFI", "WF-PWRKEY": "WIFI_PWRKEY", "2.4G-RFSW": "RF_SW", "ANT": None}


def mod_pa(name):
    m = re.search(r"PA(\d\d)", name)
    return int(m[1]) if m else None


PA_PIN = {mod_pa(n): int(p) for p, n in MOD["pins"].items() if mod_pa(n) is not None}
MCU_NETS = {int(p): (None if mod_pa(n) in MOD_FLASH else PA[mod_pa(n)]) if mod_pa(n) is not None else MOD_OTHER[n]
            for p, n in MOD["pins"].items()}
add(S, "U", "mainboard:SF32LB57-MOD", "SF32LB57-MOD-WF（16 MB PSRAM 料号待思澈确认）", "mainboard:SF32LB57-MOD_LCC72",
    "", MCU_NETS, grp="mcu", key="mcu")
# supply pins: one 3V3 pin feeds the whole module, WF_3V3 the AIC8800 (its switch is on the power sheet)
C(S, "10uF", "+3V3", grp="mcu", near=("mcu", "22", 2.6, None))
C(S, "100nF", "+3V3", grp="mcu", near=("mcu", "22", 1.8, None))
C(S, "100nF", "+3V3_WIFI", grp="mcu", near=("mcu", "53", 1.8, None))
R(S, "0R", "BAT", "VBATS", dnp=True, grp="mcu")  # VBATS (0-4.5 V ADC) only for comparison with the gauge
# 32.768 kHz: HW57 2.3.1 asks for it, the module has none inside (devkit runs on RC10K and uses PA22/23 as I2C).
# CL 7 pF needs no load caps (firmware sets PMUC LXT_CR CAP_SEL = 0).
add(S, "Y", "Device:Crystal", "32.768kHz 7pF Q13FC13500002", "Crystal:Crystal_SMD_3215-2Pin_3.2x1.5mm",
    "C48615", {1: "XTAL32K_XI", 2: "XTAL32K_XO"}, grp="mcu", key="x32")
# board revision on a GPADC pin: HW_ID = 3.3 V x R2 / (1M + R2); this board 390k = 0.93 V (PROTOTYPE 12.3)
R(S, "1M", "+3V3", "HW_ID", grp="mcu")
R(S, "390k", "HW_ID", "GND", grp="mcu")
C(S, "100nF", "HW_ID", grp="mcu")
# debug: five spring-pin pads at the bottom end. Pad 1 is a reference for the adapter (1k); RX takes 4.7k so an
# idle USB-UART TX cannot power the 3V3 rail. BOOT (PA00) and SWD_SEL (PA01) pads beside them, each with an unfitted
# pull-up (HW57 checklist): BOOT high at reset = download mode, SWD_SEL high = SWD on PA18/19 (HW57 table 2-9-2;
# the default SWD pins PA43/44 carry the screen bus here). Both have internal pull-downs.
DBG = {1: "DBG_VREF", 2: "GND", 3: "DBG_RX_PAD", 4: "DBG_TXD", 5: "DBG_RST"}
for pin, net in DBG.items():
    TP(S, net, grp="dbg", fp="TestPoint:TestPoint_Pad_D1.5mm", key=f"dbg{pin}", label=f"DBG{pin} {net}")
R(S, "1k", "DBG_VREF", "+3V3", grp="dbg")
R(S, "4.7k", "DBG_RX_PAD", "DBG_RXD", grp="dbg")
TP(S, "BOOT", grp="dbg", key="tpboot", label="BOOT PA00")
TP(S, "SWD_SEL", grp="dbg", key="tppa01", label="SWD PA01")
TP(S, "+3V3", grp="dbg", key="tp3v3", label="3V3")
R(S, "10k", "BOOT", "+3V3", dnp=True, grp="dbg")
R(S, "10k", "SWD_SEL", "+3V3", dnp=True, grp="dbg")

# TCA9535 (I2C 0x20, A0-A2 low) for the slow control lines only: the module's 45 free GPIOs are all used (PROTOTYPE 3.1).
# Power-up = all inputs, so every output has the pull that gives its safe state. Lines into a switched-off part
# (sensor hub reset, GNSS reset) are only driven low or left as inputs, never high (back-feed). INT shares the
# open-drain SYS_INT with the charger and the gauge. Unused ports get 10k to ground (SCPS201F table 4-1 note 1).
# PW pin order: TI SCPS201F figure 4-1.
TCA = {"P00": "WIFI_PWRKEY", "P01": "WIFI_WAKE", "P02": "RF_SW", "P03": "ANT_nRST", "P04": "KEY5",
       "P05": "TCA_P05", "P06": "GNSS_RST", "P07": "AMP_EN", "P10": "LED_DRV_EN", "P11": "TP_RST", "P12": "LCD_RST",
       "P13": "SD_PWR_EN", "P14": "TCA_P14", "P15": "BB_MODE", "P16": "TCA_P16", "P17": "TCA_P17", "INT": "SYS_INT",
       "A0": "GND", "A1": "GND", "A2": "GND", "GND": "GND", "VCC": "+3V3", "SCL": "I2C_SCL", "SDA": "I2C_SDA"}
TCA_PIN = {"INT": 1, "A1": 2, "A2": 3, **{f"P0{i}": 4 + i for i in range(8)}, "GND": 12,
           **{f"P1{i}": 13 + i for i in range(8)}, "A0": 21, "SCL": 22, "SDA": 23, "VCC": 24}
add(S, "U", "mainboard:TCA9535", "TCA9535PWR", "Package_SO:TSSOP-24_4.4x7.8mm_P0.65mm", "C130204",
    {p: TCA[n] for n, p in TCA_PIN.items()}, grp="tca", key="tca")
C(S, "100nF", "+3V3", grp="tca", near=("tca", "24", 1.2, None))
for n in ("TCA_P05", "TCA_P14", "TCA_P16", "TCA_P17"):
    R(S, "10k", n, "GND", grp="tca")
R(S, "10k", "BB_MODE", "GND", grp="tca")       # TPS63802 power-save until firmware asks for PWM (pi F14)
R(S, "100k", "RF_SW", "+3V3", grp="tca")       # high = antenna to the 57X BLE radio (Wiki pin 56), BLE works from reset
R(S, "100k", "WIFI_PWRKEY", "GND", grp="tca")  # devkit default 0 V (AW9523B table)
R(S, "100k", "WIFI_WAKE", "GND", grp="tca")
R(S, "100k", "TP_RST", "GND", grp="tca")       # touch (reserved) held in reset
R(S, "10k", "SYS_INT", "+3V3", grp="tca")      # charger nINT, gauge GPOUT, TCA9535 INT: all open drain

# ================================================================ power (电源)
S = "power"
USB = {"A1": "GND", "B1": "GND", "A12": "GND", "B12": "GND", "A4": "VBUS", "B4": "VBUS", "A9": "VBUS",
       "B9": "VBUS", "A5": "CC1", "B5": "CC2", "A6": "USB_P", "B6": "USB_P", "A7": "USB_N",
       "B7": "USB_N", "A8": None, "B8": None, "S1": "GND"}
add(S, "J", "mainboard:USB_C_16P", "TYPEC-315DSL-ACP16X7", "Connector_USB:USB_C_Receptacle_HRO_TYPE-C-31-M-12",
    "C2909604", USB, grp="usb", key="usb")
add(S, "D", "Device:D_TVS", "SMF12A", "Diode_SMD:D_SMF", "C123800", {1: "VBUS", 2: "GND"}, grp="usb", key="tvs")
add(S, "U", "mainboard:USBLC6-2SC6", "USBLC6-2SC6", "Package_TO_SOT_SMD:SOT-23-6", "C7519",
    {1: "USB_P", 6: "USB_P", 3: "USB_N", 4: "USB_N", 2: "GND", 5: "+3V3"}, grp="usb", key="esd")
R(S, "22R", "USB_P", "USB_DP", grp="usb", near=("mcu", "60", 4.6, 0))  # series R at the chip (HW57 2.8.6)
R(S, "22R", "USB_N", "USB_DM", grp="usb", near=("mcu", "59", 4.6, 0))
R(S, "5.1k", "CC1", "GND", grp="usb", near=("usb", "A5", 2.0, None))
R(S, "5.1k", "CC2", "GND", grp="usb", near=("usb", "B5", 2.0, None))

# charger SGM41511 (SG Micro, I2C 0x6B, JEITA on TS, nQON for ship mode; pin table: SGM41511 datasheet). Replaces
# TI BQ25622E (D3, user 2026-12-01). Values from its typical application; TS divider for a 103AT 待核.
add(S, "U", "mainboard:SGM41511", "SGM41511YTQF24G/TR", "Package_DFN_QFN:QFN-24-1EP_4x4mm_P0.5mm_EP2.7x2.7mm", "C699848",
    {1: "VBUS", 2: "CHG_PSEL", 3: None, 4: None, 5: "I2C_SCL", 6: "I2C_SDA", 7: "SYS_INT", 8: None, 9: "CHG_CE",
     10: None, 11: "TS", 12: "QON", 13: "BAT", 14: "BAT", 15: "VSYS", 16: "VSYS", 17: "GND", 18: "GND",
     19: "CHG_SW", 20: "CHG_SW", 21: "CHG_BTST", 22: "CHG_REGN", 23: "PMID", 24: "VBUS", 25: "GND"},
    grp="chg", key="chg")
add(S, "L", "Device:L", "1uH DFE322512F-1R0M", "Inductor_SMD:L_1210_3225Metric", "C3224227",
    {1: "CHG_SW", 2: "VSYS"}, grp="chg", near=("chg", "19", 2.8, None))
C(S, "47nF", "CHG_BTST", "CHG_SW", grp="chg", near=("chg", "21", 1.2, None))
C(S, "4.7uF 25V", "CHG_REGN", grp="chg", near=("chg", "22", 1.5, None))
C(S, "1uF 25V", "VBUS", grp="chg", near=("chg", "24", 1.5, None))
C(S, "10uF 25V", "PMID", grp="chg", near=("chg", "23", 1.8, None))
C(S, "10uF", "VSYS", grp="chg", near=("chg", "15", 1.6, None))
C(S, "10uF", "VSYS", grp="chg", near=("chg", "16", 2.6, None))
C(S, "10uF", "BAT", grp="chg", near=("chg", "13", 1.6, None))
R(S, "10k", "CHG_PSEL", "CHG_REGN", grp="chg")    # PSEL high: 500 mA until firmware sets IINDPM
R(S, "100k", "CHG_CE", "GND", grp="chg")          # charging allowed; firmware stops it by register
R(S, "5.23k", "CHG_REGN", "TS", grp="chg")        # TS biased from REGN (datasheet TS pin); 103AT values 待核
R(S, "30.1k", "TS", "GND", grp="chg")

# battery: pack with its own protection board (S2, user 2026-12-01; BOM states the pack requirements). 2-pin pack +
# 2-pin NTC lead, or a 3-pin pack with NTC. Pin 1 = + (silk).
add(S, "J", "Connector_Generic:Conn_01x02", "BAT PH 2P", "Connector_JST:JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal",
    "C2763693", {1: "BATP", 2: "GND"}, grp="bat", key="bat2")
add(S, "J", "Connector_Generic:Conn_01x03", "BAT PH 3P (NTC)", "Connector_JST:JST_PH_S3B-PH-SM4-TB_1x03-1MP_P2.00mm_Horizontal",
    "", {1: "BATP", 2: "TS", 3: "GND"}, dnp=True, grp="bat", key="bat3")
add(S, "J", "Connector_Generic:Conn_01x02", "NTC PH 2P", "Connector_JST:JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal",
    "C2763693", {1: "TS", 2: "GND"}, grp="bat", key="ntc")
add(S, "D", "Device:D_TVS", "TVS 5V 单向（留位不贴）", "Diode_SMD:D_SOD-323", "", {1: "BATP", 2: "GND"}, dnp=True,
    grp="bat", near=("bat2", "1", 2.5, None))

# gauge BQ27220 (I2C 0x55), Kelvin taps through net ties (BQ27220 SLUSCB7A p15)
add(S, "R", "Device:R", "10mR 1% WSL0805", "Resistor_SMD:R_0805_2012Metric", "C844478",
    {1: "BATP", 2: "BAT"}, grp="gauge", key="shunt")
NETTIE = "NetTie:NetTie-2_SMD_Pad0.5mm"
TIES = {}  # net tie ref -> (part key, pad) it sits on
for k, (sense, power, at) in {"srp": ("FG_SRP", "BATP", ("shunt", "1")), "srn": ("FG_SRN", "BAT", ("shunt", "2")),
                              "fgbat": ("FG_BAT", "BATP", ("bat2", "1"))}.items():
    TIES[add(S, "NT", "Device:NetTie_2", "NetTie", NETTIE, "", {1: power, 2: sense}, grp="gauge", key=k)] = at
add(S, "U", "mainboard:BQ27220", "BQ27220YZFR", "Package_BGA:BGA-9_1.6x1.6mm_Layout3x3_P0.5mm", "C528617",
    {"A1": "SYS_INT", "A2": "I2C_SDA", "A3": "I2C_SCL", "B1": "FG_BIN", "B2": "GND", "B3": "FG_VDD",
     "C1": "FG_SRP", "C2": "FG_SRN", "C3": "FG_BAT"}, grp="gauge", key="gauge")
C(S, "2.2uF", "FG_VDD", grp="gauge", near=("gauge", "B3", 1.2, None))
C(S, "1uF", "FG_BAT", grp="gauge", near=("gauge", "C3", 1.2, None))
R(S, "10k", "FG_BIN", "GND", grp="gauge")

# 3.3 V buck-boost TPS63802 (SLVSEU9D 12.1). MODE on TCA9535 P15: power save by default, forced PWM if GNSS C/N0
# shows PFM ripple (pi F14). Output reaches +3V3 through an 0805 0R, the first cut for bring-up.
add(S, "U", "mainboard:TPS63802", "TPS63802DLAR", "mainboard:TI_DLA0010A_VSON-HR-10", "C2845237",
    {1: "BB_EN", 2: "BB_MODE", 3: "GND", 4: "BB_FB", 5: None, 6: "BB_OUT", 7: "BB_L2", 8: "GND", 9: "BB_L1",
     10: "VSYS"}, grp="bb", key="bb")
add(S, "L", "Device:L", "0.47uH DFE252012F-R47M", "Inductor_SMD:L_1008_2520Metric", "C703140",
    {1: "BB_L1", 2: "BB_L2"}, grp="bb", near=("bb", "8", 2.4, 90))
C(S, "10uF 25V", "VSYS", grp="bb", near=("bb", "10", 1.6, None))
C(S, "22uF", "BB_OUT", grp="bb", near=("bb", "6", 1.6, None))
C(S, "22uF", "BB_OUT", grp="bb", near=("bb", "6", 2.8, None))
R(S, "510k", "BB_OUT", "BB_FB", grp="bb", near=("bb", "4", 1.2, None))          # 0.5 V x (1 + 510/91) = 3.30 V
R(S, "91k", "BB_FB", "GND", grp="bb", near=("bb", "4", 2.2, None))
R(S, "100k", "VSYS", "BB_EN", grp="bb", near=("bb", "1", 1.4, None))
R(S, "0R", "BB_OUT", "+3V3", grp="bb", fp="Resistor_SMD:R_0805_2012Metric", near=("bb", "6", 4.0, None))
add(S, "D", "Device:D_Schottky", "BAT54WS", "Diode_SMD:D_SOD-323", "C168799", {1: "DBG_RST", 2: "BB_EN"}, grp="bb")

# power key: pressed pulls QON low (ship-mode exit) and, through a P-MOS, drives the active-high PA34 (HW57
# 2.8.1.1). All keys are side-push switches on the board edge; TVS at each switch, 1k series to the MCU.
SIDE_KEY, SIDE_KEY_FP = "侧按开关 EVQP7C 类（待选型）", "Button_Switch_SMD:SW_SPST_EVQP7C"
KEY_TVS = ("ESD 5V 单向低容（待选型）", "Diode_SMD:D_SOD-523")
add(S, "SW", "Switch:SW_Push", SIDE_KEY, SIDE_KEY_FP, "", {1: "PWRKEY_N", 2: "GND"}, grp="k1", key="k1")
add(S, "D", "Device:D_TVS", *KEY_TVS, "", {1: "PWRKEY_N", 2: "GND"}, grp="k1", near=("k1", "1", 2.0, None))
C(S, "10nF", "PWRKEY_N", grp="k1", near=("k1", "1", 3.2, None))
R(S, "1M", "+3V3", "PWRKEY_N", grp="k1")
add(S, "D", "Device:D_Schottky", "BAT54WS", "Diode_SMD:D_SOD-323", "C168799", {1: "PWRKEY_N", 2: "QON"}, grp="k1")
add(S, "Q", "Transistor_FET:Q_PMOS_GSD", "AO3401A", "Package_TO_SOT_SMD:SOT-23", "C15127",
    {1: "PWRKEY_N", 2: "+3V3", 3: "PWR_KEY"}, grp="k1")
R(S, "10k", "PWR_KEY", "GND", grp="k1")  # HW57 4.7.1 #3: 10k on PA34

# load switches, off at power-up by their pull-downs: SD NAND (SY6280, EN on TCA9535 P13); GNSS, sensor hub and the
# module's Wi-Fi supply WF_3V3 (TPS22917, CT 1 nF limits inrush, pi T1), each enable straight from a PA (R1)
add(S, "U", "mainboard:SY6280", "SY6280AAAC", "Package_TO_SOT_SMD:SOT-23-5", "C207620",
    {1: "+3V3_SD", 2: "GND", 3: "SD_ISET", 4: "SD_PWR_EN", 5: "+3V3"}, grp="sdsw", key="sdsw")
R(S, "15k", "SD_ISET", "GND", grp="sdsw", near=("sdsw", "3", 1.2, None))   # ILIM = 6800 / 15k = 0.45 A
R(S, "100k", "SD_PWR_EN", "GND", grp="sdsw")
C(S, "1uF", "+3V3", grp="sdsw", near=("sdsw", "5", 1.2, None))
C(S, "4.7uF", "+3V3_SD", grp="sdsw", near=("sdsw", "1", 1.2, None))
for en, out, k in (("GNSS_EN", "+3V3_GNSS", "gsw"), ("ANT_PWR_EN", "+3V3_ANT", "asw"),
                   ("WIFI_PWR_EN", "+3V3_WIFI", "wsw")):
    add(S, "U", "mainboard:TPS22917", "TPS22917DBVR", "Package_TO_SOT_SMD:SOT-23-6", "C2681320",
        {1: "+3V3", 2: "GND", 3: en, 4: f"{k.upper()}_CT", 5: out, 6: out}, grp=k, key=k)
    C(S, "1nF", f"{k.upper()}_CT", "+3V3", grp=k, near=(k, "4", 1.2, None))
    R(S, "100k", en, "GND", grp=k)
    C(S, "1uF", "+3V3", grp=k, near=(k, "1", 1.2, None))
    C(S, "10uF", out, grp=k, near=(k, "5", 1.4, None))

# ================================================================ storage (存储)
S = "storage"
# Boot is the module's 16 MB NOR (MPI3, PA12-PA17 inside the module); the SD NAND is the data disk only, on SD1
# (PA06-PA11, IO MUX function 2, DS5702 table 5-2; the Wi-Fi has SD2). 33R series at the module on all six lines
# (HW57 2.8.5: 27-33 ohm); 16 MHz needs no external pull-ups.
add(S, "U", "mainboard:SD_NAND", "SD NAND 8GB（未选型）", "mainboard:SD_NAND_LGA-8_6x8mm", "",
    {1: "SDN_D2", 2: "SDN_D3", 3: "SDN_CMD", 4: "+3V3_SD", 5: "SDN_CLK", 6: "GND", 7: "SDN_D0", 8: "SDN_D1"},
    grp="sd", key="sdn")
for s in ("D0", "D1", "D2", "D3", "CMD", "CLK"):
    R(S, "33R", f"SD_{s}", f"SDN_{s}", grp="sd", near=("mcu", str(PA_PIN[next(k for k, v in PA.items() if v == f'SD_{s}')]), 2.4, None))
C(S, "100nF", "+3V3_SD", grp="sd", near=("sdn", "4", 1.2, None))
C(S, "10uF", "+3V3_SD", grp="sd", near=("sdn", "4", 2.4, None))

# ================================================================ gnss (定位)
S = "gnss"
# LC29H(AA): pins per Quectel LC29H Hardware Design V1.3 (figure 4, table 6); pad geometry still the third-party
# footprint (U2). RESET_N has an internal pull-up to V_BCKP: not driven any more, test pad only; the MCU power-cycles
# VCC instead (V_BCKP stays up, so it is a hot start, R1).
add(S, "U", "mainboard:LC29H", "LC29H(AA)", "mainboard:Quectel_LC29H_LCC-24", "",
    {1: None, 2: None, 3: "GNSS_PPS_2V8", 4: None, 5: None, 6: None, 7: "GNSS_2V8", 8: "GNSS_RST", 9: None,
     10: "GND", 11: "GNSS_RF", 12: "GND", 13: "GND", 14: None, 15: None, 16: None, 17: None, 18: None,
     19: None, 20: "GNSS_TX_2V8", 21: "GNSS_RX_2V8", 22: "GNSS_BCKP", 23: "GNSS_VCC", 24: "GND"}, grp="gnss",
    key="gnss")
add(S, "FB", "Device:FerriteBead_Small", "0R（可换磁珠）", "Resistor_SMD:R_0603_1608Metric", "", {1: "+3V3_GNSS", 2: "GNSS_VCC"},
    grp="gnss", near=("gnss", "23", 4.6, None))
for v, d in (("33pF", 1.1), ("100nF", 2.0), ("10uF", 3.2)):
    C(S, v, "GNSS_VCC", grp="gnss", near=("gnss", "23", d, None))
add(S, "D", "Device:D_Schottky", "B5819W", "Diode_SMD:D_SOD-123", "C8598", {1: "GNSS_BCKP", 2: "+3V3"}, grp="gnss")
for v, d in (("33pF", 1.1), ("100nF", 2.0), ("10uF", 3.2)):
    C(S, v, "GNSS_BCKP", grp="gnss", near=("gnss", "22", d, None))
C(S, "100nF", "GNSS_2V8", grp="gnss", near=("gnss", "7", 1.4, None))
# UART and 1PPS through SN74LVC1T45 (A = 3.3 V, B = LC29H VDD_EXT 2.8 V): LC29H VOH min 2.1 V < SF32 VIH,
# inputs max 3.08 V. VDD_EXT off -> both sides Hi-Z. 0R between the RX shifter and the module for a PC (dft F12).
LS = "mainboard:SN74LVC1T45"
for a, b, d in (("GNSS_RXD", "GNSS_RX_LS", "+3V3"), ("GNSS_TXD", "GNSS_TX_2V8", "GND"),
                ("GNSS_PPS", "GNSS_PPS_2V8", "GND")):
    u = add(S, "U", LS, "SN74LVC1T45DBVR", "Package_TO_SOT_SMD:SOT-23-6", "C7843",
            {1: "+3V3", 2: "GND", 3: a, 4: b, 5: d, 6: "GNSS_2V8"}, grp="gnss", key=f"ls_{a}")
    C(S, "100nF", "+3V3", grp="gnss", near=(f"ls_{a}", "1", 1.2, None))
R(S, "0R", "GNSS_RX_LS", "GNSS_RX_2V8", grp="gnss", release=False)
# antenna: one patch footprint with two feed pins (18x18 for the 2.8-inch case, 25x25 for the 3.5-inch case, same
# centre), or U.FL for tests -> SAW (B39162B8389P810, L1 + L5, fitted; 0R bypass for A/B) -> pi -> RF_IN
add(S, "AE", "mainboard:GNSS_Patch_2Feed", "双频陶瓷贴片 18×18 或 25×25（未选型）", "mainboard:GNSS_Patch_25x25_2Feed", "",
    {"F18": "GNSS_FEED18", "F25": "GNSS_FEED25"}, grp="patch", key="patch")
add(S, "J", "Connector:Conn_Coaxial", "U.FL GNSS", "Connector_Coaxial:U.FL_Hirose_U.FL-R-SMT-1_Vertical", "C5299419",
    {1: "GNSS_UFL", 2: "GND"}, grp="gnssrf", key="gufl", release=False)
strap("GNSS 天线", "贴片 18×18（2.8 寸壳）", S, "GNSS_FEED18", "GNSS_M", grp="gnssrf", key="gsel18")
strap("GNSS 天线", "贴片 25×25（3.5 寸壳）", S, "GNSS_FEED25", "GNSS_M", grp="gnssrf", key="gsel25")
strap("GNSS 天线", "U.FL", S, "GNSS_UFL", "GNSS_M", grp="gnssrf", key="gselufl", release=False)
add(S, "U", "mainboard:SAW_GNSS", "B39162B8389P810（封装待核）", "mainboard:SAW_GNSS_placeholder_1.4x1.1", "",
    {"IN": "GNSS_M", "OUT": "GNSS_F", "GND": "GND"}, grp="gnssrf", key="saw")
R(S, "0R", "GNSS_M", "GNSS_F", dnp=True, grp="gnssrf", key="sawbyp", release=False)  # SAW bypass, C/N0 comparison
C(S, "DNP", "GNSS_F", dnp=True, grp="gnssrf", lcsc="", key="gc1")
add(S, "L", "Device:L", "0R 待调", "Inductor_SMD:L_0402_1005Metric", "C17168", {1: "GNSS_F", 2: "GNSS_RF"},
    grp="gnssrf", key="gl")
C(S, "DNP", "GNSS_RF", dnp=True, grp="gnssrf", lcsc="", key="gc2")
add(S, "D", "Device:D_TVS", "ESD ≤0.6pF（留位不贴）", "Diode_SMD:D_0402_1005Metric", "", {1: "GNSS_RF", 2: "GND"},
    dnp=True, grp="gnssrf", key="gesd")

# ================================================================ sensors (传感器)
S = "sensors"
R(S, "0R", "+3V3", "+3V3_SENS", grp="sens", release=False)  # bring-up cut (dft F10)
add(S, "U", "mainboard:LSM6DSV16X", "LSM6DSV16X", "Package_LGA:LGA-14_3x2.5mm_P0.5mm_LayoutBorder3x4y", "C5267406",
    {1: "GND", 2: "GND", 3: "GND", 4: "IMU_INT1", 5: "+3V3_SENS", 6: "GND", 7: "GND", 8: "+3V3_SENS", 9: None,
     10: None, 11: None, 12: "+3V3_SENS", 13: "I2C_SCL", 14: "I2C_SDA"}, grp="sens", key="imu")
C(S, "100nF", "+3V3_SENS", grp="sens", near=("imu", "8", 1.2, None))
C(S, "100nF", "+3V3_SENS", grp="sens", near=("imu", "5", 1.2, None))
add(S, "U", "mainboard:BMP581", "BMP581", "Package_LGA:ST_HLGA-10_2x2mm_P0.5mm_LayoutBorder3x2y", "C5362283",
    {1: "+3V3_SENS", 2: "I2C_SCL", 3: "GND", 4: "I2C_SDA", 5: "GND", 6: "+3V3_SENS", 7: "GND", 8: "GND", 9: "GND",
     10: "+3V3_SENS"}, grp="sens", key="baro")
C(S, "100nF", "+3V3_SENS", grp="sens", near=("baro", "10", 1.2, None))
C(S, "100nF", "+3V3_SENS", grp="sens", near=("baro", "1", 1.2, None))
add(S, "U", "mainboard:MMC5603NJ", "MMC5603NJ", "mainboard:WLP-4_0.8x0.8mm_P0.4mm", "C404328",
    {"A1": "GND", "A2": "I2C_SCL", "B1": "+3V3_SENS", "B2": "I2C_SDA"}, dnp=True, grp="sens")
C(S, "2.2uF", "+3V3_SENS", dnp=True, grp="sens")
R(S, "4.7k", "I2C_SCL", "+3V3", grp="sens")
R(S, "4.7k", "I2C_SDA", "+3V3", grp="sens")

# ================================================================ ui (屏座与按键)
S = "ui"
# Universal screen socket (PROTOTYPE 3.4): Hirose DF12 40-pin receptacle, 0.5 mm, 3.0 mm mated height. Each panel
# has its own adapter board (hardware/adapter/), the devkit has a bridge board (hardware/devkit-bridge/). SOCKET is
# the shared definition: 16-bit 8080 bus (8-bit and SPI by adapter straps), controls, backlight supply (VSYS) and
# PWM, panel ID (adapter pull-down), touch I2C + reset (reserved), ambient light sensor on the same I2C, speaker
# lines and K4 for the 3.5-inch adapter. Row 1 = pins 1-20, row 2 = 21-40.
SOCKET = {1: "GND", **{2 + i: f"P_D{i}" for i in range(8)}, 10: "GND", **{11 + i: f"P_D{8 + i}" for i in range(8)},
          19: "GND", 20: "P_WR", 21: "GND", 22: "P_CS", 23: "P_DC", 24: "LCD_TE", 25: "LCD_RST", 26: "GND",
          27: "BL_PWM", 28: "LCD_ID", 29: "TP_INT", 30: "I2C_SCL", 31: "I2C_SDA", 32: "GND", 33: "SPK_P",
          34: "SPK_N", 35: "TP_RST", 36: "+3V3", 37: "+3V3", 38: "LCD_VSYS", 39: "LCD_VSYS", 40: "GND"}
# This board drives the bus 8 bits wide (PROTOTYPE 3.4: the module leaves 45 GPIOs, 16 bits do not fit); the upper
# byte is tied low at the socket so a panel strapped for 8 bits sees its unused DB pins grounded.
UPPER = {f"P_D{8 + i}" for i in range(8)}
# Pin 29 keeps its SOCKET name TP_INT (a28 and the bridge use it as is), but neither panel has touch: on this board it
# is K4's switch net. The 3.5-inch long case puts K4 on the a35 tail (its switch shorts pin 29 to ground), so a press
# there is a press of this board's K4 (pull-up, 1k, ESD and wake pin below). This board's K4 stays fitted; in the long
# case nothing reaches it.
ON_BOARD = {**{n: "GND" for n in UPPER}, "TP_INT": "KEY4_SW"}
add(S, "J", "mainboard:Screen_Socket_40P", "DF12(3.0)-40DS-0.5V（屏座）",
    "Connector_Hirose:Hirose_DF12_DF12C3.0-40DS-0.5V_2x20_P0.50mm_Vertical", "C506670",
    {k: ON_BOARD.get(v, v) for k, v in SOCKET.items()}, grp="lcdj", key="lcd")
# 33R source termination at the module on the 8 data lines and the three strobes (si F6); one value (S4)
BUS = [f"D{i}" for i in range(8)] + ["WR", "CS", "DC"]
for s in BUS:
    pa = next(k for k, v in PA.items() if v == f"LCD_{s}")
    R(S, "33R", f"LCD_{s}", f"P_{s}", grp="lcd", near=("mcu", str(PA_PIN[pa]), 2.4, None))
R(S, "10k", "LCD_CS", "+3V3", grp="lcdj")
R(S, "100k", "LCD_RST", "GND", grp="lcdj")             # TCA9535 P12: panel held in reset until firmware lets go
C(S, "10nF", "LCD_RST", grp="lcdj")                    # reset filter at the socket (emc F19)
R(S, "100k", "BL_PWM", "GND", grp="lcdj")             # backlight off until firmware drives it
R(S, "1M", "+3V3", "LCD_ID", grp="lcdj")              # adapter pulls down: 2.8-inch 100k, 3.5-inch 220k
C(S, "100nF", "LCD_ID", grp="lcdj")
R(S, "0R", "VSYS", "LCD_VSYS", grp="lcdj", fp="Resistor_SMD:R_0603_1608Metric", release=False)  # backlight cut
C(S, "10uF", "+3V3", grp="lcdj")
C(S, "100nF", "+3V3", grp="lcdj")
C(S, "10uF", "LCD_VSYS", grp="lcdj")
for k in (2, 3, 4, 5):
    add(S, "SW", "Switch:SW_Push", SIDE_KEY, SIDE_KEY_FP, "", {1: f"KEY{k}_SW", 2: "GND"}, grp=f"k{k}", key=f"k{k}")
    add(S, "D", "Device:D_TVS", *KEY_TVS, "", {1: f"KEY{k}_SW", 2: "GND"}, grp=f"k{k}", near=(f"k{k}", "1", 2.0, None))
    R(S, "1k", f"KEY{k}_SW", f"KEY{k}", grp=f"k{k}", near=(f"k{k}", "1", 3.4, None))
    R(S, "100k", f"KEY{k}", "+3V3", grp=f"k{k}")
# window for the 2.8-inch adapter's ambient light sensor, which looks through the board at the chin (S3): on the body
# centre line above K4, so the enclosure's light rod runs straight to the front (enclosure params ALS_ROD)
add(S, "H", "Mechanical:MountingHole", "环境光窗孔 2.0", "mainboard:NPTH_2.0mm", "", {}, grp="hole", key="alshole")

# ================================================================ radio (ANT+ 与 Wi-Fi)
S = "radio"
# Sensor hub: EByte E73-2G4M54LP(10) (nRF54L10, 40-pad LGA, 32.768 kHz crystal inside; the (15) is pin for pin,
# docs/SENSOR-HUB.md). UART 1 Mbaud with RTS/CTS on the pin matrix, hub side on the nRF54L uart20 pins of SENSOR-HUB
# 6.4 (P1.04 TX, P1.05 RX, P1.06 RTS, P1.07 CTS). Power from its own load switch (enable straight from a PA, R1: a
# hung hub is power-cycled before the expander is even set up); nRESET on TCA9535 P03 for a reset without a power
# cycle, pulled up to the switched rail and only driven low. Testability kept (dft F9): 0R on every UART line and
# in the supply. First flash over SWD: SWDIO, SWCLK, GND, VDD as one row of pads (SENSOR-HUB 7.1).
ANT_UART = {"ANT_TXD": "ANT_M_RXD", "ANT_RXD": "ANT_M_TXD", "ANT_CTS": "ANT_M_RTS", "ANT_RTS": "ANT_M_CTS"}
for mcu_net, mod_net in ANT_UART.items():
    R(S, "0R", mcu_net, mod_net, grp="ant", release=False)
R(S, "0R", "+3V3_ANT", "ANT_VCC", grp="ant", fp="Resistor_SMD:R_0603_1608Metric", release=False)
E73_PINS = {1: "P1.09", 2: "P1.10", 3: "P1.11", 4: "P1.12", 5: "P1.13", 6: "P1.14", 7: "P1.04", 8: "P1.02",
            9: "VDD", 10: "GND", 11: "SWCLK", 12: "SWDIO", 13: "P1.03", 14: "P1.06", 15: "P1.05", 16: "P1.07",
            17: "P1.08", 18: "P2.00", 19: "nRESET", 20: "P2.01", 21: "P2.02", 22: "P2.03", 23: "P2.06", 24: "P2.08",
            25: "P2.10", 26: "P0.01", 27: "P2.04", 28: "P2.05", 29: "P0.00", 30: "GND", 31: "GND", 32: "P0.02",
            33: "P0.04", 34: "P0.03", 35: "P2.09", 36: "P2.07", 37: "GND", 38: "GND", 39: "GND", 40: "GND"}
E73_NETS = {"VDD": "ANT_VCC", "GND": "GND", "P1.04": "ANT_M_TXD", "P1.05": "ANT_M_RXD", "P1.06": "ANT_M_RTS",
            "P1.07": "ANT_M_CTS", "nRESET": "ANT_nRST", "SWCLK": "ANT_SWCLK", "SWDIO": "ANT_SWDIO"}
add(S, "U", "mainboard:E73", "E73-2G4M54LP(10)", "mainboard:Ebyte_E73-2G4M54LP", "",
    {p: E73_NETS.get(n) for p, n in E73_PINS.items()}, grp="ant", key="hub")
C(S, "10uF", "ANT_VCC", grp="ant", near=("hub", "9", 2.6, None))
C(S, "100nF", "ANT_VCC", grp="ant", near=("hub", "9", 1.4, None))
R(S, "10k", "ANT_nRST", "ANT_VCC", grp="ant")  # EByte manual: external pull-up and a capacitor on nRESET
C(S, "10nF", "ANT_nRST", grp="ant")
SWD_ROW = ["ANT_SWDIO", "ANT_SWCLK", "GND", "ANT_VCC"]  # pad order in the row
for i, net in enumerate(SWD_ROW):
    TP(S, net, grp="ant", key=f"swd{i}", label=f"SWD{i + 1} {net}")
# Wi-Fi is the module's own AIC8800 (SDIO inside, SiFli SDK driver). Board side: WF_3V3 through its own load switch
# (power sheet, off by default, Wi-Fi and GNSS never on together: firmware), WF-PWRKEY, HST-WAK-WF and 2.4G-RFSW on
# TCA9535 as on the devkit (AW9523B there), and the module's Wi-Fi debug UART on test pads. The antenna is the
# module's IPEX: a 2.4 GHz FPC antenna on the inner shell at the chin, far from the GNSS patch (PROTOTYPE 2.7);
# BLE and Wi-Fi share it through the module's RF switch (RF_SW high = BLE).

# ================================================================ light (光边与扬声器)
S = "light"
N_LED, N_GROUP = 12, 6
# 12 side-view RGB LED pads on the F side, 4 per zone (front left shoulder, top, front right shoulder) at the equal
# pitch of docs/research/light-uniformity.md; the prototype fits 6, the two outer pads of each zone (light-uniformity
# model at 7 mm: 0.54 top / 0.76 shoulder, inner pair 0.40 / 0.58; PROTOTYPE 13.4). Each fitted LED shares one RGB
# channel group with the unfitted pad next to it, so fitting all 12 needs no new driver: group 2z = pads 0 and 1 of
# zone z, group 2z+1 = pads 2 and 3. LEDk_R/G/B = lamp k of light.md's 6-lamp layout.
# Driver: 18 channels, IS31FL3218 class (QFN-24, current set by REXT only, 38 mA max per channel, IS31FL3218 DS
# Rev. G p4, p9). VCC from VSYS, the LEDs' own anode rail: its outputs clamp to VCC (abs. max VCC + 0.3 V), so with
# VCC on 3V3 a dead 3V3 rail would be fed from VSYS through the LEDs. I2C needs VIH 1.4 V: fine from the 3V3 bus.
LED_FIT = (0, 3)                  # fitted pads of each zone
LED_MAX_MA, DRV_MAX_MA = 20.0, 38.0


def led_group(pad):
    return 2 * (pad // 4) + (pad % 4 >= 2)


def channel_ma(rext):
    """IS31FL3218 output current per channel for a REXT value like "3.9k": IMAX = 58.5 x 1.3 V / REXT (DS p9)."""
    return 58.5 * 1.3 / float(rext.rstrip("k"))


R(S, "0R", "VSYS", "LED_VCC", grp="ledd", release=False)
R(S, "0R", "VSYS", "LED_VSYS", grp="ledd", fp="Resistor_SMD:R_0603_1608Metric", release=False)
add(S, "U", "mainboard:LED_DRV18", "18 通道 I2C LED 驱动 IS31FL3218 类（脚序待核）", "mainboard:LED_DRV18_placeholder_QFN24",
    "", {"VCC": "LED_VCC", "GND": "GND", "SCL": "I2C_SCL", "SDA": "I2C_SDA", "SDB": "LED_DRV_EN", "REXT": "LED_REXT",
         **{f"OUT{i + 1}": f"LED{i // 3}_{'RGB'[i % 3]}" for i in range(3 * N_GROUP)}}, grp="ledd", key="ledd")
C(S, "1uF", "LED_VCC", grp="ledd", near=("ledd", "VCC", 1.4, None))
C(S, "100nF", "LED_VCC", grp="ledd", near=("ledd", "VCC", 2.4, None))
C(S, "10uF", "LED_VSYS", grp="ledd")
R(S, "100k", "LED_DRV_EN", "GND", grp="ledd")
# REXT by how many pads are fitted: 6 -> 3.9k = 19.5 mA per channel = per LED; 12 -> 2.4k = 31.7 mA per channel,
# about 15.8 mA per LED (light-uniformity F7: 16 mA green per LED at 4 per zone). Two LEDs on one sink share its
# current by their Vf: same Vf bin from one reel, and firmware keeps the PWM under the LED limit.
strap("光边贴法", "6 颗（每区 2 颗）", S, "LED_REXT", "GND", grp="ledd", key="rext6", val="3.9k")
strap("光边贴法", "12 颗（每区 4 颗）", S, "LED_REXT", "GND", grp="ledd", key="rext12", val="2.4k")
for i in range(N_LED):
    add(S, "D", "mainboard:LED_RGB_CA", "侧发光 RGB LED（未选型）", "mainboard:LED_RGB_SideView_placeholder", "",
        {"A": "LED_VSYS", **{c: f"LED{led_group(i)}_{c}" for c in "RGB"}}, grp="leds", key=f"led{i}")
# speaker: class-D amp on the module's DAC1P/DAC1N pins, EN on TCA9535 P07 (pull-down: silent from reset).
# Speaker pads on the B side of the chin (2.8-inch case); the same lines go to the screen socket for the speaker on
# the 3.5-inch adapter.
R(S, "0R", "VSYS", "AMP_VDD", grp="amp", fp="Resistor_SMD:R_0805_2012Metric", release=False)
add(S, "U", "mainboard:AMP", "D 类功放（未选型）", "mainboard:AMP_placeholder_DFN8", "",
    {"VDD": "AMP_VDD", "GND": "GND", "INP": "AMP_INP", "INN": "AMP_INN", "OUTP": "AMP_OUTP", "OUTN": "AMP_OUTN",
     "EN": "AMP_EN"}, grp="amp", key="amp")
C(S, "100nF", "AUD_P", "AMP_INP", grp="amp", near=("amp", "INP", 1.4, None))
C(S, "100nF", "AUD_N", "AMP_INN", grp="amp", near=("amp", "INN", 1.4, None))
C(S, "10uF", "AMP_VDD", grp="amp", near=("amp", "VDD", 1.8, None))
C(S, "100nF", "AMP_VDD", grp="amp", near=("amp", "VDD", 1.0, None))
R(S, "100k", "AMP_EN", "GND", grp="amp")
for o, s in (("OUTP", "SPK_P"), ("OUTN", "SPK_N")):
    R(S, "0R", f"AMP_{o}", s, grp="amp", fp="Resistor_SMD:R_0603_1608Metric")  # ferrite bead footprint
    C(S, "DNP", s, dnp=True, grp="amp", lcsc="")
add(S, "J", "Connector_Generic:Conn_01x02", "扬声器弹片触点", "mainboard:Speaker_Pads_Spring", "",
    {1: "SPK_P", 2: "SPK_N"}, grp="spk", key="spk")

# ================================================================ test points (dft F9, F12)
# one table: test_gen checks every net here has a test point
TEST_NETS = ["VBUS", "VSYS", "BAT", "VBATS", "+3V3_SD", "+3V3_GNSS", "+3V3_ANT", "+3V3_WIFI",
             "GNSS_2V8", "LCD_VSYS", "I2C_SCL", "I2C_SDA", "GNSS_TX_2V8", "GNSS_RX_2V8", "GNSS_PPS", "GNSS_RST",
             "SD_CLK", "SD_CMD", "PWR_KEY", "QON", "LCD_TE", "SYS_INT", "P_WR",
             "ANT_M_TXD", "ANT_M_RXD", "ANT_M_RTS", "ANT_M_CTS", "ANT_nRST",
             "WIFI_DBG_TX", "WIFI_DBG_RX", "WIFI_PWRKEY", "WIFI_WAKE", "RF_SW"]
for net in TEST_NETS:
    TP("power", net, grp="anttp" if net.startswith("ANT") else "wifitp" if net.startswith("WIFI") else "tp")
for g in ("tp", "tp", "tp", "anttp", "wifitp"):  # the third tp GND sits beside P_WR: probe ground spring (hw-audit M1)
    TP("power", "GND", grp=g)
for i in range(3):
    add("mcu", "FID", "Mechanical:Fiducial", "Fiducial", "Fiducial:Fiducial_1mm_Mask2mm", "", {}, grp="fid",
        key=f"fid{i}")
for i in range(2):
    add("mcu", "H", "Mechanical:MountingHole", "定位孔 1.6", "mainboard:NPTH_1.6mm", "", {}, grp="hole", key=f"hole{i}")

# Stable identity of each part, independent of the order refs are numbered in: the key if it has one, else its sheet,
# ref prefix and pin -> net map (value and footprint may change, the part stays the same part). sync.py matches the
# board's footprints to parts by it, so hand placement and routing survive renumbering.
_seen = {}
for p in PARTS:
    base = p["key"] or "/".join((p["sheet"], p["ref"].rstrip("0123456789"),
                                 ",".join(f"{k}={v}" for k, v in sorted(p["nets"].items()))))
    _seen[base] = _seen.get(base, 0) + 1
    p["id"] = base if _seen[base] == 1 else f"{base}#{_seen[base]}"

STRAP_REFS = {r for g in STRAPS.values() for o in g.values() for r in o}
DEFAULT = {"GNSS 天线": "贴片 18×18（2.8 寸壳）", "光边贴法": "6 颗（每区 2 颗）"}


def fitted(choice):
    return set().union(*(STRAPS[g][o] for g, o in choice.items()))


for p in PARTS:
    if p["ref"] in STRAP_REFS:
        p["dnp"] = p["ref"] not in fitted(DEFAULT)
    if p["sym"] == "mainboard:LED_RGB_CA":  # LED pads follow the default 光边贴法
        p["dnp"] = DEFAULT["光边贴法"].startswith("6") and int(p["key"][3:]) % 4 not in LED_FIT


def nets(parts=None):
    """{net: [(ref, pin)]}"""
    out = {}
    for p in PARTS if parts is None else parts:
        for pin, n in p["nets"].items():
            if n:
                out.setdefault(n, []).append((p["ref"], pin))
    return out


# ---------------------------------------------------------------- symbols
def eff(hide=False, justify=None, size=1.27):
    return (f'(effects (font (size {size} {size}))' + (f' (justify {justify})' if justify else '')
            + (' (hide yes)' if hide else '') + ')')


def pin_sx(x, y, a, name, num):
    return (f'(pin passive line (at {x} {y} {a}) (length 2.54) '
            f'(name "{name}" {eff()}) (number "{num}" {eff()}))')


def ic(name, left, right, ref="U", desc="", w=None):
    """left/right: [(num, pin name)] from the top. All pins passive; ERC checks connectivity only."""
    n = max(len(left), len(right))
    w = w or max(15.24, 2.54 * round((max(len(s) for _, s in left + right) * 1.6 + 6) / 2.54))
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


def mcu_sym():
    names = MOD["pins"]
    return ic("SF32LB57-MOD", [(p, names[str(p)]) for p in range(1, 37)], [(p, names[str(p)]) for p in range(37, 73)],
              desc="SiFli SF32LB57-MOD (LCC72, 24.0 x 22.5 mm), pin names from SiFli's devkit project (sf32lb57_mod.json)")


L_ = lambda *a: list(a)
CUSTOM = {
    "SF32LB57-MOD": mcu_sym(),
    "TCA9535": ic("TCA9535", L_((24, "VCC"), (22, "SCL"), (23, "SDA"), (21, "A0"), (2, "A1"), (3, "A2"), (1, "INT"),
                                (12, "GND")), [(TCA_PIN[n], n) for n in sorted(TCA_PIN) if n[0] == "P"],
                  desc="TI TCA9535PWR TSSOP-24, pins per SCPS201F"),
    "USB_C_16P": ic("USB_C_16P", L_(("A4", "VBUS"), ("A9", "VBUS"), ("B4", "VBUS"), ("B9", "VBUS"), ("A5", "CC1"),
                                    ("B5", "CC2"), ("A6", "DP1"), ("B6", "DP2"), ("A7", "DM1"), ("B7", "DM2"),
                                    ("A8", "SBU1"), ("B8", "SBU2")),
                    L_(("A1", "GND"), ("A12", "GND"), ("B1", "GND"), ("B12", "GND"), ("S1", "SHIELD")), "J",
                    "USB-C 16P receptacle"),
    "USBLC6-2SC6": ic("USBLC6-2SC6", L_((1, "IO1"), (3, "IO2"), (2, "GND")), L_((6, "IO1"), (4, "IO2"), (5, "VBUS"))),
    "SGM41511": ic("SGM41511", L_((1, "VAC"), (24, "VBUS"), (23, "PMID"), (2, "PSEL"), (9, "nCE"), (11, "TS"),
                                  (12, "nQON"), (5, "SCL"), (6, "SDA"), (17, "GND"), (18, "GND"), (25, "EP"),
                                  (8, "NC"), (10, "NC")),
                   L_((19, "SW"), (20, "SW"), (21, "BTST"), (22, "REGN"), (15, "SYS"), (16, "SYS"), (13, "BAT"),
                      (14, "BAT"), (7, "nINT"), (3, "nPG"), (4, "STAT")),
                   desc="SG Micro SGM41511 I2C 3 A charger, TQFN-4x4-24L"),
    "BQ27220": ic("BQ27220", L_(("C3", "BAT"), ("C1", "SRP"), ("C2", "SRN"), ("B1", "BIN"), ("B2", "VSS")),
                  L_(("B3", "VDD"), ("A3", "SCL"), ("A2", "SDA"), ("A1", "GPOUT"))),
    "TPS63802": ic("TPS63802", L_((10, "VIN"), (1, "EN"), (2, "MODE"), (3, "AGND"), (8, "GND")),
                   L_((9, "L1"), (7, "L2"), (6, "VOUT"), (4, "FB"), (5, "PG"))),
    "SY6280": ic("SY6280", L_((5, "IN"), (4, "EN"), (2, "GND")), L_((1, "OUT"), (3, "ISET"))),
    "TPS22917": ic("TPS22917", L_((1, "VIN"), (3, "ON"), (2, "GND")), L_((6, "VOUT"), (5, "QOD"), (4, "CT"))),
    "SD_NAND": ic("SD_NAND", L_((4, "VCC"), (5, "CLK"), (3, "CMD"), (6, "VSS")),
                  L_((7, "DAT0"), (8, "DAT1"), (1, "DAT2"), (2, "DAT3")), desc="SD NAND LGA-8, microSD pin order, 待核"),
    "LC29H": ic("LC29H", L_((23, "VCC"), (22, "V_BCKP"), (7, "VDD_EXT"), (9, "VDD_RF"), (11, "RF_IN"), (14, "ANT_ON"),
                            (10, "GND"), (12, "GND"), (13, "GND"), (24, "GND")),
                L_((20, "TXD1"), (21, "RXD1"), (3, "1PPS"), (8, "RESET_N"), (1, "WAKEUP"), (5, "D_SEL1"), (6, "D_SEL2"),
                   (15, "TXD2"), (16, "RXD2"), (18, "I2C_SDA"), (19, "I2C_SCL"), (2, "RSVD"), (4, "RSVD"), (17, "RSVD")),
                desc="Quectel LC29H(AA), pinout per HW design V1.3"),
    "SN74LVC1T45": ic("SN74LVC1T45", L_((1, "VCCA"), (3, "A"), (5, "DIR"), (2, "GND")), L_((6, "VCCB"), (4, "B"))),
    "LSM6DSV16X": ic("LSM6DSV16X", L_((8, "VDD"), (5, "VDDIO"), (12, "CS"), (1, "SDO/SA0"), (2, "SDX"), (3, "SCX"),
                                      (6, "GND"), (7, "GND")),
                     L_((13, "SCL"), (14, "SDA"), (4, "INT1"), (9, "INT2"), (10, "OCS_AUX"), (11, "SDO_AUX"))),
    "BMP581": ic("BMP581", L_((10, "VDD"), (1, "VDDIO"), (6, "CSB"), (5, "SDO"), (3, "VSS"), (8, "VSS"), (9, "VSS")),
                 L_((2, "SCK"), (4, "SDI"), (7, "INT"))),
    "MMC5603NJ": ic("MMC5603NJ", L_(("B1", "VDD"), ("A1", "VSA")), L_(("A2", "SCL"), ("B2", "SDA"))),
    "Screen_Socket_40P": ic("Screen_Socket_40P", [(str(p), SOCKET[p]) for p in range(1, 21)],
                            [(str(p), SOCKET[p]) for p in range(21, 41)], "J",
                            "universal screen socket, DF12 40P 0.5 mm (PROTOTYPE 3.4)"),
    "E73": ic("E73", [(p, E73_PINS[p]) for p in range(1, 21)], [(p, E73_PINS[p]) for p in range(21, 41)],
              desc="EByte E73-2G4M54LP(10) nRF54L10 module, pins per EByte manual V1.2"),
    "LED_DRV18": ic("LED_DRV18", [(n, n) for n in ("VCC", "GND", "SCL", "SDA", "SDB", "REXT")],
                    [(f"OUT{i}", f"OUT{i}") for i in range(1, 19)], desc="18-channel I2C LED driver, IS31FL3218 class"),
    "LED_RGB_CA": ic("LED_RGB_CA", L_(("A", "A")), [(n, n) for n in "RGB"], "D", "RGB LED, common anode"),
    "AMP": ic("AMP", [(n, n) for n in ("VDD", "INP", "INN", "EN", "GND")], [(n, n) for n in ("OUTP", "OUTN")],
              desc="mono class-D amplifier, differential in, model not chosen"),
    "SAW_GNSS": ic("SAW_GNSS", L_(("IN", "IN"), ("GND", "GND")), L_(("OUT", "OUT")), desc="GNSS SAW filter L1+L5"),
    "GNSS_Patch_2Feed": ic("GNSS_Patch_2Feed", L_(("F18", "FEED 18x18"), ("F25", "FEED 25x25")), [], "AE",
                           "GNSS patch footprint for an 18x18 or a 25x25 patch, one feed hole each"),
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
    blk = CUSTOM[name] if lib == NAME else lib_block(lib, name)
    return blk, blk.replace(f'(symbol "{name}"', f'(symbol "{lib_id}"', 1)


PIN_RE = re.compile(r'\(pin \w+ \w+\s*\(at ([-\d.]+) ([-\d.]+) ([-\d.]+)\).*?\(number "([^"]*)"', re.S)
_pins = {}


def pins_of(lib_id):
    if lib_id not in _pins:
        _pins[lib_id] = {m[3]: (float(m[0]), float(m[1]), int(float(m[2]))) for m in PIN_RE.findall(symdef(lib_id)[0])}
    return _pins[lib_id]


# ---------------------------------------------------------------- schematic
def g(v):
    return round(round(v / 1.27) * 1.27, 2)


OUT = {0: (-1, 0, 180), 180: (1, 0, 0), 90: (0, 1, 270), 270: (0, -1, 90)}  # pin angle -> outward dx, dy, label angle
POWER = ("GND", "+3V3")


def rot(px, py, a, r):
    """Symbol-space pin (y up) rotated r degrees CCW -> sheet offset (y down) and new pin angle."""
    c, s = {0: (1, 0), 90: (0, 1), 180: (-1, 0), 270: (0, -1)}[r]
    return round(px * c - py * s, 2), round(-(px * s + py * c), 2), (a + r) % 360


def schematic():
    root = uid("root")
    pwr = [0]
    files = {}
    for si, (sheet, title) in enumerate(SHEETS):
        sid = uid("sheet", sheet)
        out, used = [], set()

        def inst(lib_id, ref, val, x, y, r=0, fp="", lcsc="", dnp=False, power=False, ident=None):
            ident = ident or ref
            used.add(lib_id)
            lx, ly = (x + 2.54, y - 1.27) if not power else (x, y)
            props = [("Reference", ref, (lx, ly), power), ("Value", val, (lx, ly + 2.54), power and val != "GND"),
                     ("Footprint", fp, (x, y), True), ("Datasheet", "", (x, y), True), ("Description", "", (x, y), True)]
            if lcsc:
                props.append(("LCSC", lcsc, (x, y), True))
            p = "".join(f'(property "{k}" "{v}" (at {px} {py} 0) {eff(h, "left")})' for k, v, (px, py), h in props)
            pins = "".join(f'(pin "{n}" (uuid "{uid("pin", ident, n)}"))' for n in pins_of(lib_id))
            bom = not power and not fp.startswith(NOBOM)
            out.append(f'(symbol (lib_id "{lib_id}") (at {x} {y} {r}) (unit 1) (exclude_from_sim no) '
                       f'(in_bom {"yes" if bom else "no"}) (on_board {"no" if power else "yes"}) '
                       f'(dnp {"yes" if dnp else "no"}) (uuid "{uid("sym", ident)}") {p} {pins} '
                       f'(instances (project "{NAME}" (path "/{root}/{sid}" (reference "{ref}") (unit 1)))))')

        def hook(x, y, a, net):
            if net is None:
                out.append(f'(no_connect (at {x} {y}) (uuid "{uid("nc", sheet, x, y)}"))')
                return
            dx, dy, la = OUT[a]
            ex, ey = round(x + dx * 2.54, 2), round(y + dy * 2.54, 2)
            out.append(f'(wire (pts (xy {x} {y}) (xy {ex} {ey})) (stroke (width 0) (type default)) '
                       f'(uuid "{uid("w", sheet, x, y)}"))')
            if net in POWER:
                pwr[0] += 1
                r = {(0, 1): 0, (0, -1): 180, (1, 0): 90, (-1, 0): 270}[(dx, dy)]
                if net == "+3V3":
                    r = (r + 180) % 360
                inst(f"power:{net}", f"#PWR{pwr[0]:03d}", net, ex, ey, r, power=True)
            else:
                j = {0: "left", 180: "right", 90: "left", 270: "right"}[la]
                out.append(f'(global_label "{net}" (shape passive) (at {ex} {ey} {la}) (fields_autoplaced yes) '
                           f'{eff(justify=j)} (uuid "{uid("gl", sheet, x, y)}") '
                           f'(property "Intersheetrefs" "${{INTERSHEET_REFS}}" (at {ex} {ey} 0) {eff(hide=True)}))')

        # flow layout: two-pin parts lie horizontal, ICs upright; cells sized by pins and label lengths
        x0, y, x, row_h, W = 25.4, 38.1, 25.4, 0, 560
        for p in [q for q in PARTS if q["sheet"] == sheet]:
            pins = pins_of(p["sym"])
            r = 90 if len(pins) == 2 and p["sym"].startswith(("Device:", "Switch:")) else 0
            lab = max([len(n or "") for n in p["nets"].values()] + [3]) * 1.3 + 6
            pos = [rot(px, py, a, r) for px, py, a in pins.values()]
            xs, ys = [q[0] for q in pos] or [0], [q[1] for q in pos] or [0]  # fiducials and holes have no pins
            left = -min(xs) + (lab if any(q[2] == 0 for q in pos) else 4)
            right = max(xs) + (lab if any(q[2] == 180 for q in pos) else 4) + 12
            top = -min(ys) + (lab if any(q[2] == 270 for q in pos) else 6)
            bot = max(ys) + (lab if any(q[2] == 90 for q in pos) else 6)
            if x + left + right > W:
                x, y, row_h = x0, y + row_h, 0
            sx, sy = g(x + left), g(y + top)
            inst(p["sym"], p["ref"], p["val"], sx, sy, r, p["fp"], p["lcsc"], p["dnp"], ident=p["id"])
            for num, (px, py, a) in pins.items():
                ox, oy, na = rot(px, py, a, r)
                hook(round(sx + ox, 2), round(sy + oy, 2), na, p["nets"][num])
            x += left + right
            row_h = max(row_h, top + bot + 4)

        if sheet == "power":
            for i, net in enumerate(POWER):
                pwr[0] += 1
                fx = g(400 + 25 * i)
                inst(f"power:{net}", f"#PWR{pwr[0]:03d}", net, fx, g(20), 0, power=True)
                inst("power:PWR_FLAG", f"#FLG{i + 1:02d}", "PWR_FLAG", fx, g(20), 180 if net == "GND" else 0, power=True)
        for i, t in enumerate(NOTES.get(sheet, [])):
            out.append(f'(text "{t}" (exclude_from_sim no) (at 25.4 {g(395 - 25 * i)} 0) {eff(justify="left bottom")} '
                       f'(uuid "{uid("t", sheet, i)}"))')
        libs = " ".join(symdef(l)[1] for l in sorted(used))
        tb = (f'(title_block (title "openride 主板 v0.3：{title}") (date "2026-12-01") (rev "0.3") '
              f'(comment 1 "docs/PROTOTYPE.md §3、§12；标「待核」的脚序和封装核实前不要下单"))')
        files[sheet] = (f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0") '
                        f'(uuid "{uid("file", sheet)}") (paper "A2") {tb} (lib_symbols {libs}) {" ".join(out)} '
                        f'(embedded_fonts no))')
    blocks = []
    for i, (sheet, title) in enumerate(SHEETS):
        x, y = 30 + (i % 3) * 70, 40 + (i // 3) * 45
        blocks.append(
            f'(sheet (at {x} {y}) (size 50 25) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) '
            f'(fields_autoplaced yes) (stroke (width 0.1524) (type solid)) (fill (color 0 0 0 0.0000)) '
            f'(uuid "{uid("sheet", sheet)}") '
            f'(property "Sheetname" "{title}" (at {x} {y - 0.71} 0) {eff(justify="left bottom")}) '
            f'(property "Sheetfile" "{sheet}.kicad_sch" (at {x} {y + 25.6} 0) {eff(justify="left top")}) '
            f'(instances (project "{NAME}" (path "/{root}" (page "{i + 2}")))))')
    note = "\\n".join(ROOT_NOTE)
    blocks.append(f'(text "{note}" (exclude_from_sim no) (at 30 180 0) {eff(justify="left bottom")} '
                  f'(uuid "{uid("t", "root")}"))')
    tb = ('(title_block (title "openride 主板 v0.3") (date "2026-12-01") (rev "0.3") '
          '(comment 1 "SF32LB57-MOD-WF + SD NAND + LC29H(AA) + E73 传感器中心；docs/PROTOTYPE.md §12"))')
    files[NAME] = (f'(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0") (uuid "{root}") '
                   f'(paper "A3") {tb} (lib_symbols) {" ".join(blocks)} '
                   f'(sheet_instances (path "/" (page "1"))) (embedded_fonts no))')
    for f in [f for f in os.listdir(HERE) if f.endswith(".kicad_sch")]:
        os.remove(os.path.join(HERE, f))  # sheets dropped from SHEETS must not linger
    for f, text in files.items():
        open(os.path.join(HERE, f + ".kicad_sch"), "w", encoding="utf-8").write(text)
    lib = "(kicad_symbol_lib (version 20241209) (generator \"gen.py\") " + " ".join(CUSTOM.values()) + ")"
    open(os.path.join(HERE, NAME + ".kicad_sym"), "w", encoding="utf-8").write(lib)
    libs = [(NAME, "${KIPRJMOD}/" + NAME + ".kicad_sym")] + [
        (l, "${KICAD9_SYMBOL_DIR}/" + l + ".kicad_sym")
        for l in ("Device", "Connector", "Connector_Generic", "Switch", "Transistor_FET", "Mechanical", "power")]
    open(os.path.join(HERE, "sym-lib-table"), "w").write("(sym_lib_table (version 7)\n" + "".join(
        f'  (lib (name "{n}")(type "KiCad")(uri "{u}")(options "")(descr ""))\n' for n, u in libs) + ")\n")
    open(os.path.join(HERE, "fp-lib-table"), "w").write(
        f'(fp_lib_table (version 7)\n  (lib (name "{NAME}")(type "KiCad")(uri "${{KIPRJMOD}}/{NAME}.pretty")'
        f'(options "")(descr ""))\n)\n')


def strap_note(group):
    opts = "；".join(f"{o}：贴 {' '.join(sorted(r, key=lambda x: int(x[1:]))) or '（无）'}"
                     for o, r in STRAPS[group].items())
    return f"{group}（0R 选一，默认 {DEFAULT[group]}）：{opts}"


NOTES = {
    "power": ["充电 SGM41511（I2C 0x6B，nQON 退出 ship 模式，TS 接 NTC 走 JEITA）。电池必须自带保护板（S2），负极直接接地。",
              "调试口 RST 接 USB 转串口的 RTS#：低电平经 BAT54WS 把 TPS63802 的 EN 拉低，3V3 断电。",
              "电源键：按下拉低 nQON（退出 ship 模式）并经 P-MOS 让 PA34 读高（PA34 高有效，长按 10 s 复位）。",
              "负载开关全由下拉保持关：GNSS、传感器中心、Wi-Fi（WF_3V3）的使能直连主控（R1），SD NAND 的在 TCA9535 P13。"],
    "mcu": ["思澈 SF32LB57-MOD-WF 模组（57X + 16 MB NOR + PSRAM + AIC8800 Wi-Fi + 晶振 + 射频开关 + IPEX），从模组内 NOR 启动；引脚分配见 PROTOTYPE 3.1 节。",
            "封装按思澈开发板工程的 PAD_MODULE_LCC72_P110_2400X2250 转换（sf32lb57_mod.py）。PA12–PA17 接模组内 Flash，焊盘悬空。",
            "PA00、PA01 是启动脚，模组内也接 Wi-Fi SDIO D2/D3：只引测试点和不贴的上拉。BOOT 焊盘短接 3V3 进下载模式。",
            "32.768 kHz 晶振接 PA22/PA23（HW57 2.3.1 要求，模组内没有）。HW_ID 1M 上拉 + 390k 下拉 = v0.3。",
            "TCA9535（0x20）只放慢速控制线，INT 并在 SYS_INT 上；上电全是输入，每根输出用上下拉给出安全状态。"],
    "storage": ["SD NAND 只做数据盘，接 SD1（PA06–PA11，IO MUX 功能 2；SD2 给了模组内 Wi-Fi）；电源 SY6280，使能 TCA9535 P13。型号未选，封装占位。"],
    "gnss": ["LC29H 脚序按移远硬件设计手册 V1.3 核过；焊盘尺寸待核（U2）。电源开关使能直连 PA55，RESET_N 接 TCA9535 P06（只拉低或设输入）。",
             "电平：收、发、1PPS 都经 SN74LVC1T45，B 侧电源取 LC29H 的 VDD_EXT（2.8 V）。",
             "贴片封装按 25×25 画，两个馈针孔：18×18 贴片（2.8 寸短壳）和 25×25 贴片（3.5 寸长壳），0R 选一。",
             strap_note("GNSS 天线")],
    "ui": ["屏座 DF12 40P 定义见 PROTOTYPE 3.4 节。每种屏一块转接板（hardware/adapter/），背光驱动在转接板上。本板 8 位总线，P_D8–P_D15 接地。",
           "LCD_ID：主板 1M 上拉，转接板下拉（2.8 寸 100k，3.5 寸 220k），不插转接板读 3.3 V。",
           "5 个键都是板边侧按开关（型号待选，封装暂用 EVQP7C）。3.5 寸长壳的 K4 开关在 a35 转接板上，经屏座第 29 脚接 KEY4_SW。"],
    "radio": ["传感器中心 E73-2G4M54LP(10)（nRF54L10）：UART 1 Mbaud + RTS/CTS，负载开关使能直连主控，复位在 TCA9535 P03（只拉低）。SWD 四个焊盘一排：SWDIO、SWCLK、GND、VDD。",
              "Wi-Fi 是模组内的 AIC8800：WF_3V3 经负载开关（使能直连主控），WF-PWRKEY、HST-WAK-WF、2.4G-RFSW 在 TCA9535，接法照思澈开发板。",
              "模组 IPEX 接 2.4 GHz FPC 天线，贴内壳下端，远离额头的 GNSS 贴片（PROTOTYPE 2.7）；BLE 与 Wi-Fi 经模组内射频开关共用它。"],
    "light": ["光边 12 个焊盘，样机贴 6 颗（每区两端各 1 颗），旁边不贴的那颗和它并在同一组通道上。驱动 18 通道（IS31FL3218 类），VCC 接 VSYS。",
              "LED 驱动脚序、RGB LED、功放没选型或待核（U23），焊盘按信号名占位。LED 共阳接 VSYS，驱动芯片吸电流。",
              strap_note("光边贴法") + "。不贴的 LED 跟着贴法走。",
              "扬声器：2.8 寸壳压在 B 面下端两个弹片焊盘上；3.5 寸壳装在 3.5 寸转接板上，经屏座 SPK_P/SPK_N。"],
}
ROOT_NOTE = ["openride 主板 v0.3（SF32LB57-MOD-WF 模组）。设计说明和待核项见 docs/PROTOTYPE.md §2、§3、§12。",
             "所有芯片脚设为 passive：ERC 只查连通性（每个脚都接了网络或标了不接）。布线暂停（屏规格书到手后再布）。"]


# ---------------------------------------------------------------- footprints we draw ourselves
def footprints():
    """Write mainboard.pretty from pad tables (dimensions from the cited land patterns)."""
    import pcbnew as P
    P.KIID.SeedGenerator(1)  # same uuids every run, so regenerating leaves git clean
    lib = os.path.join(HERE, NAME + ".pretty")
    os.makedirs(lib, exist_ok=True)
    for f in os.listdir(lib):
        os.remove(os.path.join(lib, f))
    io = P.PCB_IO_MGR.PluginFind(P.PCB_IO_MGR.KICAD_SEXP)

    def fp(name, descr, pads, body, tht=False, paste=None):
        f = P.FOOTPRINT(None)
        f.SetFPID(P.LIB_ID(NAME, name))
        f.SetLibDescription(descr)
        f.SetAttributes(P.FP_SMD if not tht else P.FP_THROUGH_HOLE)
        for num, x, y, w, h, shape in pads:
            pad = P.PAD(f)
            pad.SetNumber(str(num))
            pad.SetPosition(P.VECTOR2I_MM(x, y))
            pad.SetSize(P.VECTOR2I_MM(w, h))
            if shape == "tht":
                pad.SetAttribute(P.PAD_ATTRIB_PTH)
                pad.SetShape(P.PAD_SHAPE_CIRCLE)
                pad.SetDrillSize(P.VECTOR2I_MM(1.3, 1.3))
                pad.SetLayerSet(P.PAD.PTHMask())
            elif shape == "npth":
                pad.SetAttribute(P.PAD_ATTRIB_NPTH)
                pad.SetShape(P.PAD_SHAPE_CIRCLE)
                pad.SetDrillSize(P.VECTOR2I_MM(w, h))
                pad.SetLayerSet(P.PAD.UnplatedHoleMask())
            else:
                pad.SetAttribute(P.PAD_ATTRIB_SMD)
                pad.SetShape(P.PAD_SHAPE_ROUNDRECT if shape in ("rr", "ep") else P.PAD_SHAPE_RECT if shape == "rect"
                             else P.PAD_SHAPE_OVAL)
                pad.SetRoundRectRadiusRatio(0.25 if shape == "rr" else 0.02)
                ls = P.PAD.SMDMask()
                if shape == "ep" and paste:
                    ls.RemoveLayer(P.F_Paste)  # paste comes as a window grid below
                pad.SetLayerSet(ls)
            f.Add(pad)
        for x, y, w, h in paste or []:  # paste-only apertures (exposed pad at ~60 % coverage)
            pad = P.PAD(f)
            pad.SetNumber("")
            pad.SetAttribute(P.PAD_ATTRIB_SMD)
            pad.SetShape(P.PAD_SHAPE_ROUNDRECT)
            pad.SetRoundRectRadiusRatio(0.1)
            pad.SetPosition(P.VECTOR2I_MM(x, y))
            pad.SetSize(P.VECTOR2I_MM(w, h))
            ls = P.LSET()
            ls.AddLayer(P.F_Paste)
            pad.SetLayerSet(ls)
            f.Add(pad)
        bw, bh = body
        real = [q for q in pads if q[5] != "npth"] or pads
        px0 = min([-bw / 2] + [x - w / 2 for _, x, y, w, h, _ in real])  # courtyard: body and pads
        px1 = max([bw / 2] + [x + w / 2 for _, x, y, w, h, _ in real])
        py0 = min([-bh / 2] + [y - h / 2 for _, x, y, w, h, _ in real])
        py1 = max([bh / 2] + [y + h / 2 for _, x, y, w, h, _ in real])
        for layer, (x0, y0, x1, y1, m) in ((P.F_Fab, (-bw / 2, -bh / 2, bw / 2, bh / 2, 0)),
                                           (P.F_CrtYd, (px0, py0, px1, py1, 0.25))):
            r = P.PCB_SHAPE(f, P.SHAPE_T_RECT)
            r.SetStart(P.VECTOR2I_MM(x0 - m, y0 - m))
            r.SetEnd(P.VECTOR2I_MM(x1 + m, y1 + m))
            r.SetLayer(layer)
            r.SetWidth(P.FromMM(0.05 if layer == P.F_CrtYd else 0.1))
            f.Add(r)
        c = P.PCB_SHAPE(f, P.SHAPE_T_CIRCLE)  # pin 1 mark, outside pad 1
        _, x1, y1, w1, h1, _ = pads[0]
        cx, cy = (min(x1 - w1 / 2, -bw / 2) - 0.5, y1) if x1 < 0 else (x1, min(y1 - h1 / 2, -bh / 2) - 0.5)
        c.SetCenter(P.VECTOR2I_MM(cx, cy))
        c.SetEnd(P.VECTOR2I_MM(cx + 0.1, cy))
        c.SetLayer(P.F_SilkS)
        c.SetWidth(P.FromMM(0.15))
        f.Add(c)
        f.Reference().SetLayer(P.F_SilkS)
        f.Reference().SetPosition(P.VECTOR2I_MM(0, -bh / 2 - 1))
        f.Value().SetLayer(P.F_Fab)
        f.Value().SetPosition(P.VECTOR2I_MM(0, bh / 2 + 1))
        io.FootprintSave(lib, f)

    # SF32LB57-MOD: the devkit's land pattern, pads straight from sf32lb57_mod.json (body 24.0 x 22.5 mm). The
    # library also has a 24 x 24 LCC72 + LGA36 pattern whose top and bottom rows sit 0.75 mm further out; which one the
    # MOD-WF ships in is 待思澈确认 (PROTOTYPE 3.1), so the courtyard keeps the 24 x 24 body clear.
    fp("SF32LB57-MOD_LCC72", f"SiFli SF32LB57-MOD, {MOD['footprint']} from SiFli's devkit project",
       [(n, x, y, w, h, "rect") for n, x, y, w, h in MOD["pads"]], (24.0, 24.0))
    # LC29H LCC-24, 2.5 x 0.8 oval pads, 1.1 mm pitch, gap between 7 and 8 (Quectel footprint V1.4 as cited)
    ys = [-7, -5.9, -4.8, -3.7, -2.6, -1.5, -0.4, 2.6, 3.7, 4.8, 5.9, 7]
    fp("Quectel_LC29H_LCC-24", "Quectel LC29H LCC-24 12.2x16.0 mm, 待核",
       [(i + 1, -6.1, y, 2.5, 0.8, "oval") for i, y in enumerate(ys)]
       + [(24 - i, 6.1, y, 2.5, 0.8, "oval") for i, y in enumerate(ys)], (12.2, 16.0))
    # TI DLA0010A VSON-HR (TPS63802), TI land pattern 4223750/D
    fp("TI_DLA0010A_VSON-HR-10", "TI DLA0010A VSON-HR-10 2x3 mm",
       [(i + 1, -0.85, -1 + 0.5 * i, 0.6, 0.25, "rr") for i in range(5)]
       + [(10, 0.8, -1, 0.9, 0.25, "rr"), (9, 0.8, -0.5, 0.9, 0.25, "rr"), (8, 0.6, 0, 1.3, 0.25, "rr"),
          (7, 0.8, 0.5, 0.9, 0.25, "rr"), (6, 0.8, 1, 0.9, 0.25, "rr")], (2.0, 3.0))
    # SD NAND LGA-8 6x8 mm placeholder (model not chosen): 1-4 left top-down, 5-8 right bottom-up
    fp("SD_NAND_LGA-8_6x8mm", "SD NAND LGA-8 6x8 mm placeholder, 待核",
       [(i + 1, -2.6, -1.905 + 1.27 * i, 1.4, 0.8, "rr") for i in range(4)]
       + [(8 - i, 2.6, -1.905 + 1.27 * i, 1.4, 0.8, "rr") for i in range(4)], (6.0, 8.0))
    fp("WLP-4_0.8x0.8mm_P0.4mm", "MEMSIC MMC5603NJ WLP-4",
       [("A1", -0.2, -0.2, 0.22, 0.22, "rr"), ("A2", 0.2, -0.2, 0.22, 0.22, "rr"),
        ("B1", -0.2, 0.2, 0.22, 0.22, "rr"), ("B2", 0.2, 0.2, 0.22, 0.22, "rr")], (0.8, 0.8))
    # GNSS patch: one 25x25 outline, two feed holes (18x18 patch 3.2 mm up from the centre, 25x25 patch 3.8 aside
    # and 3.2 up). Feed positions 待核 with the chosen patches (U18, U23).
    fp("GNSS_Patch_25x25_2Feed", "dual-band ceramic patch 18x18 or 25x25, one feed hole each, positions 待核",
       [("F18", 0, -3.2, 2.2, 2.2, "tht"), ("F25", 3.8, -3.2, 2.2, 2.2, "tht")], (25.0, 25.0), tht=True)
    # Placeholders below: model not chosen or land pattern not in hand (PROTOTYPE U22, U23). Pads are named after the
    # signals so nothing pretends to know a pin number; replace with the real pattern before ordering.
    def side(names, at, start, pitch, w, h, row=False):
        return [(n, start + i * pitch, at, w, h, "rr") if row else (n, at, start + i * pitch, w, h, "rr")
                for i, n in enumerate(names)]
    # EByte E73-2G4M54LP: 12.0 x 17.2 mm, antenna strip the 5.2 mm at -y. Pads from EByte's PcbLib
    # (E73-2G4M08S1F = the LP(15) renamed, manual V1.2 p11), relative to the 12 x 12 pad block, whose centre is
    # 2.6 mm below the body centre. Edge pads 1.0 x 0.6 at 1.1 mm, corners 1.0 x 1.0, four 1.2 mm ground pads inside.
    e = (-3.85, -2.75, -1.65, -0.55, 0.55, 1.65, 2.75, 3.85)
    by = 2.6
    fp("Ebyte_E73-2G4M54LP", "EByte E73-2G4M54LP(05/10/15) LGA-40 12.0x17.2 mm, antenna strip at -y (no copper)",
       [(1, -5.15, by - 5.15, 1.0, 1.0, "rect")] + [(2 + i, -5.15, by + y, 1.0, 0.6, "rr") for i, y in enumerate(e)]
       + [(10, -5.15, by + 5.15, 1.0, 1.0, "rr")] + [(11 + i, x, by + 5.15, 0.6, 1.0, "rr") for i, x in enumerate(e)]
       + [(19, 5.15, by + 5.15, 1.0, 1.0, "rr")] + [(20 + i, 5.15, by - y, 1.0, 0.6, "rr") for i, y in enumerate(e)]
       + [(28, 5.15, by - 5.15, 1.0, 1.0, "rr")] + [(29 + i, -x, by - 5.15, 0.6, 1.0, "rr") for i, x in enumerate(e)]
       + [(37, -0.90, by - 0.66, 1.2, 1.2, "rr"), (38, -0.90, by + 0.73, 1.2, 1.2, "rr"),
          (39, 0.52, by + 0.74, 1.2, 1.2, "rr"), (40, 0.52, by - 0.67, 1.2, 1.2, "rr")], (12.0, 17.2))
    fp("LED_DRV18_placeholder_QFN24", "18-channel I2C LED driver QFN-24 4x4 P0.5 (IS31FL3218 class), pin order 待核",
       side([f"OUT{i}" for i in range(1, 7)], -1.95, -1.25, 0.5, 0.7, 0.25)
       + side([f"OUT{i}" for i in range(7, 13)], 1.95, -1.25, 0.5, 0.25, 0.7, True)
       + side([f"OUT{i}" for i in range(13, 19)], 1.95, -1.25, 0.5, 0.7, 0.25)
       + side(("VCC", "SDA", "SCL", "SDB", "REXT", "GND"), -1.95, -1.25, 0.5, 0.25, 0.7, True)
       + [("GND", 0, 0, 2.5, 2.5, "rr")], (4.0, 4.0))
    fp("AMP_placeholder_DFN8", "class-D amplifier DFN-8 3x3 placeholder, pads 待核",
       side(("EN", "INP", "INN", "GND"), -1.45, -0.975, 0.65, 0.8, 0.35)
       + side(("OUTN", "GND", "VDD", "OUTP"), 1.45, -0.975, 0.65, 0.8, 0.35) + [("GND", 0, 0, 1.4, 2.2, "rr")],
       (3.0, 3.0))
    # used by the screen adapters (S3), kept in this one library
    fp("ALS_placeholder_2x2", "ambient light sensor 2x2 mm 6-pad placeholder, pads 待核",
       side(("VDD", "NC", "GND"), -0.75, -0.65, 0.65, 0.6, 0.35) + side(("SDA", "INT", "SCL"), 0.75, -0.65, 0.65, 0.6, 0.35),
       (2.0, 2.0))
    fp("LED_RGB_SideView_placeholder", "side-view RGB LED 3.0x1.5 mm placeholder, light exits at -y, pads 待核",
       side(("R", "A", "G", "B"), 0.45, -1.05, 0.7, 0.45, 0.8, True), (3.0, 1.5))
    fp("Speaker_Pads_Spring", "two ENIG pads for a spring-contact speaker, positions 待核",
       [(1, -3.0, 0, 2.5, 3.0, "rr"), (2, 3.0, 0, 2.5, 3.0, "rr")], (8.5, 3.0))
    fp("SAW_GNSS_placeholder_1.4x1.1", "GNSS SAW filter 1.4 x 1.1 mm placeholder, pads 待核",
       [("IN", -0.5, 0, 0.35, 0.5, "rr"), ("OUT", 0.5, 0, 0.35, 0.5, "rr"), ("GND", 0, 0, 0.3, 0.9, "rr")], (1.4, 1.1))
    fp("NPTH_1.6mm", "1.6 mm unplated locating hole", [("", 0, 0, 1.6, 1.6, "npth")], (2.2, 2.2))
    fp("NPTH_2.0mm", "2.0 mm unplated light window", [("", 0, 0, 2.0, 2.0, "npth")], (2.6, 2.6))


# ---------------------------------------------------------------- pcb
def read_netlist(path):
    """{net: [(ref, pin)]} from a KiCad s-expression netlist, in file order."""
    return {re.search(r'\(name "([^"]*)"', seg)[1]: re.findall(r'\(node \(ref "([^"]+)"\) \(pin "([^"]+)"\)', seg)
            for seg in open(path, encoding="utf-8").read().split("(net (code")[1:]}


# x, y, w, h (mm): as wide as the 2.8-inch panel; forehead 22 + panel 69.7 + chin 8.5. The chin is as short as the a28
# adapter allows: its 45P FFC connector runs 16.1 mm along the left edge (the FFC wraps round it) from just under the
# battery connector down to y 199.95 (adapter/gen.py); the enclosure's speaker needs about the same below the panel.
BOARD = (99.75, 100, 50.5, 100.2)
BOT = BOARD[1] + BOARD[3]
# Front view (screen side, B) is the mirror of this F-side view: board x 150.25 is the rider's left.
OUTLINE = [(112, 100), (138, 100), (150.25, 112.25), (150.25, BOT), (99.75, BOT), (99.75, 112.25)]
# Panels on the B side, top edge 22 mm below the board top for the 2.8-inch panel; the 3.5-inch panel sits 3.7 mm
# lower (its 25x25 patch needs the room) and runs 6.1 mm past the board bottom: its chin is the a35 tail's, not this
# board's (enclosure/params.py CASES).
SCREENS = {"2.8 寸 KD028（短壳）": (99.75, 122.0, 150.25, 191.7),
           "3.5 寸 KD035（长壳）": (98.87, 125.7, 151.13, 206.3)}
PATCH_AT = (125.0, 113.0)  # patch centre (B side), both sizes
# Sensor hub E73 (PROTOTYPE 2.7, 12.2): upright in the right forehead corner (F view), antenna strip up and out to the
# right board edge, above both panels. Its top edge sits just under the light-edge LED at the lower end of the right
# shoulder (light-uniformity pitch). EByte gives no keep-out size (manual 4.1): the keep-out is the antenna strip
# itself, widened to the board edge, on every copper layer. The module's own BLE/Wi-Fi antenna is an FPC on the inner
# shell at the chin (PROTOTYPE 2.7), so the board carries no other antenna.
HUB_AT = (143.95, 123.3)  # module body centre; body 12.0 x 17.2, strip the top 5.2 mm
KEEPOUT = {"E73 天线净空（规格书未给尺寸，按天线区画）": (HUB_AT[0] - 6.0, HUB_AT[1] - 8.6, 150.25, HUB_AT[1] - 3.4)}
# F-side area the screen adapters sit over, 3.0 mm above the board on the DF12 (hardware/adapter): only the
# socket inside (K4 and the light window are FIXED under the a28's lower right corner). The 3.5-inch adapter
# continues past the board bottom edge.
ADAPTER_AREA = ("屏转接板（F 面只放屏座）", (104.0, 183.6, 127.9, BOT - 0.25))
# The 2.8-inch panel FFC folds behind the panel and round the board's left edge (F view) onto the adapter's
# connector: F-side strip it lies on, no parts (待规格书: tail length and exit point, U1)
FPC_STRIP = ("屏排线（2.8 寸，F 面不放器件）", (99.75, 183.65, 104.3, 198.65))
# Back-cover posts (3 x 3 mm) press the F face here, centre POST_IN from the edge so they sit inside the cover's seal
# spigot (enclosure params POSTS, front frame -> board); [1] and [3] carry the locating pins. Rectangle corners
# below the shoulders and at the bottom: [1] top left and [3] bottom right sit on them; top right is the E73 antenna
# strip, so [0] sits on the rectangle's top line just left of the hub and the LED pads; bottom left is the 2.8-inch
# FFC strip and the a28, so [2] sits right of K4 and the a28.
POST_IN = 3.9
POSTS = [(141.2, 112.4), (BOARD[0] + POST_IN, 116.4), (130.0, BOT - POST_IN),
         (BOARD[0] + BOARD[2] - POST_IN, BOT - POST_IN)]
# Board stack-up: JLCPCB 4-layer 1.2 mm with 7628 prepreg between L1 and L2 (name and core thickness 待核 on the
# order page impedance calculator). Impedance (hardware/mainboard/stackup.py, skrf): 50 ohm CPWG = 0.35 mm line,
# 0.20 mm gap to the F ground pour; 90 ohm USB pair = 0.25 mm lines, 0.15 mm gap.
STACKUP = [("F.Cu", "copper", 0.035, None), ("dielectric 1", "prepreg", 0.2104, 4.4), ("In1.Cu", "copper", 0.0152, None),
           ("dielectric 2", "core", 0.6788, 4.6), ("In2.Cu", "copper", 0.0152, None), ("dielectric 3", "prepreg", 0.2104, 4.4),
           ("B.Cu", "copper", 0.035, None)]
THICKNESS = round(sum(t for _, _, t, _ in STACKUP), 4)
RF_W, RF_GAP, USB_W, USB_GAP = 0.35, 0.20, 0.25, 0.15
# Placement: FIXED parts first, then parts with a `near` spec at their anchor pin, then the rest at the next shelf
# spot of their group's region. Every part then goes to the nearest spot (rings of 0.2 mm) where its courtyard
# overlaps nothing on its side, stays 0.3 mm inside the outline and out of the keep-outs and post spots.
REGIONS = {
    "gnssrf": (112.5, 102.6, 124.6, 111.3), "gnss": (111.0, 124.5, 120.5, 130.5), "gsw": (110.0, 124.5, 117.0, 130.5),
    "ledd": (131.5, 102.4, 140.0, 110.5), "tca": (100.5, 112.5, 112.5, 127.0), "mcu": (112.0, 126.0, 138.0, 131.0),
    "k1": (141.0, 131.6, 149.6, 140.0), "k2": (100.5, 131.6, 108.0, 140.0), "k3": (100.5, 150.0, 108.0, 162.0),
    "k4": (128.0, 192.0, 144.0, 199.5), "k5": (141.0, 150.0, 149.6, 162.0), "sens": (137.6, 132.0, 146.0, 140.5),
    "bat": (100.5, 146.0, 112.0, 154.0), "gauge": (100.5, 166.0, 112.0, 178.0), "chg": (128.0, 160.0, 142.0, 180.0),
    "bb": (113.0, 166.0, 128.0, 182.0), "usb": (138.0, 140.0, 146.0, 180.0), "sdsw": (100.5, 147.5, 112.0, 153.0),
    "sd": (100.5, 136.0, 112.5, 148.0), "lcd": (112.0, 154.5, 138.0, 160.0), "lcdj": (111.0, 177.0, 130.0, 183.4),
    "asw": (128.5, 129.6, 137.4, 131.0), "ant": (133.4, 124.4, 137.6, 131.0), "wsw": (100.5, 153.0, 112.5, 158.5),
    "amp": (100.5, 130.5, 112.5, 138.5), "tp": (113.0, 158.0, 136.0, 166.0), "anttp": (112.0, 176.0, 130.0, 183.4),
    "wifitp": (100.5, 158.0, 112.5, 166.0), "dbg": (128.5, 184.0, 143.0, 196.0), "fid": (100, 100, 150, BOT),
    "hole": (100, 100, 150, BOT),
}
MCU_AT = (125.0, 143.0)
# Light-edge LED pads, light.md numbering: 4 up the board's right diagonal (front left shoulder, bottom to top), 4
# along the top edge (front left to right), 4 down the left diagonal. Equal pitch along each zone of the light block
# (light-uniformity.md: pad i at (i + 0.5) / 4 of the zone), the block's zones running LE_GROW past the board edge at
# each end (the outline offset by the shell wall, optics model current_zones). Where two zones meet at a shoulder
# corner the two end LEDs would overlap, so each keeps CORNER_MIN from that corner and the zone's four pads take
# one pitch between its end pads. Pads 1.3 mm in from the edge.
LE_GROW, CORNER_MIN, LED_IN = 1.15, 2.8, 1.3
ZONES = [((150.25, 112.25), (138.0, 100.0), 315, (False, True)), ((138.0, 100.0), (112.0, 100.0), 0, (True, True)),
         ((112.0, 100.0), (99.75, 112.25), 45, (True, False))]  # start, end, rotation, (start is a corner, end is)


def led_spots():
    out = {}
    for z, ((x0, y0), (x1, y1), rot, corner) in enumerate(ZONES):
        lb = ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
        ux, uy = (x1 - x0) / lb, (y1 - y0) / lb
        nx, ny = uy, -ux  # into the board for these three edges
        ideal = [(i + 0.5) * (lb + 2 * LE_GROW) / 4 - LE_GROW for i in range(4)]
        first = max(ideal[0], CORNER_MIN) if corner[0] else ideal[0]
        last = min(ideal[3], lb - CORNER_MIN) if corner[1] else ideal[3]
        for i in range(4):  # one pitch between the end pads
            d = first + (last - first) * i / 3
            out[f"led{4 * z + i}"] = (round(x0 + ux * d + nx * LED_IN, 3), round(y0 + uy * d + ny * LED_IN, 3), rot, "F")
    return out


LED_AT = led_spots()
FIXED = {  # key: (x, y, rot, side). Side keys stick 0.3 mm out of the board edge (PROTOTYPE 13.3 E1).
    "mcu": (*MCU_AT, 180, "F"), "gnss": (125.0, 117.8, 270, "F"), "patch": (*PATCH_AT, 0, "B"),
    "usb": (146.05, 169.0, 90, "F"), "tvs": (141.6, 162.2, 0, "F"), "esd": (141.0, 165.6, 0, "F"),
    "hub": (*HUB_AT, 0, "F"), "tca": (109.7, 121.2, 0, "F"), "x32": (133.6, 129.0, 0, "F"),
    # sensor hub SWD, one row for a pogo fixture or flying leads: SWDIO, SWCLK, GND, VDD top to bottom
    **{f"swd{i}": (136.3, 119.0 + 2.54 * i, 0, "F") for i in range(4)},
    # screen socket turned 180: on the adapters the data row then faces their middle, not their edge (routable)
    "lcd": (117.75, 188.1, 180, "F"), "alshole": (125.0, 195.0, 0, "F"),
    "k1": (148.2, 135.1, 90, "F"), "k5": (148.2, 155.0, 90, "F"), "k2": (101.8, 135.1, 270, "F"),
    "k3": (101.8, 155.0, 270, "F"), "k4": (125.0, BOT - 2.05, 0, "F"), "spk": (134.0, 197.1, 0, "B"),
    # barometer on the right edge, under the vent in the back cover (enclosure: vent on the back, ePTFE membrane)
    "baro": (147.0, 143.6, 0, "F"),
    # light-edge LEDs on the F side along the shoulders and the top edge, light out through the board edge
    **LED_AT,
    "ledd": (133.4, 105.8, 0, "F"),
    # GNSS: feed holes -> straps -> SAW -> pi -> RF_IN (pin 11, top left of the module), U.FL above
    "gsel18": (123.0, 107.6, 180, "F"), "gsel25": (126.9, 107.6, 0, "F"), "gselufl": (118.4, 104.9, 0, "F"),
    "gufl": (114.0, 107.3, 90, "F"), "saw": (120.3, 107.2, 90, "F"), "sawbyp": (120.3, 105.4, 0, "F"),
    "gc1": (118.0, 107.4, 0, "F"), "gl": (119.1, 109.1, 90, "F"), "gc2": (117.6, 109.1, 90, "F"),
    "gesd": (120.6, 109.1, 90, "F"),
    # power: charger and buck-boost by the USB end, gauge shunt next to the battery connector
    "chg": (135.0, 172.0, 0, "F"), "bb": (123.0, 172.0, 0, "F"), "bat2": (106.0, 178.4, 180, "F"),
    "ntc": (106.0, 168.05, 180, "F"), "bat3": (117.0, 162.5, 180, "F"), "shunt": (113.0, 180.0, 0, "F"),
    "gauge": (115.0, 175.5, 0, "F"), "sdn": (106.0, 142.5, 0, "F"), "sdsw": (106.0, 150.2, 0, "F"),
    "gsw": (113.5, 127.6, 0, "F"), "wsw": (106.5, 155.8, 0, "F"), "amp": (108.0, 134.5, 0, "F"),
    "ls_GNSS_RXD": (119.5, 127.4, 0, "F"), "ls_GNSS_TXD": (124.0, 127.4, 0, "F"), "ls_GNSS_PPS": (128.5, 127.4, 0, "F"),
    # net ties: pad 1 (power net) overlaps the shunt pad or the pack + pad, pad 2 (sense net) points away
    "srp": (111.4, 180.0, 180, "F"), "srn": (114.6, 180.0, 0, "F"), "fgbat": (107.0, 183.5, 270, "F"),
    "fid0": (113.0, 113.0, 0, "F"), "fid1": (147.5, 162.0, 0, "F"), "fid2": (141.5, 197.0, 0, "F"),
    "hole0": (*POSTS[1], 0, "F"), "hole1": (*POSTS[3], 0, "F"),
    # debug pads right of the a28 (uncovered with an adapter on), clear of the bottom posts
    **{f"dbg{i}": (134.0 + 2.7 * ((i - 1) % 3), 188.6 + 2.7 * ((i - 1) // 3), 0, "F") for i in range(1, 6)},
    "tpboot": (134.0, 194.0, 0, "F"), "tppa01": (136.0, 194.0, 0, "F"), "tp3v3": (138.0, 194.0, 0, "F"),
}
NO_LEGALIZE = {"mcu", "ledd", "gnss", "patch", "usb", "hub", "tca", "bat3", "lcd", "alshole",
               "k1", "k2", "k3", "k4", "k5",
               "spk", "gsel18", "gsel25", "gselufl", "gufl", "saw", "sawbyp", "gc1", "gl",
               "gc2", "gesd", "ntc", "bat2", "shunt", "srp", "srn", "fgbat", "hole0", "hole1", *LED_AT,
               "swd0", "swd1", "swd2", "swd3"}


def obstacles():
    """{side: [boxes]} no part may overlap: antenna keep-outs, the adapter area round the socket, the FFC strip, the
    patch feed holes and the back-cover posts. pcb() and place.py share it."""
    placed = {"F": [], "B": []}
    for kx0, ky0, kx1, ky1 in KEEPOUT.values():
        for s in "FB":
            placed[s].append((kx0, ky0, kx1, ky1))
    ax0, ay0, ax1, ay1 = ADAPTER_AREA[1]
    lx, ly = FIXED["lcd"][:2]
    lcd_box = (lx - 6.65, ly - 3.15, lx + 6.65, ly + 3.15)  # the socket courtyard
    placed["F"] += [(ax0, ay0, ax1, lcd_box[1]), (ax0, lcd_box[3], ax1, ay1), (ax0, lcd_box[1], lcd_box[0], lcd_box[3]),
                    (lcd_box[2], lcd_box[1], ax1, lcd_box[3]), FPC_STRIP[1]]
    for x, y in (PATCH_AT[0], PATCH_AT[1] - 3.2), (PATCH_AT[0] + 3.8, PATCH_AT[1] - 3.2):
        placed["F"].append((x - 1.4, y - 1.4, x + 1.4, y + 1.4))  # feed holes come through to F
    for px, py in POSTS:  # the post presses here; the two locating holes sit inside theirs
        placed["F"].append((px - 2, py - 2, px + 2, py + 2))
    return placed


def inside(px, py, poly=None):
    poly = poly or OUTLINE
    c = False
    for i in range(len(poly)):
        (x1, y1), (x2, y2) = poly[i], poly[i - 1]
        if (y1 > py) != (y2 > py) and px < x1 + (py - y1) * (x2 - x1) / (y2 - y1):
            c = not c
    return c


def edge_dist(px, py):
    import math
    d = 1e9
    for i in range(len(OUTLINE)):
        (ax, ay), (bx_, by_) = OUTLINE[i], OUTLINE[i - 1]
        dx, dy = bx_ - ax, by_ - ay
        t = max(0, min(1, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)))
        d = min(d, math.hypot(px - ax - t * dx, py - ay - t * dy))
    return d


def dress(P, f, p, netobj, padnet, fresh=True):
    """Everything on footprint f that comes from part p: ref, value, fields, flags, pad nets. pcb() and sync.py share
    it. fresh: also the text and silk layout of a footprint just loaded from the library."""
    f.SetReference(p["ref"])
    f.SetValue(p["val"])
    f.SetPath(P.KIID_PATH(f"/{uid('sheet', p['sheet'])}/{uid('sym', p['id'])}"))
    f.SetSheetfile(p["sheet"] + ".kicad_sch")
    f.SetSheetname(dict(SHEETS)[p["sheet"]])
    f.SetField("LCSC", p["lcsc"])
    f.GetFieldByName("LCSC").SetVisible(False)
    f.SetDNP(p["dnp"])
    f.SetExcludedFromBOM(p["fp"].startswith(NOBOM))
    f.SetExcludedFromPosFiles(p["fp"].startswith(("TestPoint:", "mainboard:Speaker", "mainboard:NPTH",
                                                  "NetTie:", "Fiducial:")))
    if fresh:
        f.Value().SetVisible(False)
        f.Reference().SetLayer(P.F_Fab if f.GetLayer() == P.F_Cu else P.B_Fab)  # dense board: refs on fab
        f.Reference().SetTextSize(P.VECTOR2I_MM(0.5, 0.5))
        f.Reference().SetTextThickness(P.FromMM(0.08))
        f.Reference().SetPosition(f.GetPosition())
        for item in f.GraphicalItems():  # dense board: footprint silk goes to fab (JLC places from the CPL file)
            if isinstance(item, P.PCB_TEXT) and item.GetText() == "REF**":
                item.SetText("${REFERENCE}")
            if item.GetLayer() in (P.F_SilkS, P.B_SilkS):
                item.SetLayer(P.F_Fab if item.GetLayer() == P.F_SilkS else P.B_Fab)
    for pad in f.Pads():
        n = padnet.get((p["ref"], pad.GetNumber()))
        pad.SetNet(netobj[n] if n else netobj[""])


def rule_area_specs():
    """[(name, layers, box, footprints_only)] for the keep-outs gen.py owns: antenna keep-outs on every copper layer
    (KEEPOUT) and the F-side strip the 2.8-inch FFC lies on (FPC_STRIP, the enclosure reads it)."""
    cu = ("F.Cu", "In1.Cu", "In2.Cu", "B.Cu")
    return [(name, cu, box, False) for name, box in KEEPOUT.items()] + [(FPC_STRIP[0], ("F.Cu",), FPC_STRIP[1], True)]


def shape_rule_area(P, b, z, spec):
    """Give zone z the name, layers, rectangle and rules of spec (a new zone or one sync.py reuses)."""
    name, layers, (x0, y0, x1, y1), footprints_only = spec
    ls = P.LSET()
    for l in layers:
        ls.AddLayer(b.GetLayerID(l))
    z.SetLayerSet(ls)
    z.SetZoneName(name)
    z.SetIsRuleArea(True)
    z.SetDoNotAllowTracks(not footprints_only)
    z.SetDoNotAllowVias(not footprints_only)
    z.SetDoNotAllowCopperPour(not footprints_only)
    z.SetDoNotAllowPads(False)
    z.SetDoNotAllowFootprints(footprints_only)
    o = P.SHAPE_POLY_SET()  # z.Outline() is a bare pointer on a board loaded from disk
    o.NewOutline()
    for px, py in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
        o.Append(P.FromMM(px), P.FromMM(py))
    z.SetOutline(o)
    o.thisown = False  # the zone owns its outline now; python freeing it too crashes SaveBoard


def rule_areas(P, b):
    for spec in rule_area_specs():
        z = P.ZONE(b)
        shape_rule_area(P, b, z, spec)
        b.Add(z)


def owned_rule_area(name):
    """A rule area gen.py draws (sync.py reshapes it): an antenna keep-out or the FFC strip."""
    return "天线净空" in name or name == FPC_STRIP[0]


def load_fp(P, fp):
    lib, name = fp.split(":")
    f = P.FootprintLoad(os.path.join(HERE, NAME + ".pretty") if lib == NAME else
                        os.path.join(KICAD, "footprints", lib + ".pretty"), name)
    f.SetFPIDAsString(fp)
    return f


def pcb(netlist, path=None):
    """First board: footprints placed by FIXED, near and REGIONS (place.py improves it), outline, zones, stack-up.
    Once mainboard.kicad_pcb exists, its placement and copper are source data: sync.py updates it instead."""
    import math
    import pcbnew as P
    P.KIID.SeedGenerator(2)
    b = P.BOARD()
    b.SetCopperLayerCount(4)
    netobj, padnet = {"": b.FindNet(0)}, {}
    for n, nodes in read_netlist(netlist).items():
        netobj[n] = P.NETINFO_ITEM(b, n)
        b.Add(netobj[n])
        for ref, pin in nodes:
            padnet[ref, pin] = n

    def box(f):
        cy = f.GetCourtyard(P.F_CrtYd if f.GetLayer() == P.F_Cu else P.B_CrtYd)
        bb = cy.BBox() if cy.OutlineCount() else f.GetBoundingBox(False)
        return [P.ToMM(v) for v in (bb.GetLeft(), bb.GetTop(), bb.GetRight(), bb.GetBottom())]

    placed = obstacles()  # courtyard boxes

    def free(bx, side):
        x0, y0, x1, y1 = bx
        if any(x0 < q[2] and x1 > q[0] and y0 < q[3] and y1 > q[1] for q in placed[side]):
            return False
        return all(inside(px, py) and edge_dist(px, py) >= 0.3 for px, py in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)))

    def legalize(f, side, tx, ty):
        l, t, r, bt = box(f)
        fx, fy = P.ToMM(f.GetX()), P.ToMM(f.GetY())
        ox0, oy0, ox1, oy1 = l - fx, t - fy, r - fx, bt - fy
        for k in range(0, 120):
            rad = 0.2 * k
            n = max(1, int(2 * math.pi * rad / 0.2))
            for j in range(n):
                a = 2 * math.pi * j / n
                x, y = tx + rad * math.cos(a), ty + rad * math.sin(a)
                bx = (x + ox0, y + oy0, x + ox1, y + oy1)
                if free(bx, side):
                    f.SetPosition(P.VECTOR2I_MM(x, y))
                    return bx
        print(f"warning: no free spot for {f.GetReference()} near ({tx:.1f}, {ty:.1f})")
        f.SetPosition(P.VECTOR2I_MM(tx, ty))
        return (tx + ox0, ty + oy0, tx + ox1, ty + oy1)

    fps, shelf = {}, {}
    anchors = {q["near"][0] for q in PARTS if q["near"]}  # an anchor goes down before the parts placed off it
    order = sorted(PARTS, key=lambda q: (q["key"] not in FIXED, q["key"] not in anchors, q["near"] is None))
    for p in order:
        f = load_fp(P, p["fp"])
        b.Add(f)
        fps[p["ref"]] = f
        f.SetReference(p["ref"])
        f.SetPosition(P.VECTOR2I_MM(0, 0))
        side = "F"
        if p["key"] in FIXED:
            x, y, r, side = FIXED[p["key"]]
            if side == "B":
                f.Flip(f.GetPosition(), P.FLIP_DIRECTION_TOP_BOTTOM)
            f.SetOrientationDegrees(r)
            f.SetPosition(P.VECTOR2I_MM(x, y))
            placed[side].append(box(f) if p["key"] in NO_LEGALIZE else legalize(f, side, x, y))
        elif p["near"]:
            key, pin, dist, rot = p["near"]
            anchor = fps[next(q["ref"] for q in PARTS if q["key"] == key)]
            pad = next(pd for pd in anchor.Pads() if pd.GetNumber() == pin)
            px, py = P.ToMM(pad.GetX()), P.ToMM(pad.GetY())
            ax, ay = P.ToMM(anchor.GetX()), P.ToMM(anchor.GetY())
            d = math.hypot(px - ax, py - ay) or 1
            ux, uy = (px - ax) / d, (py - ay) / d
            if key == "mcu":  # QFN: straight out of the side the pin is on
                ux, uy = (math.copysign(1, ux), 0) if abs(ux) > abs(uy) else (0, math.copysign(1, uy))
            if rot is None:  # pad 1 toward the pin
                rot = round(math.degrees(math.atan2(-uy, ux)) / 90) * 90 % 360
            f.SetOrientationDegrees(rot)
            placed["F"].append(legalize(f, "F", px + ux * dist, py + uy * dist))
        else:
            x0_, y0_, x1_, y1_ = REGIONS[p["grp"]]
            cx, cy, rh = shelf.setdefault(p["grp"], [x0_, y0_, 0])
            l, t, rr, bt = box(f)
            w_, h_ = rr - l, bt - t
            if cx + w_ > x1_ and cx > x0_:
                cx, cy, rh = x0_, cy + rh + 0.2, 0
            if cy + h_ > y1_:
                cx, cy, rh = x0_, y0_, 0
            shelf[p["grp"]] = [cx + w_ + 0.2, cy, max(rh, h_)]
            placed["F"].append(legalize(f, "F", cx - l, cy - t))
        dress(P, f, p, netobj, padnet)

    def poly(layer, pts, width=0.1):
        s = P.PCB_SHAPE(b, P.SHAPE_T_POLY)
        s.SetPolyPoints([P.VECTOR2I_MM(px, py) for px, py in pts])
        s.SetLayer(layer)
        s.SetWidth(P.FromMM(width))
        s.SetFilled(False)
        b.Add(s)

    rect = lambda x0, y0, x1, y1: [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    poly(P.Edge_Cuts, OUTLINE)
    for sx0, sy0, sx1, sy1 in SCREENS.values():
        poly(P.B_Fab, rect(sx0, sy0, sx1, sy1))  # panel outlines (B side)
    poly(P.B_Fab, rect(PATCH_AT[0] - 9, PATCH_AT[1] - 9, PATCH_AT[0] + 9, PATCH_AT[1] + 9))
    poly(P.F_Fab, rect(*ADAPTER_AREA[1]))
    texts = [("openride mainboard v0.3", 125, 150, P.F_Fab, 1.0),
             ("屏区（背面）：2.8 寸 y 122–191.7，3.5 寸 y 125.7–206.3", 125, 160, P.B_Fab, 0.8),
             ("GNSS 贴片（背面）18×18 / 25×25", 125, 121.0, P.B_Fab, 0.8),
             (ADAPTER_AREA[0], 114.25, 193.0, P.F_Fab, 0.7)]
    for key in ("bat2", "bat3"):  # battery polarity at each pack connector (dft/pi F16)
        f = fps[next(q["ref"] for q in PARTS if q["key"] == key)]
        for pd in f.Pads():
            if pd.GetNumber() == "1":
                texts.append(("+", P.ToMM(pd.GetX()), P.ToMM(pd.GetY()) - 2.6, P.F_SilkS, 1.2))
            if pd.GetNumber() in ("2", "3") and pd.GetNetname() == "GND":
                texts.append(("−", P.ToMM(pd.GetX()), P.ToMM(pd.GetY()) - 2.6, P.F_SilkS, 1.2))
    for text, x, y, layer, size in texts:
        t = P.PCB_TEXT(b)
        t.SetText(text)
        t.SetPosition(P.VECTOR2I_MM(x, y))
        t.SetLayer(layer)
        t.SetTextSize(P.VECTOR2I_MM(size, size))
        t.SetTextThickness(P.FromMM(0.15))
        if layer in (P.B_SilkS, P.B_Fab):
            t.SetMirrored(True)
        b.Add(t)

    def zone(layers, pts, net, name):
        z = P.ZONE(b)
        ls = P.LSET()
        for l in layers:
            ls.AddLayer(l)
        z.SetLayerSet(ls)
        z.SetZoneName(name)
        z.SetNet(netobj[net])
        z.SetLocalClearance(P.FromMM(RF_GAP))  # also the CPWG gap of the RF lines on F
        z.SetMinThickness(P.FromMM(0.2))
        z.SetPadConnection(P.ZONE_CONNECTION_FULL)
        z.SetIslandRemovalMode(P.ISLAND_REMOVAL_MODE_ALWAYS)
        o = z.Outline()
        o.NewOutline()
        for px, py in pts:
            o.Append(P.FromMM(px), P.FromMM(py))
        b.Add(z)

    inset = [(112.1, 100.3), (137.9, 100.3), (149.95, 112.35), (149.95, BOT - 0.3), (100.05, BOT - 0.3), (100.05, 112.35)]
    inset2 = [(112.5, 101.3), (137.5, 101.3), (148.95, 112.75), (148.95, BOT - 1.3), (101.05, BOT - 1.3), (101.05, 112.75)]
    zone([P.In1_Cu], inset, "GND", name="GND")  # L2: solid reference everywhere except the antenna keep-outs
    zone([P.F_Cu], inset, "GND", name="GND_F")
    zone([P.B_Cu], inset, "GND", name="GND_B")  # under the patch and behind the screens
    zone([P.In2_Cu], inset2, "+3V3", name="+3V3")
    rule_areas(P, b)
    b.SetLayerType(P.In1_Cu, P.LT_POWER)
    b.SetLayerType(P.In2_Cu, P.LT_POWER)
    ds = b.GetDesignSettings()
    ds.SetBoardThickness(P.FromMM(THICKNESS))
    ds.SetAuxOrigin(P.VECTOR2I_MM(BOARD[0], BOARD[1] + BOARD[3]))
    path = path or os.path.join(HERE, NAME + ".kicad_pcb")
    P.SaveBoard(path, b)
    stackup(path)
    project()  # SaveBoard rewrites .kicad_pro with default rules


def stackup(path):
    """Write the JLCPCB 4-layer stack-up, ENIG finish and green mask into the board file (no pcbnew API for it)."""
    text = open(path, encoding="utf-8").read()
    layers = ['(layer "F.SilkS" (type "Top Silk Screen") (color "White"))',
              '(layer "F.Paste" (type "Top Solder Paste"))',
              '(layer "F.Mask" (type "Top Solder Mask") (color "Green") (thickness 0.01))']
    for name, kind, t, er in STACKUP:
        if kind == "copper":
            layers.append(f'(layer "{name}" (type "copper") (thickness {t}))')
        else:
            layers.append(f'(layer "{name}" (type "{kind}") (thickness {t}) (material "FR4") (epsilon_r {er}) '
                          f'(loss_tangent 0.02))')
    layers += ['(layer "B.Mask" (type "Bottom Solder Mask") (color "Green") (thickness 0.01))',
               '(layer "B.Paste" (type "Bottom Solder Paste"))',
               '(layer "B.SilkS" (type "Bottom Silk Screen") (color "White"))']
    st = ('(stackup ' + " ".join(layers) + ' (copper_finish "ENIG") (dielectric_constraints yes) '
          '(edge_connector no) (castellated_pads no) (edge_plating no))')
    text = re.sub(r"\(stackup .*?\(edge_plating no\)\)\s*", "", text, flags=re.S)
    text = text.replace("\t(setup\n", f"\t(setup\n\t\t{st}\n", 1)
    text = re.sub(r"\(general\s*\(thickness [\d.]+\)", f"(general\n\t\t(thickness {THICKNESS})", text, count=1)
    open(path, "w", encoding="utf-8").write(text)


# Net classes for the routing that comes later (track width mm, nets); every net not listed is Default
ROUTE = {
    "RF": (RF_W, ["GNSS_FEED18", "GNSS_FEED25", "GNSS_M", "GNSS_F", "GNSS_UFL", "GNSS_RF"]),
    "USB": (0.2, ["USB_DP", "USB_DM", "USB_P", "USB_N"]),
    "XTAL": (0.1, ["XTAL32K_XI", "XTAL32K_XO"]),  # HW57 3.3: top layer, <= 10 mm, 0.1 mm, guarded
    "POWER": (0.3, ["VBUS", "PMID", "VSYS", "BAT", "BATP", "CHG_SW", "BB_L1", "BB_L2", "BB_OUT", "AMP_VDD",
                    "LED_VSYS", "LCD_VSYS", "SPK_P", "SPK_N", "AMP_OUTP", "AMP_OUTN", "+3V3_WIFI"]),
    "RAIL": (0.3, ["+3V3_SD", "+3V3_GNSS", "GNSS_VCC", "+3V3_ANT", "ANT_VCC", "CHG_REGN",
                   "CHG_BTST", "GNSS_BCKP", "GNSS_2V8", "+3V3_SENS", "LED_VCC"]),
    "MCU_RAIL": (0.2, ["FG_VDD", "VBATS"]),
}
VIA = (0.5, 0.2)  # diameter, drill: 0.15 ring (JLC minimum) + 0.1 clearance
DEFAULT_W = 0.15


def project():
    cls = lambda name, w, prio: {
        "name": name, "clearance": 0.1, "track_width": w, "via_diameter": VIA[0], "via_drill": VIA[1],
        "microvia_diameter": 0.3, "microvia_drill": 0.1, "diff_pair_width": USB_W, "diff_pair_gap": USB_GAP,
        "diff_pair_via_gap": 0.25, "wire_width": 6, "bus_width": 12, "line_style": 0, "priority": prio,
        "pcb_color": "rgba(0, 0, 0, 0.000)", "schematic_color": "rgba(0, 0, 0, 0.000)"}
    pro = {
        "board": {"design_settings": {
            "defaults": {},
            "rules": {"min_clearance": 0.1, "min_track_width": 0.1, "min_via_diameter": 0.4,
                      "min_through_hole_diameter": 0.2, "min_via_annular_width": 0.1,
                      "min_hole_clearance": 0.25, "min_hole_to_hole": 0.25, "min_copper_edge_clearance": 0.2,
                      "min_silk_clearance": 0.0, "min_text_height": 0.5, "min_text_thickness": 0.08},
            "track_widths": [], "via_dimensions": [], "diff_pair_dimensions": [], "drc_exclusions": [],
            # footprints differ from the library on purpose: their silk moved to the fab layer (pcb())
            "rule_severities": {"lib_footprint_mismatch": "ignore"}}},
        "meta": {"filename": NAME + ".kicad_pro", "version": 3},
        "net_settings": {"meta": {"version": 4},
                         "classes": [cls("Default", DEFAULT_W, 2147483647)]
                         + [cls(c, w, i) for i, (c, (w, _)) in enumerate(ROUTE.items())],
                         "net_colors": None, "netclass_assignments": None,
                         "netclass_patterns": [{"netclass": c, "pattern": n} for c, (_, ns) in ROUTE.items()
                                               for n in ns]},
        "sheets": [[uid("root"), "Root"]] + [[uid("sheet", s), t] for s, t in SHEETS],
        "text_variables": {},
    }
    json.dump(pro, open(os.path.join(HERE, NAME + ".kicad_pro"), "w", encoding="utf-8"), indent=2, ensure_ascii=False)
    dru = os.path.join(HERE, NAME + ".kicad_dru")
    if os.path.exists(dru):
        os.remove(dru)


if __name__ == "__main__":
    step = sys.argv[1]
    if step == "sch":
        schematic()
        project()
    elif step == "fp":
        footprints()
    elif step == "pcb":
        pcb(sys.argv[2])
    elif step == "check":  # the exported netlist joins exactly the pins the parts table names
        got = {n.lstrip("/"): sorted(v) for n, v in read_netlist(sys.argv[2]).items()
               if not n.startswith("unconnected-")}
        want = {n: sorted(v) for n, v in nets().items()}
        bad = {n for n in set(got) | set(want) if got.get(n) != want.get(n)}
        assert not bad, {n: (got.get(n), want.get(n)) for n in sorted(bad)[:5]}
        print(f"netlist matches parts table: {len(want)} nets")
    elif step == "zones":  # filling needs a board loaded from disk (crashes on the in-memory one)
        import pcbnew as P
        path = os.path.join(HERE, NAME + ".kicad_pcb")
        b = P.LoadBoard(path)
        P.ZONE_FILLER(b).Fill(b.Zones())
        P.SaveBoard(path, b)
