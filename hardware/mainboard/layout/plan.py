"""Pre-placement study only. No KiCad files are written."""

import csv
import json
import math
from html import escape
from pathlib import Path

here = Path(__file__).resolve().parent
board = json.loads((here.parent / "mechanical.json").read_text())
# Guide coordinates only. Imported from the matching 38c76fa v2 land patterns,
# plus KiCad 9 R/C/L5, U22, U23, U30 and D30. Heights are planning allowances.
guides = json.loads((here / "guides.json").read_text())
rows = list(csv.DictReader((here.parent / "connections.csv").open()))
refs = {r["ref"]: r for r in rows if r["group"] != "ports"}
nets = {(r["ref"], r["pad_or_logical_port"]): r["net"] for r in rows}
parts, pads, routes = {}, {}, []
guides["J1"] = [
    "GT-USB-9069B / drill guides",
    [
        [p["pad"], *[float(p[k]) for k in ("dx_right", "dy_down", "guide_x", "guide_y")]]
        for p in csv.DictReader((here.parent / "usb.csv").open())
    ],
]
qfn = []
for i in range(20):
    v = (i - 9.5) * 0.35
    for n, (x, y) in enumerate([(-3.95, v), (v, 3.95), (3.95, -v), (-v, -3.95)]):
        qfn.append([str(i + 1 + n * 20), x, y, *([0.17, 0.65] if n % 2 else [0.65, 0.17])])
guides["U9"] = ["S31 QFN80 pitch .35", qfn + [["81", 0, 0, 6.5, 6.5]]]
for key in ("AE1", "J20", "J21", "L30", "U21", "D2", "D11", "U32", "Y2"):
    guides[key] = [refs[key]["value"] + " / TBD", []]


def put(ref, x, y, w, h, z, side="F", rot=0, key=None):
    r = refs[ref]
    assert ref not in parts
    package, local = guides[key or ref]
    theta = math.radians(rot)
    co, si = round(math.cos(theta), 10), round(math.sin(theta), 10)

    def bounds(a, b):
        return abs(co)*a + abs(si)*b, abs(si)*a + abs(co)*b

    w, h = bounds(w, h)
    ps = []
    for p, a, b, c, d in local:
        if side == "B" and ref != "J1":
            a = -a
        a, b = co*a - si*b, si*a + co*b
        c, d = bounds(c, d)
        ps.append([p, round(x + a, 4), round(y + b, 4), round(c, 4), round(d, 4), nets.get((ref, p), "")])
        w, h = max(w, 2 * abs(a) + c), max(h, 2 * abs(b) + d)
    pads[ref] = ps
    parts[ref] = {
        "x": round(x, 4),
        "y": round(y, 4),
        "side": side,
        "rotation": rot,
        "w": round(w, 4),
        "h": round(h, 4),
        "z": z,
        "group": r["group"],
        "source": package,
        "value": r["value"],
        "dnp": int(r["dnp"]),
    }


def line(names, x, y, dx=3, dy=0, side="F", rot=0):
    for i, ref in enumerate(names.split()):
        key = (
            "TP1"
            if ref.startswith("TP")
            else "NT1"
            if ref.startswith("NT")
            else (
                ref
                if ref in ["D1", "D2", "D5", "D10", "D11", "R9"]
                else "D4"
                if ref.startswith("D")
                else "R"
                if ref.startswith("R") or ref in ["L3", "FB1"]
                else "C"
            )
        )
        z = {"TP1": 0, "NT1": 0, "D1": 1.2, "D10": 1.2}.get(key, 0.9)
        w, h = (4, 2) if key in ["D2", "D11"] else (0, 0)
        put(ref, x + i * dx, y + i * dy, w, h, z, side, rot, key)


x, y, _ = board["gnss"]
put("AE1", x, y, *board["gnss_max"])
for ref, x, y, angle in board["leds"]:
    put(ref, x, y, 3, 2, 1.6, rot=angle, key="D12")
