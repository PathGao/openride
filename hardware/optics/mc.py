"""Monte Carlo ray tracer for one light-edge band: three zones in a row, LEDs on the floor, a scattering cover on top.

Frame (mm): x along the band through all zones (left shoulder, top, right shoulder, unfolded flat), y across the
band, z out of the cover. Floor z = 0, cover inner face z = h, outer face z = h + t. Ribs are thin opaque walls at
the zone boundaries, from the floor up to rib_h, optionally continuing rib_groove into a slot in the cover.
Every opaque surface (floor, side walls, end walls, ribs) is a Lambertian reflector with reflectance wall_r.
Photons carry weights; every loss is booked in `absorbed`, so exits + absorbed == launched weight exactly.
"""
from dataclasses import dataclass

import numpy as np

EPS = 1e-7
W_MIN, P_SURVIVE = 1e-3, 0.1   # Russian roulette below W_MIN
MAX_EVENTS = 20000


@dataclass(frozen=True)
class Box:
    lengths: tuple       # zone lengths along x, in order
    width: float         # band width across (y)
    h: float             # floor to cover inner face
    wall_r: float        # diffuse reflectance of floor, walls and ribs
    rib_h: float         # rib height from the floor; >= h closes the air gap
    rib_groove: float = 0.0   # rib depth into a slot in the cover inner face

    @property
    def bounds(self):
        return np.concatenate([[0.0], np.cumsum(self.lengths)])


@dataclass(frozen=True)
class Cover:
    t: float             # thickness
    n: float = 1.585     # refractive index (PC 1.585, PETG 1.57)
    mus: float = 0.0     # volume scattering coefficient, 1/mm
    mua: float = 0.0     # volume absorption coefficient, 1/mm (smoke tint)
    g: float = 0.0       # Henyey-Greenstein anisotropy of the volume scattering
    rough: float = 0.0   # rms facet slope of the frosted outer face (Gaussian slopes)


@dataclass(frozen=True)
class Sources:
    pos: np.ndarray      # (k, 3)
    axis: np.ndarray     # (k, 3) unit optical axis
    zone: np.ndarray     # (k,) zone index each LED belongs to
    m: float = 1.0       # intensity ~ cos^m about the axis (m = 1: Lambertian, 120 degree full width at half max)


@dataclass
class Result:
    x: np.ndarray        # exit point on the outer face
    y: np.ndarray
    cz: np.ndarray       # exit direction cosine to the face normal
    w: np.ndarray
    tag: np.ndarray      # source zone (-1 for external light)
    launched: float
    absorbed: float      # walls, volume, roulette, event cap
    capped: int


def m_for_half_angle(deg):
    """cos^m exponent whose intensity halves at `deg` off axis."""
    return np.log(0.5) / np.log(np.cos(np.radians(deg)))


def _rotate(u, ct, phi):
    """Directions at polar cosine ct and azimuth phi about each row of u."""
    st = np.sqrt(np.maximum(0.0, 1 - ct * ct))
    cp, sp = np.cos(phi), np.sin(phi)
    ux, uy, uz = u[:, 0], u[:, 1], u[:, 2]
    den = np.sqrt(np.maximum(1e-12, 1 - uz * uz))
    out = np.empty_like(u)
    out[:, 0] = st * (ux * uz * cp - uy * sp) / den + ux * ct
    out[:, 1] = st * (uy * uz * cp + ux * sp) / den + uy * ct
    out[:, 2] = -st * cp * den + uz * ct
    pole = np.abs(uz) > 0.99999
    if pole.any():
        out[pole, 0] = st[pole] * cp[pole]
        out[pole, 1] = st[pole] * sp[pole]
        out[pole, 2] = np.sign(uz[pole]) * ct[pole]
    return out / np.linalg.norm(out, axis=1, keepdims=True)


def _lambert(rng, k, axis, sign):
    c = np.sqrt(rng.random(k))
    s = np.sqrt(1 - c * c)
    phi = 2 * np.pi * rng.random(k)
    d = np.empty((k, 3))
    others = [a for a in range(3) if a != axis]
    d[:, axis] = sign * c
    d[:, others[0]] = s * np.cos(phi)
    d[:, others[1]] = s * np.sin(phi)
    return d


