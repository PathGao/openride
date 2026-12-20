"""V3 envelope study. Input millimetres from top centre, y down. CAD +Z faces rider."""
import json
import math
from pathlib import Path

import cadquery as cq
import trimesh

HERE = Path(__file__).resolve().parent
BOARD = json.loads((HERE.parent / 'mainboard/mechanical.json').read_text())
BAND = json.loads((HERE / 'light.json').read_text())
OUT = HERE / 'out/v3'
W, H, T = 59, 128, 21.2
PANEL = (55.2, 93.2, 5.91)
CELL = (44, 75, 7.7)
AA = (45.36, 75.6)
CY = 73.5
SHOULDER = 10
BEVEL_Y, BEVEL_Z = 121.5, 12.2


def bevel(inset):
    # Offset the inside plane along its normal to keep a wall under the slope.
    run, rise = H-BEVEL_Y, T-BEVEL_Z
    z = BEVEL_Z-inset*math.hypot(run, rise)/run
    return (cq.Workplane('YZ').polyline([(-H-2,z-2*rise/run),(-BEVEL_Y+4,z+(run+4)*rise/run),
                                        (-H-2,T+12)]).close().extrude(W, both=True))

IVORY = 'eee9dc'
INK = '20242a'


def block(x, y, z, w, h, t, radius=0):
    p = cq.Workplane().box(w, h, t).translate((x, -y, z+t/2))
    return p.edges('|Z').fillet(radius) if radius else p


MOUNT_BASE = (33.0, 1.0)
MOUNT_NECK_D, MOUNT_NECK_H = 24.9, 1.8
MOUNT_TAB_SPAN, MOUNT_TAB_T, MOUNT_TAB_W = 28.6, 1.85, 11.0
MOUNT_DETENT = (4.0, 12.0, 1.0, 2.8, 1.0)
MOUNT_ROOT_R = 0.8


def mount():
    """Quarter-turn cradle centred at the origin, for union with the back cover."""
    def cylinder(d, z, h):
        return cq.Workplane(cq.Plane(origin=(0, 0, z), normal=(0, 0, -1), xDir=(1, 0, 0))).circle(d/2).extrude(h)

    zn = -MOUNT_BASE[1]                         # platform face
    m = cylinder(MOUNT_BASE[0], 0.01, MOUNT_BASE[1] + 0.01)
    neck = cylinder(MOUNT_NECK_D, zn + 0.01, MOUNT_NECK_H + 0.01)
    zc = zn - MOUNT_NECK_H                      # tab underside
    cap = cylinder(MOUNT_NECK_D, zc, MOUNT_TAB_T)
    tabs = (block(0, 0, zc-MOUNT_TAB_T, MOUNT_TAB_SPAN, MOUNT_TAB_W, MOUNT_TAB_T)
            .intersect(cylinder(MOUNT_TAB_SPAN, zc, MOUNT_TAB_T)))
    cap = cap.union(tabs).edges("<Z").chamfer(0.3)
    m = m.union(neck).union(cap)
    m = m.edges(cq.selectors.BoxSelector((-MOUNT_NECK_D / 2 - 0.1, -MOUNT_NECK_D / 2 - 0.1, zn - 0.05),
                                         (MOUNT_NECK_D / 2 + 0.1, MOUNT_NECK_D / 2 + 0.1, zn + 0.05))).fillet(MOUNT_ROOT_R)
    r0, r1, w0, w1, dd = MOUNT_DETENT
    zo = zc - MOUNT_TAB_T                       # outer face
    for sx in (-1, 1):
        pts = [(sx * r0, -w0 / 2), (sx * r1, -w1 / 2), (sx * r1, w1 / 2),
               (sx * r0, w0 / 2)]
        m = m.cut(cq.Workplane("XY").workplane(offset=zo - 1).polyline(pts).close().extrude(1 + dd))
    r, R = MOUNT_BASE[0] / 2, MOUNT_ROOT_R      # concave round where the platform leaves the cover
    a = R * (1 - 1 / math.sqrt(2))
    root = (cq.Workplane("XZ").moveTo(r - 0.01, 0.01).lineTo(r + R, 0.01).lineTo(r + R, 0)
            .threePointArc((r + a, -a), (r, -R)).lineTo(r - 0.01, -R).close()
            .revolve(360, (0, 0, 0), (0, 1, 0)))
    return m.union(root)


def outline(w, top, bottom, cut, z, depth, radius):
    r = w/2
    p = (cq.Workplane(origin=(0, 0, z)).polyline([
        (-r+cut, -top), (r-cut, -top), (r, -top-cut), (r, -bottom),
        (-r, -bottom), (-r, -top-cut)]).close().extrude(depth))
    if not radius:
        return p
    return p.edges('|Z').fillet(radius)


