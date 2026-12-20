"""Flat-shaded orthographic CAD rendering with a depth buffer."""

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

plt.rcParams["font.sans-serif"] = ["Microsoft YaHei", "Noto Sans CJK SC", "Source Han Sans SC", "DejaVu Sans"]


def tris(shape):
    v, t = shape.val().tessellate(0.05, 0.2)
    v = np.array([(p.x, p.y, p.z) for p in v])
    return v[np.array(t)]


def camera(d):
    d = np.asarray(d, float) / np.linalg.norm(d)
    right = np.cross([0, 1, 0], d)
    right /= np.linalg.norm(right)
    return np.array([right, np.cross(d, right), d])


def draw(ax, items, d, *, palette, px_per_mm=8, turn=False):
    """z-buffer raster: per pixel the nearest triangle wins; outlines where the object changes."""
    R = camera(d)
    light = R.T @ np.array([-0.35, 0.6, 0.75])
    light /= np.linalg.norm(light)
    P, C, ids = [], [], []
    for i, (shape, name) in enumerate(items):
        T = tris(shape)
        n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
        n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
        keep = n @ R[2] > 1e-6
        T, n = T[keep], n[keep]
        P.append(T @ R.T)
        C.append(np.clip(np.array(palette[name])[None, :] * (0.45 + 0.75 * np.clip(n @ light, 0, 1))[:, None], 0, 1))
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
    if turn:
        # Illustrative right turn. Only visible lens pixels emit, never the insert or frame.
        row, col = np.where(obj == 1 + [name for _, name in items].index('lens'))
        world = np.column_stack(((col+.5)/px_per_mm+lo[0], (row+.5)/px_per_mm+lo[1],
                                 zbuf[row,col])) @ R
        x, y = world[:,0], -world[:,1]
        strength = np.clip((x-8)/3, 0, 1)
        glow = np.column_stack((.995-.025*y/25, .625-.11*y/25, .075+.05*y/25))
        img[row,col] += strength[:,None] * (glow - img[row,col])
    edge = np.zeros_like(obj, bool)
    edge[1:, :] |= obj[1:, :] != obj[:-1, :]
    edge[:, 1:] |= obj[:, 1:] != obj[:, :-1]
    img[edge] *= 0.25
    ax.imshow(img, origin="lower", interpolation="lanczos")
    ax.axis("off")
    return R, lo, px_per_mm