def _hg(rng, k, g):
    r = rng.random(k)
    if abs(g) < 1e-6:
        return 2 * r - 1
    tmp = (1 - g * g) / (1 - g + 2 * g * r)
    return np.clip((1 + g * g - tmp * tmp) / (2 * g), -1, 1)


def fresnel(ci, n1, n2):
    """Unpolarised reflectance and transmitted cosine for incidence cosine ci from n1 into n2."""
    eta = n1 / n2
    s2 = eta * eta * (1 - ci * ci)
    ct = np.sqrt(np.maximum(0.0, 1 - s2))
    rs = ((n1 * ci - n2 * ct) / (n1 * ci + n2 * ct)) ** 2
    rp = ((n1 * ct - n2 * ci) / (n1 * ct + n2 * ci)) ** 2
    return np.where(s2 >= 1, 1.0, (rs + rp) / 2), ct


def interface(rng, u, s, n1, n2, rough):
    """Cross or reflect at a z face. s = +1 for a photon going up. Returns (new u, transmitted mask)."""
    k = len(u)
    m = np.zeros((k, 3))
    m[:, 2] = s
    if rough > 0:
        todo = np.ones(k, bool)
        for _ in range(6):   # resample facets the photon cannot see
            idx = np.flatnonzero(todo)
            if not len(idx):
                break
            f = np.column_stack([rng.normal(0, rough, (len(idx), 2)), np.ones(len(idx))])
            f /= np.linalg.norm(f, axis=1, keepdims=True)
            f[:, 2] *= s
            ok = np.einsum("ij,ij->i", u[idx], f) > 1e-6
            m[idx[ok]] = f[ok]
            todo[idx[ok]] = False
    ci = np.einsum("ij,ij->i", u, m)
    R, ct = fresnel(ci, n1, n2)
    eta = n1 / n2
    tr = rng.random(k) >= R
    t = eta * u + (ct - eta * ci)[:, None] * m
    r = u - 2 * ci[:, None] * m
    # facets that would send the ray back through the macro face: fall back to the flat face
    bad_t = tr & (t[:, 2] * s <= 0)
    bad_r = ~tr & (r[:, 2] * s >= 0)
    out = np.where(tr[:, None], t, r)
    if (bad_t | bad_r).any():
        b = bad_t | bad_r
        flat_ci = np.abs(u[b, 2])
        Rf, ctf = fresnel(flat_ci, n1, n2)
        trf = rng.random(b.sum()) >= Rf
        nb = np.zeros((b.sum(), 3))
        nb[:, 2] = s
        tf = eta * u[b] + (ctf - eta * flat_ci)[:, None] * nb
        rf = u[b].copy()
        rf[:, 2] *= -1
        out[b] = np.where(trf[:, None], tf, rf)
        tr[b] = trf
    return out / np.linalg.norm(out, axis=1, keepdims=True), tr


def emit(rng, src, n_each):
    k = len(src.pos)
    rep = np.repeat(np.arange(k), n_each)
    ct = rng.random(len(rep)) ** (1 / (src.m + 1))
    u = _rotate(src.axis[rep].astype(float), ct, 2 * np.pi * rng.random(len(rep)))
    return src.pos[rep].astype(float), u, src.zone[rep]


