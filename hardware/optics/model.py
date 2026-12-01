"""Inputs for the light-edge simulation: zone geometry, cover materials, LED and photometry assumptions.

Every number tagged 推测 is an assumption, not a measurement; docs/research/light-uniformity.md lists where each
one comes from and which prototype measurement replaces it.
"""
import math
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np

import mc

ENCLOSURE = Path(__file__).resolve().parent.parent / "enclosure"


# ---------------------------------------------------------------- geometry
@dataclass(frozen=True)
class Zones:
    names: tuple
    lengths: tuple       # mm along the band
    width: float         # mm across the band (emitting width of each zone)


BAND_W = 7.0             # 推测: width of each zone's emitting face; the new light-edge block sets it


def current_zones(width=BAND_W):
    """Zone lengths from the board outline in hardware/enclosure, offset to the inner-shell outer outline.
    Replace with the light-edge block's real face sizes once hardware/enclosure has them: anything returning
    Zones works."""
    sys.path.insert(0, str(ENCLOSURE))
    try:
        import board
        from params import FIT, WALL
        pts = board.outline()
    finally:
        sys.path.remove(str(ENCLOSURE))
    top = max(p[1] for p in pts)
    tops = sorted((p for p in pts if abs(p[1] - top) < 1e-6), key=lambda p: p[0])
    right_corner = max((p for p in pts if p[1] < top), key=lambda p: (p[0], p[1]))
    d = FIT + WALL
    top_len = tops[-1][0] - tops[0][0]
    sh = math.dist(tops[-1], right_corner)
    # a convex outline offset by d grows each edge by d * tan(turn / 2) at both ends; corners here turn 45 degrees
    grow = 2 * d * math.tan(math.radians(22.5))
    return Zones(("left", "top", "right"), (sh + grow, top_len + grow, sh + grow), width)


# ---------------------------------------------------------------- cover material
@dataclass(frozen=True)
class Material:
    """Cover material. Transmittance is the datasheet-style number; the reduced scattering coefficient
    mus_r = mus * (1 - g) sets how strongly the bulk spreads light, which datasheets do not give directly."""
    name: str
    n: float
    T2: float            # total luminous transmittance of a 2 mm plate (ASTM D1003 style)
    mus_r: float         # reduced scattering coefficient, 1/mm
    g: float = 0.7       # 推测: HG anisotropy of filler particles and print voids
    rough: float = 0.25  # 推测: rms facet slope of a frosted (bead-blasted or textured-plate) outer face

    @property
    def mus(self):
        return self.mus_r / (1 - self.g)


# A lossless 2 mm plate in this model transmits 0.65 / 0.57 / 0.48 at mus_r 0.3 / 0.5 / 1.0, so a smoked
# (T2 0.2~0.5) cover must get most of its loss from tint, and mus_r above ~1 would make it a white diffuser.
SMOKE = Material("smoke", 1.585, 0.35, 0.5)              # 推测: smoked frosted PC, the official light edge
SMOKE_WEAK = Material("smoke_weak", 1.585, 0.35, 0.15)   # bulk nearly clear, the frosted face does most of the work
SMOKE_STRONG = Material("smoke_strong", 1.585, 0.35, 1.0)
SMOKE_DARK = Material("smoke_dark", 1.585, 0.20, 0.5)
SMOKE_LIGHT = Material("smoke_light", 1.585, 0.50, 0.5)
NATURAL = Material("natural", 1.585, 0.60, 0.3)          # 推测: uncoloured frosted PC / PETG, for comparison


def slab_t_haze(n, mus, mua, g, rough, t=2.0, photons=20000, seed=1):
    """Total transmittance and haze of a plate lit by a normal collimated beam on its smooth face."""
    big = 400.0
    box = mc.Box((big,), big, 1.0, 0.0, 0.0)   # black, distant walls: only the plate matters
    cov = mc.Cover(t, n, mus, mua, g, rough)
    rng = np.random.default_rng(seed)
    p = np.tile([big / 2, big / 2, 0.5], (photons, 1))
    u = np.tile([0.0, 0.0, 1.0], (photons, 1))
    r = mc.trace(box, cov, p, u, np.zeros(photons, int), rng)
    T = r.w.sum() / photons
    haze = r.w[r.cz < math.cos(math.radians(2.5))].sum() / max(r.w.sum(), 1e-12)
    return T, haze


def calibrate(mat, photons=20000):
    """Absorption coefficient (1/mm) that gives the material's 2 mm transmittance in this model, and the haze
    that results."""
    lo, hi = 0.0, 5.0
    for _ in range(18):
        mid = (lo + hi) / 2
        T, _ = slab_t_haze(mat.n, mat.mus, mid, mat.g, mat.rough, photons=photons)
        lo, hi = (mid, hi) if T > mat.T2 else (lo, mid)
    mua = (lo + hi) / 2
    return mua, slab_t_haze(mat.n, mat.mus, mua, mat.g, mat.rough, photons=photons)[1]


def cover(mat, mua, t):
    return mc.Cover(t, mat.n, mat.mus, mua, mat.g, mat.rough)


# ---------------------------------------------------------------- walls and LEDs
WALLS = {"white": 0.88, "dark": 0.06}   # 推测: matte white ASA / PC print vs black
LED_H = 1.0                              # params.py B_HEIGHTS side-view LED, 待核
LED_HALF_ANGLE = 60.0                    # 推测: side-view RGB datasheets quote 2θ½ = 110~140 degrees, 120 typical
MCD_20MA = {"R": 150.0, "G": 400.0, "B": 80.0}   # 推测: on-axis intensity at 20 mA, small side-view RGB
VSYS = 3.8                               # V, LED anodes on VSYS (PROTOTYPE 第 3 节), nominal Li-ion


def leds(zones, per_zone, aim):
    """per_zone: one count for every zone, or a tuple per zone. Side-view LEDs on the floor, centre LED_H / 2 up. aim 'across': at the inner edge, axis across the band;
    'along': on the centre line at the start of each LED's segment, axis along the band."""
    b = np.concatenate([[0.0], np.cumsum(zones.lengths)])
    counts = per_zone if isinstance(per_zone, tuple) else (per_zone,) * len(zones.lengths)
    pos, axis, zone = [], [], []
    for z, (L, k) in enumerate(zip(zones.lengths, counts)):
        pitch = L / k
        for i in range(k):
            if aim == "across":
                pos.append((b[z] + (i + 0.5) * pitch, 0.5, LED_H / 2))
                axis.append((0.0, 1.0, 0.0))
            else:
                pos.append((b[z] + i * pitch + 0.5, zones.width / 2, LED_H / 2))
                axis.append((1.0, 0.0, 0.0))
            zone.append(z)
    return mc.Sources(np.array(pos), np.array(axis), np.array(zone), mc.m_for_half_angle(LED_HALF_ANGLE))


def lumens(channel, ma, m):
    """Luminous flux of one LED channel at `ma`, intensity linear in current (推测), cos^m pattern."""
    i0 = MCD_20MA[channel] / 1000 * ma / 20
    return 2 * math.pi * i0 / (m + 1)
