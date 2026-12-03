"""Which module pin may carry which signal: the limits the pin assignment (place.py, T2) works inside.

Sources: HW57 = SiFli SF32LB57x-HW-Application.md, UM57 = UM5701 SF32LB57x user manual chapter 5. Read by place.py
(search space) and test_gen.py (the committed pinmap.json obeys them).
"""
EXPOSED = [0, 1, *range(6, 12), *range(18, 57)]  # PA12-PA17 run to the module's NOR (Wiki57)

# IO MUX functions that exist on one pin only (HW57 table 2-6-1), boot straps (HW57 table 2-9-2), the long-press
# power key (HW57 4.7.1), and PA00/PA01, which are the Wi-Fi SDIO D2/D3 inside the module.
FIXED = {0: "BOOT", 1: "SWD_SEL", 6: "SD_D2", 7: "SD_D3", 8: "SD_CLK", 9: "SD_CMD", 10: "SD_D0", 11: "SD_D1",
         18: "DBG_RXD", 19: "DBG_TXD", 22: "XTAL32K_XI", 23: "XTAL32K_XO", 34: "PWR_KEY", 35: "USB_DP", 36: "USB_DM"}

GPADC = set(range(28, 39))                 # CH0-CH10, HW57 2.8.9; analog reaches a pin only through IO MUX f15
WAKE = set(range(33, 43))                  # HW57 table 2-2-2 (UM57 5.10 also lists PA24-PA27: not relied on)
PULL_UP_AT_RESET = {11, 18, 26, 27, 39, 40, 41, 42}   # UM57 5.4, 10-40 kOhm; every other exposed pin pulls down
HIGH_AT_POWER_UP = {21}                    # UM57 5.13: drives itself high at power-up and when leaving hibernate

ANALOG = {"LCD_ID", "HW_ID"}
WAKES = {"KEY2", "KEY3", "KEY4", "IMU_INT1", "SYS_INT"}  # KEY5 is on TCA9535 and wakes the chip through SYS_INT
# Off until firmware turns them on: a load switch or backlight enable with a pull-down. On a pin that pulls up at
# reset (10-40k against 100k) or drives high, the switch would turn on before firmware runs.
OFF_AT_RESET = {"GNSS_EN", "ANT_PWR_EN", "WIFI_PWR_EN", "BL_PWM"}
# The only signals PA21's power-up high cannot hurt: outputs into an input that tolerates a short high (UART TX and
# RTS idle high, CS high = deselected, the screen bus ignores strobes while the panel is in reset).
HIGH_IS_HARMLESS = {"GNSS_RXD", "ANT_TXD", "ANT_RTS", "LCD_WR", "LCD_DC", "LCD_CS", *(f"LCD_D{i}" for i in range(8))}
# Pulled up on the board: on a pin that pulls down at reset they sit at a divider until firmware drops the internal
# pull (PROTOTYPE 3.1). Allowed, but the assignment prefers pull-up pins for them (place.py PULL_MISMATCH).
PULLED_UP = {"KEY2", "KEY3", "KEY4", "I2C_SCL", "I2C_SDA", "SYS_INT", "LCD_CS"}


def allowed(signal):
    """Set of PA numbers `signal` may sit on."""
    fixed = {v: k for k, v in FIXED.items()}
    if signal in fixed:
        return {fixed[signal]}
    ok = set(EXPOSED) - set(FIXED)
    if signal in ANALOG:
        ok &= GPADC
    if signal in WAKES:
        ok &= WAKE
    if signal in OFF_AT_RESET:
        ok -= PULL_UP_AT_RESET
    if signal not in HIGH_IS_HARMLESS:
        ok -= HIGH_AT_POWER_UP
    return ok


def violations(pa):
    """Every rule the map {PA: signal} breaks, as text; [] when it is legal."""
    out = [f"PA{k:02d} {v}: allowed only on {sorted(allowed(v))}" for k, v in pa.items() if k not in allowed(v)]
    out += [f"PA{k:02d} is not an exposed pin" for k in pa if k not in EXPOSED]
    out += [f"{v} on two pins" for v in set(pa.values()) if list(pa.values()).count(v) > 1]
    out += [f"PA{k:02d} must stay {v}" for k, v in FIXED.items() if pa.get(k) != v]
    return out