def trace(box, cover, p, u, tag, rng, in_cover=None):
    """Trace photons from p along u (weight 1 each) until they leave the outer face or are absorbed."""
    n = len(p)
    p, u = p.astype(float).copy(), u.astype(float).copy()
    w = np.ones(n)
    inc = np.zeros(n, bool) if in_cover is None else in_cover.copy()
    tag = np.asarray(tag).copy()
    ev = np.zeros(n, int)
    X, Y, H, T = box.bounds[-1], box.width, box.h, box.h + cover.t
    ribs = box.bounds[1:-1]
    mut = cover.mus + cover.mua
    out = {k: [] for k in ("x", "y", "cz", "w", "tag")}
    absorbed, capped = 0.0, 0

    def lose(mask_idx, frac):
        nonlocal absorbed
        absorbed += float(np.sum(w[mask_idx] * frac))
        w[mask_idx] *= 1 - frac

    alive = np.arange(n)
    while len(alive):
        P, U = p[alive], u[alive]
        C = inc[alive]
        k = len(alive)
        dist = np.full(k, np.inf)
        code = np.full(k, -1)

        def plane(axis, value, c):
            nonlocal dist, code
            with np.errstate(divide="ignore", invalid="ignore"):
                d = (value - P[:, axis]) / U[:, axis]
            hit = (d > EPS) & (d < dist)
            dist = np.where(hit, d, dist)
            code = np.where(hit, c, code)

        zlo = np.where(C, H, 0.0)
        zhi = np.where(C, T, H)
        with np.errstate(divide="ignore", invalid="ignore"):
            for value, c in ((zlo, 0), (zhi, 1)):
                d = (value - P[:, 2]) / U[:, 2]
                hit = (d > EPS) & (d < dist)
                dist = np.where(hit, d, dist)
                code = np.where(hit, c, code)
        plane(1, 0.0, 2)
        plane(1, Y, 3)
        plane(0, 0.0, 4)
        plane(0, X, 5)
        for j, b in enumerate(ribs):
            plane(0, b, 6 + j)

        scat = np.zeros(k, bool)
        if mut > 0:
            free = -np.log(1 - rng.random(k)) / mut
            scat = C & (free < dist)
            dist = np.where(scat, free, dist)
        P = P + U * dist[:, None]
        p[alive] = P
        ev[alive] += 1
        done = np.zeros(k, bool)

        # volume scattering
        i = np.flatnonzero(scat)
        if len(i):
            a = alive[i]
            lose(a, cover.mua / mut)
            u[a] = _rotate(U[i], _hg(rng, len(i), cover.g), 2 * np.pi * rng.random(len(i)))

        # opaque surfaces: floor (air only), side walls, end walls, blocked ribs
        rib_code = code >= 6
        blocked = np.zeros(k, bool)
        if rib_code.any():
            top = np.where(C, H + box.rib_groove, box.rib_h)
            blocked = rib_code & ~scat & (P[:, 2] < top)
            through = rib_code & ~scat & ~blocked
            p[alive[through]] += U[through] * EPS * 10
        for c_, axis, sign_of in ((0, 2, None), (2, 1, +1), (3, 1, -1), (4, 0, +1), (5, 0, -1)):
            sel = ~scat & (code == c_)
            if c_ == 0:
                sel &= ~C
            i = np.flatnonzero(sel)
            if len(i):
                a = alive[i]
                lose(a, 1 - box.wall_r)
                u[a] = _lambert(rng, len(i), axis, +1 if sign_of is None else sign_of)
        i = np.flatnonzero(blocked)
        if len(i):
            a = alive[i]
            lose(a, 1 - box.wall_r)
            u[a] = _lambert(rng, len(i), 0, 1)
            u[a, 0] = -np.sign(U[i, 0]) * np.abs(u[a, 0])

        # air -> cover inner face
        i = np.flatnonzero(~scat & ~C & (code == 1))
        if len(i):
            a = alive[i]
            u[a], tr = interface(rng, U[i], +1, 1.0, cover.n, 0.0)
            inc[a[tr]] = True
        # cover -> air at the inner face
        i = np.flatnonzero(~scat & C & (code == 0))
        if len(i):
            a = alive[i]
            u[a], tr = interface(rng, U[i], -1, cover.n, 1.0, 0.0)
            inc[a[tr]] = False
        # outer face
        i = np.flatnonzero(~scat & C & (code == 1))
        if len(i):
            a = alive[i]
            u[a], tr = interface(rng, U[i], +1, cover.n, 1.0, cover.rough)
            e = a[tr]
            for key, v in (("x", p[e, 0]), ("y", p[e, 1]), ("cz", u[e, 2]), ("w", w[e]), ("tag", tag[e])):
                out[key].append(v.copy())
            done[i[tr]] = True

        # roulette, event cap
        low = np.flatnonzero(~done & (w[alive] < W_MIN))
        if len(low):
            a = alive[low]
            live = rng.random(len(low)) < P_SURVIVE
            absorbed += float(np.sum(w[a[~live]]))
            absorbed -= float(np.sum(w[a[live]] * (1 / P_SURVIVE - 1)))
            w[a[live]] /= P_SURVIVE
            done[low[~live]] = True
        cap = ~done & (ev[alive] >= MAX_EVENTS)
        if cap.any():
            absorbed += float(np.sum(w[alive[cap]]))
            capped += int(cap.sum())
            done |= cap
        alive = alive[~done]

    cat = {k: (np.concatenate(v) if v else np.zeros(0)) for k, v in out.items()}
    return Result(cat["x"], cat["y"], cat["cz"], cat["w"], cat["tag"].astype(int), float(n), absorbed, capped)