u = board["usb"]
put("J1", u["x"], u["y"], u["width"], u["length"], u["height"], "B")
for i, y in enumerate(board["keys_left_y"]):
    put(["SW1", "SW5"][i], -23.8, y, 5, 3, 2, "B", 270, "SW1")
for i, y in enumerate(board["keys_right_y"]):
    put(["SW2", "SW3"][i], 23.8, y, 5, 3, 2, "B", 90, "SW1")
put("SW4", board["chin_key_x"], 119.8, 5, 3, 1.6, "F", 180, "SW1")
put("U15", 13, 17.35, 12.2, 16, 2.5)
put("U19", 4.5, 23.538, 1.4, 1.1, 0.8)
put("J5", -15, 17, 4.4, 4.2, 2.5, "B")
line("R56 R57 L3 D11 C47 C48", -10, 15, 0, 1.85, "B")
line("R59 R60 FB1 C37 C38 C39 C40 C41 C42", -21, 26.3, 2.9)
line("D10", 23, 26)
for i in range(3):
    put("U" + str(16 + i), -14 + i * 5, 31, 3.8, 3.2, 1.4, key="U6")
line("C43 C44 C45 C46", -15, 34, 3.3)
line("TP32 TP33 TP34 TP35 TP36", -22.6, 23, 1.35, 0)
put("U21", -1, 8, 5.6, 5.6, 1, "B", 180)
line("C57 C58 C59 R83 R84 R85 R86", -7, 6, 0, 1.5, "B")
put("U9", 10, 34, 8, 8, 1, rot=180)
put("U23", 6, 21.4, 8.3, 5.3, 2.16, "B", 180)
line("C125 C126 R106 R107 R108", 12, 19, 0, 1.45, "B")
put("Y2", 13, 42, 3.2, 2.5, 1)
put("L5", 13, 39.5, 1, 0.5, 0.4)
line("C102 C103", 9.5, 42, 7)
line("C104 C118 C119 C120 R101 C101", 16, 32, 0, 1.4)
line("C105 C106 C107 C114 C115 C116 C117", 4, 31, 0, 1.5)
line("C108 C109 C110 C111 C112 C113 C127", 5, 28.1, 1.5, 0, "F", 90)
line("R102 R103 R104 R105", 8, 45)
line("TP60 TP61 TP62 TP63 TP64 TP65", 18.3, 30, 0, 2)
line("R1 R2", 0.5, 31.7, 0, 1.4)
put("U11", 16, 11, 8.5, 8.5, 1.3, "B")
line("R47 R48 R49 R50 R51 R52", 1, 14, 1.4, 0, "B", 90)
line("R92 R93 R94 R95 R96 C30 C31", 22, 10, 0, 1.5, "B")
put("U12", -1, 59, 3, 2.5, 1)
put("U13", -22, 75, 2, 2, 1)
put("U14", -23.6, 45, 1, 1, 0.6)
line("C32 C33 C34 C35 C36", -6, 62)
line("R53 R54 R55", -4, 56)
line("TP28 TP29 TP30 TP31", -4, 52)
put("U10", -14, 60, 7.2, 7.8, 1.2)
put("Q1", -14, 68, 3.5, 3, 1.3)
line("C28 C29 R27 R28 R29 R30 R31", -18, 54)
line("D4 D5 R35 R36 R37 R38", -21, 40, 0, 2)
line("D6 R39 R40", 21, 37, 0, 2)
line("D7 R41 R42", 21, 58, 0, 2)
line("D8 R43 R44", -3, 116)
line("D9 R45 R46", -21, 58, 0, 2)
line("TP25 TP26 TP27", -17, 72)
put("U20", 17, 112.8, 12, 17.2, 2.5, "B", 180)
line("C54 C55 C56 R77 R78 R79 R80 R81 R82", 8, 103, 0, 1.6, "B")
line("TP41 TP42 TP43 TP44 TP45 TP46 TP47 TP48 TP49 TP50", 5, 99, 2)
put("U22", 16, 78, 6, 5, 1.75)
line("C60 C61 C62 C63 C64 C65", 9, 74)
line("R88 R89 R90 R91", 10, 82)
put("J7", 6, 119.5, 9, 3, 0.1, "B")
put("U4", -3, 87, 2.5, 2.6, 1)
put("L2", 0, 87, 2.5, 2, 1.2, rot=90)
line("C10 C11 C12 C13", -6, 84, 3.5)
line("R11 R12 R13 R14", -6, 90)
for i in range(3):
    put("U" + str(5 + i), -16 + i * 6, 77, 3.8, 3.2, 1.4, key="U5" if not i else "U6")
