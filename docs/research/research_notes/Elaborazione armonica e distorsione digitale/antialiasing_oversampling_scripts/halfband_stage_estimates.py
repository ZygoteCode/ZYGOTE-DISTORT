import math, numpy as np
from decimal import Decimal, getcontext
# (a) half-band FIR stage specs: passband fp, stopband R/2 - fp (aliasing allowed only into fp..fs/2)
def kaiser_taps(A, dnorm):  # Kaiser estimate, dnorm = transition width / sampling rate
    N = (A - 7.95) / (14.36 * dnorm) + 1
    m = math.ceil((N + 1) / 4); return 4 * m - 1   # half-band length 4m-1
for fs in (44100.0, 48000.0):
    for fp, A in ((20000.0, 100.0), (20000.0, 120.0)):
        print(f"\nfs={fs:.0f} fp={fp:.0f} A={A:.0f} dB")
        tot_lat = 0.0
        for s in range(1, 6):
            R = fs * 2 ** s; d = 0.5 - 2 * fp / R
            N = kaiser_taps(A, d); mult = (N + 1) // 4 + 1   # unique symmetric taps + centre
            lat_base = 2 * ((N - 1) / 2) / 2 ** s           # up + down, in base-rate samples
            tot_lat += lat_base
            print(f" stage {s} ({R/1000:.1f} kHz): TBW={d:.4f}  taps~{N:4d}  mult/low-rate-sample~{mult:3d}"
                  f"  latency(up+down)={lat_base:6.2f} base spl; cumulative to {2**s:2d}x: {tot_lat:6.2f} spl = {1000*tot_lat/fs:.3f} ms")
# (b) Taylor-corrected fallback for tanh first-order ADAA in float32
getcontext().prec = 60
def exact(x0, x1):
    X0, X1 = Decimal(float(x0)), Decimal(float(x1)); F = lambda t: (((t.exp() + (-t).exp()) / 2).ln())
    return float((F(X0) - F(X1)) / (X0 - X1))
print("\nTaylor fallback (float32 tanh): xbar delta | midpoint err | midpoint+f''*d^2/24 err")
for xb in (0.3, 1.0, 2.0):
    for dl in (1e-1, 5e-2, 2e-2, 1e-2):
        x0 = np.float32(xb + dl / 2); x1 = np.float32(xb - dl / 2); ex = exact(x0, x1)
        m = np.float32(0.5) * (x0 + x1); d = x0 - x1; t = np.tanh(m)
        fpp = np.float32(-2) * t * (np.float32(1) - t * t)
        y1 = t; y2 = t + fpp * d * d / np.float32(24)
        print(f" {xb:4.1f} {dl:6.0e} | {abs(float(y1)-ex):9.2e} | {abs(float(y2)-ex):9.2e}")
