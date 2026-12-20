# Conditioning of the direct 2nd-order ADAA formula (Bilbao et al. eq. 15) in float64, hard clipper.
# Exact references: linear region -> (x0+x1+x2)/3 ; all samples saturated (>1) -> 1.0
import numpy as np
def F1(x): return 0.5*x*x if abs(x) <= 1 else abs(x) - 0.5
def F2(x): return x**3/6 if abs(x) <= 1 else np.sign(x)*(0.5*x*x + 1/6) - 0.5*x
def adaa2_direct(x0, x1, x2):
    D01 = (F2(x0) - F2(x1)) / (x0 - x1); D12 = (F2(x1) - F2(x2)) / (x1 - x2)
    return 2.0 * (D01 - D12) / (x0 - x2)
print(" xbar   delta   | err (ramp x0>x1>x2) | err (x0~x2, x1 offset)")
for xb in (0.5, 3.0, 10.0):
    for d in (1e-2, 1e-3, 1e-4, 1e-5, 1e-6):
        x0, x1, x2 = xb + d, xb, xb - d                      # monotone ramp, spacing d
        ref = (x0 + x1 + x2) / 3 if xb + d <= 1 else 1.0
        e1 = abs(adaa2_direct(x0, x1, x2) - ref)
        y0, y1, y2 = xb + d, xb + 0.3 if xb < 1 else xb + 0.3, xb - d * 0.999  # outer diff tiny-ish
        if xb < 1:
            y1 = xb + 0.3 if xb + 0.3 <= 1 else xb - 0.3
            ref2 = (y0 + y1 + y2) / 3
        else:
            ref2 = 1.0
        e2 = abs(adaa2_direct(y0, y1, y2) - ref2)
        print(f" {xb:5.1f} {d:7.0e} | {e1:12.2e}        | {e2:12.2e}")
