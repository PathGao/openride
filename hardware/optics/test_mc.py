"""Behaviour tests for the ray tracer. Run: python test_mc.py"""
import math

import numpy as np

import mc
import model


def up_led(x, y, z=0.5):
    return mc.Sources(np.array([[x, y, z]]), np.array([[0.0, 0.0, 1.0]]), np.array([0]), 1.0)


def test_clear_plate_matches_fresnel():
    n = 1.585
    T, haze = model.slab_t_haze(n, 0.0, 0.0, 0.0, 0.0, photons=40000)
    R = ((n - 1) / (n + 1)) ** 2
    expect = (1 - R) / (1 + R)          # both faces plus all inter-reflections, normal incidence
    assert abs(T - expect) < 3 * math.sqrt(expect * (1 - expect) / 40000) + 1e-3, (T, expect)
    assert haze == 0.0


def test_no_scattering_is_a_direct_spot():
    """Index-matched, clear, smooth cover over black walls: every photon flies straight from the LED and the
    exit pattern is the Lambertian spot, fraction inside radius r = sin^2(atan(r / D))."""
    box = mc.Box((200.0,), 200.0, 3.0, 0.0, 0.0)
    cov = mc.Cover(2.0, n=1.0)
    D = box.h + cov.t - 0.5
    N = 50000
    r = mc.run_leds(box, cov, up_led(100.0, 100.0), N, seed=3)
    rad = np.hypot(r.x - 100.0, r.y - 100.0)
    assert np.allclose(rad, D * np.sqrt(1 - r.cz ** 2) / r.cz, atol=1e-6), "exit point off the straight ray"
    for r0 in (1.0, 3.0, 8.0):
        p = math.sin(math.atan(r0 / D)) ** 2
        got = np.sum(r.w[rad < r0]) / N
        assert abs(got - p) < 4 * math.sqrt(p * (1 - p) / N) + 1e-3, (r0, got, p)


def test_energy_conserved():
    z = model.Zones(("a", "b", "c"), (10.0, 14.0, 10.0), 6.0)
    src = model.leds(z, 2, "across")
    # lossless: white walls with reflectance 1, scattering without absorption -> everything leaves the face
    box = mc.Box(z.lengths, z.width, 3.0, 1.0, 3.0)
    cov = mc.Cover(2.0, 1.585, mus=3.0, mua=0.0, g=0.7, rough=0.3)
    r = mc.run_leds(box, cov, src, 3000, seed=4)
    assert r.capped == 0 and abs(r.absorbed) < 1e-9 and abs(r.w.sum() - r.launched) < 1e-6 * r.launched
    # lossy: exits + absorbed (walls, bulk, roulette) == launched
    box = mc.Box(z.lengths, z.width, 3.0, 0.5, 1.5)
    cov = mc.Cover(2.0, 1.585, mus=3.0, mua=0.2, g=0.7, rough=0.3)
    r = mc.run_leds(box, cov, src, 3000, seed=5)
    assert abs(r.w.sum() + r.absorbed - r.launched) < 1e-6 * r.launched
    assert 0 < r.w.sum() < r.launched


def test_full_divider_stops_crosstalk():
    z = model.Zones(("a", "b", "c"), (10.0, 14.0, 10.0), 6.0)
    src = model.leds(z, 2, "along")
    lit = src.zone == 1
    one = mc.Sources(src.pos[lit], src.axis[lit], src.zone[lit], src.m)
    cov = mc.Cover(2.0, 1.585, mus=3.0, mua=0.05, g=0.7, rough=0.3)
    b = np.array([0.0, 10.0, 24.0, 34.0])
    leak = []
    for rib_frac, groove in ((1.0, 2.0), (0.0, 0.0)):
        box = mc.Box(z.lengths, z.width, 3.0, 0.9, 3.0 * rib_frac, groove)
        r = mc.run_leds(box, cov, one, 4000, seed=6)
        leak.append(r.w[(r.x < b[1]) | (r.x > b[2])].sum())
    assert leak[0] == 0.0, "light crossed a divider that closes the cavity and cuts through the cover"
    assert leak[1] > 0.0


if __name__ == "__main__":
    for name, fn in list(globals().items()):
        if name.startswith("test_"):
            fn()
            print("ok", name)
