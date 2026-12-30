#!/usr/bin/env python3
"""Measurements of Clean Chords and ADAPT (v0.4.0) with the real engine, on synthetic material only.

Clean Chords: sustained chords through five distortions, off / Live / Studio. The figure is the energy
of the products away from every note's harmonics (more than 10 Hz and 0.6 %, 25 Hz - 2.5 kHz) against
the energy on them; for a fifth or a fourth the series of the common sub-octave counts as consonant.

ADAPT: factory presets on material they were not made on and 12 dB lower. The figure is the generated
level minus the one measured when the preset was made.

Usage:
    python scripts/measure_v04.py --tools build/dsp-release/Tools [--jobs 4] [--presets 2]
Prints the Markdown tables of docs/MEASUREMENTS.md, sections 10 and 11.
"""
from __future__ import annotations

import argparse
import concurrent.futures as futures
import importlib.util
import json
import math
import random
import struct
import subprocess
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
FS = 48000
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def presets_module():
    spec = importlib.util.spec_from_file_location("factory_presets", ROOT / "Presets" / "Authoring" / "factory_presets.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def hz(name: str) -> float:
    return 440.0 * 2 ** ((12 * (int(name[-1]) + 1) + NAMES.index(name[:-1]) - 69) / 12)


def read_wav(path: Path) -> np.ndarray:
    d = path.read_bytes()
    pos, fmt, ch, bits = 12, 1, 1, 16
    while pos + 8 <= len(d):
        cid, size = d[pos:pos + 4], struct.unpack("<I", d[pos + 4:pos + 8])[0]
        if cid == b"fmt ":
            fmt, ch = struct.unpack("<HH", d[pos + 8:pos + 12])
            bits = struct.unpack("<H", d[pos + 22:pos + 24])[0]
        elif cid == b"data":
            assert bits == 32, "32-bit float expected"
            return np.frombuffer(d[pos + 8:pos + 8 + size], "<f4").reshape(-1, ch).astype(float)
        pos += 8 + size + (size & 1)
    raise ValueError(path)


# ---------------------------------------------------------------------------------------------
#  Chords
# ---------------------------------------------------------------------------------------------
CHORDS = {
    "saw C": ("saw", ["C4", "E4", "G4"]), "saw A7": ("saw", ["A2", "C#3", "E3", "G3"]),
    "strings E": ("pluck", ["E2", "B2", "E3", "G#3", "B3", "E4"]), "strings G7": ("pluck", ["G2", "B2", "D3", "G3", "B3", "F4"]),
    "strings Am": ("pluck", ["A2", "E3", "A3", "C4", "E4"]), "strings D": ("pluck", ["D3", "A3", "D4", "F#4"]),
    "organ Cmaj7": ("organ", ["C3", "E3", "G3", "B3"]), "piano Dm7": ("piano", ["D3", "F3", "A3", "C4"]),
}
INHARMONICITY = {"saw": 0.0, "pluck": 1.2e-4, "organ": 0.0, "piano": 4.0e-4}
DISTORTIONS = {
    "Hard Clip, 18 dB": {"distOn": 1, "distType": "Hard Clip", "distDrive": 18},
    "Saturator Tube, 18 dB": {"satOn": 1, "satType": "Tube", "satDrive": 18},
    "Driver Crunch, 12 dB": {"drvOn": 1, "drvMode": "Crunch", "drvDrive": 12},
    "Transistor Fuzz, 12 dB": {"distOn": 1, "distType": "Transistor Fuzz", "distDrive": 12},
    "Soft Clip, 18 dB, 3 bands": {"distOn": 1, "distType": "Soft Clip", "distDrive": 18, "bands": 3},
}
MODES = {"off": {}, "Live": {"chordAmount": 1}, "Studio": {"chordAmount": 1, "chordMode": "Studio"}}


def chord(kind: str, notes: list[str], seconds: float = 3.0) -> np.ndarray:
    n = int(seconds * FS)
    t = np.arange(n) / FS
    rng = np.random.default_rng(len(notes) * 1000 + int(hz(notes[0])))
    b = INHARMONICITY[kind]
    out = np.zeros(n)
    for k, name in enumerate(notes):
        f0, y = hz(name), np.zeros(n)
        for h in range(1, 60):
            f = h * f0 * math.sqrt(1 + b * h * h)
            if f > 9000:
                break
            if kind == "saw":
                a, decay = 1.0 / h, 0.0
            elif kind == "organ":
                a, decay = {1: 1.0, 2: 0.8, 3: 0.5, 4: 0.6, 6: 0.3, 8: 0.3}.get(h, 0.0), 0.0
            elif kind == "piano":
                a, decay = h ** -1.3, 0.5 + 0.12 * h
            else:
                a, decay = abs(math.sin(math.pi * h * 0.18)) / h ** 1.2, 1.4 * (1 + 0.012 * h ** 1.7)
            if a > 0:
                y += a * np.sin(2 * np.pi * f * t + rng.uniform(0, 2 * math.pi)) * np.exp(-decay * t)
        start = int(0.012 * FS) * k if kind == "pluck" else 0
        y *= np.minimum(1.0, t / 0.003)
        out[start:] += y[:n - start]
    return out * 0.2 / np.max(np.abs(out)) * 2.0


def consonant_series(notes: list[str]) -> list[float]:
    """The notes, plus the common sub-octaves of every fifth and fourth."""
    f = [hz(x) for x in notes]
    out = list(f)
    for a in f:
        for b in f:
            cents = 1200 * math.log2(b / a) if b > a else 0.0
            if abs(cents - 702) < 35:
                out.append(a / 2)
            if abs(cents - 498) < 35:
                out.append(a / 3)
    return out


def dissonant_db(y: np.ndarray, series: list[float], b: float) -> float:
    size, lo, hi = 16384, 25.0, 2500.0
    seg, w, p = y[int(0.6 * FS):int(2.6 * FS)], np.hanning(size), 0.0
    for i in range(0, len(seg) - size + 1, size // 4):
        p = p + np.abs(np.fft.rfft(seg[i:i + size] * w)) ** 2
    f = np.arange(len(p)) * FS / size
    near = np.full(len(p), 1e9)
    for f0 in series:
        for h in range(1, int(hi * 1.05 / f0) + 1):
            near = np.minimum(near, np.abs(f - h * f0 * math.sqrt(1 + b * h * h)))
    band = (f >= lo) & (f <= hi)
    on, off = near <= np.maximum(3 * FS / size, 0.003 * f), near > np.maximum(10.0, 0.006 * f)
    return 10 * math.log10(p[band & off].sum() / p[band & on].sum())


# ---------------------------------------------------------------------------------------------
#  Tools
# ---------------------------------------------------------------------------------------------
class Bench:
    def __init__(self, tools: Path, work: Path, fp):
        self.render_exe, self.assist_exe, self.work, self.fp = tools / "zdist_render.exe", tools / "zdist_assist.exe", work, fp

    def wav(self, name: str, x: np.ndarray) -> Path:
        path = self.work / (name + ".wav")
        self.fp.write_wav_float(path, (x if x.ndim == 2 else np.stack([x, x], axis=1)).astype(np.float32))
        return path

    def render(self, wav: Path, params: dict, tag: str, extra: list[str], audio: bool):
        out, rep, sets = (self.work / (tag + e) for e in (".wav", ".json", ".txt"))
        sets.write_text("".join("%s=%s\n" % (k, self.fp.value_text(k, v)) for k, v in params.items()), encoding="utf-8")
        subprocess.run([str(self.render_exe), "--in", str(wav), "--out", str(out), "--setfile", str(sets), "--report", str(rep), *extra], check=True, capture_output=True)
        y = read_wav(out)[:, 0] if audio else None
        data = json.loads(rep.read_text(encoding="utf-8"))
        for f in (out, rep):
            f.unlink()
        return y, data, sets


def measure_chords(bench: Bench, pool) -> None:
    wavs = {}
    for name, (kind, notes) in CHORDS.items():
        wavs[name] = bench.wav("chord_" + name.replace(" ", "_"), np.concatenate([chord(kind, notes), np.zeros(8000)]))

    def one(job):
        d, c, m = job
        kind, notes = CHORDS[c]
        params = {"satOn": 0, "inputGain": 6, **DISTORTIONS[d], **MODES[m]}
        y, r, _ = bench.render(wavs[c], params, "c%d" % abs(hash(job)), [], True)
        return dissonant_db(y[r["latency"]:], consonant_series(notes), INHARMONICITY[kind]), r["generatedDbIntegrated"], r["outLufsIntegrated"], r["latency"]

    jobs = [(d, c, m) for d in DISTORTIONS for c in CHORDS for m in MODES]
    res = dict(zip(jobs, pool.map(one, jobs)))
    print("| Distortion | Dissonant products: off | Live | Studio | Generated: off | Live | Studio | Loudness change (Live, Studio) | Added latency |")
    print("|---|---|---|---|---|---|---|---|---|")
    total = []
    for d in DISTORTIONS:
        m = {k: np.mean([res[(d, c, k)] for c in CHORDS], axis=0) for k in MODES}
        total.append([m[k][0] for k in MODES])
        print("| %s | %.1f dB | %.1f dB | %.1f dB | %.1f dB | %.1f dB | %.1f dB | %+.2f, %+.2f LU | %d, %d samples |" % (
            d, m["off"][0], m["Live"][0], m["Studio"][0], m["off"][1], m["Live"][1], m["Studio"][1], m["Live"][2] - m["off"][2], m["Studio"][2] - m["off"][2],
            m["Live"][3] - m["off"][3], m["Studio"][3] - m["off"][3]))
    t = np.mean(total, axis=0)
    print("| **Mean** | **%.1f dB** | **%.1f dB** | **%.1f dB** | | | | | |" % tuple(t))
    worst = max(res[(d, c, "Live")][0] - res[(d, c, "off")][0] for d in DISTORTIONS for c in CHORDS)
    print("\nWorst single case (Live against off): %+.1f dB. %d chords x %d distortions.\n" % (worst, len(CHORDS), len(DISTORTIONS)))


def measure_adapt(bench: Bench, pool, per_category: int) -> None:
    fp = bench.fp
    mats = {k: v for k, v in fp.reference_material().items() if k in ("vocal", "guitar", "drums", "bass", "mix")}
    wavs = {(k, g): bench.wav("m_%s_%d" % (k, -g), v * 10 ** (g / 20)) for k, v in mats.items() for g in (0, -12)}
    random.seed(4)
    picks = []
    for folder in sorted((ROOT / "Presets" / "Factory").iterdir()):
        picks += random.sample(sorted(folder.glob("*.json")), per_category)

    def one(job):
        path, key = job
        p = json.loads(path.read_text(encoding="utf-8"))
        tag, route = "a%d" % abs(hash(job)), ["--order", p["routing"]["order"], "--lanes", p["routing"]["lanes"]]
        target = p["calibration"]["generatedDb"]
        _, before, sets = bench.render(wavs[key], p["parameters"], tag, route, False)
        r = json.loads(subprocess.run([str(bench.assist_exe), "adapt", "--in", str(wavs[key]), "--setfile", str(sets), "--target", str(target), *route],
                                      capture_output=True, text=True).stdout)  # exit code 1: this preset cannot do it on this signal
        _, after, _ = bench.render(wavs[key], {**p["parameters"], "adapt": r["adaptDb"], "adaptTrim": r["trimDb"]}, tag, route, False)
        return (before["generatedDbIntegrated"] - target, after["generatedDbIntegrated"] - target, before["outLufsIntegrated"] - before["inLufsIntegrated"],
                after["outLufsIntegrated"] - after["inLufsIntegrated"], r["renders"], 1.0 if r["ok"] else 0.0)

    jobs = [(p, k) for p in picks for k in wavs]
    e = np.array(list(pool.map(one, jobs)))
    print("| %d presets x %d signals | without ADAPT | with ADAPT |" % (len(picks), len(wavs)))
    print("|---|---|---|")
    a = np.abs(e[:, :2])
    print("| Distance from the preset's own amount, median | %.1f dB | %.1f dB |" % tuple(np.median(a, axis=0)))
    print("| same, 90 %% of the cases below | %.1f dB | %.1f dB |" % tuple(np.percentile(a, 90, axis=0)))
    print("| within 1 dB | %.0f %% | %.0f %% |" % tuple(100 * np.mean(a <= 1.0, axis=0)))
    print("| Loudness out - in, rms | %.1f LU | %.1f LU |" % tuple(np.sqrt(np.mean(e[:, 2:4] ** 2, axis=0))))
    print("\n%.1f renders of three seconds per preset on average; in %d of %d cases the preset cannot reach its amount on that signal and is left alone.\n" % (
        e[:, 4].mean(), int(np.sum(e[:, 5] == 0)), len(e)))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--tools", type=Path, required=True, help="folder of zdist_render.exe and zdist_assist.exe")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--presets", type=int, default=2, help="presets per category for ADAPT")
    ap.add_argument("--only", choices=["chords", "adapt"])
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="zdist_v04_") as work, futures.ThreadPoolExecutor(args.jobs) as pool:
        bench = Bench(args.tools.resolve(), Path(work), presets_module())
        if args.only != "adapt":
            measure_chords(bench, pool)
        if args.only != "chords":
            measure_adapt(bench, pool, args.presets)


if __name__ == "__main__":
    main()
