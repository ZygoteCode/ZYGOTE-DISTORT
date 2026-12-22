#!/usr/bin/env python3
"""ZYGOTE DISTORT measurement harness (docs/MEASUREMENT_PROTOCOL.md).

Renders coherent test signals through the real engine with zdist_render and measures:
  1. aliasing (inharmonic energy) and THD against the oversampling factor, with and without ADAA;
  2. THD, H2..H5 and the inharmonic energy of a high tone for every algorithm of every engine;
  2b. an aliasing table of every algorithm: Auto oversampling at 5 and 10 kHz, 1x with and without ADAA;
  3. SMPTE-style intermodulation (60 Hz + 7 kHz, 4:1) of every saturator family;
  4. latency against the oversampling factor and the filter quality;
  5. CPU cost (zdist_perf, thread CPU time).

Writes docs/MEASUREMENTS.md and docs/measurements/*.svg. Every number in those files comes from
this script; nothing is typed by hand.

usage: python scripts/measure.py --render build/release/Tools/zdist_render.exe
                                 [--perf build/release/Tools/zdist_perf.exe] [--perf-note note.md] [--jobs 6]
The algorithm lists come from the renderer itself (zdist_render --choices <parameter>).
"""
from __future__ import annotations

import argparse
import concurrent.futures as futures
import datetime
import json
import math
import os
import platform
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "docs"
FS = 48000
N = 1 << 16          # analysis length (coherent sampling, rectangular window)
WARMUP = 24000       # samples discarded before the analysis window (settling, latency)
OS_FACTORS = ["1x", "2x", "4x", "8x", "16x", "32x"]
LAT_QUALITIES = ("High", "Low Latency", "Minimum Phase", "Ultra")

DIST_TYPES: list[str] = []   # filled from the renderer (zdist_render --choices)
DRV_MODES: list[str] = []
EXC_MODES: list[str] = []
SAT_TYPES: list[str] = []
ONLY = {"distortion": {"distOn": 1, "satOn": 0}, "driver": {"drvOn": 1, "satOn": 0},
        "exciter": {"excOn": 1, "satOn": 0}, "saturator": {"satOn": 1}}
OS_PARAM = {"dist": "distOs", "drv": "drvOs", "exc": "excOs", "sat": "satOs"}
MODULE_OF = {"dist": "distortion", "drv": "driver", "exc": "exciter", "sat": "saturator"}


def choices(exe: Path, param: str) -> list[str]:
    r = subprocess.run([str(exe), "--choices", param], capture_output=True, text=True, check=True)
    return [l.strip() for l in r.stdout.splitlines() if l.strip()]


def coherent_bin(hz: float) -> int:
    k = int(round(hz * N / FS))
    return k if k % 2 == 1 else k + 1


def write_wav(path: Path, x: np.ndarray) -> None:
    data = np.stack([x, x], axis=1).astype("<f4").tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHH", 16, 3, 2, FS, FS * 8, 8, 32))
        f.write(b"data" + struct.pack("<I", len(data)) + data)


