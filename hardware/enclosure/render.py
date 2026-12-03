"""Review renders of the assembly: python render.py OUTDIR -> front, back, side, section, exploded PNG.
Flat-shaded triangles in a z-buffer, orthographic. Good enough to review shape, not for photos."""
import os
import sys

import cadquery as cq
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

import enclosure as E  # noqa: E402
from params import MATERIAL  # noqa: E402

plt.rcParams["font.sans-serif"] = ["Microsoft YaHei", "Noto Sans CJK SC", "Source Han Sans SC", "DejaVu Sans"]


def scene(explode=0.0):
    return [(s.translate((0, 0, E.explode_dz(n) * explode)), ck) for n, ck, s in E.placed(E.parts())]


def tris(shape):
    v, t = shape.val().tessellate(0.05, 0.2)
    v = np.array([(p.x, p.y, p.z) for p in v])
    return v[np.array(t)]


def camera(d):
    d = np.asarray(d, float) / np.linalg.norm(d)
    right = np.cross([0, 1, 0], d)
    right /= np.linalg.norm(right)
    return np.array([right, np.cross(d, right), d])


def draw(ax, items, d, cut=None, px_per_mm=8):
    """z-buffer raster: per pixel the nearest triangle wins; outlines where the object changes."""
    R = camera(d)
    light = R.T @ np.array([-0.35, 0.6, 0.75])
    light /= np.linalg.norm(light)
    P, C, ids = [], [], []
    for i, (shape, name) in enumerate(items):
        if cut is not None:
            shape = shape.intersect(cut)
            if not shape.solids().vals():
                continue
        T = tris(shape)
        n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
        n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
        keep = n @ R[2] > 1e-6
        T, n = T[keep], n[keep]
        P.append(T @ R.T)
        C.append(np.clip(np.array(E.COLORS[name])[None, :] * (0.45 + 0.75 * np.clip(n @ light, 0, 1))[:, None], 0, 1))
        ids.append(np.full(len(T), i + 1))
    P, C, ids = np.concatenate(P), np.concatenate(C), np.concatenate(ids)
    lo = P[:, :, :2].reshape(-1, 2).min(0) - 4
    hi = P[:, :, :2].reshape(-1, 2).max(0) + 4
    W, H = np.ceil((hi - lo) * px_per_mm).astype(int)
    xy = (P[:, :, :2] - lo) * px_per_mm
    zbuf = np.full((H, W), -np.inf)
    img = np.ones((H, W, 3))
    obj = np.zeros((H, W), int)
    for t in range(len(P)):
        (x0, y0), (x1, y1), (x2, y2) = xy[t]
        den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        if abs(den) < 1e-9:
            continue
        cx0, cx1 = int(max(min(x0, x1, x2), 0)), int(min(max(x0, x1, x2) + 1, W))
        cy0, cy1 = int(max(min(y0, y1, y2), 0)), int(min(max(y0, y1, y2) + 1, H))
        gx, gy = np.meshgrid(np.arange(cx0, cx1) + 0.5, np.arange(cy0, cy1) + 0.5)
        l0 = ((y1 - y2) * (gx - x2) + (x2 - x1) * (gy - y2)) / den
        l1 = ((y2 - y0) * (gx - x2) + (x0 - x2) * (gy - y2)) / den
        l2 = 1 - l0 - l1
        inside = (l0 >= -1e-6) & (l1 >= -1e-6) & (l2 >= -1e-6)
        z = l0 * P[t, 0, 2] + l1 * P[t, 1, 2] + l2 * P[t, 2, 2]
        zb = zbuf[cy0:cy1, cx0:cx1]
        win = inside & (z > zb)
        zb[win] = z[win]
        img[cy0:cy1, cx0:cx1][win] = C[t]
        obj[cy0:cy1, cx0:cx1][win] = ids[t]
    edge = np.zeros_like(obj, bool)
    edge[1:, :] |= obj[1:, :] != obj[:-1, :]
    edge[:, 1:] |= obj[:, 1:] != obj[:, :-1]
    img[edge] *= 0.25
    ax.imshow(img, origin="lower", interpolation="lanczos")
    ax.axis("off")


def main(out):
    os.makedirs(out, exist_ok=True)
    w, h, t = E.size()
    size = (f"{E.C['name']}：机身 {w:.1f} × {h:.1f} × {t:.1f} mm，光边块与心情件齐平，下巴 {E.chin():.1f} mm，"
            f"安装座 +{E.mount_height():.2f} mm，{MATERIAL}")
    views = {
        "front": ("正面：屏、窄光边带、梯形心情件（都齐平）、屏下中线环境光窗、左右对称侧键、底边斜面上的 K4 和出声口", (0.45, 0.3, 1), None, 0),
        "back": (f"背面：平后盖，Garmin 转接座（可换）压着 {len(E.SCREWS)} 颗 M2 螺丝，气压透气孔藏在转接座下", (-0.45, 0.3, -1), None, 0),
        "side": ("左侧：K1、K5、USB-C，光边块接缝（右为正面）", (-1, 0, 0), None, 0),
        "section": ("x = 0 剖视：心情件、贴片、屏、主板、转接板、电池、后盖止口与密封条、转接座、底边斜面与 K4", (1, 0, 0),
                    cq.Workplane().box(200, 300, 200).translate((-100, 0, 0)), 0),
        "exploded": ("爆炸图：转接座与螺丝、后盖、电池、主板、前壳、按键、心情件、光边块", (0.9, 0.35, 0.6), None, 14),
        "chin": ("下巴特写（斜面底边）：K4 居中，两侧出声槽，屏下中线环境光窗", (0.2, -0.45, 1),
                 cq.Workplane().box(200, 40, 200).translate((0, E.Y_BOT_OUT + 18, 0)), 0),
    }
    for name, (title, d, cut, ex) in views.items():
        fig, ax = plt.subplots(figsize=(6, 8) if name in ("front", "back") else (8, 4) if name == "chin" else (8, 7), dpi=150)
        draw(ax, scene(ex), d, cut)
        ax.set_title(f"{title}\n{size}", fontsize=9)
        fig.savefig(os.path.join(out, name + ".png"), bbox_inches="tight", facecolor="white")
        plt.close(fig)
        print("wrote", name + ".png")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "out")
