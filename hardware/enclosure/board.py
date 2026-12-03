"""Read the mainboard and the case's screen adapter from their KiCad PCBs, in the enclosure's front-view frame.

Parts are found by their net names (the schematic's public contract) or footprint names, not by reference designators.
Front view = looking at the screen side (PCB B side): front x = centre x - pcb x, front y = centre y - pcb y.
The adapter is flipped onto the mainboard F side (hardware/adapter/gen.py): adapter (x, y) = mainboard (x, 300 - y).
"""
import functools
import math
import os
import re

from params import ADAPTER_PCB, BOARD_PCB, CASE, HUB_CRT, HUB_STRIP

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.join(HERE, BOARD_PCB)
ADP = os.path.join(HERE, ADAPTER_PCB[CASE])
ADP_Y0 = 300.0


def _blocks(text, head, indent="\t"):
    """S-expression blocks starting with `head` at one indent level, e.g. '(footprint ' at one tab."""
    i = 0
    while (j := text.find("\n" + indent + head, i)) >= 0:
        d, k = 0, j + 1 + len(indent)
        start = k
        while True:
            d += {"(": 1, ")": -1}.get(text[k], 0)
            if d == 0:
                break
            k += 1
        yield text[start:k + 1]
        i = k


def _xy(s, key):
    return tuple(map(float, re.search(r"\(" + key + r" ([-\d.]+) ([-\d.]+)\)", s).groups()))


