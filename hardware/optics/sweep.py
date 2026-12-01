"""Parameter sweep for the light edge: LEDs per zone x cover thickness x LED-to-face distance x wall colour x LED
aim, then rib height for crosstalk, ambient reflectance, luminance and current. Writes out/sweep.csv,
out/summary.json, out/summary.png and a heat map per chosen configuration.
Run: bash hardware/optics/run.sh [--quick]"""
import csv
import itertools
import json
import math
import os
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import mc
import model

OUT = Path(__file__).resolve().parent / "out"
QUICK = "--quick" in sys.argv
PHOTONS_ZONE = 20000 if QUICK else 160000     # launched per zone; noise column in sweep.csv is per smoothed spot
PER_ZONE = (1, 2, 3, 4)
THICK = (1.0, 1.5, 2.0, 2.5, 3.0)
DIST = (2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0)
AIMS = ("across", "along")
MAT = model.SMOKE
TARGETS = (0.6, 0.8)

# photometry (推测, see docs/research/light-uniformity.md): ambient on the face, contrast and night level wanted
E_SUN, E_SHADE = 50000.0, 10000.0   # lx on the light-edge face: sun high on a tilted face / visor shade or overcast
CONTRAST = 1.5                      # (signal + background) / background for a clearly lit zone
L_NIGHT = 20.0                      # cd/m2 mean, comfortable for a dark-adapted rider
MA_NOMINAL, MA_MAX = 16.0, 20.0     # light.md 第 7 节 channel current at 2 per zone; common abs. max for 0603/0805 side-view


def cavity_h(t, d):
    return d - t + model.LED_H / 2


def valid(t, d):
    return cavity_h(t, d) >= model.LED_H + 0.2     # LED top clears the cover inner face


def simulate(cfg, rib_frac=1.0, groove=0.0, photons=PHOTONS_ZONE, seed=0, zones=None):
    n, t, d, wall, aim, mat, mua = cfg
    z = zones or model.current_zones()
    h = cavity_h(t, d)
    box = mc.Box(z.lengths, z.width, h, model.WALLS[wall], rib_frac * h, groove)
    src = model.leds(z, n, aim)
    counts = n if isinstance(n, tuple) else (n,) * 3
    each = photons // max(counts)
    res = mc.run_leds(box, model.cover(mat, mua, t), src, each, seed)
    launched = {k: each * counts[k] for k in range(3)}
    maps, xc, yc = mc.exit_map(res, box, launched)
    stats = [mc.zone_stats(maps[k], xc, yc, box, k) for k in range(3)]
    b = box.bounds
    cols = [(xc > b[k]) & (xc < b[k + 1]) for k in range(3)]
    # crosstalk: neighbour's mean / lit zone's mean, and the first 2 mm past the seam
    xt = max(maps[1][:, cols[j]].mean() for j in (0, 2)) / maps[1][:, cols[1]].mean()
    seam = maps[1][:, (xc > b[2]) & (xc < b[2] + 2)].mean() / maps[1][:, cols[1]].mean()
    own = [res.w[(res.tag == k) & (res.x >= b[k]) & (res.x < b[k + 1])].sum() / launched[k] for k in range(3)]
    s = res.tag == 1
    on_axis = res.w[s & (res.cz > math.cos(math.radians(20)))].sum() / res.w[s].sum() / math.sin(math.radians(20)) ** 2
    return {"n": n, "t": t, "d": d, "wall": wall, "aim": aim, "material": mat.name, "width": z.width,
            "rib_frac": rib_frac,
            "groove": groove, "h": h,
            "u_min": min(s_["u"] for s_ in stats), "u_left": stats[0]["u"], "u_top": stats[1]["u"],
            "u_right": stats[2]["u"],
            "worst": ("left", "top", "right")[int(np.argmin([s_["u"] for s_ in stats]))],
            "top_min_at": stats[1]["min_at"], "top_max_at": stats[1]["max_at"],
            "left_min_at": stats[0]["min_at"], "left_max_at": stats[0]["max_at"],
            "eff_top": own[1], "eff_left": own[0], "exit_total": float(res.w.sum() / res.launched),
            "absorbed": res.absorbed / res.launched,
            "mean_top_per_mm2": stats[1]["mean"], "mean_left_per_mm2": stats[0]["mean"],
            "crosstalk": float(xt), "seam_2mm": float(seam), "on_axis": float(on_axis),
            "noise": float(1 / math.sqrt(max(1, (res.tag == 1).sum() / maps[1].size * 12)))}, maps, xc, yc


