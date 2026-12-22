"""Regression check of the engine against a stored baseline.

    python scripts/regression.py baseline --render <zdist_render.exe> --dir <baseline dir>
    python scripts/regression.py compare  --render <zdist_render.exe> --dir <baseline dir> [--limit -100]

`baseline` renders deterministic test material (drums, bass and chords, a sine sweep, decorrelated
noise; 12 s, 48 kHz stereo) through every factory preset and stores the outputs, the preset files
used and the reported latencies. `compare` renders the same presets (the stored copies, so preset
edits do not hide engine changes) with another build and reports, per preset, the null of the new
output against the baseline (dB relative to the baseline level) and any latency change. Exit code 1
if a preset differs by more than --limit dB or changes its latency.
"""
from __future__ import annotations

import argparse
import concurrent.futures as cf
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

FS = 48000
ROOT = Path(__file__).resolve().parent.parent


def write_wav(path: Path, x: np.ndarray, fs: int = FS) -> None:
    data = np.asarray(x, dtype="<f4")
    ch = data.shape[1] if data.ndim == 2 else 1
    raw = data.tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(raw)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHH", 16, 3, ch, fs, fs * ch * 4, ch * 4, 32))
        f.write(b"data" + struct.pack("<I", len(raw)) + raw)


def read_wav(path: Path) -> np.ndarray:
    data = path.read_bytes()
    pos, fmt, ch, bits, payload = 12, 1, 1, 16, b""
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt, ch = struct.unpack("<HH", body[:4])
            bits = struct.unpack("<H", body[14:16])[0]
            if fmt == 0xFFFE:
                fmt = struct.unpack("<H", body[24:26])[0]
        elif cid == b"data":
            payload = body
        pos += 8 + size + (size & 1)
    if fmt == 3:
        x = np.frombuffer(payload, dtype="<f4" if bits == 32 else "<f8").astype(np.float64)
    else:
        x = np.frombuffer(payload, dtype="<i2").astype(np.float64) / 32768.0
    return x[: len(x) // ch * ch].reshape(-1, ch)


def material() -> np.ndarray:
    """Deterministic 12 s stereo test programme."""
    rng = np.random.default_rng(20261221)
    n = 12 * FS
    t = np.arange(n) / FS
    x = np.zeros((n, 2))
    # 0-3 s: drums at 120 BPM (kick, snare, hats).
    for k in range(12):
        s = int(k * 0.25 * FS)
        m = min(n, s + int(0.3 * FS))
        tt = np.arange(m - s) / FS
        if k % 4 in (0, 2):
            f = 45.0 + 75.0 * np.exp(-tt * 30.0)
            x[s:m, :] += (0.8 * np.sin(2 * np.pi * np.cumsum(f) / FS) * np.exp(-tt * 9.0))[:, None]
        else:
            burst = rng.standard_normal(m - s) * np.exp(-tt * 22.0) * 0.35
            x[s:m, 0] += burst + 0.3 * np.sin(2 * np.pi * 190.0 * tt) * np.exp(-tt * 18.0)
            x[s:m, 1] += np.roll(burst, 7) + 0.3 * np.sin(2 * np.pi * 190.0 * tt) * np.exp(-tt * 18.0)
        h0, h1 = s + int(0.125 * FS), min(n, s + int(0.125 * FS) + int(0.05 * FS))
        hat = np.diff(rng.standard_normal(h1 - h0 + 1)) * 0.08 * np.exp(-np.arange(h1 - h0) / FS * 60.0)
        x[h0:h1, 0] += hat
        x[h0:h1, 1] += hat[::-1]
    # 3-6 s: bass (saw 55 Hz) and chords (three saws).
    a, b = 3 * FS, 6 * FS
    tt = t[a:b] - 3.0
    saw = lambda f: 2.0 * ((tt * f) % 1.0) - 1.0
    bass = 0.35 * saw(55.0)
    bass = np.convolve(bass, np.ones(24) / 24.0, mode="same")
    chord = 0.12 * (saw(220.0) + saw(277.18) + saw(329.63))
    x[a:b, 0] += bass + chord
    x[a:b, 1] += bass + 0.9 * chord
    # 6-9 s: logarithmic sine sweep at -12 dBFS.
    a, b = 6 * FS, 9 * FS
    tt = t[a:b] - 6.0
    f0, f1, dur = 20.0, 20000.0, 3.0
    phase = 2 * np.pi * f0 * dur / np.log(f1 / f0) * (np.exp(tt / dur * np.log(f1 / f0)) - 1.0)
    x[a:b, :] += (0.25 * np.sin(phase))[:, None]
    # 9-12 s: pink-ish decorrelated noise at about -18 dBFS.
    a, b = 9 * FS, 12 * FS
    for c in range(2):
        w = rng.standard_normal(b - a)
        spec = np.fft.rfft(w)
        f = np.fft.rfftfreq(len(w), 1.0 / FS)
        spec[1:] /= np.sqrt(f[1:])
        p = np.fft.irfft(spec, len(w))
        x[a:b, c] += 0.125 * p / np.sqrt(np.mean(p * p))
    return x


def value_text(v) -> str:
    if isinstance(v, bool):
        return "1" if v else "0"
    if isinstance(v, (int, float)):
        return repr(float(v))
    return str(v)


def render(exe: Path, preset: dict, src: Path, out: Path, work: Path) -> int:
    setfile = work / (out.stem + ".txt")
    setfile.write_text("\n".join("%s=%s" % (k, value_text(v)) for k, v in preset["parameters"].items()) + "\n", encoding="utf-8")
    args = [str(exe), "--in", str(src), "--out", str(out), "--setfile", str(setfile), "--report", str(work / (out.stem + ".json"))]
    routing = preset.get("routing", {})
    for key in ("order", "lanes"):
        v = routing.get(key)
        if v:
            args += ["--" + key, v if isinstance(v, str) else ",".join(str(e) for e in v)]
    subprocess.run(args, check=True, capture_output=True)
    report = json.loads((work / (out.stem + ".json")).read_text(encoding="utf-8"))
    return int(report.get("latency", 0))


def presets_from(folder: Path) -> list[tuple[str, dict]]:
    out = []
    for p in sorted(folder.rglob("*.json")):
        d = json.loads(p.read_text(encoding="utf-8"))
        if "parameters" in d:
            out.append((p.relative_to(folder).as_posix(), d))
    return out


def safe_name(rel: str) -> str:
    return rel.replace("/", "__").replace(" ", "_").replace(".json", "")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mode", choices=["baseline", "compare"])
    ap.add_argument("--render", type=Path, required=True)
    ap.add_argument("--dir", type=Path, required=True)
    ap.add_argument("--limit", type=float, default=-100.0)
    ap.add_argument("--jobs", type=int, default=8)
    args = ap.parse_args()
    base = args.dir
    work = base / ("work_" + args.mode)
    work.mkdir(parents=True, exist_ok=True)
    src = base / "material.wav"
    if args.mode == "baseline":
        (base / "presets").mkdir(parents=True, exist_ok=True)
        (base / "outputs").mkdir(parents=True, exist_ok=True)
        write_wav(src, material())
        shutil.copytree(ROOT / "Presets" / "Factory", base / "presets", dirs_exist_ok=True)
    presets = presets_from(base / "presets")
    out_dir = base / ("outputs" if args.mode == "baseline" else "current")
    out_dir.mkdir(parents=True, exist_ok=True)
    latencies: dict[str, int] = {}
    with cf.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        jobs = {pool.submit(render, args.render, d, src, out_dir / (safe_name(rel) + ".wav"), work): rel for rel, d in presets}
        for fut in cf.as_completed(jobs):
            latencies[jobs[fut]] = fut.result()
    if args.mode == "baseline":
        (base / "latencies.json").write_text(json.dumps(latencies, indent=1, sort_keys=True), encoding="utf-8")
        print("baseline: %d presets rendered into %s" % (len(presets), out_dir))
        return 0
    ref_lat = json.loads((base / "latencies.json").read_text(encoding="utf-8"))
    worst, failures = -400.0, []
    for rel, _ in presets:
        a = read_wav(base / "outputs" / (safe_name(rel) + ".wav"))
        b = read_wav(out_dir / (safe_name(rel) + ".wav"))
        m = min(len(a), len(b))
        e = float(np.sum((a[:m] - b[:m]) ** 2))
        r = float(np.sum(a[:m] ** 2)) + 1e-30
        null = 10.0 * np.log10(max(e, 1e-30) / r)
        worst = max(worst, null)
        if null > args.limit or ref_lat.get(rel) != latencies.get(rel):
            failures.append("%s: null %.1f dB, latency %s -> %s" % (rel, null, ref_lat.get(rel), latencies.get(rel)))
    print("compared %d presets; worst null %.1f dB" % (len(presets), worst))
    for f in failures:
        print("  DIFFERS  " + f)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