line("C14 C15 C16 C17 C18 C19 C20 C22", -19, 80)
line("R15 R16 R17 R18", -18, 82)
line("TP5 TP6 TP7 TP9", -18, 85)
put("U1", -12, 111, 3.6, 3, 1.4, rot=90)
put("J3", -6, 109, 10.4, 10, 6.5, "B")
put("U2", -9, 101, 4, 4, 1)
put("L1", -8, 96, 3.2, 2.5, 1.2)
put("U3", 0, 105, 1.6, 1.6, 0.8)
line("C1 C2 C3 C4", -13.2, 96, 0, 2.1)
line("C5 C6 C7 C8 C9 C66", -4, 98, 0, 1.8)
line("D1", -18, 105)
line("D2 R3 R4", -23.3, 107, 0, 2.2)
line("NT1 NT2 NT3", -1, 108, 2)
line("R5 R6 R7 R8 R9 R10", -7.5, 105, 0, 1.8)
line("TP1 TP2 TP3 TP4", -12, 92)
for i in range(3):
    line(" ".join(f"R{200 + i * 8 + j}" for j in range(8)), -11, 37 + i * 3.5, 1.45, 0, "F", 90)
line(" ".join(f"R{j}" for j in range(224, 233)), -5, 70, 1.5, 0, "F", 90)
put("J20", 7, 65.8, 25, 4.5, 1.6)
put("J21", 17, 51, 8, 5, 1.6)
put("U30", 8.5, 59, 3.2, 2.2, 1.1)
put("U31", 3, 113, 3.6, 3, 1.3, "B", key="U6")
put("U32", -20.3, 18.9, 7, 3, 2.6)
put("U33", 8, 51, 3.6, 3, 1.3, key="U5")
put("L30", 2.5, 105.8, 4, 4, 2.2, "B")
put("D30", 2.8, 109.6, 5, 3, 2.3, "B")
line("C200 C201 C202", 12, 61)
line("C203", 8, 54)
line("C204 C205", 1, 115.3, 3, 0, "B")
line("C206 R233", 1, 116.9, 3, 0, "B")
line("TP80 TP81 R234 C207 C208", 10, 55.5)
line("R235", 7, 116.9, 3, 0, "B")
line("C209", -20.5, 21.4)
assert parts.keys() == refs.keys(), refs.keys() - parts.keys()


def dump(name, data):
    (here / name).write_text(json.dumps(data, ensure_ascii=False, indent=1) + "\n")


dump(
    "placement.json",
    {
        "units": "mm",
        "view": "front x-right y-down, clockwise, B mirrored locally in X before rotation except J1 absolute guides",
        "parts": parts,
    },
)
half = board["width"] / 2
top, bottom = board["top"], board["bottom"]
chamfer, radius = board["top_chamfer"], board["bottom_radius"]
errors = []
for ref, p in parts.items():
    x, y = abs(p["x"]) + p["w"] / 2, p["y"] - p["h"] / 2
    corner = math.hypot(max(0, x - half + radius), max(0, y + p["h"] - bottom + radius))
    diagonal = x - y
    if abs(p["rotation"]) == 45:
        # Side-view LED is parallel to the chamfer. Project the 2 mm body depth
        # onto the normal instead of testing an empty corner of its bounding box.
        assert p["rotation"] * p["x"] > 0
        diagonal = max(abs(p["x"]) - p["y"] + math.sqrt(2),
                       *(abs(a)+w/2-b+h/2 for _,a,b,w,h,_ in pads[ref]))
    if y < top or diagonal > half - chamfer - top or corner > radius + 1e-8:
        errors.append([ref, "edge"])
    for k, q in parts.items():
        if k >= ref or p["side"] != q["side"]:
            continue
        if all(abs(p[a] - q[a]) < (p[b] + q[b]) / 2 + 0.15 for a, b in [("x", "w"), ("y", "h")]):
            errors.append([ref, k])
