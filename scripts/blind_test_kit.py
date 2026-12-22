"""Blind listening kit: ZYGOTE DISTORT against other processors, matched and anonymised.

    python -I scripts/blind_test_kit.py kit --config <config.json> --out <folder>
    python -I scripts/blind_test_kit.py analyse --key <folder>/key.json --ratings <ratings.json>

kit: for every trial (a piece of material and a character such as tube, tape or fuzz) every
contender is rendered with its matching style, its drive calibrated so that the non-linear part
of its output on that material (the part a linear filter cannot explain, from the coherence
between input and output) reaches the same level; the outputs are aligned in time with the input
and matched in integrated loudness (ITU-R BS.1770, gated). The folder then holds anonymised WAV
files, player.html (a MUSHRA-style blind test that runs in a browser: random order, hidden
names, the dry reference available, ratings exported as JSON), key.json (which file is which:
keep it closed until the ratings are done) and objective.md (calibrated drive, non-linear level,
aliasing of a 5 kHz tone, THD of a 1 kHz tone, latency and render time of every contender).

analyse: mean ratings with 95 % confidence intervals, how often each contender beat ZYGOTE
DISTORT on the same trial, and a two-sided sign test.

Contenders are rendered by command-line tools (zdist_render for ZYGOTE DISTORT, zdist_host_render
for VST3 plugins, any tool with the same options for other formats). Third-party processors are
only run on the machine that owns them; nothing they produce belongs in the repository.
"""
from __future__ import annotations

import argparse
import json
import math
import random
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import numpy as np

FS = 48000


