"""Reproducible checks for the ZYGOTE DISTORT antialiasing notes.
(1) antiderivative verification by central differences,
(2) linear-region responses of ADAA forms,
(3) float32 vs float64 conditioning of first-order ADAA (tanh),
(4) alias-to-signal ratio (ASR) under ideal resampling (coherent sampling).
Run: python -I verify_adaa.py
"""
import math, sys
import numpy as np

try:
    import scipy.special as ssp
    HAVE_SCIPY = True
except Exception:
    HAVE_SCIPY = False
try:
    import mpmath
    HAVE_MP = True
except Exception:
    HAVE_MP = False

print("numpy", np.__version__, "scipy", HAVE_SCIPY, "mpmath", HAVE_MP)

LOG2 = math.log(2.0)
PI2_24 = math.pi ** 2 / 24.0

def li2(z):
    z = np.asarray(z, dtype=float)
    if HAVE_SCIPY:
        return ssp.spence(1.0 - z)  # scipy: spence(1-z) = Li2(z)
    if HAVE_MP:
        return np.vectorize(lambda t: float(mpmath.polylog(2, t)))(z)
    # Landen identity for z in [-1, 0]: Li2(z) = -0.5*ln(1-z)^2 - Li2(z/(z-1)), with z/(z-1) in [0, 1/2]
    w = z / (z - 1.0)
    k = np.arange(1, 80, dtype=float)
    series = np.sum(np.power.outer(w, k) / (k * k), axis=-1)
    return -0.5 * np.log1p(-z) ** 2 - series

# ---------------- shapers: f, F1, F2 (F(0)=0 normalisation) ----------------
def tanh_f(x): return np.tanh(x)
def tanh_F1(x):
    a = np.abs(x); return a + np.log1p(np.exp(-2 * a)) - LOG2
def tanh_F2(x):
    a = np.abs(x)
    return np.sign(x) * (0.5 * a * a - a * LOG2 + 0.5 * li2(-np.exp(-2 * a)) + PI2_24)
def tanh_xF(x):  # Parker et al. eq. (22): antiderivative of x*tanh(x), odd-normalised
    a = np.abs(x)
    g = 0.5 * (a * a + 2 * a * np.log1p(np.exp(-2 * a)) - li2(-np.exp(-2 * a))) - PI2_24
    return np.sign(x) * g

def hc_f(x): return np.clip(x, -1, 1)
def hc_F1(x): return np.where(np.abs(x) <= 1, 0.5 * x * x, np.abs(x) - 0.5)
def hc_F2(x): return np.where(np.abs(x) <= 1, x ** 3 / 6, np.sign(x) * (0.5 * x * x + 1 / 6) - 0.5 * x)

def rat_f(x): return x / (1 + np.abs(x))
def rat_F1(x): a = np.abs(x); return a - np.log1p(a)
def rat_F2(x): a = np.abs(x); return np.sign(x) * (0.5 * a * a - (1 + a) * np.log1p(a) + a)

def atan_f(x): return np.arctan(x)
def atan_F1(x): return x * np.arctan(x) - 0.5 * np.log1p(x * x)
def atan_F2(x): return 0.5 * (x * x - 1) * np.arctan(x) + 0.5 * x - 0.5 * x * np.log1p(x * x)

def cub_f(x): return np.where(np.abs(x) <= 1, x - x ** 3 / 3, np.sign(x) * 2 / 3)
def cub_F1(x): return np.where(np.abs(x) <= 1, x * x / 2 - x ** 4 / 12, 2 / 3 * np.abs(x) - 0.25)
def cub_F2(x):
    a = np.abs(x)
    return np.where(a <= 1, x ** 3 / 6 - x ** 5 / 60, np.sign(x) * (a * a / 3 - a / 4 + 1 / 15))

def sin_f(x): return np.sin(x)
def sin_F1(x): return 1 - np.cos(x)
def sin_F2(x): return x - np.sin(x)

def abs_f(x): return np.abs(x)
def abs_F1(x): return 0.5 * x * np.abs(x)
def abs_F2(x): return np.abs(x) ** 3 / 6