for ref, pins in pads.items():
    if pins:
        assert {p[0] for p in pins if p[0]} == {pin for r, pin in nets if r == ref}, ref
    if ref.startswith(("C", "R")):
        assert ("0805" if ref == "R9" else "0603") in parts[ref]["source"], ref
if errors:
    raise ValueError(f"Placement conflicts: {errors}")


def trial(start, end, width, *mid):
    def pin(name):
        ref, n = name.split(".")
        return next((x, y, net) for p, x, y, w, h, net in pads[ref] if p == n)

    x, y, n = pin(start)
    u, v, m = pin(end)
    assert n and n == m
    a, b = (parts[k.split(".")[0]]["side"] for k in (start, end))
    points = [[x, y], *mid, [u, v]]
    routes.append(
        {
            "net": n,
            "layer": a if a == b else a + "→" + b,
            "width": width,
            "points": points,
            "terminals": [start, end],
            "length": round(sum(map(math.dist, points, points[1:])), 3),
            "status": "trial" if a == b else "via required",
        }
    )


trial("U19.OUT", "U15.11", 0.18)
trial("U4.9", "L2.1", 0.2, [-1.5, 86.5], [-0.925, 85.925])
trial("U4.7", "L2.2", 0.2, [-1.5, 87.5], [-0.925, 88.075])
trial("U9.44", "R1.2", 0.1, [5.6, 31.725], [5.52, 31.645], [1.38, 31.645])
trial("U9.45", "R2.2", 0.1, [5.6, 32.075], [5.39, 31.865], [2.56, 31.865])
trial("U9.41", "U23.6", 0.1, [5.2, 30.675], [5.2, 25.1525])
trial("U9.42", "U23.5", 0.1, [4.6, 31.025], [4.6, 24.4825])
trial("U9.37", "U23.2", 0.1, [7.725, 29], [2.4125, 23.6875])
trial("U9.36", "U23.1", 0.1, [8.075, 28.9675])
trial("U9.38", "U23.3", 0.1, [7.375, 25.7275])
trial("U9.40", "U23.7", 0.1, [6.675, 24.9475])
trial("U1.4", "J1.A7", 0.13, [-15, 112.1375], [-15.3625, 112.5], [-18.32, 112.5])
trial("U1.6", "J1.B6", 0.13, [-11.05, 113], [-11.3, 113.25], [-16.93, 113.25])
trial("U2.20", "L1.1", 0.2, [-8.25, 97.15])
trial("U31.3", "D30.2", 0.25, [5.5, 113.95], [5.5, 111.6], [4.9, 111], [1, 111], [0.8, 110.8])
trial("U9.32", "R52.1", 0.1, [9.475, 16.3])
trial("R52.2", "U11.3", 0.1, [10, 13.175], [10.8, 12.375], [10.8, 11.27], [11.6, 10.47], [19.11, 10.47])
trial(
    "U9.53",
    "R216.1",
    0.1,
    [5.6, 34.875],
    [5.475, 34.75],
    [1, 34.75],
    [0.5, 35.25],
    [0.5, 41.25],
    [-0.5, 42.25],
    [-10.075, 42.25],
)
trial("R1.1", "U1.1", 0.13, [-1.45, 31.7], [-1.45, 33.7], [-12, 44.25], [-12, 108], [-11.05, 108.95])
trial("R2.1", "U1.3", 0.13, [-2.2, 33.1], [-12.35, 43.25], [-12.35, 107.4], [-12.95, 108], [-12.95, 108.95])