def parts(panel=PANEL, cell=CELL, *, plugged=False):
    b = BOARD
    shell = outline(W, 0, H, SHOULDER, 0, T, 5).cut(bevel(0)).edges('not |Z').fillet(1.25)
    pocket = outline(W-3, 1.5, H-1.5, 9, 1.5, T-3, 3.5).cut(bevel(1.5))
    rim = shell.cut(pocket)
    back = rim.intersect(block(0, H/2, 0, W+1, H+1, 4))
    rim = rim.cut(block(0, H/2, -1, W+1, H+1, 5))
    rim = rim.cut(block(0, CY, 15, PANEL[0]+.4, PANEL[1]+.4, T, 2))
    # Split the finished shell on a plane so both shoulders meet the body flush.
    width, end = BAND['width'], BAND['end_y']
    cap_region = shell.intersect(block(0, end/2, T-width, W+2, end, width))
    window = outline(W-2*width, width, end+3, 6.8, T-width-1, width+2, 1.5)
    lens = cap_region.cut(window)
    insert = cap_region.intersect(window).intersect(block(0, end/2, T-1.2, W, end, 1.2))
    rim = rim.cut(lens).cut(insert)
    p = {}
    for side, ys in [(-1, b['keys_left_y']), (1, b['keys_right_y'])]:
        for i, y in enumerate(ys):
            key = block(side*(W/2-.5), y, 10, 2.6, 11, 4.6).edges('|X').fillet(2)
            rim = rim.cut(key)
            p[f'key_{side}_{i}'] = (key, '797970')
    cap = block(0, 0, -1.6, 15, 5.5, 2.5, 2.6).edges('>Z').fillet(.45)
    for x in (-2.5, 2.5):
        cap = cap.union(cq.Workplane(origin=(x, 0, .9)).circle(.75).extrude(.3))
    cap = (cap.rotate((0,0,0), (1,0,0), math.degrees(math.atan2(T-BEVEL_Z, H-BEVEL_Y)))
           .translate((b['chin_key_x'], -(BEVEL_Y+H)/2, (BEVEL_Z+T)/2)))
    p['K4'] = (cap, 'f58029')
    rim = rim.cut(cap)
    p['frame'] = (rim, IVORY)
    usb = b['usb']
    x, y = usb['x'], usb['y']
    # GT-USB-9069B. Reinforce the wall around the recessed mating face.
    face = 12.3 - usb['height']
    boss = block(x, y, 0, 12, 17, 3.1, 2.5)
    recess = block(x, y, -1, 10, 15, 2.5, 2)
    back = back.union(boss).cut(recess).cut(block(x, y, 0, 4, 9.8, 4, 1.6))
    flange = block(x, y, 10.25, usb['width'], usb['length'], 2.05, 1)
    body = block(x, y, face+2, 5.16, 10.55, 10.25-face-2, 1)
    mouth = block(x, y, face, 3.16, 8.94, 2, 1.5)
    p['socket'] = (flange.union(body).union(mouth), INK)
    if plugged:
        p['plug_envelope'] = (block(x, y, face-1.5-24, 8, 12, 24), 'f58029')
    else:
        p['cover'] = (block(x, y, .05, 9.8, 14.8, 1.4, 1.9), '4d5153')
    p['back'] = (back.union(mount().translate((0, -H/2, 0))), 'cbc7ba')
    # Three emission zones under one continuous smoked face.
    p['insert'] = (insert, '34373a')
    p['lens'] = (lens, '393c3f')
    p['pcb'] = (outline(b['width'], b['top'], b['bottom'], b['top_chamfer'],
                        12.3, 1, 0).edges('|Z and <Y').fillet(b['bottom_radius']), '166752')
    x, y, _ = b['gnss']
    p['gnss'] = (block(x, y, 13.3, *b["gnss_max"]), 'd4b88f')
    for i, (_, x, y, angle) in enumerate(b['leds']):
        led = block(0, 0, 13.3, 3, 2, 1.6).rotate((0,0,0), (0,0,1), -angle)
        p[f'led{i}'] = (led.translate((x,-y,0)), 'ffb241')
    p['cell'] = (block(0, H/2, 2.2, *cell, 1.5), 'a8b4be')
    p['panel'] = (block(0, CY, T-panel[2], *panel, 2), INK)
    return p


def check(p):
    from itertools import combinations
    for name, (solid, _) in p.items():
        shape = solid.val()
        if not shape.isValid() or len(solid.solids().vals()) != 1:
            raise ValueError(f'invalid {name}')
    for (a, (s, _)), (b, (t, _)) in combinations(p.items(), 2):
        u, v = s.val().BoundingBox(), t.val().BoundingBox()
        if any(getattr(i, k+'max') <= getattr(j, k+'min')+1e-6
               for k in 'xyz' for i, j in [(u,v), (v,u)]):
            continue
        overlap = s.val().intersect(t.val()).Volume()
        if overlap > .001:
            raise ValueError(f'{a} / {b}: {overlap:.3f} mm³')
    for part, limits in [('panel', PANEL), ('cell', (44, 79, 9.1))]:
        box = p[part][0].val().BoundingBox()
        if any(d > bound+1e-5 for d, bound in zip((box.xlen,box.ylen,box.zlen), limits)):
            raise ValueError(f'{part} exceeds reserved envelope')


def export(p, basename='openride-v3'):
    OUT.mkdir(parents=True, exist_ok=True)
    model = cq.Assembly(name='OpenRide')
    for name, (s, color) in p.items():
        model.add(s, name=name, color=cq.Color(*(n/255 for n in bytes.fromhex(color))))
    for fmt in ['step','glb']:
        model.export(str(OUT / f'{basename}.{fmt}'))
    if 'plug_envelope' in p:
        return
    printable = {k: p[k][0] for k in ['frame','back','insert','K4','lens','cover']}
    for name, solid in printable.items():
        path = OUT / f'{name}.stl'
        cq.exporters.export(solid, str(path))
        # Binary STL rounds the two tangent points at the bevel to the same vertex.
        mesh = trimesh.load(path)
        keep = mesh.nondegenerate_faces()
        if not keep.all():
            mesh.update_faces(keep)
            mesh.export(path)
        if not trimesh.load(path).is_volume:
            raise ValueError(f'{name}: invalid STL volume')


if __name__ == '__main__':
    assembly = parts()
    check(assembly)
    export(assembly)
    rear = parts(plugged=True)
    check(rear)
    export(rear, 'usb-plugged')
    print(len(assembly), 'solids checked and exported to', OUT)