def relu_f(x): return np.maximum(x, 0)
def relu_F1(x): return 0.5 * np.maximum(x, 0) ** 2
def relu_F2(x): return np.maximum(x, 0) ** 3 / 6

K_NEG = 0.5  # asymmetric exponential example: +1 saturation, -K_NEG saturation, unit slope at 0
def dio_f(x):
    xp = np.minimum(np.maximum(x, 0), 700); xn = np.maximum(np.minimum(x, 0), -700)
    return np.where(x >= 0, 1 - np.exp(-xp), -K_NEG * (1 - np.exp(xn / K_NEG)))
def dio_F1(x):
    k = K_NEG; xp = np.maximum(x, 0); xn = np.minimum(x, 0)
    return np.where(x >= 0, xp + np.exp(-xp) - 1, -k * xn + k * k * (np.exp(xn / k) - 1))
def dio_F2(x):
    k = K_NEG; xp = np.maximum(x, 0); xn = np.minimum(x, 0)
    return np.where(x >= 0, 0.5 * xp * xp - np.exp(-xp) - xp + 1,
                    -0.5 * k * xn * xn + k ** 3 * (np.exp(xn / k) - 1) - k * k * xn)

def tri_f(x):  # triangle wavefolder, unit slope |x|<=1, folds at +/-1, period 4
    u = np.mod(x + 1, 4) - 1
    return np.where(u <= 1, u, 2 - u)
def tri_F1(x):
    u = np.mod(x + 1, 4) - 1
    return np.where(u <= 1, 0.5 * u * u, 2 * u - 0.5 * u * u - 1)

QLEV = 8.0  # bit reducer: y = round(Q x)/Q
def bit_f(x): return np.round(QLEV * x) / QLEV
def bit_F1(x):
    v = np.abs(QLEV * x); k = np.floor(v + 0.5)
    return (k * v - 0.5 * k * k) / (QLEV * QLEV)

SHAPERS = {
    "tanh": (tanh_f, tanh_F1, tanh_F2), "hardclip": (hc_f, hc_F1, hc_F2),
    "x/(1+|x|)": (rat_f, rat_F1, rat_F2), "atan": (atan_f, atan_F1, atan_F2),
    "cubic": (cub_f, cub_F1, cub_F2), "sin": (sin_f, sin_F1, sin_F2),
    "abs": (abs_f, abs_F1, abs_F2), "relu": (relu_f, relu_F1, relu_F2),
    "exp-asym": (dio_f, dio_F1, dio_F2), "trifold": (tri_f, tri_F1, None),
    "bitcrush": (bit_f, bit_F1, None),
}

print("\n=== (1) antiderivative checks: max |dF/dx - lower| on test grid (h=1e-5) ===")
rng = np.random.default_rng(1)
xs = np.concatenate([rng.uniform(-6, 6, 4000), rng.uniform(-30, 30, 2000)])
h = 1e-5
for name, (f, F1, F2) in SHAPERS.items():
    # avoid points within 2h of kinks/jumps (central difference invalid there)
    kinks = {"hardclip": [-1, 1], "cubic": [-1, 1], "abs": [0], "relu": [0], "exp-asym": [0]}.get(name, [])
    x = xs.copy()
    if name == "trifold":
        u = np.mod(x + 1, 2); x = x[np.minimum(u, 2 - u) > 1e-3]
    if name == "bitcrush":
        x = x[np.abs(x) < 4]; fr = np.abs(QLEV * x - np.floor(QLEV * x) - 0.5); x = x[fr > 1e-3]
    for k in kinks: x = x[np.abs(x - k) > 1e-3]
    e1 = np.max(np.abs((F1(x + h) - F1(x - h)) / (2 * h) - f(x)))
    msg = f"{name:10s} F1'-f: {e1:.2e}"
    if F2 is not None:
        e2 = np.max(np.abs((F2(x + h) - F2(x - h)) / (2 * h) - F1(x)))
        msg += f"   F2'-F1: {e2:.2e}"
    print(msg)