for t in routes[-2:]:
    t.update(
        layer="F→B→F", vias=[t["points"][1], t["points"][-3]], segment_layers="FBBBFF", status="via required"
    )

# Conservative pad clearance screen. Cross-layer polylines have no via assignment.
for t in routes:
    blockers = set()
    if len(t["layer"]) == 1 or "segment_layers" in t:
        layers = t.get("segment_layers", t["layer"] * (len(t["points"]) - 1))
        for a, b, layer in zip(t["points"], t["points"][1:], layers):
            for ref, ps in pads.items():
                if parts[ref]["side"] != layer and ref != "J1":
                    continue
                for pin, x, y, w, h, n in ps:
                    if n == t["net"]:
                        continue
                    lo, hi = 0.0, 1.0
                    for i, (center, size) in enumerate(((x, w), (y, h))):
                        dist = center - a[i]
                        margin = (size + t["width"]) / 2 + 0.1
                        delta = b[i] - a[i]
                        if delta:
                            v1, v2 = sorted(((dist - margin) / delta, (dist + margin) / delta))
                            lo, hi = max(lo, v1), min(hi, v2)
                        elif abs(dist) > margin:
                            hi = -1
                    if lo <= hi:
                        blockers.add(f"{ref}.{pin}")
        if blockers:
            t.update(status="blocked", blockers=sorted(blockers))
dump("routes.json", {"routes": routes})
report = {
    "count": len(parts),
    "overlaps": errors,
    "clearance_mm": 0.15,
    "empty_guides": sorted(k for k, v in pads.items() if not v),
    "route_pad_clearance_mm": 0.1,
    "checks": {
        status: sum(t["status"] == status for t in routes) for status in ("trial", "blocked", "via required")
    },
}
dump("check.json", report)
print(report)