def _courtyard(fp):
    """Courtyard points in footprint-local coordinates. A rectangle gives its four corners and a circle its
    bounding square: KiCad stores only start/end or centre/end for them."""
    pts = []
    for e in _blocks(fp, "(fp_", "\t\t"):
        if not re.search(r'\(layer "[FB]\.CrtYd"\)', e):
            continue
        if e.startswith("(fp_rect"):
            (x0, y0), (x1, y1) = _xy(e, "start"), _xy(e, "end")
            pts += [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
        elif e.startswith("(fp_circle"):
            (cx, cy), (ex, ey) = _xy(e, "center"), _xy(e, "end")
            r = math.hypot(ex - cx, ey - cy)
            pts += [(cx - r, cy - r), (cx + r, cy - r), (cx + r, cy + r), (cx - r, cy + r)]
        else:
            pts += [tuple(map(float, p)) for p in re.findall(r"\((?:start|mid|end|xy) ([-\d.]+) ([-\d.]+)\)", e)]
    return pts


@functools.cache
def _text(path=PCB):
    with open(path, encoding="utf-8") as f:
        return f.read()


def _polys(path=PCB):
    out = []
    for s in _blocks(_text(path), "(gr_poly"):
        if '(layer "Edge.Cuts")' in s:
            out.append([tuple(map(float, p)) for p in re.findall(r"\(xy ([-\d.]+) ([-\d.]+)\)", s)])
    return sorted(out, key=lambda p: -_area(p))


def _area(p):
    return abs(sum(p[i - 1][0] * p[i][1] - p[i][0] * p[i - 1][1] for i in range(len(p)))) / 2


@functools.cache
def centre():
    xs, ys = zip(*_polys()[0])
    return (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2


def front(x, y):
    cx, cy = centre()
    return cx - x, cy - y


def adp_front(x, y):
    return front(x, ADP_Y0 - y)


def outline():
    """Board outline (largest Edge.Cuts polygon) in the front frame."""
    return [front(*p) for p in _polys()[0]]


def keepouts():
    """{zone name: [(x, y)] front frame} for the board's named keepout zones (e.g. "BLE 天线净空")."""
    out = {}
    for s in _blocks(_text(), "(zone"):
        m = re.search(r'\(name "([^"]+)"\)', s)
        if m and "(keepout" in s:
            out[m[1]] = [front(*map(float, p)) for p in re.findall(r"\(xy ([-\d.]+) ([-\d.]+)\)", s)]
    return out


def thickness(path=PCB):
    """Board thickness from the PCB's stack-up (the board file is the one place it is written)."""
    return float(re.search(r"\(general\s*\(thickness ([\d.]+)\)", _text(path))[1])


def fpc():
    """F-side strip the folded screen FPC lies on (rule area "屏排线..."): (xmin, ymin, xmax, ymax) front frame."""
    pts = next(v for k, v in keepouts().items() if k.startswith("屏排线"))
    xs, ys = zip(*pts)
    return min(xs), min(ys), max(xs), max(ys)


@functools.cache
def parts(path=PCB, to_front=front):
    """[{fp, ref, side, at (front x, y), rot, nets, courtyard [(x, y)] front frame}] for every footprint."""
    out = []
    for s in _blocks(_text(path), "(footprint "):
        x, y, rot = re.search(r"\(at ([-\d.]+) ([-\d.]+) ?([-\d.]*)\)", s).groups()
        x, y, rot = float(x), float(y), float(rot or 0)
        a = math.radians(rot)
        pts = _courtyard(s)
        # KiCad: board = at + R(rot) * local, y down
        crt = [to_front(x + px * math.cos(a) + py * math.sin(a), y - px * math.sin(a) + py * math.cos(a)) for px, py in pts]
        out.append({"fp": s.split('"')[1], "ref": re.search(r'\(property "Reference" "([^"]+)"', s)[1],
                    "side": re.search(r'\(layer "([FB])\.Cu"\)', s)[1], "at": to_front(x, y), "rot": rot,
                    "nets": {n.lstrip("/") for n in re.findall(r'\(net \d+ "([^"]+)"\)', s)}, "courtyard": crt,
                    "dnp": bool(re.search(r"\(attr [^)]*\bdnp\b", s))})
    return out


def by_net(net, prefix, side=None, ps=None):
    """The one footprint with a pad on `net` whose reference starts with `prefix` (SW, D, J, AE)."""
    hits = [p for p in (ps or parts()) if net in p["nets"] and re.fullmatch(prefix + r"\d+", p["ref"])
            and (side is None or p["side"] == side)]
    assert len(hits) == 1, (net, [h["ref"] for h in hits])
    return hits[0]


KEY_NETS = {"K1": "PWRKEY_N", "K2": "KEY2_SW", "K3": "KEY3_SW", "K4": "KEY4_SW", "K5": "KEY5_SW"}  # switch side of the 1k


ADP_KEY_NETS = {"K4": "TP_INT"}   # socket line 29 carries KEY4_SW on the mainboard and is called TP_INT on the a35


def key_on_adapter(k):
    """The key's switch on the case's screen adapter (long-case K4 sits on the a35 tail), or None."""
    net = ADP_KEY_NETS.get(k)
    hits = [p for p in adapter_parts() if net in p["nets"] and re.fullmatch(r"SW\d+", p["ref"])] if net else []
    return hits[0] if hits else None


def key(k):
    return key_on_adapter(k) or by_net(KEY_NETS[k], "SW")


LED_FP = "LED_RGB_SideView"
ZONE_DIR = ((0, 1), (1, 0), (0, -1))   # light.md order in each zone: left shoulder up, top left to right, right down


@functools.cache
def leds():
    """All 12 light-edge LED pads, fitted or not (`dnp`), in light.md numbering: index 4 z + i, zone z = left, top,
    right. Found by footprint: two pads share one channel group LEDk_R/G/B (zone k // 2), so a net names a pair."""
    zones = {}
    for p in parts():
        if LED_FP in p["fp"]:
            k = next(int(m[1]) for n in p["nets"] if (m := re.fullmatch(r"LED(\d+)_R", n)))
            zones.setdefault(k // 2, []).append(p)
    assert sorted(zones) == [0, 1, 2] and all(len(v) == 4 for v in zones.values()), {z: len(v) for z, v in zones.items()}
    out = []
    for z, (dx, dy) in enumerate(ZONE_DIR):
        out += sorted(zones[z], key=lambda p: p["at"][0] * dx + p["at"][1] * dy)
    return out


def led(n):
    """Light-edge LED pad n (design/light.md section 1 numbering, 0-11)."""
    return leds()[n]


def hub_antenna():
    """Sensor hub antenna strip (xmin, ymin, xmax, ymax), front frame: the top HUB_STRIP mm of the E73 body, widened
    to the board edge on the module's side (EByte gives no keep-out size; mainboard gen.py KEEPOUT draws the same
    strip). Read from the footprint, so a keep-out zone the board file has not caught up with cannot hide it."""
    hits = [p for p in parts() if "E73" in p["fp"]]
    assert len(hits) == 1, [h["ref"] for h in hits]
    xs, ys = zip(*hits[0]["courtyard"])
    x0, x1, top = min(xs) + HUB_CRT, max(xs) - HUB_CRT, max(ys) - HUB_CRT
    edge = [x for x, _ in outline()]
    x0, x1 = (min(edge), x1) if x0 + x1 < 0 else (x0, max(edge))
    return x0, top - HUB_STRIP, x1, top


def adapter_parts():
    """The case's screen adapter footprints, in the front frame (they all face the mainboard: +z)."""
    return parts(ADP, adp_front)


def adapter_outline():
    return [adp_front(*p) for p in _polys(ADP)[0]]


def adapter_thickness():
    return thickness(ADP)


def als():
    """Ambient light sensor: on the screen adapter (S3), looking at the rider."""
    return by_net("I2C_SDA", "U", ps=[p for p in adapter_parts() if "ALS" in p["fp"]])


def als_hole():
    """The mainboard's light window over the short case's sensor, or None (mainboard gen.py "alshole")."""
    ax, ay = als()["at"]
    hits = [p for p in parts() if "NPTH" in p["fp"] and math.dist(p["at"], (ax, ay)) < 0.5]
    return hits[0] if hits else None


def patch():
    hits = [p for p in parts() if "GNSS_Patch" in p["fp"]]
    assert len(hits) == 1, [h["ref"] for h in hits]
    return hits[0]


def usb():
    return by_net("CC1", "J")


def speaker_contacts():
    """The spring-contact pads the speaker presses on: mainboard B side (short case) or the a35 tail (long case)."""
    hits = [p for p in (parts() if CASE == "28" else adapter_parts()) if "Speaker_Pads" in p["fp"]]
    assert len(hits) == 1, [h["ref"] for h in hits]
    return hits[0]