def _row(args):
    return simulate(*args)[0]


def luminance(row, channel, ma):
    """Mean on-axis luminance (cd/m2) of the worse of the top and shoulder zones, one channel at `ma`."""
    m = model.mc.m_for_half_angle(model.LED_HALF_ANGLE)
    flux = row["n"] * model.lumens(channel, ma, m)
    per_mm2 = min(row["mean_top_per_mm2"], row["mean_left_per_mm2"])
    return per_mm2 * flux * 1e6 / math.pi * row["on_axis"]


def best(rows, thr, wall, aim=None):
    ok = [r for r in rows if r["u_min"] >= thr and r["wall"] == wall and (aim is None or r["aim"] == aim)]
    return min(ok, key=lambda r: (r["n"], r["d"], -r["eff_top"])) if ok else None


def ambient(r, mat, mua, sun_deg=None, seed=2):
    z = model.current_zones(r["width"])
    box = mc.Box(z.lengths, z.width, r["h"], model.WALLS[r["wall"]], r["h"])
    return mc.run_ambient(box, model.cover(mat, mua, r["t"]), 60000, seed=seed, sun_deg=sun_deg)


def detail(r, mua):
    cfg = (r["n"], r["t"], r["d"], r["wall"], r["aim"], MAT, mua)
    ribs = []
    for frac, gr in [(f, 0.0) for f in (0.0, 0.25, 0.5, 0.75, 1.0)] + [(1.0, r["t"] / 2), (1.0, r["t"])]:
        x = simulate(cfg, frac, gr, photons=PHOTONS_ZONE // 2, seed=1)[0]
        ribs.append({"rib_h": frac * r["h"], "rib_frac": frac, "groove": gr, "crosstalk": x["crosstalk"],
                     "seam_2mm": x["seam_2mm"], "u_min": x["u_min"]})
    rho = ambient(r, MAT, mua)
    rho_sun = ambient(r, MAT, mua, sun_deg=45, seed=3)
    lum = {ch: luminance(r, ch, 1.0) for ch in "RGB"}       # cd/m2 per mA
    need = {}
    for name, e, rr in (("sun", E_SUN, rho_sun), ("shade", E_SHADE, rho)):
        l_req = (CONTRAST - 1) * rr * e / math.pi
        need[name] = {"L_bg": rr * e / math.pi, "L_req": l_req, "ma": {ch: l_req / lum[ch] for ch in "RGB"},
                      "contrast_at_max": {ch: 1 + lum[ch] * MA_MAX / (rr * e / math.pi) for ch in "RGB"}}
    need["night"] = {"L_req": L_NIGHT, "ma": {ch: L_NIGHT / lum[ch] for ch in "RGB"}}
    leds = 3 * r["n"]
    nominal = MA_NOMINAL * 2 / r["n"]          # light.md keeps the total: 16 mA at 2 per zone, 8 mA at 4
    return {"ribs": ribs, "rho_diffuse": rho, "rho_sun45": rho_sun, "cd_m2_per_ma": lum, "need": need,
            "leds_total": leds, "nominal_ma_per_channel": nominal,
            "L_at_nominal": {ch: lum[ch] * nominal for ch in "RGB"},
            "white_full_ma_total": leds * 3 * nominal, "white_full_mw": leds * 3 * nominal * model.VSYS}


def main():
    OUT.mkdir(exist_ok=True)
    mua, haze = model.calibrate(MAT)
    print(f"{MAT.name}: mua {mua:.4f}/mm, haze {haze:.3f} at 2 mm", flush=True)
    cfgs = [(n, t, d, w, a, MAT, mua) for n, t, d, w, a in
            itertools.product(PER_ZONE, THICK, DIST, model.WALLS, AIMS) if valid(t, d)]
    with ProcessPoolExecutor(max(1, (os.cpu_count() or 2) - 1)) as ex:
        rows = list(ex.map(_row, [(c,) for c in cfgs], chunksize=1))
    with open(OUT / "sweep.csv", "w", newline="") as f:
        wr = csv.DictWriter(f, fieldnames=list(rows[0]))
        wr.writeheader()
        wr.writerows(rows)
    print(f"{len(rows)} configurations", flush=True)

    summary = {"material": {"name": MAT.name, "T2": MAT.T2, "mus_r": MAT.mus_r, "mua": mua, "haze2": haze},
               "zones": model.current_zones().__dict__, "photons_per_zone": PHOTONS_ZONE, "picks": {}}
    picks = {}
    for thr, wall, aim in itertools.product(TARGETS, model.WALLS, (None, *AIMS)):
        r = best(rows, thr, wall, aim)
        key = f"U{thr}_{wall}_{aim or 'any'}"
        summary["picks"][key] = r
        if r and aim is None:
            picks[key] = r
    for wall in model.WALLS:
        picks[f"best_{wall}"] = max((r for r in rows if r["wall"] == wall), key=lambda r: (r["u_min"], -r["n"]))
    summary["picks"].update({k: v for k, v in picks.items() if k.startswith("best_")})
    # best uniformity reachable per (n, wall), for the doc's table
    summary["best_u"] = {f"{n}_{w}": max((r for r in rows if r["n"] == n and r["wall"] == w), key=lambda r: r["u_min"])
                         for n in PER_ZONE for w in model.WALLS}

    # crosstalk vs rib height and slot depth, ambient reflectance, luminance and current for each pick
    details = {}
    for key, r in picks.items():
        details[key] = detail(r, mua)
        print(key, json.dumps(details[key]["need"]["sun"]["ma"]), flush=True)

    # sensitivity of the main pick to the cover material and the band width
    main_key = next(k for k in ("U0.8_white_any", "U0.6_white_any", "best_white") if k in picks)
    r = picks[main_key]
    sens = []
    for mat in (model.SMOKE, model.SMOKE_WEAK, model.SMOKE_STRONG, model.SMOKE_DARK, model.SMOKE_LIGHT, model.NATURAL):
        m_mua, m_haze = (mua, haze) if mat is MAT else model.calibrate(mat)
        x = simulate((r["n"], r["t"], r["d"], r["wall"], r["aim"], mat, m_mua))[0]
        x["rho_diffuse"] = ambient(x, mat, m_mua)
        x["haze2"] = m_haze
        sens.append(x)
    for w in (5.0, 10.0):
        x = simulate((r["n"], r["t"], r["d"], r["wall"], r["aim"], MAT, mua), zones=model.current_zones(w))[0]
        sens.append(x)
    summary["main"] = main_key
    summary["sensitivity"] = sens

    # the sweep's min/mean carries ~±0.03 sampling spread: re-run the picks at 4x photons, 3 seeds, and check
    # whether more LEDs in the longer top zone lift the ceiling
    jobs = [((r["n"], r["t"], r["d"], r["wall"], r["aim"], MAT, mua), 1.0, 0.0, 4 * PHOTONS_ZONE, s)
            for r in picks.values() for s in range(3)]
    jobs += [((n, 1.0, d, "white", "across", MAT, mua), 1.0, 0.0, 4 * PHOTONS_ZONE, 0)
             for n in ((2, 3, 2), (3, 4, 3), (4, 5, 4), (4, 6, 4)) for d in (4.0, 5.0, 6.0)]
    with ProcessPoolExecutor(max(1, (os.cpu_count() or 2) - 1)) as ex:
        summary["confirm"] = [{k: x[k] for k in ("n", "t", "d", "wall", "aim", "u_min", "u_top", "u_left", "eff_top")}
                              | {"seed": j[4]} for j, x in zip(jobs, ex.map(_row, jobs))]
    summary["details"] = details
    with open(OUT / "summary.json", "w", encoding="utf-8") as f:
        json.dump(summary, f, indent=1, default=float)

    import plot
    plot.summary(rows, picks, details, {k: simulate((r["n"], r["t"], r["d"], r["wall"], r["aim"], MAT, mua))
                                        for k, r in picks.items()}, OUT)


if __name__ == "__main__":
    main()