html = """<!doctype html><meta charset=utf-8><title>OpenRide · 预布局</title>
<style>body{background:#10202a;color:#f1efe3;font:16px system-ui;margin:auto;width:96%;max-width:1050px}
svg{width:49%;vertical-align:top}g:hover rect{stroke:white;stroke-width:.15}text{pointer-events:none}
button{padding:8px;margin:5px;background:#dfebdd;border:none;border-radius:6px}header{position:sticky;top:0;background:#10202a}</style>
<header><b>OpenRide　/　主板预布局</b>　正面投影 · 左 F　右 B · mm　<button onclick="document.body.style.maxWidth='none';document.body.style.width='2100px'">放大</button><button onclick="location.reload()">复位</button>
<div id="info">悬停查看器件。黄绿为同层试线，红色与焊盘冲突，紫色需换层。不可投产。</div></header>"""
colors = dict(
    zip(
        sorted({p["group"] for p in parts.values()}),
        ["efac64", "89d5ab", "d2cd97", "bca7ee", "f89580", "8ccdea", "e7d48e", "b4e3e1", "adbbd1"],
    )
)
for side in "FB":
    path = f"M{chamfer - half} {top}H{half - chamfer}L{half} {top + chamfer}V{bottom - radius}a{radius} {radius} 0 0 1 {-radius} {radius}H{radius - half}a{radius} {radius} 0 0 1 {-radius} {-radius}V{top + chamfer}Z"
    html += f'<svg viewBox="{-half - 1} {top - 2} {2 * half + 2} {bottom - top + 4}"><path d="{path}" fill="#214a47" stroke="#87baa2" stroke-width=".13"/>'
    if side == "B":
        html += '<rect x="-22" y="24.5" width="44" height="79" rx="1.5" fill="#bcd9ce0a" stroke="#9bc4ba" stroke-width=".12" stroke-dasharray="1 .6"/><text x="3" y="63" text-anchor="middle" fill="#b9d4ca" font-size="1.2">最大电池包络 · 板背净高 1.00 mm</text>'
    for ref, p in parts.items():
        if p["side"] != side:
            continue
        x, y, w, h = [p[a] for a in ("x", "y", "w", "h")]
        label = f"{ref}　{p['value']}　({x}, {y})　{w} × {h} × {p['z']} mm"
        html += f'<g onmouseenter="info.textContent=this.firstChild.textContent"><title>{escape(label)}</title><rect x="{x - w / 2}" y="{y - h / 2}" width="{w}" height="{h}" fill="#{colors[p["group"]]}" rx=".15"/>'
        if p["source"] == guides["D12"][0]:
            html += f'<g transform="translate({x} {y}) rotate({p["rotation"]})"><rect x="-1.5" y="-1" width="3" height="2" fill="#df852c"/><path d="M-.9 -.6L0 -1  .9 -.6" fill="none" stroke="white" stroke-width=".18"/></g>'
        for _, a, b, c, d, _ in pads[ref]:
            html += f'<rect x="{a - c / 2}" y="{b - d / 2}" width="{c}" height="{d}" fill="#fff3" stroke="#27403d" stroke-width=".03"/>'
        html += f'<text x="{x}" y="{y}" text-anchor="middle" dominant-baseline="central" font-size="{min(w / len(ref) * 1.5, h * 0.65, 1.4)}">{ref}</text></g>'
    for t in routes:
        if side in t["layer"]:
            color = {"trial": "#e8ff66", "blocked": "#ff5441", "via required": "#b997ff"}[t["status"]]
            if "segment_layers" in t:
                for a, b, layer in zip(t["points"], t["points"][1:], t["segment_layers"]):
                    if layer == side:
                        html += f'<path d="M{a[0]} {a[1]}L{b[0]} {b[1]}" stroke="{color}" stroke-width="{t["width"]}"/>'
                for x, y in t["vias"]:
                    html += f'<circle cx="{x}" cy="{y}" r=".21" fill="#201747" stroke="{color}" stroke-width=".1"/>'
                continue
            pts = " ".join(f"{x},{y}" for x, y in t["points"])
            html += f'<polyline points="{pts}" fill="none" stroke="{color}" stroke-width="{t["width"]}"><title>{t["net"]}</title></polyline>'
    html += "</svg>"
html += "<h2>空间检查</h2><p>正面屏下净高 1.99 mm。背面按 44 × 79 × 9.1 mm 电芯包络核对，板背余量 1.00 mm。图示高度为预估，按键推杆、连接器插拔路径和排线弯折未建模。</p>"
html += "<p>天线 AE1 下方的 U21 与定位模块 U15 下方的 U11 需做射频隔离验证。U20 朝下的天线区须核实全层禁布。主控射频口 X5 尚无实体天线。建议两外层各邻接连续地平面，换层旁配回流过孔。</p>"
html += "<h2>试线清单</h2><p>按焊盘外扩 0.10 mm 加半线宽检查同层折线。尚未检查线间距、过孔、阻抗和回流。USB 主干按分段换层试走，其余跨层线路仅表示投影。</p>"
html += "<p>未画焊盘　" + "、".join(report["empty_guides"]) + "</p>"
html += '<table style="width:100%;text-align:left"><tr><th>网络<th>路径<th>长度 mm<th>线宽 mm<th>状态 / 障碍焊盘</tr>'
for t in routes:
    state = {"trial": "未见焊盘阻挡", "blocked": "需改线", "via required": "需换层"}[t["status"]]
    if "segment_layers" in t:
        state = "拟换层，过孔待核"
    html += f"<tr><td>{t['net']}<td>{' → '.join(t['terminals'])}<td>{t['length']}<td>{t['width']}<td>{state} {' '.join(t.get('blockers', []))}</tr>"
(here / "preview.html").write_text(html + "</table>")
dump("pads.json", pads)