def read_wav(path: Path) -> np.ndarray:
    raw = path.read_bytes()
    pos, fmt, ch, bits, data = 12, None, 2, 32, None
    while pos + 8 <= len(raw):
        cid, size = raw[pos:pos + 4], struct.unpack("<I", raw[pos + 4:pos + 8])[0]
        body = raw[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt, ch = struct.unpack("<HH", body[:4])
            bits = struct.unpack("<H", body[14:16])[0]
        elif cid == b"data":
            data = body
        pos += 8 + size + (size & 1)
    assert fmt == 3 and bits == 32 and data is not None
    return np.frombuffer(data, dtype="<f4").reshape(-1, ch).astype(np.float64)


def tone(bins: list[tuple[int, float]]) -> np.ndarray:
    n = np.arange(WARMUP + N + 4096)
    x = np.zeros(len(n))
    for k, amp in bins:
        x += amp * np.sin(2 * np.pi * k * n / N)
    return x


class Renderer:
    def __init__(self, exe: Path, work: Path):
        self.exe, self.work = exe, work

    def run(self, signal_name: str, signal: np.ndarray, settings: dict, tag: str) -> tuple[np.ndarray, dict]:
        wav_in = self.work / (signal_name + ".wav")
        if not wav_in.exists():
            write_wav(wav_in, signal)
        out, rep = self.work / (tag + ".wav"), self.work / (tag + ".json")
        cmd = [str(self.exe), "--in", str(wav_in), "--out", str(out), "--block", "512", "--report", str(rep)]
        for k, v in settings.items():
            cmd += ["--set", "%s=%s" % (k, v)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError("zdist_render failed (%s): %s" % (tag, r.stderr))
        y = read_wav(out)
        report = json.loads(rep.read_text())
        out.unlink()
        rep.unlink()
        return y, report


def spectrum(y: np.ndarray) -> np.ndarray:
    seg = y[-N:, 0]
    return np.abs(np.fft.rfft(seg)) * 2.0 / N


AUDIBLE_BIN = int(20000.0 * N / FS)


def harmonic_analysis(a: np.ndarray, k: int) -> dict:
    fund = a[k]
    total = float(np.sum(a[1:-1] ** 2))
    used = np.zeros(len(a), dtype=bool)
    used[0] = used[k] = True
    harm = {}
    hp = 0.0
    m = 2
    while m * k < N // 2:
        used[m * k] = True
        hp += a[m * k] ** 2
        if m <= 5:
            harm[m] = 20 * math.log10(max(a[m * k], 1e-12) / max(fund, 1e-12))
        m += 1
    mask = ~used
    mask[0] = mask[-1] = False
    ip_full = float(np.sum(a[mask] ** 2))
    mask[AUDIBLE_BIN:] = False
    ip = float(np.sum(a[mask] ** 2))
    # No fundamental (e.g. full-wave rectification: only even harmonics): ratios are meaningless.
    if fund * fund < 1e-8 * total:
        return {"fundDb": -200.0, "thdDb": None, "inharmonicDb": None, "inharmonicFullDb": None, "h": {}}
    ratio = lambda p: 10 * math.log10(max(p, 1e-24) / max(fund * fund, 1e-24))
    return {"fundDb": 20 * math.log10(max(fund, 1e-12)), "thdDb": ratio(hp), "inharmonicDb": ratio(ip),
            "inharmonicFullDb": ratio(ip_full), "h": harm}


def imd_smpte(a: np.ndarray, k1: int, k2: int) -> float:
    side = 0.0
    for j in range(1, 5):
        for s in (k2 - j * k1, k2 + j * k1):
            side += a[s] ** 2
    return 10 * math.log10(max(side, 1e-24) / max(a[k2] ** 2, 1e-24))


def svg_lines(path: Path, title: str, xlabels: list[str], series: dict[str, list[float]], ylabel: str,
              ymin: float, ymax: float) -> None:
    w, h, ml, mr, mt, mb = 720, 380, 70, 160, 40, 50
    pw, ph = w - ml - mr, h - mt - mb
    colours = ["#e8615a", "#62c6e4", "#f0aa3c", "#5fd394", "#ad86f5", "#f2d65e"]
    xs = [ml + pw * i / (len(xlabels) - 1) for i in range(len(xlabels))]
    ypos = lambda v: mt + ph * (ymax - max(ymin, min(ymax, v))) / (ymax - ymin)
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" font-family="Segoe UI, sans-serif" font-size="12">' % (w, h),
           '<rect width="100%" height="100%" fill="#15171b"/>',
           '<text x="%d" y="24" fill="#e8eaee" font-size="15">%s</text>' % (ml, title)]
    step = 10 if (ymax - ymin) <= 80 else 20
    v = math.ceil(ymin / step) * step
    while v <= ymax:
        y = ypos(v)
        out.append('<line x1="%d" y1="%.1f" x2="%d" y2="%.1f" stroke="#32373f"/>' % (ml, y, ml + pw, y))
        out.append('<text x="%d" y="%.1f" fill="#a3aab5" text-anchor="end">%d</text>' % (ml - 6, y + 4, v))
        v += step
    for x, lab in zip(xs, xlabels):
        out.append('<text x="%.1f" y="%d" fill="#a3aab5" text-anchor="middle">%s</text>' % (x, mt + ph + 20, lab))
    out.append('<text x="16" y="%d" fill="#a3aab5" transform="rotate(-90 16 %d)" text-anchor="middle">%s</text>' % (mt + ph // 2, mt + ph // 2, ylabel))
    for idx, (name, vals) in enumerate(series.items()):
        col = colours[idx % len(colours)]
        pts = " ".join("%.1f,%.1f" % (x, ypos(v)) for x, v in zip(xs, vals))
        out.append('<polyline points="%s" fill="none" stroke="%s" stroke-width="2"/>' % (pts, col))
        for x, v in zip(xs, vals):
            out.append('<circle cx="%.1f" cy="%.1f" r="3" fill="%s"/>' % (x, ypos(v), col))
        ly = mt + 14 + idx * 18
        out.append('<rect x="%d" y="%d" width="14" height="3" fill="%s"/>' % (ml + pw + 14, ly - 4, col))
        out.append('<text x="%d" y="%d" fill="#e8eaee">%s</text>' % (ml + pw + 34, ly, name))
    out.append("</svg>")
    path.write_text("\n".join(out), encoding="utf-8")


def fmt(v) -> str:
    if v is None:
        return "n/a"
    return "%.1f" % v if v > -199 else "< -200"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--render", type=Path, required=True)
    ap.add_argument("--perf", type=Path)
    ap.add_argument("--perf-note", type=Path, help="text added after the CPU table (e.g. a comparison with an older version)")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    args = ap.parse_args()
    DIST_TYPES[:] = choices(args.render, "distType")
    DRV_MODES[:] = choices(args.render, "drvMode")
    EXC_MODES[:] = choices(args.render, "excMode")
    SAT_TYPES[:] = choices(args.render, "satType")

    work = Path(tempfile.mkdtemp(prefix="zdist_measure_"))
    (DOCS / "measurements").mkdir(parents=True, exist_ok=True)
    r = Renderer(args.render, work)
    k_low, k_high, k_top = coherent_bin(1000.0), coherent_bin(5000.0), coherent_bin(10000.0)
    k_imd1, k_imd2 = coherent_bin(60.0), coherent_bin(7000.0)
    sig = {
        "low": tone([(k_low, 10 ** (-12 / 20))]),
        "high": tone([(k_high, 10 ** (-6 / 20))]),
        "top": tone([(k_top, 10 ** (-6 / 20))]),
        "imd": tone([(k_imd1, 0.8 * 10 ** (-12 / 20)), (k_imd2, 0.2 * 10 ** (-12 / 20))]),
    }
    for name, x in sig.items():
        write_wav(work / (name + ".wav"), x)

    jobs = []

    def submit(pool, key, signal, settings):
        jobs.append((key, pool.submit(r.run, signal, sig[signal], settings, "_".join(map(str, key)).replace(" ", "_").replace("/", "_"))))

    with futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        # 1. Aliasing against oversampling, ADAA on / off.
        for t in ("Hard Clip", "Tube-Inspired", "Wavefold"):
            for os_f in OS_FACTORS:
                for adaa in (0, 1):
                    submit(pool, ("alias", t, os_f, adaa), "high",
                           {**ONLY["distortion"], "distType": t, "distDrive": 18, "distOs": os_f, "adaa": adaa})
        # 2. Every algorithm of every engine (default oversampling "Auto", ADAA on).
        base = {"dist": lambda t: {**ONLY["distortion"], "distType": t, "distDrive": 18},
                "drv": lambda m: {**ONLY["driver"], "drvMode": m, "drvDrive": 12},
                "exc": lambda m: {**ONLY["exciter"], "excMode": m, "excAmount": 0.5},
                "sat": lambda t: {**ONLY["saturator"], "satType": t, "satDrive": 12}}
        for prefix, names in (("dist", DIST_TYPES), ("drv", DRV_MODES), ("exc", EXC_MODES), ("sat", SAT_TYPES)):
            for nme in names:
                for s in ("low", "high", "top") + (("imd",) if prefix == "sat" else ()):
                    submit(pool, (prefix, nme, s), s, base[prefix](nme))
                # 2b. Without oversampling, ADAA on and off; Auto with second-order ADAA.
                for adaa in (0, 1):
                    submit(pool, (prefix, nme, "1x", adaa), "high", {**base[prefix](nme), OS_PARAM[prefix]: "1x", "adaa": adaa})
                submit(pool, (prefix, nme, "adaa2"), "high", {**base[prefix](nme), "adaaOrder": "Second"})
                submit(pool, (prefix, nme, "1x", 2), "high", {**base[prefix](nme), OS_PARAM[prefix]: "1x", "adaaOrder": "Second"})
        # 4. Latency.
        for q in LAT_QUALITIES:
            for os_f in OS_FACTORS:
                submit(pool, ("lat", q, os_f), "low", {**ONLY["distortion"], "distType": "Soft Clip", "distOs": os_f, "osQuality": q})
        for os_f in ["Auto"] + OS_FACTORS:  # Zero Latency: Auto runs at 1x, explicit factors use minimum-phase filters
            submit(pool, ("latz", os_f), "low", {**ONLY["distortion"], "distType": "Soft Clip", "distOs": os_f, "zeroLatency": 1})
        results = {key: fut.result() for key, fut in jobs}

    # ---- Analysis -------------------------------------------------------------------------------
    alias_rows, series = [], {}
    for t in ("Hard Clip", "Tube-Inspired", "Wavefold"):
        for adaa in (0, 1):
            vals = []
            for os_f in OS_FACTORS:
                y, rep = results[("alias", t, os_f, adaa)]
                an = harmonic_analysis(spectrum(y), k_high)
                vals.append(an["inharmonicDb"])
                alias_rows.append((t, os_f, "on" if adaa else "off", an["thdDb"], an["inharmonicDb"], an["inharmonicFullDb"], rep["latency"]))
            series["%s, ADAA %s" % (t, "on" if adaa else "off")] = vals
    svg_lines(DOCS / "measurements" / "aliasing_vs_oversampling.svg",
              "Inharmonic energy (aliasing) - %.0f Hz sine, -6 dBFS, drive +18 dB" % (k_high * FS / N),
              OS_FACTORS, series, "dB re fundamental", -140, 0)

    def module_rows(prefix, names):
        rows = []
        for nme in names:
            lo = harmonic_analysis(spectrum(results[(prefix, nme, "low")][0]), k_low)
            hi = harmonic_analysis(spectrum(results[(prefix, nme, "high")][0]), k_high)
            def h(an, m):
                return None if an["thdDb"] is None else an["h"].get(m, -200)
            rows.append((nme, lo["thdDb"], h(lo, 2), h(lo, 3), h(lo, 4), h(lo, 5),
                         lo["inharmonicDb"], hi["inharmonicDb"], results[(prefix, nme, "low")][1]["latency"]))
        return rows

    def alias_table_rows(prefix, names):
        rows = []
        for nme in names:
            auto5 = harmonic_analysis(spectrum(results[(prefix, nme, "high")][0]), k_high)["inharmonicDb"]
            auto10 = harmonic_analysis(spectrum(results[(prefix, nme, "top")][0]), k_top)["inharmonicDb"]
            off1 = harmonic_analysis(spectrum(results[(prefix, nme, "1x", 0)][0]), k_high)["inharmonicDb"]
            on1 = harmonic_analysis(spectrum(results[(prefix, nme, "1x", 1)][0]), k_high)["inharmonicDb"]
            on2 = harmonic_analysis(spectrum(results[(prefix, nme, "1x", 2)][0]), k_high)["inharmonicDb"]
            auto2 = harmonic_analysis(spectrum(results[(prefix, nme, "adaa2")][0]), k_high)["inharmonicDb"]
            factor = results[(prefix, nme, "high")][1].get("oversampling", {}).get(MODULE_OF[prefix], 0)
            rows.append((nme, factor, auto5, auto10, off1, on1, on2, auto2))
        return rows

    alias_all = [("Distortion", alias_table_rows("dist", DIST_TYPES)), ("Driver", alias_table_rows("drv", DRV_MODES)),
                 ("Exciter", alias_table_rows("exc", EXC_MODES)), ("Saturator", alias_table_rows("sat", SAT_TYPES))]
    dist_rows, drv_rows = module_rows("dist", DIST_TYPES), module_rows("drv", DRV_MODES)
    exc_rows, sat_rows = module_rows("exc", EXC_MODES), module_rows("sat", SAT_TYPES)
    imd_rows = [(t, imd_smpte(spectrum(results[("sat", t, "imd")][0]), k_imd1, k_imd2)) for t in SAT_TYPES]
    lat_rows = [(q, os_f, results[("lat", q, os_f)][1]["latency"]) for q in LAT_QUALITIES for os_f in OS_FACTORS]
    latz_rows = [(os_f, results[("latz", os_f)][1]["latency"]) for os_f in ["Auto"] + OS_FACTORS]

    perf_text = ""
    if args.perf:
        p = subprocess.run([str(args.perf)], capture_output=True, text=True)
        perf_text = p.stdout.strip()
    shutil.rmtree(work, ignore_errors=True)

    # ---- Report ---------------------------------------------------------------------------------
    f_low, f_high = k_low * FS / N, k_high * FS / N
    L = []
    L.append("# ZYGOTE DISTORT - Misure")
    L.append("")
    L.append("Generato da `scripts/measure.py` il %s (%s, Python %s). Ogni numero viene da un render del motore reale "
             "(`zdist_render`, blocchi da 512 campioni, 48 kHz) analizzato con FFT a %d punti, campionamento coerente "
             "(finestra rettangolare, toni su bin dispari). Protocollo: `docs/MEASUREMENT_PROTOCOL.md`."
             % (datetime.date.today().isoformat(), platform.platform(), platform.python_version(), N))
    L.append("")
    L.append("Definizioni: **THD** = energia delle armoniche sotto Nyquist rispetto alla fondamentale; **inarmonico** = "
             "energia sotto 20 kHz che non e' fondamentale, armonica o DC (alias, intermodulazione, rumore), rispetto alla "
             "fondamentale; con un tono a %.0f Hz e' dominato dall'aliasing. La tabella 1 riporta anche l'inarmonico a banda "
             "piena (fino a Nyquist): tra 20 e 24 kHz compaiono prodotti dovuti alla banda di transizione dei filtri half-band "
             "attorno a Nyquist (per esempio H5 = 25 kHz di un tono a 5 kHz si ripiega a 23 kHz), indipendenti dal fattore di "
             "oversampling. **n/a**: nessuna fondamentale in uscita (raddrizzamento a onda intera: solo armoniche pari, "
             "l'ottava sopra), quindi i rapporti non hanno senso." % f_high)
    L.append("")
    L.append("## 1. Aliasing contro oversampling e ADAA")
    L.append("")
    L.append("Tono %.1f Hz a -6 dBFS, drive +18 dB, solo il modulo Distortion. Grafico: `measurements/aliasing_vs_oversampling.svg`." % f_high)
    L.append("")
    L.append("![Aliasing contro oversampling](measurements/aliasing_vs_oversampling.svg)")
    L.append("")
    L.append("| Tipo | OS | ADAA | THD (dB) | Inarmonico < 20 kHz (dB) | Inarmonico banda piena (dB) | Latenza (campioni) |")
    L.append("|---|---|---|---:|---:|---:|---:|")
    for t, os_f, adaa, thd, inh, inh_full, lat in alias_rows:
        L.append("| %s | %s | %s | %s | %s | %s | %d |" % (t, os_f, adaa, fmt(thd), fmt(inh), fmt(inh_full), lat))
    L.append("")

    def table(title, rows, note):
        L.append(title)
        L.append("")
        L.append(note)
        L.append("")
        L.append("| Algoritmo | THD @%.0f Hz | H2 | H3 | H4 | H5 | Inarm. @%.0f Hz | Inarm. @%.0f Hz | Latenza |" % (f_low, f_low, f_high))
        L.append("|---|---:|---:|---:|---:|---:|---:|---:|---:|")
        for row in rows:
            L.append("| %s | %s | %s | %s | %s | %s | %s | %s | %d |" % (row[0], *[fmt(v) for v in row[1:8]], row[8]))
        L.append("")

    table("## 2. Distortion: %d algoritmi" % len(DIST_TYPES), dist_rows,
          "Drive +18 dB, oversampling Auto, ADAA attivo. Toni: %.1f Hz a -12 dBFS e %.1f Hz a -6 dBFS. Valori in dB rispetto alla fondamentale. "
          "Ring Modulation, Sample Rate Reduction e Bit Reduction producono componenti inarmoniche per natura (bande laterali, alias, rumore di quantizzazione)." % (f_low, f_high))
    table("## 3. Driver: %d modi" % len(DRV_MODES), drv_rows, "Drive +12 dB, 2 stadi, oversampling Auto.")
    table("## 4. Exciter: %d modi" % len(EXC_MODES), exc_rows, "Amount 50 %, oversampling Auto. Ogni modo genera nella propria banda (Air 6-20 kHz, Presence 1.5-6 kHz, Body 120-700 Hz, "
          "Detail 3-12 kHz, Vocal Clarity 1-5 kHz, Transient 2-12 kHz, Low-End Harmonics sotto 120 Hz, Mastering 2-16 kHz): un tono fuori banda "
          "non riceve componenti, per costruzione.")
    table("## 5. Saturator: %d famiglie" % len(SAT_TYPES), sat_rows, "Drive +12 dB, oversampling Auto.")
    total = sum(len(r) for _, r in alias_all)
    L.append("## 6. Aliasing di tutti i %d algoritmi" % total)
    L.append("")
    L.append("Inarmonico sotto 20 kHz (dB rispetto alla fondamentale; dominato dall'aliasing) con le stesse impostazioni delle "
             "tabelle 2-5: con l'oversampling Auto (fattore scelto dal motore a 48 kHz) a %.0f Hz e a %.0f Hz (-6 dBFS), e senza "
             "oversampling (1x) a %.0f Hz con ADAA spento, di primo e di secondo ordine; l'ultima colonna e' l'Auto con ADAA di secondo "
             "ordine (impostazione ADAA Order). Sotto -100 dB il residuo e' rumore numerico. Gli algoritmi che "
             "generano componenti inarmoniche per natura (modulazioni, quantizzatori, riduzione di frequenza, spettrali) non sono "
             "confrontabili con la colonna 1x." % (k_high * FS / N, k_top * FS / N, k_high * FS / N))
    L.append("")
    L.append("| Motore | Algoritmo | OS Auto | Auto @5 kHz | Auto @10 kHz | 1x ADAA off | 1x ADAA 1 | 1x ADAA 2 | Auto ADAA 2 @5 kHz |")
    L.append("|---|---|---:|---:|---:|---:|---:|---:|---:|")
    for engine, rows in alias_all:
        for nme, factor, a5, a10, off1, on1, on2, auto2 in rows:
            L.append("| %s | %s | %s | %s | %s | %s | %s | %s | %s |" % (engine, nme, ("%dx" % factor) if factor else "-", fmt(a5), fmt(a10),
                                                                      fmt(off1), fmt(on1), fmt(on2), fmt(auto2)))
    L.append("")
    L.append("## 7. Intermodulazione SMPTE (saturator)")
    L.append("")
    L.append("60 Hz + 7 kHz in rapporto 4:1 a -12 dBFS; somma delle bande laterali 7 kHz +- 1..4 x 60 Hz rispetto al livello a 7 kHz.")
    L.append("")
    L.append("| Famiglia | IMD (dB) |")
    L.append("|---|---:|")
    for t, v in imd_rows:
        L.append("| %s | %s |" % (t, fmt(v)))
    L.append("")
    L.append("## 8. Latenza")
    L.append("")
    L.append("Latenza dichiarata all'host per un singolo modulo Distortion (Soft Clip); intera in campioni a 48 kHz.")
    L.append("")
    L.append("| Filtro | " + " | ".join(OS_FACTORS) + " |")
    L.append("|---|" + "---:|" * len(OS_FACTORS))
    for q in LAT_QUALITIES:
        L.append("| %s | " % q + " | ".join(str(lat) for qq, _, lat in lat_rows if qq == q) + " |")
    L.append("")
    L.append("Modalità **Zero Latency** (nessun ritardo compensato; Auto = 1x, fattori espliciti con filtri a fase minima): "
             + ", ".join("%s %d" % (f, l) for f, l in latz_rows) + " campioni.")
    L.append("")
    if perf_text:
        L.append("## 9. CPU")
        L.append("")
        L.append("`zdist_perf`: tempo CPU del thread di elaborazione / durata dell'audio (percentuale di un core in tempo reale). "
                 "Macchina di sviluppo; il carico di altri processi non entra nel tempo del thread, ma frequenza e cache sì.")
        L.append("")
        L.append(perf_text)
        L.append("")
        if args.perf_note and args.perf_note.exists():
            L.append(args.perf_note.read_text(encoding="utf-8").strip())
            L.append("")
    L.append("## Limiti")
    L.append("")
    L.append("- Segnali sintetici stazionari: misurano il comportamento statico; le parti dinamiche (DHEE, TIE, budget) "
             "sono verificate dai test automatici (`Tests/Unit`).")
    L.append("- La latenza dei filtri di oversampling e' compensata, non nulla: vedere la tabella 8.")
    L.append("- Le armoniche sopra Nyquist sono escluse dalla THD per definizione; quelle che ricadono sotto Nyquist "
             "per aliasing compaiono come inarmonico.")
    (DOCS / "MEASUREMENTS.md").write_text("\n".join(L) + "\n", encoding="utf-8")
    print("wrote", DOCS / "MEASUREMENTS.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