x = rng.uniform(-6, 6, 4000)
e = np.max(np.abs((tanh_xF(x + h) - tanh_xF(x - h)) / (2 * h) - x * np.tanh(x)))
print(f"tanh xF (Parker eq.22)  d/dx - x tanh x: {e:.2e}")
# Chebyshev antiderivative identity: int T_n = 0.5*(T_{n+1}/(n+1) - T_{n-1}/(n-1)), n>=2
from numpy.polynomial import chebyshev as C
x = np.linspace(-1, 1, 2001)
worst = 0
for n in range(2, 9):
    Tn = C.Chebyshev.basis(n); Tp = C.Chebyshev.basis(n + 1); Tm = C.Chebyshev.basis(n - 1)
    G = lambda t: 0.5 * (Tp(t) / (n + 1) - Tm(t) / (n - 1))
    worst = max(worst, np.max(np.abs((G(x + h) - G(x - h)) / (2 * h) - Tn(x))))
print(f"Chebyshev identity n=2..8 max err: {worst:.2e}")

print("\n=== (2) linear-region magnitude responses (dB) ===")
def mag_db(b, f, fs):
    w = 2 * math.pi * f / fs
    z = np.exp(-1j * w * np.arange(len(b)))
    return 20 * math.log10(abs(np.dot(b, z)))
forms = {"ADAA1 [1,1]/2": [0.5, 0.5], "ADAA2-Bilbao [1,1,1]/3": [1 / 3] * 3,
         "Parker-tri [1,4,1]/6": [1 / 6, 4 / 6, 1 / 6]}
for fs in [44100, 48000, 88200, 96000, 176400, 192000, 384000]:
    row = [f"fs={fs:6d}"]
    for nm, b in forms.items():
        row.append(nm.split()[0] + ": " + ", ".join(f"{fr//1000}k {mag_db(b, fr, fs):6.2f}" for fr in [10000, 16000, 20000]))
    print(" | ".join(row))
# empirical check: run ADAA2 on f(x)=x and ADAA3 additivity test
def adaa2(x, f, F1, F2, tol=1e-6):
    x0, x1, x2 = x, np.roll(x, 1), np.roll(x, 2)
    def D(a, b):
        d = a - b; s = np.abs(d) < tol
        return np.where(s, F1(0.5 * (a + b)), (F2(a) - F2(b)) / np.where(s, 1, d))
    d02 = x0 - x2; s = np.abs(d02) < tol
    main = 2 * (D(x0, x1) - D(x1, x2)) / np.where(s, 1, d02)
    xb = 0.5 * (x0 + x2); dl = xb - x1; s2 = np.abs(dl) < tol
    fb = np.where(s2, f(0.5 * (xb + x1)), (2 / np.where(s2, 1, dl)) * (F1(xb) + (F2(x1) - F2(xb)) / np.where(s2, 1, dl)))
    return np.where(s, fb, main)
lin = (lambda t: t, lambda t: 0.5 * t * t, lambda t: t ** 3 / 6)
xr = rng.standard_normal(1000)
y = adaa2(xr, *lin)
ref = (xr + np.roll(xr, 1) + np.roll(xr, 2)) / 3
print("ADAA2(Bilbao) on f(x)=x vs (x0+x1+x2)/3: max err %.2e" % np.max(np.abs(y - ref)))
def adaa3_lin(x):
    x0, x1, x2, x3 = x, np.roll(x, 1), np.roll(x, 2), np.roll(x, 3)
    return (x0 - x3) * (x0 + x1 + x2 + x3) / (12 * (x1 - x2))
a = rng.standard_normal(1000); b = rng.standard_normal(1000)
add_err = np.median(np.abs(adaa3_lin(a + b) - adaa3_lin(a) - adaa3_lin(b)))
print("Bilbao p=3 on f(x)=x: median |y(a+b)-y(a)-y(b)| = %.3f  (nonzero => not LTI)" % add_err)

print("\n=== (3) first-order ADAA conditioning for tanh: |error| vs exact ===")
from decimal import Decimal, getcontext
def exact_dd(x0, x1):
    getcontext().prec = 60
    X0, X1 = Decimal(float(x0)), Decimal(float(x1))
    F = lambda t: (((t.exp() + (-t).exp()) / 2).ln())
    if X0 != X1:
        return float((F(X0) - F(X1)) / (X0 - X1))
    return math.tanh(float(x0))
