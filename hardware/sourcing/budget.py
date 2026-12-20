"""Compare BOM targets with public price tiers and estimate riding endurance."""

import argparse
import csv
import math
from decimal import Decimal
from pathlib import Path


def cost(parts, batch, usd):
    target = partial = forecast = Decimal(0)
    missing = []
    for part in parts:
        allowance = Decimal(part["target_cny"])
        target += allowance
        if not part["tiers"]:
            missing.append(part["id"])
            forecast += allowance
            continue
        tiers = {int(n): Decimal(p) for n, p in
                 (pair.split(":") for pair in part["tiers"].split())}
        required = max(batch * int(part["qty"]), min(tiers))
        multiple = int(part.get("multiple") or 1)
        required = (required + multiple - 1) // multiple * multiple
        price = tiers[max(n for n in tiers if n <= required)]
        amount = price * required * {"USD": usd, "CNY": 1}[part["currency"]] / batch
        partial += amount
        forecast += amount
    return target, partial, forecast, missing


USABLE_MWH_PER_MAH = 3.7 * 0.85
TARGET_HOURS = 20


def daytime_led(normal, high, duty_percent):
    """High mode replaces normal mode for this percentage of riding time."""
    if not 0 <= duty_percent <= 100:
        raise ValueError("高亮时长占比应在 0 到 100 之间")
    if high is None:
        if duty_percent:
            raise ValueError("指定高亮时长时须提供 --led-high")
        return normal
    if high < normal:
        raise ValueError("高亮总功耗不能低于普通模式")
    return normal + (high - normal) * duty_percent / 100


def required_mah(load):
    return math.ceil(load * TARGET_HOURS / USABLE_MWH_PER_MAH)


def endurance(mah, led, backlight):
    # mAh × V = mWh. Usable fraction includes conversion losses and reserve.
    energy = mah * USABLE_MWH_PER_MAH
    load = 120 + 40 + backlight + 80 + 20 + led + 30
    return load, energy / load, energy / TARGET_HOURS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--usd", type=Decimal, default=Decimal("7.10"), help="CNY per USD")
    parser.add_argument("--mah", type=int, default=3520)
    parser.add_argument("--led", type=int, default=100, help="普通时段光边平均功耗 (mW)")
    parser.add_argument("--led-high", type=int, help="高亮时段光边总功耗 (mW)")
    parser.add_argument("--led-duty", type=float, default=0, help="高亮占全程百分比 (0–100)")
    parser.add_argument("--backlight", type=int, default=140, help="average mW")
    args = parser.parse_args()
    if (not args.usd.is_finite() or args.usd <= 0 or args.mah <= 0
            or min(args.led, args.backlight) < 0):
        parser.error("汇率和容量须为正数，功耗不能为负")
    try:
        led = daytime_led(args.led, args.led_high, args.led_duty)
    except ValueError as error:
        parser.error(str(error))
    with Path(__file__).with_name("parts.csv").open(encoding="utf-8") as f:
        parts = list(csv.DictReader(f))
    print(f"元/台，假定 1 USD = {args.usd} CNY。缺价项以目标代入，仅用于筛选。")
    for batch in (1, 5, 20, 100):
        target, partial, forecast, missing = cost(parts, batch, args.usd)
        print(f"{batch:3} 台  目标 {target}  公开价小计 {partial:.2f}  "
              f"混合估算 {forecast:.2f}  距 400 元 {400 - forecast:+.2f}")
    print("缺少价格，无法判断实际达标情况：" + " ".join(missing)
          if missing else "参考价齐全，仍须核实采购条件")
    load, hours, limit = endurance(args.mah, led, args.backlight)
    print(f"光边平均 {led:g} mW（高亮占 {args.led_duty:g}%）  背光平均 {args.backlight} mW")
    print(f"{args.mah} mAh  平均 {load:g} mW  估算 {hours:.2f} h  "
          f"{TARGET_HOURS} h 功耗上限 {limit:.1f} mW  至少 {required_mah(load)} mAh")


if __name__ == "__main__":
    main()
