"""Drawings projected from the model: python drawing.py OUTDIR -> three_view.svg, plus outline_front.png and
outline_side.png when reference/<case>.json exists.

The three views are hidden-line projections of the outside parts, third-angle, with sizes measured from the
projected geometry. The reference is the outline of the 2D design (front: body seen from the screen side; side:
profile seen from the left, back face at z = 0, so the mount pad behind it is cut off), in its own frame with "anchor" at the display active-area centre; the model's
outline is moved so the two active-area centres meet, then compared pixel edge to pixel edge. Status "draft" only
reports the deviation; "approved" fails the build when either view is off by more than TOL.
"""
import json
import os
import sys

import cadquery as cq
import matplotlib
import numpy as np
from OCP.BRepLib import BRepLib
from OCP.GCPnts import GCPnts_QuasiUniformDeflection
from OCP.gp import gp_Ax2, gp_Dir, gp_Pnt
from OCP.HLRAlgo import HLRAlgo_Projector
from OCP.HLRBRep import HLRBRep_Algo, HLRBRep_HLRToShape
from PIL import Image, ImageDraw

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

import enclosure as E  # noqa: E402

plt.rcParams["font.sans-serif"] = ["Microsoft YaHei", "Noto Sans CJK SC", "Source Han Sans SC", "DejaVu Sans"]
TOL = 0.2        # mm: allowed outline deviation from an approved reference
PX = 0.05        # mm per pixel in the outline comparison
BODY = ("front_shell", "back_cover", "lens", "light_block", "nameplate")   # what a reference outline covers
# view: (direction toward the viewer, drawing x axis); drawing y is direction x drawing-x (right-handed)
VIEWS = {"front": ((0, 0, 1), (1, 0, 0)), "side": ((-1, 0, 0), (0, 0, 1)), "top": ((0, 1, 0), (1, 0, 0))}


def axes(view):
    n, vx = (np.array(a, float) for a in VIEWS[view])
    return vx, np.cross(n, vx)


def hlr(shapes, view):
    """Visible edges of the shapes seen along view, as polylines in drawing coordinates (mm)."""
    n, vx = VIEWS[view]
    algo = HLRBRep_Algo()
    algo.Add(cq.Compound.makeCompound(shapes).wrapped)
    algo.Projector(HLRAlgo_Projector(gp_Ax2(gp_Pnt(), gp_Dir(*n), gp_Dir(*vx))))
    algo.Update()
    algo.Hide()
    h = HLRBRep_HLRToShape(algo)
    lines = []
    for c in (h.VCompound(), h.Rg1LineVCompound(), h.OutLineVCompound()):
        if c.IsNull():
            continue
        BRepLib.BuildCurves3d_s(c, 1e-6)
        for e in cq.Shape.cast(c).Edges():
            a = e._geomAdaptor()
            d = GCPnts_QuasiUniformDeflection(a, 0.01, a.FirstParameter(), a.LastParameter())
            if d.IsDone():
                lines.append(np.array([(d.Value(i).X(), d.Value(i).Y()) for i in range(1, d.NbPoints() + 1)]))
    return lines


def triangles(shapes, view):
    """Tessellated faces projected onto the view plane: (n, 3, 2) mm. Their union is the outline."""
    ax, ay = axes(view)
    out = []
    for s in shapes:
        v, t = s.tessellate(0.02, 0.1)
        if not t:         # nothing left after the side view's cut at the back face
            continue
        v = np.array([(p.x, p.y, p.z) for p in v])
        out.append(np.stack([v @ ax, v @ ay], -1)[np.array(t)])
    return np.concatenate(out)


def masks(tris, ref, lo, size):
    """Rasterise the model triangles and the reference polygon on the same grid (row 0 at lo[1])."""
    m, r = Image.new("1", size), Image.new("1", size)
    dm, dr = ImageDraw.Draw(m), ImageDraw.Draw(r)
    for t in (tris - lo) / PX:
        dm.polygon([tuple(p) for p in t], fill=1)
    dr.polygon([tuple(p) for p in (ref - lo) / PX], fill=1)
    return solid(m), np.array(r)


def solid(img):
    """Fill see-through holes (key holes facing each other across the cavity): only the outer outline counts."""
    g = img.convert("L")
    ImageDraw.floodfill(g, (0, 0), 128)   # the grid has a 1 mm margin, so the corner is outside
    return np.array(g) != 128


