"""Impedance of the mainboard's controlled lines for the stack-up in gen.py (STACKUP, RF_W, RF_GAP, USB_W, USB_GAP).

Run with the RF venv (.toolchain/env.sh sets RF_PYTHON): $RF_PYTHON stackup.py
- 50 ohm RF line: grounded coplanar waveguide (F ground pour at RF_GAP, In1 below), scikit-rf CPW model with a
  metal backside, at 1.575 and 2.44 GHz.
- 90 ohm USB pair: 2D quasi-static finite-difference solve of the edge-coupled microstrip (odd mode), with and
  without 20 um of solder mask (er 3.8). Checked against Hammerstad-Jensen for a single line to about 1 %.
JLCPCB's own calculator on the order page is the reference: if it disagrees by more than a few ohm, change the
widths in gen.py, not the numbers here.
"""
import math
import re

import numpy as np
import skrf as rf
from skrf.media import CPW

src = open(__file__.replace("stackup.py", "gen.py"), encoding="utf-8").read()
H, ER = 0.2104, 4.4                         # L1-L2 prepreg (7628) from gen.py STACKUP
RF_W, RF_GAP, USB_W, USB_GAP = (float(v) for v in re.search(
    r"RF_W, RF_GAP, USB_W, USB_GAP = ([\d.]+), ([\d.]+), ([\d.]+), ([\d.]+)", src).groups())
assert f'("dielectric 1", "prepreg", {H}, {ER})' in src, "stack-up in gen.py changed: update H, ER here"
T = 0.035
C0 = 299792458.0
def solve(w, s, h, er, t=0.035, mask=0.0, er_m=3.8, dx=0.005, diff=False, volts=(1.0,-1.0), raw=False):
    W = (2*w + s if diff else w) + 2.4  # domain width mm
    H = h + t + mask + 1.6
    nx, ny = int(W/dx)+1, int(H/dx)+1
    def run(epsd, epsm):
        eps = np.ones((ny, nx))
        jd = int(round(h/dx))
        eps[:jd, :] = epsd
        if mask > 0:
            # conformal-ish mask: mask over dielectric and traces
            jm = int(round((h+mask)/dx)); eps[jd:jm, :] = epsm
        fixed = np.zeros((ny, nx), bool); V = np.zeros((ny, nx))
        fixed[0, :] = fixed[-1, :] = True; fixed[:, 0] = fixed[:, -1] = True
        jt0, jt1 = jd, jd + max(1, int(round(t/dx)))
        cx = nx//2
        def strip(x0, x1, v):
            i0, i1 = int(round(x0/dx)), int(round(x1/dx))
            fixed[jt0:jt1+1, i0:i1+1] = True; V[jt0:jt1+1, i0:i1+1] = v
            if mask > 0:  # mask over trace top
                jm2 = min(ny-1, jt1+1+int(round(mask/dx))); 
                sl = eps[jt1+1:jm2, i0:i1+1]; sl[:] = epsm
        if diff:
            xl = W/2 - s/2 - w; strip(xl, xl+w, volts[0]); strip(W/2 + s/2, W/2+s/2+w, volts[1])
        else:
            strip(W/2 - w/2, W/2 + w/2, 1.0)
        # face permittivities (average) for 5-point stencil
        eN = 0.5*(eps[1:-1,1:-1]+eps[2:,1:-1]); eS = 0.5*(eps[1:-1,1:-1]+eps[:-2,1:-1])
        eE = 0.5*(eps[1:-1,1:-1]+eps[1:-1,2:]); eW = 0.5*(eps[1:-1,1:-1]+eps[1:-1,:-2])
        free = ~fixed[1:-1,1:-1]
        def A(u):  # operator on full grid u (fixed entries treated via mask)
            r = (eN*u[2:,1:-1] + eS*u[:-2,1:-1] + eE*u[1:-1,2:] + eW*u[1:-1,:-2]) - (eN+eS+eE+eW)*u[1:-1,1:-1]
            return r
        # CG on free unknowns: solve A(x+V)=0 -> A(x) = -A(V)
        b = -A(V); b[~free] = 0
        def Af(x):
            u = np.zeros((ny, nx)); u[1:-1,1:-1] = np.where(free, x, 0)
            r = -A(u); r[~free] = 0; return r
        x = np.zeros_like(b); r = -b - Af(x)*0; r = (-b) - Af(x)
        r = -b.copy(); p = r.copy(); rs = (r*r).sum()
        # solve -A x = -b  (SPD)
        for it in range(20000):
            Ap = Af(p); a = rs/(p*Ap).sum(); x += a*p; r -= a*Ap; rn = (r*r).sum()
            if rn < 1e-20*b.size: break
            p = r + (rn/rs)*p; rs = rn
        u = V.copy(); u[1:-1,1:-1] = np.where(free, x, V[1:-1,1:-1])
        # charge on conductor at +1: Gauss via energy W = 0.5 * sum eps |E|^2 ; C = 2W/V^2 (per conductor pair setup)
        ex = np.diff(u, axis=1); ey = np.diff(u, axis=0)
        epx = 0.5*(eps[:,1:]+eps[:,:-1]); epy = 0.5*(eps[1:,:]+eps[:-1,:])
        Wd = 0.5*((epx*ex**2).sum() + (epy*ey**2).sum())  # in eps0 units (dx cancels in 2D)
        return 2*Wd  # C/eps0 for total energy with given voltages
    c = run(er, er_m); c0 = run(1.0, 1.0)
    if raw: return c, c0
    if diff:
        # total energy with +1/-1: C_tot = 2*C_odd_per_line*(1^2) -> energy = 0.5*2*Codd*1 -> 2W = 2 Codd
        c, c0 = c/2, c0/2
    eps0 = 8.854e-12
    Z = 1/(C0*eps0*math.sqrt(c*c0))
    eeff = c/c0
    return (2*Z if diff else Z), eeff


def cpwg(w, s, f=(1.57542e9, 2.44e9)):
    m = CPW(frequency=rf.Frequency.from_f(list(f), unit="Hz"), w=w * 1e-3, s=s * 1e-3, h=H * 1e-3, ep_r=ER,
            t=T * 1e-3, has_metal_backside=True, rho=1.7e-8, tand=0.02)
    return [float(np.real(z)) for z in m.z0]


if __name__ == "__main__":
    print(f"stack-up L1-L2 {H} mm, er {ER}")
    z = cpwg(RF_W, RF_GAP)
    print(f"RF  CPWG w {RF_W} gap {RF_GAP}: {z[0]:.1f} ohm @1.575 GHz, {z[1]:.1f} ohm @2.44 GHz; "
          f"w +-0.02: {cpwg(RF_W + 0.02, RF_GAP)[0]:.1f} / {cpwg(RF_W - 0.02, RF_GAP)[0]:.1f}")
    for mask in (0.0, 0.02):
        zd, e = solve(USB_W, USB_GAP, H, ER, T, mask, diff=True, dx=0.01)
        print(f"USB pair w {USB_W} gap {USB_GAP}, mask {mask}: {zd:.1f} ohm differential")