# ---------------------------------------------------------------------------------------------
#  WAV I/O
# ---------------------------------------------------------------------------------------------
def read_wav(path: Path) -> tuple[np.ndarray, int]:
    raw = path.read_bytes()
    pos, fmt, ch, bits, rate, data = 12, None, 2, 16, FS, None
    while pos + 8 <= len(raw):
        cid, size = raw[pos:pos + 4], struct.unpack("<I", raw[pos + 4:pos + 8])[0]
        body = raw[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt, ch, rate = struct.unpack("<HHI", body[:8])
            bits = struct.unpack("<H", body[14:16])[0]
            if fmt == 0xFFFE:
                fmt = struct.unpack("<H", body[24:26])[0]
        elif cid == b"data":
            data = body
        pos += 8 + size + (size & 1)
    assert data is not None
    if fmt == 3:
        x = np.frombuffer(data, dtype="<f4" if bits == 32 else "<f8").astype(np.float64)
    elif bits == 16:
        x = np.frombuffer(data, dtype="<i2").astype(np.float64) / 32768.0
    elif bits == 24:
        b = np.frombuffer(data, dtype=np.uint8).reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        v = np.where(v >= 1 << 23, v - (1 << 24), v)
        x = v.astype(np.float64) / float(1 << 23)
    else:
        x = np.frombuffer(data, dtype="<i4").astype(np.float64) / 2147483648.0
    x = x.reshape(-1, ch)
    if ch == 1:
        x = np.repeat(x, 2, axis=1)
    return x[:, :2], rate


def write_wav(path: Path, x: np.ndarray, rate: int = FS, bits: int = 32) -> None:
    x = np.asarray(x, dtype=np.float64)
    if x.ndim == 1:
        x = np.stack([x, x], axis=1)
    if bits == 24:
        v = np.clip(np.round(x * (1 << 23)), -(1 << 23), (1 << 23) - 1).astype(np.int32).reshape(-1)
        b = np.stack([v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF], axis=1).astype(np.uint8).tobytes()
        fmt, data = 1, b
    else:
        fmt, data = 3, x.astype("<f4").tobytes()
    ch = x.shape[1]
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHH", 16, fmt, ch, rate, rate * ch * bits // 8, ch * bits // 8, bits))
        f.write(b"data" + struct.pack("<I", len(data)) + data)


# ---------------------------------------------------------------------------------------------
#  Measurements
# ---------------------------------------------------------------------------------------------
def k_weighting_gain(freqs: np.ndarray, rate: int) -> np.ndarray:
    """|H|^2 of the BS.1770 K-weighting (the two biquads of libebur128's analog prototypes)."""
    def biquad_resp(b, a, w):
        z = np.exp(-1j * w)
        return np.abs((b[0] + b[1] * z + b[2] * z * z) / (a[0] + a[1] * z + a[2] * z * z)) ** 2
    f0, g, q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    k = math.tan(math.pi * f0 / rate)
    vh = 10 ** (g / 20)
    vb = vh ** 0.4996667741545416
    a0 = 1 + k / q + k * k
    b1 = [(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0]
    a1 = [1.0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0]
    f0, q = 38.13547087602444, 0.5003270373238773
    k = math.tan(math.pi * f0 / rate)
    b2 = [1.0, -2.0, 1.0]
    a2 = [1.0, 2 * (k * k - 1) / (1 + k / q + k * k), (1 - k / q + k * k) / (1 + k / q + k * k)]
    w = 2 * np.pi * freqs / rate
    return biquad_resp(b1, a1, w) * biquad_resp(b2, a2, w)


def integrated_lufs(x: np.ndarray, rate: int = FS) -> float:
    """Integrated loudness (absolute and relative gates); the weighting is applied in the
    frequency domain (energy is all that matters here)."""
    n = len(x)
    spec = np.fft.rfft(x, axis=0)
    gain = k_weighting_gain(np.fft.rfftfreq(n, 1.0 / rate), rate)
    y = np.fft.irfft(spec * np.sqrt(gain)[:, None], n=n, axis=0)
    hop, blk = int(0.1 * rate), int(0.4 * rate)
    z = []
    for start in range(0, n - blk + 1, hop):
        z.append(float(np.sum(np.mean(y[start:start + blk] ** 2, axis=0))))
    z = np.array(z)
    if len(z) == 0:
        return -120.0
    loud = -0.691 + 10 * np.log10(np.maximum(z, 1e-20))
    keep = loud > -70
    if not keep.any():
        return -120.0
    gate = -0.691 + 10 * np.log10(np.mean(z[keep])) - 10
    keep &= loud > gate
    return float(-0.691 + 10 * np.log10(np.mean(z[keep])))


def nonlinear_db(x: np.ndarray, y: np.ndarray, rate: int = FS, seg: int = 4096) -> float:
    """Level of the part of y that no linear filter of x explains: sum (1 - coherence) Syy over
    sum coherence Syy (Welch, Hann, 50 % overlap, mono sums)."""
    a, b = x.mean(axis=1), y.mean(axis=1)
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]
    win = np.hanning(seg)
    sxx = syy = 0.0
    sxy = 0.0
    for s in range(0, n - seg + 1, seg // 2):
        fa, fb = np.fft.rfft(a[s:s + seg] * win), np.fft.rfft(b[s:s + seg] * win)
        sxx = sxx + np.abs(fa) ** 2
        syy = syy + np.abs(fb) ** 2
        sxy = sxy + fb * np.conj(fa)
    f = np.fft.rfftfreq(seg, 1.0 / rate)
    band = (f > 20) & (f < 20000)
    coh = np.abs(sxy[band]) ** 2 / np.maximum(sxx[band] * syy[band], 1e-30)
    lin = np.sum(coh * syy[band])
    res = np.sum((1 - coh) * syy[band])
    return float(10 * np.log10(max(res, 1e-30) / max(lin, 1e-30)))


def align(x: np.ndarray, y: np.ndarray, max_lag: int = 8192) -> np.ndarray:
    """y shifted so that it lines up with x (cross-correlation of the mono sums)."""
    a, b = x.mean(axis=1), y.mean(axis=1)
    n = min(len(a), len(b), 6 * FS)
    size = 1 << int(math.ceil(math.log2(2 * n)))
    corr = np.fft.irfft(np.fft.rfft(b[:n], size) * np.conj(np.fft.rfft(a[:n], size)), size)
    lags = np.concatenate([corr[:max_lag], corr[-max_lag:]])
    k = int(np.argmax(np.abs(lags)))
    lag = k if k < max_lag else k - 2 * max_lag
    out = np.zeros_like(x)
    if lag >= 0:
        m = min(len(y) - lag, len(x))
        out[:m] = y[lag:lag + m]
    else:
        m = min(len(y), len(x) + lag)
        out[-lag:-lag + m] = y[:m]
    return out


def tone_analysis(y: np.ndarray, k: int, n: int) -> tuple[float, float]:
    """THD and inharmonic (below 20 kHz) of a coherent tone at bin k of n (dB re fundamental)."""
    a = np.abs(np.fft.rfft(y[-n:].mean(axis=1))) * 2 / n
    used = np.zeros(len(a), dtype=bool)
    used[0] = used[k] = True
    hp, m = 0.0, 2
    while m * k < n // 2:
        hp += a[m * k] ** 2
        used[m * k] = True
        m += 1
    mask = ~used
    mask[int(20000 * n / FS):] = False
    fund = max(a[k] ** 2, 1e-30)
    return 10 * math.log10(max(hp, 1e-30) / fund), 10 * math.log10(max(float(np.sum(a[mask] ** 2)), 1e-30) / fund)


# ---------------------------------------------------------------------------------------------
#  Rendering
# ---------------------------------------------------------------------------------------------
def drive_spec(contender: dict, style: dict) -> dict:
    return style.get("drive", contender.get("drive"))


def render(contender: dict, style: dict, drive: float, wav_in: Path, wav_out: Path, report: Path, extra: dict | None = None) -> dict:
    """style: {"set": {name: value}, "text": {name: text}, "drive": {"param", "lo", "hi"}} (the last
    two optional). zdist_render takes natural units and choice names; the host tools take
    normalised values (--set) or the plugin's own text (--settext)."""
    kind = contender["kind"]
    if kind == "zdist":
        cmd = [contender["exe"], "--in", str(wav_in), "--out", str(wav_out), "--report", str(report)]
    else:
        cmd = [contender["exe"], "--plugin", contender["plugin"], "--in", str(wav_in), "--out", str(wav_out), "--report", str(report)]
    for k, v in {**contender.get("fixed", {}), **style.get("set", {})}.items():
        cmd += ["--set", "%s=%s" % (k, v)]
    for k, v in style.get("text", {}).items():
        cmd += ["--settext", "%s=%s" % (k, v)]
    cmd += ["--set", "%s=%s" % (drive_spec(contender, style)["param"], drive)]
    for k, v in (extra or {}).items():
        cmd += ["--set", "%s=%s" % (k, v)]
    t0 = time.perf_counter()
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("%s failed: %s %s" % (contender["name"], r.stdout, r.stderr))
    rep = json.loads(report.read_text()) if report.exists() else {}
    rep["seconds"] = time.perf_counter() - t0
    return rep


def calibrate(contender, style, x, work: Path, target_db: float, steps: int = 11) -> tuple[float, float, dict]:
    """Drive (in the contender's own units) whose non-linear level on x is closest to target.
    When even the lowest drive distorts more than the target and the contender names a fallback
    (e.g. its input gain), the drive stays at its lowest and the fallback is calibrated instead;
    its value comes back in the third element (extra settings)."""
    wav_in = work / "cal_in.wav"
    write_wav(wav_in, x)

    def search(lo, hi, measure):
        cache = {}

        def level(v):
            if v not in cache:
                cache[v] = measure(v)
            return cache[v]

        if level(hi) < target_db:
            return hi, level(hi), cache
        if level(lo) > target_db:
            return lo, level(lo), cache
        a, b = lo, hi
        for _ in range(steps):
            mid = 0.5 * (a + b)
            if level(mid) < target_db:
                a = mid
            else:
                b = mid
        best = min(cache, key=lambda v: abs(cache[v] - target_db))
        return best, cache[best], cache

    def measure(drive, extra=None):
        out = work / "cal_out.wav"
        render(contender, style, drive, wav_in, out, work / "cal.json", extra)
        y, _ = read_wav(out)
        return nonlinear_db(x, align(x, y))

    spec = drive_spec(contender, style)
    drive, achieved, _ = search(spec["lo"], spec["hi"], measure)
    fb = style.get("fallback", contender.get("fallback"))
    if achieved > target_db + 0.5 and drive == spec["lo"] and fb:
        v, achieved, _ = search(fb["lo"], fb["hi"], lambda g: measure (spec["lo"], {fb["param"]: g}))
        return spec["lo"], achieved, {fb["param"]: v}
    return drive, achieved, {}


PLAYER = r"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>Blind listening test</title>
<style>
body{font-family:Segoe UI,Arial,sans-serif;background:#15171b;color:#e8eaee;margin:24px;max-width:980px}
h1{font-weight:600;letter-spacing:.04em}h2{color:#62c6e4;font-weight:600}
.row{display:flex;align-items:center;gap:14px;margin:10px 0;padding:10px;background:#1d2026;border:1px solid #32373f;border-radius:8px}
button{background:#252930;color:#e8eaee;border:1px solid #32373f;border-radius:6px;padding:8px 14px;cursor:pointer;font-size:14px}
button.on{background:#62c6e4;color:#15171b}input[type=range]{width:360px}.val{width:40px;text-align:right;color:#a3aab5}
textarea{width:100%;height:60px;background:#1d2026;color:#e8eaee;border:1px solid #32373f;border-radius:6px}
.muted{color:#6f7782}.nav{margin-top:18px;display:flex;gap:10px}
</style></head><body>
<h1>BLIND LISTENING TEST</h1>
<p class="muted">Every trial plays one piece of material through several processors, matched in amount of distortion and in
loudness, in a random order and without names. Rate each sample from 0 (bad) to 100 (excellent) for how good it sounds as a
<b id="cat"></b> treatment of this material. Switching samples keeps the playback position. Use headphones or good monitors at a
comfortable fixed level. When done, press EXPORT and keep the file.</p>
<div id="trial"></div>
<div class="nav"><button id="prev">PREVIOUS</button><button id="next">NEXT</button><button id="exp">EXPORT RATINGS</button>
<span id="pos" class="muted"></span></div>
<script>
const TRIALS = __TRIALS__;
const ratings = JSON.parse(localStorage.getItem("zdistBlind") || "{}");
let t = 0, current = null, audios = {};
function save(){ localStorage.setItem("zdistBlind", JSON.stringify(ratings)); }
function play(id){
  const pos = current && audios[current] ? audios[current].currentTime : 0;
  Object.values(audios).forEach(a=>a.pause());
  document.querySelectorAll("button.play").forEach(b=>b.classList.remove("on"));
  if (current === id){ current = null; return; }
  current = id; const a = audios[id]; a.currentTime = pos; a.loop = true; a.play();
  document.getElementById("b_"+id).classList.add("on");
}
function show(){
  Object.values(audios).forEach(a=>a.pause()); audios = {}; current = null;
  const tr = TRIALS[t]; document.getElementById("cat").textContent = tr.category;
  let h = "<h2>Trial "+(t+1)+" of "+TRIALS.length+": "+tr.material+" ("+tr.category+")</h2>";
  h += '<div class="row"><button class="play" id="b_ref" onclick="play(\'ref\')">REFERENCE (dry)</button><span class="muted">unprocessed, loudness-matched</span></div>';
  audios.ref = new Audio(tr.reference);
  tr.samples.forEach((s,i)=>{
    const key = tr.id+"/"+s.label; const v = ratings[key] ?? 50;
    audios[s.label] = new Audio(s.file);
    h += '<div class="row"><button class="play" id="b_'+s.label+'" onclick="play(\''+s.label+'\')">SAMPLE '+s.label+'</button>'
      +'<input type="range" min="0" max="100" value="'+v+'" oninput="ratings[\''+key+'\']=+this.value;this.nextSibling.textContent=this.value;save()"><span class="val">'+v+'</span></div>';
  });
  const ck = tr.id+"/comment";
  h += '<p class="muted">Comment (optional)</p><textarea oninput="ratings[\''+ck+'\']=this.value;save()">'+(ratings[ck]||"")+'</textarea>';
  document.getElementById("trial").innerHTML = h;
  document.getElementById("pos").textContent = (t+1)+" / "+TRIALS.length;
}
document.getElementById("prev").onclick=()=>{ if(t>0){t--;show();} };
document.getElementById("next").onclick=()=>{ if(t<TRIALS.length-1){t++;show();} };
document.getElementById("exp").onclick=()=>{
  const blob = new Blob([JSON.stringify({ratings, exported: new Date().toISOString()}, null, 1)], {type:"application/json"});
  const a = document.createElement("a"); a.href = URL.createObjectURL(blob); a.download = "ratings.json"; a.click();
};
show();
</script></body></html>
"""


def kit(args) -> int:
    cfg = json.loads(Path(args.config).read_text(encoding="utf-8"))
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="zdist_blind_"))
    rng = random.Random(cfg.get("seed", 1234))
    target = cfg.get("target_nonlinear_db", -22.0)
    trials, key, objective = [], {"trials": {}}, []
    # Objective test tones.
    n = 1 << 16
    k1, k5 = int(round(1000 * n / FS)) | 1, int(round(5000 * n / FS)) | 1
    tt = np.arange(24000 + n)
    tones = {"1k": np.stack([0.25 * np.sin(2 * np.pi * k1 * tt / n)] * 2, axis=1),
             "5k": np.stack([0.5 * np.sin(2 * np.pi * k5 * tt / n)] * 2, axis=1)}
    for ti, trial in enumerate(cfg["trials"]):
        mat = next(m for m in cfg["material"] if m["name"] == trial["material"])
        x, rate = read_wav(Path(mat["file"]))
        assert rate == FS, "material at 48 kHz"
        s0 = int(mat.get("start", 0) * FS)
        x = x[s0:s0 + int(mat.get("seconds", 7) * FS)]
        ref_lufs = integrated_lufs(x)
        tid = "t%02d" % (ti + 1)
        ref_name = "%s_reference.wav" % tid
        write_wav(out / ref_name, x * 10 ** ((-23.0 - ref_lufs) / 20), bits=24)
        samples = []
        labels = [chr(ord("A") + i) for i in range(len(cfg["contenders"]))]
        rng.shuffle(labels)
        for ci, con in enumerate(cfg["contenders"]):
            style = con["styles"][trial["category"]]
            cal_x = x[: int(cfg.get("calibration_seconds", 3.5) * FS)]
            drive, achieved, extra = calibrate(con, style, cal_x, work, target)
            wav_in, wav_out = work / "in.wav", work / "out.wav"
            write_wav(wav_in, x)
            rep = render(con, style, drive, wav_in, wav_out, work / "out.json", extra)
            y, _ = read_wav(wav_out)
            y = align(x, y)
            lufs = integrated_lufs(y)
            y = y * 10 ** ((-23.0 - lufs) / 20)
            label = labels[ci]
            fname = "%s_%s.wav" % (tid, label)
            write_wav(out / fname, np.clip(y, -1.0, 1.0), bits=24)
            samples.append({"label": label, "file": fname})
            key["trials"].setdefault(tid, {})[label] = con["name"]
            # Objective measurements at the calibrated setting.
            tone_res = {}
            for tname, sig in tones.items():
                write_wav(work / "tone.wav", sig)
                render(con, style, drive, work / "tone.wav", work / "tone_out.wav", work / "tone.json", extra)
                ty, _ = read_wav(work / "tone_out.wav")
                tone_res[tname] = tone_analysis(ty, k1 if tname == "1k" else k5, n)
            objective.append({"trial": tid, "material": trial["material"], "category": trial["category"], "contender": con["name"],
                              "drive": drive, "nonlinear_db": nonlinear_db(x, y), "thd_1k": tone_res["1k"][0],
                              "inharmonic_5k": tone_res["5k"][1], "latency": rep.get("latency", 0),
                              "render_rt": rep["seconds"] / (len(x) / FS), "settings": rep.get("parameters", {}), "extra": extra})
            print("%s %-10s %-24s drive %.3f %s non-linear %.1f dB" % (tid, trial["category"], con["name"], drive,
                                                                       ("(+ %s)" % extra) if extra else "", achieved), flush=True)
        samples.sort(key=lambda s: s["label"])
        trials.append({"id": tid, "material": trial["material"], "category": trial["category"], "reference": ref_name, "samples": samples})
    (out / "player.html").write_text(PLAYER.replace("__TRIALS__", json.dumps(trials)), encoding="utf-8")
    key["target_nonlinear_db"] = target
    (out / "key.json").write_text(json.dumps(key, indent=1), encoding="utf-8")
    lines = ["# Objective comparison", "",
             "Every contender at the drive that gives the same non-linear level on the trial material (target %.1f dB); "
             "THD of a 1 kHz tone at -12 dBFS and inharmonic energy (aliasing) of a 5 kHz tone at -6 dBFS at that drive; render "
             "time as a fraction of real time (one thread, plugin loading included)." % target, "",
             "| Trial | Material | Character | Contender | Drive | Non-linear (dB) | THD 1 kHz (dB) | Inharmonic 5 kHz (dB) | Latency | Render (x RT) |",
             "|---|---|---|---|---:|---:|---:|---:|---:|---:|"]
    for o in objective:
        lines.append("| %s | %s | %s | %s | %.3f | %.1f | %.1f | %.1f | %d | %.2f |" % (
            o["trial"], o["material"], o["category"], o["contender"], o["drive"], o["nonlinear_db"], o["thd_1k"], o["inharmonic_5k"],
            o["latency"], o["render_rt"]))
    (out / "objective.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    (out / "objective.json").write_text(json.dumps(objective, indent=1), encoding="utf-8")
    print("wrote", out / "player.html")
    return 0


def lag_of(x: np.ndarray, y: np.ndarray, max_lag: int = 8192) -> int:
    """Delay of y against x in samples (peak of the cross-correlation of the mono sums)."""
    a, b = x.mean(axis=1), y.mean(axis=1)
    n = min(len(a), len(b))
    size = 1 << int(math.ceil(math.log2(2 * n)))
    corr = np.fft.irfft(np.fft.rfft(b[:n], size) * np.conj(np.fft.rfft(a[:n], size)), size)
    lags = np.concatenate([corr[:max_lag], corr[-max_lag:]])
    k = int(np.argmax(np.abs(lags)))
    return k if k < max_lag else k - 2 * max_lag


def delays(args) -> int:
    """True delay of every contender at its lowest drive: the delay it reports to the host plus
    what is left in its output after that compensation (filters it does not report)."""
    cfg = json.loads(Path(args.config).read_text(encoding="utf-8"))
    work = Path(tempfile.mkdtemp(prefix="zdist_delay_"))
    rng = np.random.default_rng(5)
    x = np.stack([rng.normal(0, 0.05, 2 * FS)] * 2, axis=1)
    write_wav(work / "noise.wav", x)
    print("| Contender | Character | Reported (samples) | Unreported (samples) | True delay (samples) | True delay (ms) |")
    print("|---|---|---:|---:|---:|---:|")
    for con in cfg["contenders"]:
        for cat, style in con["styles"].items():
            spec = drive_spec(con, style)
            rep = render(con, style, spec["lo"], work / "noise.wav", work / "out.wav", work / "r.json")
            y, _ = read_wav(work / "out.wav")
            lag = lag_of(x, y)
            reported = int(rep.get("latency", 0))
            # zdist_render leaves its latency in the file; the host tools remove the reported part.
            true = lag if con["kind"] == "zdist" else reported + lag
            unreported = true - reported
            print("| %s | %s | %d | %d | %d | %.2f |" % (con["name"], cat, reported, unreported, true, 1000.0 * true / FS), flush=True)
    return 0


def analyse(args) -> int:
    key = json.loads(Path(args.key).read_text(encoding="utf-8"))
    data = json.loads(Path(args.ratings).read_text(encoding="utf-8"))
    ratings = data.get("ratings", data)
    by = {}
    per_trial = {}
    for k, v in ratings.items():
        tid, label = k.split("/")
        if label == "comment" or tid not in key["trials"]:
            continue
        name = key["trials"][tid][label]
        by.setdefault(name, []).append(float(v))
        per_trial.setdefault(tid, {})[name] = float(v)
    ours = next((n for n in by if n.startswith("ZYGOTE")), None)
    print("| Contender | Mean | 95 % CI | Trials | Beat ZYGOTE | Sign test p |")
    print("|---|---:|---:|---:|---:|---:|")
    for name, vals in sorted(by.items(), key=lambda kv: -np.mean(kv[1])):
        a = np.array(vals)
        ci = 1.96 * a.std(ddof=1) / math.sqrt(len(a)) if len(a) > 1 else float("nan")
        wins = losses = 0
        if ours and name != ours:
            for tid, r in per_trial.items():
                if name in r and ours in r:
                    wins += r[name] > r[ours]
                    losses += r[name] < r[ours]
        m = wins + losses
        p = min(1.0, 2 * sum(math.comb(m, i) for i in range(0, min(wins, losses) + 1)) / 2 ** m) if m else float("nan")
        beat = "-" if name == ours else "%d of %d" % (wins, m)
        print("| %s | %.1f | +-%.1f | %d | %s | %s |" % (name, a.mean(), ci, len(a), beat, "-" if name == ours else "%.3f" % p))
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    k = sub.add_parser("kit")
    k.add_argument("--config", required=True)
    k.add_argument("--out", required=True)
    d = sub.add_parser("delays")
    d.add_argument("--config", required=True)
    a = sub.add_parser("analyse")
    a.add_argument("--key", required=True)
    a.add_argument("--ratings", required=True)
    args = ap.parse_args()
    return {"kit": kit, "delays": delays, "analyse": analyse}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