def edge(m):
    inner = m.copy()
    inner[1:] &= m[:-1]
    inner[:-1] &= m[1:]
    inner[:, 1:] &= m[:, :-1]
    inner[:, :-1] &= m[:, 1:]
    return np.argwhere(m & ~inner)[:, ::-1].astype(np.float32)   # (x, y) pixels


def nearest(a, b, chunk=500):
    return np.concatenate([np.sqrt(((a[i:i + chunk, None] - b[None]) ** 2).sum(-1).min(1)) for i in range(0, len(a), chunk)])


def deviation(tris, ref):
    """Largest distance between the two outlines (mm, both directions) and where it is, with the masks drawn."""
    pts = np.concatenate([tris.reshape(-1, 2), ref])
    lo = pts.min(0) - 1.0
    size = tuple(np.ceil((pts.max(0) + 1.0 - lo) / PX).astype(int))
    m, r = masks(tris, ref, lo, size)
    em, er = edge(m), edge(r)
    dm, dr = nearest(em, er), nearest(er, em)
    worst = em[dm.argmax()] if dm.max() >= dr.max() else er[dr.argmax()]
    return max(dm.max(), dr.max()) * PX, worst * PX + lo, (m, r, lo)


def judge(status, worst, where):
    """draft: report. approved: fail over TOL. Anything else is a typo in the reference file."""
    if status not in ("draft", "approved"):
        raise SystemExit(f"{where}: reference status {status!r}, expected draft or approved")
    if status == "approved" and worst > TOL:
        raise SystemExit(f"{where}: outline off the approved reference by {worst:.2f} mm (limit {TOL} mm)")
    return f"{where}: outline off the {status} reference by {worst:.2f} mm" + ("" if status == "approved" else " (draft: report only)")


def compare(shapes, ref, view, out):
    ax, ay = ref["anchor"] if view == "front" else (0.0, ref["anchor"][1])   # side: z = 0 is the back face in both
    shift = np.array([ax, ay]) - np.array([0.0, E.ACTIVE_Y])
    if view == "side":   # the back cover carries the mount pad below z = 0; the reference stops at the back face
        front = cq.Solid.makeBox(1000, 1000, 1000, cq.Vector(-500, -500, 0))
        shapes = [s.intersect(front) for s in shapes]
    worst, at, (m, r, lo) = deviation(triangles(shapes, view) + shift, np.array(ref[view], float))
    img = np.ones(m.shape + (3,))
    img[m & r] = (0.82, 0.82, 0.82)
    img[m & ~r] = (0.15, 0.45, 0.85)
    img[r & ~m] = (0.95, 0.6, 0.1)
    fig, a = plt.subplots(figsize=(6, 8) if view == "front" else (4, 8), dpi=150)
    ext = (lo[0], lo[0] + m.shape[1] * PX, lo[1], lo[1] + m.shape[0] * PX)
    a.imshow(img, origin="lower", extent=ext, interpolation="nearest")
    a.plot(*at, "o", ms=14, mfc="none", mec="red", mew=1.5)
    a.annotate(f"{worst:.2f} mm", at, (10, -14), textcoords="offset points", color="red", fontsize=8)
    a.set_aspect("equal")
    a.tick_params(labelsize=6)
    a.set_title(f"{'正面' if view == 'front' else '左侧'}外轮廓：灰 = 重合，蓝 = 只有模型，橙 = 只有参考（{ref['status']}）\n"
                f"最大偏差 {worst:.2f} mm，按显示区中心对齐", fontsize=8)
    fig.savefig(os.path.join(out, f"outline_{view}.png"), bbox_inches="tight", facecolor="white")
    plt.close(fig)
    return worst


def svg_view(lines, ox, oy, s):
    return "".join('<polyline points="' + " ".join(f"{ox + x * s:.2f},{oy - y * s:.2f}" for x, y in pl) + '"/>'
                   for pl in lines)


def dim(x0, y0, x1, y1, label, off):
    """Dimension line in SVG pixels, offset off pixels to the left of the direction x0,y0 -> x1,y1."""
    d = np.array([x1 - x0, y1 - y0], float)
    n = np.array([d[1], -d[0]]) / np.linalg.norm(d) * off
    a, b = np.array([x0, y0]) + n, np.array([x1, y1]) + n
    mx, my = (a + b) / 2 + n / abs(off) * 10
    rot = np.degrees(np.arctan2(d[1], d[0]))
    rot = rot - 180 if abs(rot) > 90 else rot
    return (f'<line x1="{x0}" y1="{y0}" x2="{a[0]:.1f}" y2="{a[1]:.1f}" class="ext"/>'
            f'<line x1="{x1}" y1="{y1}" x2="{b[0]:.1f}" y2="{b[1]:.1f}" class="ext"/>'
            f'<line x1="{a[0]:.1f}" y1="{a[1]:.1f}" x2="{b[0]:.1f}" y2="{b[1]:.1f}" class="dim"/>'
            f'<text x="{mx:.1f}" y="{my:.1f}" transform="rotate({rot:.0f} {mx:.1f} {my:.1f})">{label}</text>')