def run_leds(box, cover, src, n_each, seed=0):
    rng = np.random.default_rng(seed)
    p, u, tag = emit(rng, src, n_each)
    return trace(box, cover, p, u, tag, rng)


def run_ambient(box, cover, n, seed=0, sun_deg=None):
    """External light onto the outer face: diffuse (sun_deg None) or collimated at sun_deg from the normal.
    Returns the fraction sent back out (specular + diffuse), i.e. the band's reflectance."""
    rng = np.random.default_rng(seed)
    X, Y, T = box.bounds[-1], box.width, box.h + cover.t
    p = np.column_stack([rng.random(n) * X, rng.random(n) * Y, np.full(n, T)])
    if sun_deg is None:
        u = _lambert(rng, n, 2, -1)
    else:
        a = np.radians(sun_deg)
        u = np.tile([np.sin(a), 0.0, -np.cos(a)], (n, 1))
    u2, tr = interface(rng, u, -1, 1.0, cover.n, cover.rough)
    back = float(np.sum(~tr))
    r = trace(box, cover, p[tr], u2[tr], np.full(tr.sum(), -1), rng, in_cover=np.ones(tr.sum(), bool))
    return (back + r.w.sum()) / n


def exit_map(res, box, n_launched_per_tag, bin_mm=0.5, sigma_mm=0.5):
    """{zone tag: exitance map [ny, nx] in (exiting flux / mm2) per unit flux launched from that zone}.
    Smoothed with a Gaussian of sigma_mm, normalised at the edges."""
    X, Y = box.bounds[-1], box.width
    nx, ny = int(round(X / bin_mm)), max(1, int(round(Y / bin_mm)))
    ex, ey = np.linspace(0, X, nx + 1), np.linspace(0, Y, ny + 1)
    maps = {}
    for t, nl in n_launched_per_tag.items():
        s = res.tag == t
        h, _, _ = np.histogram2d(res.y[s], res.x[s], bins=[ey, ex], weights=res.w[s])
        cell = (X / nx) * (Y / ny)
        maps[t] = _smooth(h / (nl * cell), sigma_mm / (X / nx), sigma_mm / (Y / ny))
    return maps, (ex[:-1] + ex[1:]) / 2, (ey[:-1] + ey[1:]) / 2


def _smooth(a, sx, sy):
    def k1(s):
        if s <= 0:
            return np.array([1.0])
        r = int(np.ceil(3 * s))
        x = np.arange(-r, r + 1)
        g = np.exp(-x * x / (2 * s * s))
        return g / g.sum()

    def conv(m, kx, ky):
        m = np.apply_along_axis(lambda v: np.convolve(v, kx, mode="same"), 1, m)
        return np.apply_along_axis(lambda v: np.convolve(v, ky, mode="same"), 0, m)
    kx, ky = k1(sx), k1(sy)
    return conv(a, kx, ky) / conv(np.ones_like(a), kx, ky)


def zone_stats(m, xc, yc, box, zone, inset=1.0):
    """Uniformity (min / mean), mean, and the darkest and brightest points of map m inside one zone, ignoring a
    strip `inset` wide along the zone's edges (the seam at a rib and the block's rim are dark by design).
    Positions are zone-local: x from the zone's left end, y from the LED (inner) edge."""
    b = box.bounds
    cols = (xc > b[zone] + inset) & (xc < b[zone + 1] - inset)
    rows = (yc > inset) & (yc < box.width - inset)
    z = m[rows][:, cols]
    xs, yc = xc[cols] - b[zone], yc[rows]
    imin, imax = np.unravel_index(np.argmin(z), z.shape), np.unravel_index(np.argmax(z), z.shape)
    return {"u": float(z.min() / z.mean()), "mean": float(z.mean()),
            "min_at": (float(xs[imin[1]]), float(yc[imin[0]])), "max_at": (float(xs[imax[1]]), float(yc[imax[0]])),
            "max_over_mean": float(z.max() / z.mean())}
