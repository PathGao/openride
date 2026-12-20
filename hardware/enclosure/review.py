"""Orthographic CAD review. Project the simulator framebuffer onto the display plane."""
from matplotlib.transforms import Affine2D
import numpy as np
from render import draw, plt
from enclosure import parts, HERE, AA, T, CY, OUT

ROOT = HERE.parents[1]
p = parts()
colors = {k: np.frombuffer(bytes.fromhex(c), dtype=np.uint8)/255 for k, (_, c) in p.items()}
shots = ROOT / 'firmware/sim/screenshots/480x800'
fig = plt.figure(figsize=(13, 8))
for i, (d, shot) in enumerate([((0,0,1), '39-data-4-turn'), ((.62,-.62,1), '24-map-osm-day'),
                               ((-.7,.3,-1), None)]):
    ax = fig.add_axes([i/3, .05, 1/3, .9])
    items = [(s,k) for k,(s,_) in p.items() if k not in ('cell','pcb','gnss') and not k.startswith('led')]
    R, lo, scale = draw(ax, items, d, px_per_mm=12, palette=colors, turn=i == 0)
    if not shot:
        continue
    ax.autoscale(False)
    a, b = AA[0]/2, AA[1]/2
    m = np.eye(3)
    m[:2,:2] = scale*R[:2,:2]
    m[:2,2] = scale*(R[:2,2]*T-lo)-.5
    tr = Affine2D(m) + ax.transData
    ax.imshow(plt.imread(shots / (shot+'.png')), extent=(-a,a,-CY-b,-CY+b),
              transform=tr, origin='upper', interpolation='lanczos', zorder=2)
    ax.text(0, -15.5, 'OpenRide', transform=tr, ha='center', va='center',
            fontweight='bold', style='italic', size=13, color='#efeade',
            rotation=np.degrees(np.arctan2(R[1,0],R[0,0])))
OUT.mkdir(parents=True, exist_ok=True)
fig.savefig(OUT/'openride-v3.png', dpi=170, bbox_inches='tight', pad_inches=.12)
plt.close(fig)

fig, axes = plt.subplots(1, 2, figsize=(10, 2.7))
for on, ax in zip([False, True], axes):
    _, lo, scale = draw(ax, [(p[k][0], k) for k in ['frame','lens','insert']],
                        (0,0,1), px_per_mm=14, palette=colors, turn=on)
    ax.set_ylim((-26-lo[1])*scale, (2-lo[1])*scale)
    ax.text(-lo[0]*scale, (-15.5-lo[1])*scale, 'OpenRide', ha='center', va='center',
            fontweight='bold', style='italic', size=16, color='#efeade')
fig.tight_layout(pad=.1)
fig.savefig(OUT/'light-states.png', dpi=150, bbox_inches='tight', pad_inches=.08)
plt.close(fig)

fig, ax = plt.subplots(figsize=(14, 8))
dz = dict(back=-58, cover=-58, socket=-10, cell=-32, pcb=-10, gnss=-10, panel=36, insert=36, lens=36)
draw(ax, [(s.translate((0,0,-10 if k.startswith('led') else dz.get(k,0))), k)
          for k,(s,_) in p.items()], (-1,.45,.72), px_per_mm=8, palette=colors)
fig.savefig(OUT/'exploded.png', dpi=160, bbox_inches='tight', pad_inches=.1)