def three_view(shapes, path, s=4.0, gap=60):
    """Front in the middle, left side to its left, top above it (third angle); sizes measured from the edges."""
    v = {k: hlr(shapes, k) for k in ("front", "side", "top")}
    box = {k: (np.concatenate(ls).min(0), np.concatenate(ls).max(0)) for k, ls in v.items()}
    (fx0, fy0), (fx1, fy1) = box["front"]
    (sx0, _), (sx1, _) = box["side"]
    (_, ty0), (_, ty1) = box["top"]
    ox = gap + (sx1 - sx0) * s + gap - fx0 * s          # front origin in SVG pixels
    oy = 80 + (ty1 - ty0) * s + gap + fy1 * s
    sox = gap - sx0 * s                                  # side: same rows as the front
    toy = 80 + ty1 * s                                   # top: above the front, same columns
    w = max(ox + fx1 * s + gap + 60, 900)                # room for the title
    h = oy - fy0 * s + gap + 40
    X = lambda x: ox + x * s  # noqa: E731
    Y = lambda y: oy - y * s  # noqa: E731
    body = (f'<g class="model">{svg_view(v["front"], ox, oy, s)}{svg_view(v["side"], sox, oy, s)}'
            f'{svg_view(v["top"], ox, toy, s)}</g>'
            + dim(X(fx0), Y(fy0), X(fx1), Y(fy0), f"{fx1 - fx0:.1f}", -24)
            + dim(X(fx1), Y(fy0), X(fx1), Y(fy1), f"{fy1 - fy0:.1f}", -24)
            + dim(sox + sx0 * s, Y(fy0), sox + sx1 * s, Y(fy0), f"{sx1 - sx0:.1f}", -24)
            + f'<text x="{gap}" y="34" class="title">{E.C["name"]} 三视图：从 CAD 投影，第三角，单位 mm，尺寸从几何量出</text>'
            + f'<text x="{X((fx0 + fx1) / 2)}" y="{h - 12:.0f}" class="cap">正面</text>'
            + f'<text x="{sox + (sx0 + sx1) / 2 * s:.0f}" y="{h - 12:.0f}" class="cap">左侧（右为正面）</text>'
            + f'<text x="{X((fx0 + fx1) / 2)}" y="{toy - ty1 * s - 8:.0f}" class="cap">俯视（下为正面）</text>')
    style = ("<style>.model polyline{fill:none;stroke:#222;stroke-width:0.7}.ext{stroke:#888;stroke-width:0.5}"
             ".dim{stroke:#1f5fa8;stroke-width:0.8}text{font:13px 'Microsoft YaHei',sans-serif;fill:#1f5fa8;"
             "text-anchor:middle;dominant-baseline:middle}.title{font-size:15px;fill:#222;text-anchor:start}.cap{fill:#444}</style>")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w:.0f}" height="{h:.0f}" viewBox="0 0 {w:.0f} {h:.0f}">'
                f'<rect width="100%" height="100%" fill="white"/>{style}{body}</svg>\n')


def main(out):
    os.makedirs(out, exist_ok=True)
    items = {n: s.val() for n, _, s in E.placed(E.parts())}
    outside = [s for n, s in items.items() if n in BODY or n == "mount" or n.startswith("plunger_")]
    three_view(outside, os.path.join(out, "three_view.svg"))
    print("wrote three_view.svg")
    ref_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "reference", f"{E.CASE}.json")
    if not os.path.exists(ref_path):
        print(f"no reference for case {E.CASE}: outline check skipped")
        return
    with open(ref_path, encoding="utf-8") as f:
        ref = json.load(f)
    body = [items[n] for n in BODY]
    worst = {view: compare(body, ref, view, out) for view in ("front", "side")}   # both images before any failure
    failed = []
    for view, d in worst.items():
        try:
            print(judge(ref["status"], d, f"case {E.CASE} {view}"))
        except SystemExit as e:
            print(e)
            failed.append(view)
    if failed:
        raise SystemExit(1)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join("out", E.CASE))
