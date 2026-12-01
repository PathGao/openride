"""Figures for sweep.py: out/summary.png (committed) and one heat map per chosen configuration (not committed)."""
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

import mc
import model

PER_ZONE_COLORS = {1: "#9aa5b1", 2: "#4c78a8", 3: "#f58518", 4: "#54a24b"}


def _heat(ax, sim, title):
    row, maps, xc, yc = sim
    total = maps[0] + maps[1] + maps[2]
    z = model.current_zones()
    b = np.concatenate([[0.0], np.cumsum(z.lengths)])
    ext = (0, b[-1], 0, z.width)
    norm = np.ones_like(total)
    for k in range(3):     # each zone against its own mean: zones may differ in length and LED pitch
        c = (xc > b[k]) & (xc < b[k + 1])
        norm[:, c] = total[:, c].mean()
    im = ax.imshow(total / norm, origin="lower", extent=ext, aspect="auto", cmap="magma", vmin=0, vmax=1.6)
    for x in b[1:-1]:
        ax.axvline(x, color="w", lw=0.6, ls=":")
    box = mc.Box(z.lengths, z.width, 1.0, 0.0, 1.0)
    for k in range(3):
        st = mc.zone_stats(maps[k], xc, yc, box, k)
        ax.plot(b[k] + st["min_at"][0], st["min_at"][1], "c+", ms=8)
        ax.plot(b[k] + st["max_at"][0], st["max_at"][1], "wx", ms=6)
    ax.set_title(title, fontsize=7, loc="left")
    ax.set_xlabel("along the band, mm (left shoulder | top | right shoulder)", fontsize=7)
    ax.set_ylabel("across, mm\n(LED edge at 0)", fontsize=7)
    ax.tick_params(labelsize=6)
    return im


def _label(r):
    return (f"{r['n']}/zone, cover {r['t']:.1f} mm, LED-face {r['d']:.0f} mm, {r['wall']} walls, aim {r['aim']}\n"
            f"U worst {r['u_min']:.2f} ({r['worst']}), own-zone efficiency {r['eff_top']:.0%}")


def summary(rows, picks, details, sims, out):
    fig = plt.figure(figsize=(11, 9.5))
    gs = fig.add_gridspec(3, 2, height_ratios=[1.2, 1, 1], hspace=0.75, wspace=0.28)

    ax = fig.add_subplot(gs[0, 0])
    for n in sorted({r["n"] for r in rows}):
        for wall, ls in (("white", "-"), ("dark", "--")):
            ds = sorted({r["d"] for r in rows})
            best = [max([r["u_min"] for r in rows if r["n"] == n and r["wall"] == wall and r["d"] == d] or [np.nan])
                    for d in ds]
            ax.plot(ds, best, ls, color=PER_ZONE_COLORS[n], marker="o", ms=3,
                    label=f"{n}/zone {wall}" if wall == "white" or n == 4 else None)
    for thr in (0.6, 0.8):
        ax.axhline(thr, color="k", lw=0.5, ls=":")
    ax.set_xlabel("LED centre to cover outer face, mm", fontsize=8)
    ax.set_ylabel("uniformity min/mean (worst zone)\nbest over cover thickness and aim", fontsize=8)
    ax.set_title("Best uniformity vs distance (solid white walls, dashed dark)", fontsize=9)
    ax.legend(fontsize=6, ncol=2)
    ax.set_ylim(0, 1)
    ax.tick_params(labelsize=7)

    ax = fig.add_subplot(gs[0, 1])
    key = next((k for k in ("U0.8_white_any", "U0.6_white_any") if k in details), None)
    if key:
        ribs = details[key]["ribs"]
        plain = [x for x in ribs if x["groove"] == 0]
        ax.plot([x["rib_h"] for x in plain], [100 * x["crosstalk"] for x in plain], "o-", label="zone mean")
        ax.plot([x["rib_h"] for x in plain], [100 * x["seam_2mm"] for x in plain], "s--", label="first 2 mm past seam")
        for x in ribs:
            if x["groove"] > 0:
                ax.plot(x["rib_h"], 100 * x["crosstalk"], "k^", ms=5)
                ax.annotate(f"slot {x['groove']:.1f} mm", (x["rib_h"], 100 * x["crosstalk"]), fontsize=6,
                            xytext=(-40, 6), textcoords="offset points")
        ax.set_yscale("log")
        ax.set_xlabel("rib height from the floor, mm (full = cavity height)", fontsize=8)
        ax.set_ylabel("neighbour luminance / lit zone, %", fontsize=8)
        ax.set_title(f"Crosstalk top -> shoulder, {key.split('_')[0]} pick", fontsize=9)
        ax.legend(fontsize=7)
        ax.tick_params(labelsize=7)

    slots = [(gs[1, :], "U0.6_white_any"), (gs[2, :], "U0.8_white_any" if "U0.8_white_any" in sims else "best_white")]
    im = None
    for spec, key in slots:
        ax = fig.add_subplot(spec)
        if key in sims:
            im = _heat(ax, sims[key], f"{key} (each zone / its own mean, all lit): "
                       + _label(picks[key]).replace("\n", "; ") + "   (+ darkest, x brightest)")
        else:
            ax.text(0.5, 0.5, f"no configuration reaches {key.split('_')[0]}", ha="center", transform=ax.transAxes)
            ax.axis("off")
    if im is not None:
        fig.colorbar(im, ax=fig.axes[2:], shrink=0.6, label="exitance / own zone mean")
    fig.savefig(out / "summary.png", dpi=110)
    plt.close(fig)

    for key, sim in sims.items():
        fig, ax = plt.subplots(figsize=(10, 2.4))
        im = _heat(ax, sim, _label(sim[0]))
        fig.colorbar(im, ax=ax)
        fig.tight_layout()
        fig.savefig(out / f"heat_{key}.png", dpi=110)
        plt.close(fig)