if True:  # reference: 60-digit decimal arithmetic (no third-party packages needed)
    print("xbar    delta  | f32 direct  f32 midpoint | f64 direct  f64 midpoint")
    for xb in [0.1, 1.0, 3.0, 10.0, 30.0]:
        for dl in [1e-1, 1e-2, 1e-3, 1e-4, 1e-5, 1e-6, 1e-8]:
            x0 = np.float32(xb + dl / 2); x1 = np.float32(xb - dl / 2)
            if x0 == x1: continue
            ex = exact_dd(x0, x1)
            F32 = lambda t: np.float32(np.abs(t) + np.log1p(np.exp(np.float32(-2) * np.abs(t))) - np.float32(LOG2))
            d32 = (F32(x0) - F32(x1)) / (x0 - x1)
            m32 = np.float32(np.tanh(np.float32(0.5) * (x0 + x1)))
            X0, X1 = float(x0), float(x1)
            d64 = (tanh_F1(np.float64(X0)) - tanh_F1(np.float64(X1))) / (X0 - X1)
            m64 = math.tanh(0.5 * (X0 + X1))
            print(f"{xb:5.1f} {dl:7.0e} | {abs(d32-ex):10.2e} {abs(m32-ex):10.2e}   | {abs(d64-ex):10.2e} {abs(m64-ex):10.2e}")

print("\n=== (4) ASR under ideal resampling (coherent sampling, fs=48k, N=16384/base) ===")
FS = 48000.0; N = 16384; BAND = 20000.0
def adaa1(x, f, F1, tol):
    x1 = np.roll(x, 1); d = x - x1; s = np.abs(d) < tol
    return np.where(s, f(0.5 * (x + x1)), (F1(x) - F1(x1)) / np.where(s, 1, d))
def measure(y, L, p):
    M = L * N; Y = np.fft.rfft(y) / M; P = np.abs(Y) ** 2
    kmax = int(BAND * N / FS)  # bin index (same for all L since bin spacing = FS/N)
    idx = np.arange(1, kmax + 1); harm = idx[idx % p == 0]; alias = idx[idx % p != 0]
    Ph = P[harm].sum(); Pa = P[alias].sum(); Pf = P[p]
    asr = 10 * math.log10(Pa / Ph + 1e-300); spur = 10 * math.log10(P[alias].max() / Pf + 1e-300)
    return asr, spur
cases = {"tanh g=5": (5.0, "tanh"), "hardclip g=10": (10.0, "hardclip"),
         "trifold g=4": (4.0, "trifold"), "bitcrush Q=8 g=1": (1.0, "bitcrush")}
primes = {"108Hz": 37, "987Hz": 337, "4005Hz": 1367, "8001Hz": 2731}
for cname, (g, sh) in cases.items():
    f, F1, F2 = SHAPERS[sh]
    print(f"-- {cname}:  ASR dB / worst spur dBc  (in-band 0-20 kHz)")
    for fname, p in primes.items():
        out = []
        for L in [1, 2, 4, 8, 16, 32]:
            n = np.arange(L * N); x = g * np.sin(2 * math.pi * p * n / (L * N))
            out.append(("triv x%d" % L, measure(f(x), L, p)))
        for L in [1, 2, 4, 8]:
            n = np.arange(L * N); x = g * np.sin(2 * math.pi * p * n / (L * N))
            out.append(("ADAA1 x%d" % L, measure(adaa1(x, f, F1, 1e-7), L, p)))
        if F2 is not None:
            for L in [1, 2, 4]:
                n = np.arange(L * N); x = g * np.sin(2 * math.pi * p * n / (L * N))
                out.append(("ADAA2 x%d" % L, measure(adaa2(x, f, F1, F2, 1e-6), L, p)))
        print(f"  f0={fname:7s} " + "  ".join(f"{k}:{a:6.1f}/{s:6.1f}" for k, (a, s) in out))
