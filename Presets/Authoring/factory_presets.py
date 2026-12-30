#!/usr/bin/env python3
"""ZYGOTE DISTORT factory preset authoring.

Writes Presets/Factory/<Category>/<Name>.json from the recipes in this file. With --render, every
preset's output gain is calibrated with zdist_render on deterministic synthetic reference material
for its category, so that presets are level-matched (integrated loudness, ITU-R BS.1770-4, within
0.5 LU of the input) and can be compared without a loudness bias. The measured values are stored
in each file ("calibration"), as a quality-control trail.

Usage:
    python Presets/Authoring/factory_presets.py                       # write uncalibrated files
    python Presets/Authoring/factory_presets.py --render build/release/Tools/zdist_render.exe [--jobs 6]
    python Presets/Authoring/factory_presets.py --check               # validate recipes only

The reference material is synthetic (additive synthesis, deterministic): it is representative of
the category's spectrum and dynamics, not of any real recording. Calibration on real material will
differ by a few LU depending on the source; the plugin's AUTO GAIN matches loudness on the actual
signal.
"""
from __future__ import annotations

import argparse
import concurrent.futures as futures
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
FACTORY = ROOT / "Presets" / "Factory"
FS = 48000
DURATION = 6.0
SCHEMA = "zygote-distort-preset"
VERSION = "1.0.0"
AUTHOR = "ZYGOTE"

MODULE_IDS = {"Distortion": 0, "Driver": 1, "Exciter": 2, "Saturator": 3}
DEFAULT_ORDER = ["Driver", "Distortion", "Saturator", "Exciter"]
DEFAULT_LANES = {"Distortion": 0, "Driver": 0, "Exciter": 1, "Saturator": 1}

# Choice names (must match the plugin's parameter table).
DIST_TYPES = ["Soft Clip", "Hard Clip", "Symmetric Clip", "Asymmetric Clip", "Tube-Inspired", "Diode-Inspired",
              "Transistor-Inspired", "Foldback", "Wavefold", "Rectifier", "Full-Wave Rectification",
              "Half-Wave Rectification", "Polynomial", "Chebyshev", "Sine Shaper", "Quantization", "Bit Reduction",
              "Sample Rate Reduction", "Ring Modulation", "Frequency Modulation", "Feedback", "Multi-Stage", "Dynamic",
              "Spectral", "FFT Spectral", "Diode Clipper (WDF)", "Op-Amp Clipper (WDF)", "Transistor Fuzz"]
DRV_MODES = ["Clean", "Warm", "Tube", "Solid State", "Transformer", "Push", "Crunch", "Heavy", "Extreme", "Triode (WDF)",
             "Power Amp (Sag)"]
EXC_MODES = ["Air", "Presence", "Body", "Detail", "Vocal Clarity", "Transient", "Low-End Harmonics", "Mastering"]
SAT_TYPES = ["Tube", "Tape", "Transformer", "Console", "Diode", "Transistor", "Soft", "Asymmetric", "Dynamic",
             "Frequency-Dependent", "Multi-Stage", "Harmonic", "Parallel", "Tape Hysteresis", "Transformer Hysteresis"]
CHOICES = {
    "distType": DIST_TYPES, "drvMode": DRV_MODES, "excMode": EXC_MODES, "satType": SAT_TYPES,
    "intelligence": ["Manual", "Assisted", "Adaptive", "Conservative", "Creative"],
    "budgetProfile": ["Flat", "Presence", "Harshness", "Low End", "Air"],
    "conflictMode": ["Off", "Monitor", "Guard", "Strict"],
    "transientMode": ["Off", "Preserve", "Balanced", "Punch", "Aggressive", "Destroy"],
    "topology": ["Serial", "Parallel", "Split", "Send/Return"],
    "stereoMode": ["Stereo", "Dual Mono", "Mid/Side", "Mid Only", "Side Only"],
    "xoverSlope": ["24 dB/oct (LR4)", "48 dB/oct (LR8)", "6 dB/oct (Butterworth)", "18 dB/oct (Butterworth)", "Linear Phase",
                   "Linear Phase (Low Latency)"],
    "osQuality": ["High", "Low Latency", "Minimum Phase", "Ultra"],
    "monitor": ["Normal", "Delta", "Harmonics", "Module Harmonics"],
    "monitorModule": ["Distortion", "Driver", "Exciter", "Saturator"],
    "sendPoint": ["Pre", "Post"],
    "geqBands": ["10 Bands", "15 Bands", "31 Bands"],
    "geqPosition": ["Pre", "Post"],
    "lfoShape": ["Sine", "Triangle", "Square", "Saw", "Random"],
    "envSource": ["Input", "Side-chain"],
    "cabModel": ["Off", "Open 1x12", "Closed 2x12", "Vintage 4x12", "Bright 1x10", "Dark Room", "User IR"],
    "adaaOrder": ["First", "Second"],
    "chordMode": ["Live", "Studio"],
}
CHOICES["budgetProfile"] = CHOICES["budgetProfile"] + ["Auto (Source)"]
# Tempo divisions, modulation sources and destinations (destinations: the frozen list of the engine).
DIVISIONS = ["4 Bars", "2 Bars", "1 Bar", "1/2", "1/2 D", "1/2 T", "1/4", "1/4 D", "1/4 T", "1/8", "1/8 D", "1/8 T",
             "1/16", "1/16 D", "1/16 T", "1/32"]
MOD_SOURCES = ["None", "LFO 1", "LFO 2", "Envelope", "Sequencer", "Velocity", "Gate", "Note"]


def _mod_destinations() -> list[str]:
    text = (ROOT / "Source" / "DSP" / "Engine" / "Modulation.cpp").read_text(encoding="utf-8")
    block = text[text.index("static const std::vector<std::string> ids {"):]
    block = block[:block.index("};")]
    return ["None"] + re.findall(r'"([A-Za-z0-9]+)"', block)


MOD_DESTS = _mod_destinations()
for k in ("lfoDivision", "lfo2Division", "seqDivision"):
    CHOICES[k] = DIVISIONS
CHOICES["lfo2Shape"] = CHOICES["lfoShape"]
for k in range(1, 9):
    CHOICES["mod%dSource" % k] = MOD_SOURCES
    CHOICES["mod%dDest" % k] = MOD_DESTS
for k in range(1, 9):
    CHOICES["b%dStereo" % k] = ["Global", "L/R", "M/S"]
for p in ("dist", "drv", "exc", "sat"):
    CHOICES[p + "Os"] = ["Auto", "1x", "2x", "4x", "8x", "16x", "32x"]
    CHOICES[p + "Target"] = ["Both", "Left / Mid", "Right / Side"]
for p in ("pre", "post"):
    CHOICES[p + "HpSlope"] = ["Off", "12 dB/oct", "24 dB/oct", "48 dB/oct"]
    CHOICES[p + "LpSlope"] = ["Off", "12 dB/oct", "24 dB/oct", "48 dB/oct"]

CATEGORIES = {
    "Vocals": dict(folder="Vocals", material="vocal",
                   source="Lead or backing vocal, dry, recorded at a moderate level (around -18 LUFS).",
                   limits="Drive amounts assume a vocal around -18 LUFS; hotter recordings distort more."),
    "Drums": dict(folder="Drums", material="drums",
                  source="Drum bus or individual drums (kick, snare, overheads, room).",
                  limits="Transient behaviour depends on the material; check attacks on solo and in the mix."),
    "Bass": dict(folder="Bass", material="bass",
                 source="DI or amplified bass guitar, or synth bass.",
                 limits="Low-frequency harmonics can mask the kick; check the low end on full-range monitors."),
    "Guitars": dict(folder="Guitars", material="guitar",
                    source="DI electric guitar (driver presets) or recorded electric / acoustic guitar.",
                    limits="Algorithmic drive voicings, not emulations of specific amplifiers; the cabinets are synthetic responses."),
    "Synths": dict(folder="Synths", material="synth",
                   source="Synth pads, leads, plucks and arpeggios.",
                   limits="Bright synth sources reach the aliasing limits sooner; raise oversampling for very bright patches."),
    "Piano & Keys": dict(folder="Piano and Keys", material="piano",
                         source="Acoustic piano, electric piano, organ, clavinet.",
                         limits="Velocity-dependent behaviour follows the input level; calibrate the input gain to the performance."),
    "Mix Bus": dict(folder="Mix Bus", material="mix",
                    source="Full mix or a subgroup before the master chain.",
                    limits="Subtle by design; level-matched comparisons (AUTO GAIN or A/B) are needed to judge it."),
    "Mastering": dict(folder="Mastering", material="master",
                      source="Finished stereo mix before the final limiter.",
                      limits="Not a limiter: follow with a true-peak limiter; check the result on several playback systems."),
    "Creative": dict(folder="Creative", material="mix",
                     source="Any source; intended as an effect.",
                     limits="Extreme settings: use the module mix or the global mix to blend."),
    "Multi-Module": dict(folder="Multi-Module", material="mix",
                         source="Any source; demonstrates the routing, multiband and ZHIA features.",
                         limits="Complex routing raises the CPU load and the latency (shown in the readout strip)."),
}

INTENSITIES = ("Subtle", "Moderate", "Strong", "Extreme")


# ---------------------------------------------------------------------------------------------
#  Recipe helpers (natural units; choices by name)
# ---------------------------------------------------------------------------------------------
def _prefixed(prefix: str, extra: dict) -> dict:
    out = {}
    for k, v in extra.items():
        out[prefix + k[0].upper() + k[1:]] = v
    return out


def DIST(t: str, drive: float = 0.0, **kw) -> dict:
    assert t in DIST_TYPES, t
    return {"distOn": True, "distType": t, "distDrive": drive, **_prefixed("dist", kw)}


def DRV(mode: str, drive: float = 0.0, stages: int = 2, **kw) -> dict:
    assert mode in DRV_MODES, mode
    return {"drvOn": True, "drvMode": mode, "drvDrive": drive, "drvStages": stages, **_prefixed("drv", kw)}


# Focus of each exciter mode at shift 0 (must match ExciterModule::bandFor).
EXC_FOCUS = {"Air": 11000.0, "Presence": 3000.0, "Body": 300.0, "Detail": 6000.0, "Vocal Clarity": 2500.0,
             "Transient": 5000.0, "Low-End Harmonics": 60.0, "Mastering": 7000.0}


def EXC(mode: str, amount: float = 0.3, focus: float | None = None, **kw) -> dict:
    """focus (Hz) is converted to the mode-relative Focus Shift in octaves."""
    assert mode in EXC_MODES, mode
    out = {"excOn": True, "excMode": mode, "excAmount": amount, **_prefixed("exc", kw)}
    if focus is not None:
        shift = round(math.log2(focus / EXC_FOCUS[mode]), 2)
        if abs(shift) >= 0.01:
            out["excShift"] = max(-2.0, min(2.0, shift))
    return out


def SAT(t: str, drive: float = 6.0, **kw) -> dict:
    assert t in SAT_TYPES, t
    return {"satOn": True, "satType": t, "satDrive": drive, **_prefixed("sat", kw)}


def EQ(which: str, **kw) -> dict:
    out = {which + "EqOn": True}
    names = {"hp": "HpFreq", "hpSlope": "HpSlope", "lp": "LpFreq", "lpSlope": "LpSlope", "ls": "LsFreq",
             "lsGain": "LsGain", "b1": "B1Freq", "b1Gain": "B1Gain", "b1Q": "B1Q", "b2": "B2Freq", "b2Gain": "B2Gain",
             "b2Q": "B2Q", "hs": "HsFreq", "hsGain": "HsGain", "tilt": "Tilt"}
    for k, v in kw.items():
        out[which + names[k]] = v
    if "hp" in kw and "hpSlope" not in kw:
        out[which + "HpSlope"] = "24 dB/oct"
    if "lp" in kw and "lpSlope" not in kw:
        out[which + "LpSlope"] = "24 dB/oct"
    return out


def PRE(**kw) -> dict:
    return EQ("pre", **kw)


def POST(**kw) -> dict:
    return EQ("post", **kw)


def ZHIA(mode: str = "Adaptive", budget: float | None = None, profile: str = "Flat", conflict: str | None = None,
         threshold: float | None = None, **kw) -> dict:
    out = {"intelligence": mode}
    if budget is not None:
        out.update({"budgetOn": True, "budget": budget, "budgetProfile": profile})
    if conflict is not None:
        out["conflictMode"] = conflict
    if threshold is not None:
        out["conflictThreshold"] = threshold
    out.update(kw)
    return out


def BANDS(n: int, xovers: list[float], slope: str = "24 dB/oct (LR4)", **band) -> dict:
    """band options: b<k>=dict(drive=..., mix=..., output=..., mods=[...modules used...], solo/mute/bypass)."""
    out = {"bands": n, "xoverSlope": slope}
    for k, f in enumerate(xovers):
        out["xover%d" % (k + 1)] = f
    for key, opts in band.items():
        k = int(key[1:])
        pre = "b%d" % k
        for name, v in opts.items():
            if name == "mods":
                for mod, pid in (("Distortion", "Dist"), ("Driver", "Drv"), ("Exciter", "Exc"), ("Saturator", "Sat")):
                    out[pre + pid] = mod in v
            else:
                out[pre + name[0].upper() + name[1:]] = v
    return out


def TRANSIENT(mode: str, amount: float = 0.5) -> dict:
    return {"transientMode": mode, "transientAmount": amount}


def DYN(amount: float, attack: float = 0.0, sustain: float = 0.0, low: float = 0.0, peak: float = 0.0) -> dict:
    return {"dynamicsAmount": amount, "attackDrive": attack, "sustainDrive": sustain, "lowLevel": low, "peakGuard": peak}


def MS(**kw) -> dict:
    return {"stereoMode": "Mid/Side", **kw}


def MOD(slot: int, source: str, dest: str, amount: float) -> dict:
    """One slot of the modulation matrix (amount: -1 .. 1 of the destination's range)."""
    assert source in MOD_SOURCES and dest in MOD_DESTS, (source, dest)
    return {"mod%dSource" % slot: source, "mod%dDest" % slot: dest, "mod%dAmount" % slot: amount}


def SEQ(steps: list[float], division: str = "1/16", glide: float = 0.0) -> dict:
    """Step sequencer pattern (values -1 .. 1), synchronised to the host tempo."""
    assert 1 <= len(steps) <= 16 and division in DIVISIONS
    out = {"seqSteps": len(steps), "seqDivision": division, "seqGlide": glide}
    for k, v in enumerate(steps):
        out["seq%d" % (k + 1)] = v
    return out


def CHORDS(amount: float = 1.0, mode: str = "Live") -> dict:
    """Clean Chords: notes that would clash are distorted apart. Such presets are calibrated on chords."""
    return {"chordAmount": amount, **({"chordMode": mode} if mode != "Live" else {})}


def merge(*parts: dict) -> dict:
    out: dict = {}
    for p in parts:
        for k, v in p.items():
            assert k not in out or out[k] == v, "conflicting value for " + k
            out[k] = v
    return out


class Preset:
    def __init__(self, category: str, name: str, intensity: str, description: str, result: str, params: dict,
                 order: list[str] | None = None, lanes: dict | None = None, source: str | None = None,
                 limits: str | None = None):
        assert category in CATEGORIES, category
        assert intensity in INTENSITIES, intensity
        self.category, self.name, self.intensity = category, name, intensity
        self.description, self.result = description, result
        self.params = params
        self.order = order or DEFAULT_ORDER
        self.lanes = lanes or DEFAULT_LANES
        self.source = source or CATEGORIES[category]["source"]
        self.limits = limits or CATEGORIES[category]["limits"]

    def modules(self) -> list[str]:
        mods = [m for m, pid in (("Distortion", "distOn"), ("Driver", "drvOn"), ("Exciter", "excOn"),
                                 ("Saturator", "satOn")) if self.full_params().get(pid)]
        return [m for m in self.order if m in mods]

    def full_params(self) -> dict:
        # Every module is off unless the recipe turns it on (the plugin's default enables the saturator).
        base = {"distOn": False, "drvOn": False, "excOn": False, "satOn": False}
        base.update(self.params)
        return base

    def routing(self) -> tuple[str, str]:
        order = ",".join(str(MODULE_IDS[m]) for m in self.order)
        lanes = ",".join(str(self.lanes[m]) for m in ("Distortion", "Driver", "Exciter", "Saturator"))
        return order, lanes


PRESETS: list[Preset] = []


def add(category: str, rows: list[tuple]) -> None:
    for row in rows:
        name, intensity, desc, result, params = row[:5]
        opts = row[5] if len(row) > 5 else {}
        PRESETS.append(Preset(category, name, intensity, desc, result, params, **opts))


# ---------------------------------------------------------------------------------------------
#  VOCALS
# ---------------------------------------------------------------------------------------------
add("Vocals", [
    ("Vocal Warmth", "Subtle", "Tube-style saturation at low drive with a presence-weighted harmonic budget.",
     "Fuller, slightly denser vocal without audible distortion.",
     merge(SAT("Tube", 4, amount=0.8), ZHIA("Adaptive", -30, "Presence"))),
    ("Vocal Tape Glue", "Subtle", "Tape-inspired saturation with soft high-frequency compression; the low end below 80 Hz stays linear.",
     "Smoother, more cohesive vocal level and a softer top.",
     merge(SAT("Tape", 5, softness=0.4), {"lowPreserve": 80})),
    ("Airy Vocal", "Moderate", "Air exciter around 10 kHz with dynamic excitation, plus gentle soft saturation.",
     "Open, breathy top end that follows the performance.",
     merge(EXC("Air", 0.35, focus=10000, dynamic=0.6), SAT("Soft", 3))),
    ("Vocal Presence Lift", "Moderate", "Presence exciter at 3 kHz with adaptive excitation; harshness-weighted budget and conflict guard keep it controlled.",
     "Vocal steps forward in the mix without extra EQ boost.",
     merge(EXC("Presence", 0.3, focus=3000, dynamic=0.7), ZHIA("Adaptive", -28, "Harshness", "Guard"))),
    ("Vocal Clarity", "Moderate", "Vocal-clarity exciter after an 90 Hz high-pass on the input.",
     "More intelligible consonants and a cleaner low end.",
     merge(EXC("Vocal Clarity", 0.4), PRE(hp=90, hpSlope="12 dB/oct"))),
    ("Radio Voice", "Strong", "Band-limited (300 Hz - 4 kHz) soft clipping with a mid bump after the curve.",
     "Small-speaker broadcast character.",
     merge(DIST("Soft Clip", 14), PRE(hp=300, lp=4000), POST(b1=1500, b1Gain=4, b1Q=0.8))),
    ("Telephone", "Strong", "Steep 400 Hz - 3.4 kHz band limit into hard clipping.",
     "Narrow-band telephone effect with grit.",
     merge(DIST("Hard Clip", 10), PRE(hp=400, hpSlope="48 dB/oct", lp=3400, lpSlope="48 dB/oct"))),
    ("Megaphone", "Extreme", "Diode-inspired asymmetric clipping of a 600 Hz - 3 kHz band with a resonant mid boost.",
     "Loud-hailer style, aggressive and narrow.",
     merge(DIST("Diode-Inspired", 22, shape=0.7), PRE(hp=600, lp=3000), POST(b1=1800, b1Gain=6, b1Q=1.2))),
    ("Vocal Grit", "Moderate", "Two-stage crunch driver blended at 40 % with the clean vocal.",
     "Edge and attitude while the clean voice stays intact.",
     merge(DRV("Crunch", 6, 2, mix=0.4))),
    ("Parallel Vocal Crush", "Strong", "Heavy hard clipping mixed at 25 % with transient preservation.",
     "Thick, present vocal with clean consonant attacks.",
     merge(DIST("Hard Clip", 24, mix=0.25), TRANSIENT("Preserve", 0.7))),
    ("Breathy Exciter", "Subtle", "Soft air exciter with high dynamic sensitivity.",
     "Gentle breath and sheen on quiet passages, restrained on loud ones.",
     merge(EXC("Air", 0.25, focus=8000, softness=0.8, dynamic=0.8))),
    ("Vintage Console Vox", "Subtle", "Console-inspired saturation with a slight 10 kHz shelf after it.",
     "Classic polished vocal colour.",
     merge(SAT("Console", 6), POST(hs=10000, hsGain=1.5))),
    ("Transformer Vox", "Moderate", "Transformer-inspired saturation: harmonics concentrated in the low mids.",
     "Weight and density in the chest register.",
     merge(SAT("Transformer", 9))),
    ("Rap Vocal Edge", "Moderate", "Asymmetric saturation (even harmonics) plus a detail exciter and punchy transients.",
     "Forward, articulate spoken vocal that cuts through beats.",
     merge(SAT("Asymmetric", 8), EXC("Detail", 0.25), TRANSIENT("Punch", 0.4))),
    ("Soft Lead Vocal", "Subtle", "Soft saturation with extra drive on quiet passages (dynamic harmonic evolution).",
     "Quiet phrases gain density; loud phrases stay clean.",
     merge(SAT("Soft", 4), DYN(0.5, low=3))),
    ("Distorted Lead Vox", "Strong", "Three-stage tube-style driver with a 9 kHz low-pass after it.",
     "Overdriven rock lead vocal.",
     merge(DRV("Tube", 12, 3), POST(lp=9000, lpSlope="12 dB/oct"))),
    ("Backing Vocal Blend", "Subtle", "Tape saturation at 60 % with a mirrored harmonic spread between the channels.",
     "Backing vocals sit wider and blend behind the lead.",
     merge(SAT("Tape", 4, mix=0.6), {"harmonicSpread": 0.4})),
    ("Whisper Enhancer", "Moderate", "Detail exciter above 3 kHz with extra drive on low-level passages.",
     "Whispers and quiet words become clearer.",
     merge(EXC("Detail", 0.3, dynamic=0.3), DYN(0.6, low=6))),
    ("Vocal Soft Top Saturation", "Subtle", "Tube saturation with a harshness-weighted budget and strict conflict management.",
     "Warmth without extra sibilance or edge.",
     merge(SAT("Tube", 6), ZHIA("Adaptive", -30, "Harshness", "Strict"))),
    ("Lo-Fi Vocal", "Strong", "8-bit reduction at 50 % after a 6 kHz low-pass.",
     "Gritty, digital lo-fi texture.",
     merge(DIST("Bit Reduction", 6, bits=6, mix=0.5), PRE(lp=6000))),
    ("Shouted Vocal", "Strong", "Pushed two-stage driver with stage compression.",
     "Intense, saturated shout.",
     merge(DRV("Push", 10, 2, compression=0.5))),
    ("Vocal Body", "Moderate", "Body exciter at 300 Hz with light transformer saturation.",
     "Thin vocals gain chest and warmth.",
     merge(EXC("Body", 0.3, focus=300), SAT("Transformer", 3))),
    ("Choir Side Sheen", "Subtle", "Mid/side: air excitation only on the side signal, plus harmonic spread.",
     "Wider, airier ensemble without changing the centre.",
     merge(MS(harmonicSpread=0.5), EXC("Air", 0.3, focus=8000, target="Right / Side"))),
    ("Mid Focus Vocal", "Moderate", "Mid/side: tube saturation only on the mid signal.",
     "Centre vocal gains density; reverb and width stay clean.",
     merge(MS(), SAT("Tube", 7, target="Left / Mid"))),
    ("Vocal Fuzz", "Extreme", "Foldback distortion at 50 % with a 7 kHz low-pass.",
     "Buzzing, broken-up vocal effect.",
     merge(DIST("Foldback", 18, mix=0.5), POST(lp=7000))),
    ("Adaptive Vocal Polish", "Moderate", "Tube saturation and presence excitation under an adaptive budget and conflict guard.",
     "Finished, present vocal that stays controlled as the performance changes.",
     merge(SAT("Tube", 6), EXC("Presence", 0.25), ZHIA("Adaptive", -26, "Presence", "Guard"))),
])

# ---------------------------------------------------------------------------------------------
#  DRUMS
# ---------------------------------------------------------------------------------------------
add("Drums", [
    ("Drum Bus Glue", "Subtle", "Tape saturation with balanced transient integrity.",
     "Cohesive kit with intact attacks.",
     merge(SAT("Tape", 6), TRANSIENT("Balanced", 0.5))),
    ("Drum Bus Crunch", "Moderate", "Two-stage crunch driver at 50 % mix.",
     "Grit and excitement on the whole kit.",
     merge(DRV("Crunch", 6, 2, mix=0.5))),
    ("Parallel Drum Smash", "Strong", "Hard clipping at 30 % mix with transient preservation.",
     "Huge sustain and density under clean hits.",
     merge(DIST("Hard Clip", 20, mix=0.3), TRANSIENT("Preserve", 0.8))),
    ("Kick Thump", "Moderate", "Low-end harmonics exciter focused at 80 Hz.",
     "Kick fundamental becomes audible on small speakers.",
     merge(EXC("Low-End Harmonics", 0.35, focus=80))),
    ("Kick Click", "Moderate", "Transient exciter focused at 4 kHz.",
     "More beater definition.",
     merge(EXC("Transient", 0.4, focus=4000))),
    ("Snare Crack", "Moderate", "Asymmetric saturation, punchy transients and a little detail excitation.",
     "Snappier, more aggressive snare.",
     merge(SAT("Asymmetric", 9), TRANSIENT("Punch", 0.5), EXC("Detail", 0.2))),
    ("Snare Fizz", "Strong", "Wavefolding above 200 Hz at 35 % mix.",
     "Buzzing, fizzy snare texture.",
     merge(DIST("Wavefold", 8, mix=0.35), PRE(hp=200, hpSlope="12 dB/oct"))),
    ("Room Destroyer", "Extreme", "Very hard clipping of the room above 150 Hz with destructive transient mode.",
     "Exploding, compressed room sound.",
     merge(DIST("Hard Clip", 30), {"globalDrive": 6}, TRANSIENT("Destroy", 0.8), PRE(hp=150))),
    ("Tape Drums", "Moderate", "Tape saturation with soft top and generated harmonics limited to 12 kHz.",
     "Warm, rounded vintage drum sound.",
     merge(SAT("Tape", 10, softness=0.6), {"hEqHighCut": 12000})),
    ("Punchy Transients", "Moderate", "Transistor-style saturation with punch-emphasising transient integrity.",
     "Harder-hitting drums.",
     merge(SAT("Transistor", 6), TRANSIENT("Punch", 0.8))),
    ("Overhead Sheen", "Subtle", "Air exciter at 12 kHz.",
     "Brighter, more open cymbals.",
     merge(EXC("Air", 0.2, focus=12000))),
    ("Hi-Hat Grit", "Moderate", "10-bit reduction at 30 % on the band above 3 kHz.",
     "Crunchy, digital hats.",
     merge(DIST("Bit Reduction", 0, bits=8, mix=0.4), PRE(hp=3000))),
    ("Breakbeat Crush", "Strong", "Sample-rate reduction to 12 kHz at 60 % mix.",
     "Sampler-style aliased break.",
     merge(DIST("Sample Rate Reduction", 3, rate=12000, mix=0.6))),
    ("808 Saturation", "Moderate", "Two bands at 150 Hz: tube saturation only in the low band.",
     "Thicker, more audible 808 while the top of the kit stays clean.",
     merge(SAT("Tube", 10), BANDS(2, [150], b2=dict(mods=[])))),
    ("Kick Drive", "Strong", "Heavy two-stage driver with the content below 40 Hz kept linear.",
     "Aggressive, distorted kick with a clean sub.",
     merge(DRV("Heavy", 8, 2), {"lowPreserve": 40})),
    ("Drum Transformer", "Subtle", "Transformer-inspired saturation.",
     "Low-mid weight and glue.",
     merge(SAT("Transformer", 8))),
    ("Snappy Console", "Subtle", "Console-inspired saturation with balanced transients.",
     "Polished, studio-console drum colour.",
     merge(SAT("Console", 5), TRANSIENT("Balanced", 0.4))),
    ("Trash Kit", "Extreme", "Extreme driver into an 8 kHz low-pass.",
     "Blown-out, trashy kit.",
     merge(DRV("Extreme", 14, 3), POST(lp=8000))),
    ("Multiband Drum Bus", "Moderate", "Three bands (150 Hz, 3 kHz) with more drive on the lows and less on the highs, tape saturation.",
     "Weighty low end, controlled cymbals.",
     merge(SAT("Tape", 8), BANDS(3, [150, 3000], b1=dict(drive=3), b3=dict(drive=-3)))),
    ("Toms Weight", "Moderate", "Body exciter at 150 Hz with soft saturation.",
     "Bigger, rounder toms.",
     merge(EXC("Body", 0.35, focus=150), SAT("Soft", 4))),
    ("Clap Spread", "Moderate", "Asymmetric saturation with a strong mirrored harmonic spread.",
     "Wider claps and percussion.",
     merge(SAT("Asymmetric", 8), {"harmonicSpread": 0.6})),
    ("Drum Bus Budget", "Moderate", "Warm driver under an adaptive harmonic budget and conflict guard.",
     "Consistent drive across quiet and loud sections.",
     merge(DRV("Warm", 8, 2), ZHIA("Adaptive", -22, "Flat", "Guard"))),
    ("Lo-Fi Drum Loop", "Strong", "Sample-rate reduction to 11 kHz after a 7 kHz low-pass, then tape saturation.",
     "Dusty, sampled loop character.",
     merge(DIST("Sample Rate Reduction", 0, rate=11025), SAT("Tape", 8), PRE(lp=7000))),
    ("Industrial Kick", "Extreme", "Feedback distortion with a 2 kHz feedback tone.",
     "Metallic, ringing distortion.",
     merge(DIST("Feedback", 18, feedback=0.6, fbTone=2000))),
    ("Snare Body", "Subtle", "Body exciter at 220 Hz.",
     "Fuller snare shell tone.",
     merge(EXC("Body", 0.25, focus=220))),
    ("Ghost Note Lift", "Moderate", "Soft saturation with low-level drive and less drive on attacks.",
     "Ghost notes and room detail come up; hits stay clean.",
     merge(SAT("Soft", 4), DYN(0.8, attack=-3, low=6))),
])

# ---------------------------------------------------------------------------------------------
#  BASS
# ---------------------------------------------------------------------------------------------
add("Bass", [
    ("Bass Warmth", "Subtle", "Tube saturation at low drive.",
     "Rounder, warmer bass.",
     merge(SAT("Tube", 5))),
    ("Bass Growl", "Moderate", "Two-stage crunch driver; content below 100 Hz kept linear.",
     "Growl in the mids with a clean sub.",
     merge(DRV("Crunch", 8, 2), {"lowPreserve": 100})),
    ("Clean Sub Dirty Top", "Strong", "Two bands at 150 Hz: hard clipping only above the crossover.",
     "Distorted bass texture over an untouched sub.",
     merge(DIST("Hard Clip", 16), BANDS(2, [150], b1=dict(mods=[])))),
    ("Bass Presence", "Moderate", "Low-end harmonics exciter focused at 90 Hz.",
     "Bass line audible on small speakers.",
     merge(EXC("Low-End Harmonics", 0.35, focus=90))),
    ("Fuzz Bass", "Strong", "Foldback distortion at 60 % with the sub below 80 Hz kept linear.",
     "Fuzzy, buzzing bass.",
     merge(DIST("Foldback", 14, mix=0.6), {"lowPreserve": 80})),
    ("Tape Bass", "Subtle", "Tape saturation.",
     "Smooth, compressed bass.",
     merge(SAT("Tape", 7))),
    ("Amp Bass Drive", "Moderate", "Tube-style driver with output-stage load and a low-end lift.",
     "Amp-like overdrive.",
     merge(DRV("Tube", 9, 2, load=0.7, low=2))),
    ("Synth Bass Bite", "Moderate", "Asymmetric clipping at 50 % mix.",
     "Bite and edge on synth bass.",
     merge(DIST("Asymmetric Clip", 10, mix=0.5))),
    ("Reese Grit", "Strong", "Wavefolding at 40 % with a harmonic spread between the channels.",
     "Gritty, moving reese texture.",
     merge(DIST("Wavefold", 10, mix=0.4), {"harmonicSpread": 0.3})),
    ("Octave Up Bass", "Moderate", "Full-wave rectification at 30 % mix (adds the octave).",
     "Octave-up layer on the bass.",
     merge(DIST("Full-Wave Rectification", 6, mix=0.3))),
    ("Bass Transformer", "Subtle", "Transformer-inspired saturation.",
     "Dense low mids.",
     merge(SAT("Transformer", 10))),
    ("Bass DI Console", "Subtle", "Console-inspired saturation.",
     "Polished DI bass.",
     merge(SAT("Console", 6))),
    ("Pick Attack", "Moderate", "Punchy transient integrity plus a transient exciter at 2.5 kHz.",
     "Clearer pick attack.",
     merge(TRANSIENT("Punch", 0.6), EXC("Transient", 0.3, focus=2500))),
    ("Sub Harmonics", "Moderate", "Low-end harmonics exciter focused at 60 Hz.",
     "Sub content made audible through its harmonics.",
     merge(EXC("Low-End Harmonics", 0.5, focus=60))),
    ("Distorted Synth Bass", "Strong", "Heavy three-stage driver; content below 120 Hz kept linear.",
     "Aggressive distorted synth bass with a clean sub.",
     merge(DRV("Heavy", 10, 3), {"lowPreserve": 120})),
    ("Bass Rectifier", "Strong", "Half-wave rectification at 40 % mix.",
     "Hollow, octave-rich bass.",
     merge(DIST("Half-Wave Rectification", 8, mix=0.4))),
    ("Smooth Bass Saturation", "Subtle", "Soft saturation.",
     "Gentle density.",
     merge(SAT("Soft", 6))),
    ("808 Distortion", "Strong", "Tube-inspired distortion with a 6 kHz low-pass.",
     "Distorted, aggressive 808.",
     merge(DIST("Tube-Inspired", 18), POST(lp=6000))),
    ("Bass Multiband Drive", "Moderate", "Three bands (100 Hz, 800 Hz): crunch drive above 100 Hz only.",
     "Driven mids and highs, clean lows.",
     merge(DRV("Crunch", 8, 2), BANDS(3, [100, 800], b1=dict(mods=[])))),
    ("Dub Bass", "Moderate", "Soft tape saturation into a 4 kHz low-pass.",
     "Round, dark dub bass.",
     merge(SAT("Tape", 9, softness=0.8), POST(lp=4000, lpSlope="12 dB/oct"))),
    ("Bass Second Harmonic", "Moderate", "Chebyshev targeting of the 2nd harmonic only.",
     "Warmth from a single even harmonic.",
     merge(DIST("Chebyshev", 0, h2=0.3, h3=0.0, h4=0.0, h5=0.0, h6=0.0))),
    ("Bass Odd Harmonics", "Moderate", "Chebyshev targeting of the 3rd and 5th harmonics.",
     "Hollow, reedy bass tone.",
     merge(DIST("Chebyshev", 0, h2=0.0, h3=0.25, h4=0.0, h5=0.08, h6=0.0))),
    ("Bit Bass", "Strong", "6-bit reduction at 50 %; sub below 60 Hz kept linear.",
     "Digital, crunchy bass.",
     merge(DIST("Bit Reduction", 0, bits=6, mix=0.5), {"lowPreserve": 60})),
    ("Bass Budgeted Drive", "Moderate", "Push driver under a conservative low-end-weighted budget.",
     "Drive that never muddies the low end.",
     merge(DRV("Push", 10, 2), ZHIA("Conservative", -24, "Low End"))),
    ("Muted Bass Thump", "Subtle", "Body exciter at 120 Hz with light tube saturation.",
     "Thumpy, muted bass.",
     merge(EXC("Body", 0.25, focus=120), SAT("Tube", 3))),
    ("Bass Grind", "Extreme", "Four-stage extreme driver with a linear sub and a 5 kHz low-pass.",
     "Grinding, saturated bass.",
     merge(DRV("Extreme", 12, 4), {"lowPreserve": 100}, POST(lp=5000))),
])

# ---------------------------------------------------------------------------------------------
#  GUITARS
# ---------------------------------------------------------------------------------------------
add("Guitars", [
    ("Clean Edge", "Subtle", "Single-stage clean driver.",
     "Clean tone with a touch of edge.",
     merge(DRV("Clean", 6, 1))),
    ("Warm Crunch", "Moderate", "Two-stage warm driver.",
     "Warm, slightly broken-up rhythm tone.",
     merge(DRV("Warm", 10, 2))),
    ("Classic Crunch", "Moderate", "Two-stage crunch driver with a presence lift.",
     "Classic rock crunch.",
     merge(DRV("Crunch", 12, 2, presence=2))),
    ("Tube Breakup", "Moderate", "Tube-style driver with a little supply sag.",
     "Touch-sensitive breakup.",
     merge(DRV("Tube", 12, 2, sag=0.3))),
    ("Solid State Drive", "Moderate", "Solid-state voicing.",
     "Tight, focused drive.",
     merge(DRV("Solid State", 12, 2))),
    ("Pushed Amp", "Strong", "Three-stage push driver.",
     "Saturated, singing lead tone.",
     merge(DRV("Push", 16, 3))),
    ("Heavy Rhythm", "Strong", "Heavy three-stage driver between a 100 Hz high-pass and an 8 kHz low-pass.",
     "Tight high-gain rhythm.",
     merge(DRV("Heavy", 18, 3), PRE(hp=100), POST(lp=8000))),
    ("Extreme Lead", "Extreme", "Four-stage extreme driver with a 7 kHz low-pass.",
     "Maximum sustain lead.",
     merge(DRV("Extreme", 22, 4), POST(lp=7000))),
    ("Fuzz Pedal", "Strong", "Asymmetric clipping at high drive.",
     "Thick, fuzzy tone.",
     merge(DIST("Asymmetric Clip", 24))),
    ("Octave Fuzz", "Extreme", "Full-wave rectification at high drive.",
     "Octave-up fuzz.",
     merge(DIST("Full-Wave Rectification", 18))),
    ("Acoustic Sparkle", "Subtle", "Air exciter focused near 4.8 kHz with drive (measured on real recordings: about +2 dB above 9 kHz).",
     "Brighter strings.",
     merge(EXC("Air", 0.6, focus=4800, drive=9, saturation=0.8))),
    ("Acoustic Body", "Subtle", "Body exciter at 200 Hz with light tape saturation.",
     "Fuller acoustic guitar.",
     merge(EXC("Body", 0.25, focus=200), SAT("Tape", 3))),
    ("Jangle", "Moderate", "Detail exciter with a clean driver.",
     "Chiming clean guitars.",
     merge(EXC("Detail", 0.3), DRV("Clean", 4, 1))),
    ("Sag Blues", "Moderate", "Tube-style driver with heavy sag and stage compression.",
     "Spongy, compressed blues tone.",
     merge(DRV("Tube", 14, 2, sag=0.7, compression=0.4))),
    ("Transformer Rhythm", "Moderate", "Warm driver into transformer saturation.",
     "Dense, weighty rhythm.",
     merge(DRV("Warm", 6, 2), SAT("Transformer", 12))),
    ("Lo-Fi Guitar", "Strong", "9-bit reduction into a 5 kHz low-pass.",
     "Lo-fi, digital guitar.",
     merge(DIST("Bit Reduction", 0, bits=7), POST(lp=5000))),
    ("Ring Mod Guitar", "Extreme", "Ring modulation at 440 Hz, 80 % depth.",
     "Bell-like, inharmonic tone.",
     merge(DIST("Ring Modulation", 0, ring=440, shape=0.8))),
    ("Wavefold Lead", "Strong", "Wavefolding.",
     "Synth-like folded lead.",
     merge(DIST("Wavefold", 12))),
    ("Stereo Wide Crunch", "Moderate", "Crunch driver with harmonic spread and a drive offset between the channels.",
     "Wider stereo rhythm from a mono part.",
     merge(DRV("Crunch", 10, 2), {"harmonicSpread": 0.6, "channelOffset": 1.5})),
    ("Dual Lane Rhythm", "Strong", "Split routing: driver on lane A, hard clipping on lane B, balanced 50/50.",
     "Two distortion characters layered.",
     merge(DRV("Crunch", 12, 2), DIST("Hard Clip", 14), {"topology": "Split", "laneBalance": 0.5}),
     dict(lanes={"Distortion": 1, "Driver": 0, "Exciter": 1, "Saturator": 1})),
    ("Clean Plus Dirty", "Moderate", "Parallel routing: soft saturation and a crunch driver side by side.",
     "Clean body plus distorted edge.",
     merge(SAT("Soft", 3), DRV("Crunch", 14, 2), {"topology": "Parallel"})),
    ("Tight Metal", "Strong", "Steep 120 Hz high-pass before a heavy driver.",
     "Tight low end for fast riffs.",
     merge(DRV("Heavy", 16, 3), PRE(hp=120))),
    ("Feedback Drone", "Extreme", "Feedback distortion with high feedback.",
     "Sustaining, howling drone.",
     merge(DIST("Feedback", 16, feedback=0.85))),
    ("Multiband Guitar Drive", "Moderate", "Three bands (250 Hz, 2.5 kHz) with less drive on the lows.",
     "Crunch without flub.",
     merge(DRV("Crunch", 10, 2), BANDS(3, [250, 2500], b1=dict(drive=-6)))),
    ("Slide Sustain", "Moderate", "Tube driver with compression and more drive on sustained notes.",
     "Long, singing sustain.",
     merge(DRV("Tube", 14, 2, compression=0.6), DYN(0.6, sustain=4))),
    ("Glassy Clean", "Subtle", "Soft saturation with a presence exciter.",
     "Glassy, polished clean tone.",
     merge(SAT("Soft", 3), EXC("Presence", 0.2))),
])

# ---------------------------------------------------------------------------------------------
#  SYNTHS
# ---------------------------------------------------------------------------------------------
add("Synths", [
    ("Analog Warmth", "Subtle", "Tube saturation.", "Warmer, less sterile synth.", merge(SAT("Tube", 5))),
    ("Pad Sheen", "Subtle", "Air exciter.", "Shimmering pad top.", merge(EXC("Air", 0.25))),
    ("Lead Bite", "Moderate", "Asymmetric clipping at 60 %.", "Lead cuts through.", merge(DIST("Asymmetric Clip", 10, mix=0.6))),
    ("Wavefolder", "Strong", "Wavefolding.", "West-coast style folded harmonics.", merge(DIST("Wavefold", 14))),
    ("Sine Shaper Lead", "Moderate", "Sine shaper.", "Smooth, bell-like overtones.", merge(DIST("Sine Shaper", 8))),
    ("Bitcrushed Pluck", "Strong", "6-bit reduction.", "Crunchy digital plucks.", merge(DIST("Bit Reduction", 0, bits=6))),
    ("Downsampled Lead", "Strong", "Sample-rate reduction to 8 kHz.", "Aliased, vintage-sampler lead.",
     merge(DIST("Sample Rate Reduction", 0, rate=8000))),
    ("FM Grit", "Strong", "Signal-driven delay modulation (frequency modulation).", "Gritty, metallic movement.",
     merge(DIST("Frequency Modulation", 6, shape=0.6))),
    ("Ring Bell", "Strong", "Ring modulation at 700 Hz.", "Bell-like inharmonic tones.",
     merge(DIST("Ring Modulation", 0, ring=700, shape=0.7))),
    ("Tape Pad", "Subtle", "Tape saturation.", "Softer, glued pad.", merge(SAT("Tape", 6))),
    ("Wide Harmonics", "Moderate", "Asymmetric saturation with a strong mirrored harmonic spread.", "Wider stereo synth.",
     merge(SAT("Asymmetric", 6), {"harmonicSpread": 0.8})),
    ("Supersaw Glue", "Subtle", "Console saturation under an adaptive budget.", "Cohesive supersaw stack.",
     merge(SAT("Console", 5), ZHIA("Adaptive", -30))),
    ("Acid Squelch", "Strong", "Two-stage crunch driver with a presence lift.", "Squelchy acid line.",
     merge(DRV("Crunch", 14, 2, presence=4))),
    ("Polynomial Warmth", "Subtle", "Polynomial curve (2nd and 3rd harmonic).", "Subtle analogue warmth.",
     merge(DIST("Polynomial", 4, shape=0.6))),
    ("Chebyshev Organ", "Moderate", "Chebyshev targeting of H2-H6 with decreasing levels.", "Organ-like harmonic series.",
     merge(DIST("Chebyshev", 0, h2=0.2, h3=0.15, h4=0.1, h5=0.05, h6=0.03))),
    ("Arp Crunch", "Moderate", "Transistor saturation with punchy transients.", "Snappy arpeggios.",
     merge(SAT("Transistor", 9), TRANSIENT("Punch", 0.5))),
    ("Sub Synth Harmonics", "Moderate", "Low-end harmonics exciter.", "Audible sub bass on small speakers.",
     merge(EXC("Low-End Harmonics", 0.35))),
    ("Pad Movement", "Moderate", "Tube saturation with less drive on attacks and more on sustain.", "Swelling, evolving pad.",
     merge(SAT("Tube", 8), DYN(0.7, attack=-4, sustain=4))),
    ("Digital Destroy", "Extreme", "4-bit quantisation.", "Harsh digital destruction.", merge(DIST("Quantization", 6, bits=4))),
    ("Feedback Lead", "Strong", "Feedback distortion.", "Resonant, screaming lead.", merge(DIST("Feedback", 10, feedback=0.5))),
    ("Multi-Stage Lead", "Strong", "Three cascaded stages with interstage filtering.", "Thick, saturated lead.",
     merge(DIST("Multi-Stage", 18))),
    ("Side Shimmer", "Moderate", "Mid/side: air excitation on the side signal only.", "Airy width, solid centre.",
     merge(MS(), EXC("Air", 0.35, focus=8000, target="Right / Side"))),
    ("Bright Pluck", "Moderate", "Detail exciter.", "Sharper, brighter plucks.", merge(EXC("Detail", 0.35))),
    ("Spectral Edge", "Moderate", "Spectral distortion type.", "Edgy, upper-mid harmonics.", merge(DIST("Spectral", 10))),
    ("Dynamic Lead Drive", "Moderate", "Envelope-dependent drive.", "Drive follows the playing.",
     merge(DIST("Dynamic", 12, dynamics=0.6))),
    ("Synth Bus Polish", "Subtle", "Tape saturation and a light presence exciter under an adaptive budget.", "Polished synth group.",
     merge(SAT("Tape", 5), EXC("Presence", 0.15), ZHIA("Adaptive", -28))),
])

# ---------------------------------------------------------------------------------------------
#  PIANO & KEYS
# ---------------------------------------------------------------------------------------------
add("Piano & Keys", [
    ("Piano Warmth", "Subtle", "Tube saturation.", "Warmer piano.", merge(SAT("Tube", 4))),
    ("Piano Air", "Subtle", "Air exciter focused near 4.8 kHz with drive (measured on real recordings: about +2 dB above 9 kHz).",
     "More open top end.", merge(EXC("Air", 0.5, focus=4800, drive=9, saturation=0.8))),
    ("Felt Piano Body", "Subtle", "Body exciter and tape saturation into a 9 kHz low-pass.", "Soft, intimate felt piano.",
     merge(EXC("Body", 0.2), SAT("Tape", 3), POST(lp=9000, lpSlope="12 dB/oct"))),
    ("EP Bark", "Moderate", "Warm driver with more drive on attacks.", "Electric piano barks when played hard.",
     merge(DRV("Warm", 10, 2), DYN(0.6, attack=4))),
    ("Electric Piano Drive", "Moderate", "Tube-style driver.", "Driven electric piano.", merge(DRV("Tube", 10, 2))),
    ("Organ Overdrive", "Strong", "Two-stage push driver.", "Overdriven organ.", merge(DRV("Push", 14, 2))),
    ("Organ Crunch", "Moderate", "Crunch driver.", "Gritty organ.", merge(DRV("Crunch", 10, 2))),
    ("Lo-Fi Keys", "Strong", "10-bit reduction and tape saturation into a 6 kHz low-pass.", "Dusty lo-fi keys.",
     merge(DIST("Bit Reduction", 0, bits=10), SAT("Tape", 8), POST(lp=6000))),
    ("Clav Bite", "Moderate", "Asymmetric saturation with a detail exciter.", "Funky, biting clavinet.",
     merge(SAT("Asymmetric", 8), EXC("Detail", 0.25))),
    ("Upright Tape", "Subtle", "Soft tape saturation.", "Vintage upright piano colour.", merge(SAT("Tape", 6, softness=0.7))),
    ("Bright Pop Piano", "Moderate", "Presence exciter with console saturation.", "Bright, forward pop piano.",
     merge(EXC("Presence", 0.3), SAT("Console", 4))),
    ("Piano Console", "Subtle", "Console saturation.", "Polished studio piano.", merge(SAT("Console", 5))),
    ("Toy Piano", "Strong", "Sample-rate reduction to 9 kHz at 60 %.", "Small, toy-like piano.",
     merge(DIST("Sample Rate Reduction", 0, rate=9000, mix=0.6))),
    ("Piano Transformer", "Subtle", "Transformer saturation.", "Dense low register.", merge(SAT("Transformer", 7))),
    ("Wurly Growl", "Moderate", "Solid-state driver with more drive on attacks.", "Growling reed piano.",
     merge(DRV("Solid State", 10, 2), DYN(0.6, attack=5))),
    ("Rhodes Bell", "Subtle", "Detail exciter with soft saturation.", "Bell-like tines.", merge(EXC("Detail", 0.2), SAT("Soft", 3))),
    ("Distorted Keys", "Strong", "Tube-inspired distortion.", "Heavily distorted keys.", merge(DIST("Tube-Inspired", 16))),
    ("Keys Stereo Spread", "Moderate", "Tube saturation with harmonic spread.", "Wider keys.",
     merge(SAT("Tube", 6), {"harmonicSpread": 0.6})),
    ("Soft Keys Lift", "Moderate", "Soft saturation with more drive on quiet passages.", "Quiet playing gains presence.",
     merge(SAT("Soft", 4), DYN(0.7, low=6))),
    ("Harpsichord Edge", "Moderate", "Transient exciter.", "Crisper plucked attacks.", merge(EXC("Transient", 0.4))),
    ("Mellow Low Keys", "Subtle", "Two bands at 300 Hz: tube saturation in the low band only.", "Warm low register, untouched top.",
     merge(SAT("Tube", 6), BANDS(2, [300], b2=dict(mods=[])))),
    ("Grand Clarity", "Subtle", "Presence exciter under an adaptive presence-weighted budget.", "Clear grand piano.",
     merge(EXC("Presence", 0.3), ZHIA("Adaptive", -32, "Presence"))),
    ("Broken Keys", "Extreme", "Wavefolding into a 6 kHz low-pass.", "Broken, glitchy keys.",
     merge(DIST("Wavefold", 16), POST(lp=6000))),
    ("Synth Keys Hybrid", "Moderate", "Sine shaper at 50 %.", "Synth-like overtones on keys.",
     merge(DIST("Sine Shaper", 6, mix=0.5))),
    ("Organ Hot Preamp", "Strong", "Three-stage tube-style driver.", "Saturated organ preamp.", merge(DRV("Tube", 16, 3))),
    ("Piano Odd Harmonics", "Moderate", "Chebyshev targeting of the 3rd and 5th harmonics.", "Hollow, woody piano.",
     merge(DIST("Chebyshev", 0, h2=0.0, h3=0.12, h4=0.0, h5=0.04, h6=0.0))),
])

# ---------------------------------------------------------------------------------------------
#  MIX BUS
# ---------------------------------------------------------------------------------------------
add("Mix Bus", [
    ("Mix Glue Tape", "Subtle", "Tape saturation under an adaptive budget.", "Glued, cohesive mix.",
     merge(SAT("Tape", 4), ZHIA("Adaptive", -32))),
    ("Console Summing", "Subtle", "Console saturation.", "Console-style summing colour.", merge(SAT("Console", 4))),
    ("Transformer Bus", "Subtle", "Transformer saturation.", "Weight in the low mids.", merge(SAT("Transformer", 6))),
    ("Bus Warmth", "Subtle", "Tube saturation.", "Warmer mix.", merge(SAT("Tube", 3))),
    ("Bus Presence", "Subtle", "Presence exciter.", "More forward mix.", merge(EXC("Presence", 0.15))),
    ("Bus Air", "Subtle", "Air exciter.", "Open top end.", merge(EXC("Air", 0.15))),
    ("Low-End Glue", "Moderate", "Two bands at 200 Hz: tape saturation in the low band only.", "Tighter, denser low end.",
     merge(SAT("Tape", 6), BANDS(2, [200], b2=dict(mods=[])))),
    ("Parallel Bus Drive", "Moderate", "Warm driver at 30 % mix.", "Energy and grit under the mix.",
     merge(DRV("Warm", 8, 2, mix=0.3))),
    ("Mix Punch", "Moderate", "Punchy transients with transistor saturation.", "Punchier mix.",
     merge(TRANSIENT("Punch", 0.4), SAT("Transistor", 4))),
    ("Bus Width", "Moderate", "Mid/side: tube saturation on the side only, with harmonic spread.", "Wider mix.",
     merge(MS(harmonicSpread=0.3), SAT("Tube", 6, target="Right / Side"))),
    ("Mono Low Saturation", "Moderate", "Mid/side and two bands at 150 Hz: saturation of the mid low end only.", "Solid mono low end.",
     merge(MS(), SAT("Tape", 6, target="Left / Mid"), BANDS(2, [150], b2=dict(mods=[])))),
    ("Bus Harshness Guard", "Subtle", "Tube saturation with strict conflict management and a harshness-weighted budget.",
     "Warmth without extra harshness.",
     merge(SAT("Tube", 5), ZHIA("Adaptive", -28, "Harshness", "Strict"))),
    ("Tape Bus Clean", "Subtle", "Tape saturation without a noise floor.", "Clean tape colour.", merge(SAT("Tape", 5))),
    ("Tape Bus Noise Floor", "Subtle", "Tape saturation with a deterministic noise floor at -78 dB.", "Tape colour with a faint noise bed.",
     merge(SAT("Tape", 5, noise=-78))),
    ("Multiband Bus Saturation", "Moderate", "Four bands (120 Hz, 800 Hz, 5 kHz) with less drive on the top band.",
     "Balanced saturation across the spectrum.",
     merge(SAT("Tape", 6), BANDS(4, [120, 800, 5000], b4=dict(drive=-3)))),
    ("Beat Bus", "Moderate", "Warm driver plus a low-end harmonics exciter.", "Weighty beat bus.",
     merge(DRV("Warm", 6, 2), EXC("Low-End Harmonics", 0.15))),
    ("Pop Mix Sheen", "Moderate", "Console saturation and an air exciter.", "Polished, bright pop mix.",
     merge(SAT("Console", 4), EXC("Air", 0.2))),
    ("Rock Mix Crunch", "Moderate", "Crunch driver at 25 % mix.", "Rock mix with bite.", merge(DRV("Crunch", 5, 2, mix=0.25))),
    ("Hip-Hop Bus Weight", "Moderate", "Low-end harmonics exciter with tube saturation.", "Heavy, warm low end.",
     merge(EXC("Low-End Harmonics", 0.25), SAT("Tube", 4))),
    ("Lo-Fi Bus", "Strong", "Tape saturation plus sample-rate reduction at 30 % into a 9 kHz low-pass.", "Lo-fi mix character.",
     merge(SAT("Tape", 10), DIST("Sample Rate Reduction", 0, rate=16000, mix=0.3), POST(lp=9000))),
    ("Bus Soft Clip", "Moderate", "Soft clipping with the soft output ceiling at -0.3 dB.", "Controlled peaks, denser mix.",
     merge(DIST("Soft Clip", 4), {"ceilingOn": True, "ceiling": -0.3})),
    ("Bus Even Harmonics", "Subtle", "Harmonic saturation balanced towards even harmonics.", "Warm, smooth colour.",
     merge(SAT("Harmonic", 4, balance=0.6))),
    ("Bus Odd Harmonics", "Subtle", "Harmonic saturation balanced towards odd harmonics.", "Edgier, more present colour.",
     merge(SAT("Harmonic", 4, balance=-0.6))),
    ("Dynamic Bus Saturation", "Moderate", "Dynamic saturation that responds to level.", "Saturation follows the arrangement.",
     merge(SAT("Dynamic", 6, dynamic=0.5))),
    ("Vocal Subgroup", "Subtle", "Tube saturation with a light vocal-clarity exciter.", "Cohesive vocal group.",
     merge(SAT("Tube", 4), EXC("Vocal Clarity", 0.15))),
    ("Guitar Subgroup", "Moderate", "Warm driver with harmonic spread.", "Wider, denser guitar group.",
     merge(DRV("Warm", 6, 2), {"harmonicSpread": 0.3})),
])

# ---------------------------------------------------------------------------------------------
#  MASTERING
# ---------------------------------------------------------------------------------------------
add("Mastering", [
    ("Master Tape Subtle", "Subtle", "Tape saturation under a conservative budget.", "Gentle tape density.",
     merge(SAT("Tape", 3), ZHIA("Conservative", -34))),
    ("Master Console", "Subtle", "Console saturation.", "Console colour.", merge(SAT("Console", 3))),
    ("Master Transformer", "Subtle", "Transformer saturation.", "Low-mid weight.", merge(SAT("Transformer", 4))),
    ("Master Tube Sheen", "Subtle", "Tube saturation with a light air exciter.", "Warm and open.",
     merge(SAT("Tube", 2.5), EXC("Air", 0.1))),
    ("Master Air", "Subtle", "Mastering exciter.", "Open, detailed top.", merge(EXC("Mastering", 0.15))),
    ("Master Presence", "Subtle", "Presence exciter under a harshness-weighted budget.", "Forward without harshness.",
     merge(EXC("Presence", 0.12), ZHIA("Adaptive", -36, "Harshness"))),
    ("Master Low-End Density", "Subtle", "Two bands at 120 Hz: tape saturation in the low band only.", "Denser low end.",
     merge(SAT("Tape", 4), BANDS(2, [120], b2=dict(mods=[])))),
    ("Master Side Air", "Subtle", "Mid/side: mastering exciter on the side signal only.", "Wider, airier master.",
     merge(MS(), EXC("Mastering", 0.15, target="Right / Side"))),
    ("Master Soft Clip", "Moderate", "Soft clipping 1 dB below full scale, before a limiter.", "Peaks rounded before limiting.",
     merge(DIST("Soft Clip", 3, threshold=-1))),
    ("Master Knee Clip", "Moderate", "Symmetric clipping with a wide knee.", "Transparent peak shaving.",
     merge(DIST("Symmetric Clip", 2, knee=0.8))),
    ("Master Even Glow", "Subtle", "Harmonic saturation balanced towards even harmonics.", "Gentle glow.",
     merge(SAT("Harmonic", 3, balance=0.5))),
    ("Master Multiband Glue", "Subtle", "Three bands (150 Hz, 4 kHz) of tape saturation.", "Even saturation across the spectrum.",
     merge(SAT("Tape", 3), BANDS(3, [150, 4000]))),
    ("Master Harshness Control", "Subtle", "Tube saturation with strict conflict management and a conservative harshness budget.",
     "Warmth with controlled upper mids.",
     merge(SAT("Tube", 3), ZHIA("Conservative", -36, "Harshness", "Strict"))),
    ("Master Loudness Prep", "Moderate", "Soft clipping and tape saturation with balanced transients.", "Denser master before limiting.",
     merge(DIST("Soft Clip", 4), SAT("Tape", 3), TRANSIENT("Balanced", 0.4))),
    ("Master Vinyl Warmth", "Subtle", "Tape saturation with a gentle 12 kHz shelf cut.", "Softer, warmer master.",
     merge(SAT("Tape", 4), POST(hs=12000, hsGain=-1.5))),
    ("Master Analog Chain", "Subtle", "Clean driver into transformer saturation.", "Analogue-chain colour.",
     merge(DRV("Clean", 2, 1), SAT("Transformer", 3))),
    ("Master Low Preserve", "Subtle", "Tube saturation with the content below 60 Hz kept linear.", "Warmth with an untouched sub.",
     merge(SAT("Tube", 4), {"lowPreserve": 60})),
    ("Master Punch", "Moderate", "Punchy transients with transistor saturation.", "Punchier master.",
     merge(TRANSIENT("Punch", 0.3), SAT("Transistor", 3))),
    ("Master Clarity", "Subtle", "Detail exciter under an adaptive budget.", "Clearer detail.",
     merge(EXC("Detail", 0.1), ZHIA("Adaptive", -34))),
    ("Master Gentle Width", "Subtle", "Tape saturation with a light harmonic spread.", "Slightly wider image.",
     merge(SAT("Tape", 3), {"harmonicSpread": 0.25})),
    ("Master Dynamic Saturation", "Subtle", "Dynamic saturation with less saturation on loud passages.", "Density on quieter sections.",
     merge(SAT("Dynamic", 3, dynamic=-0.4))),
    ("Master Budget Guard", "Subtle", "Tube saturation and air excitation under a conservative budget.", "Safe, controlled colour.",
     merge(SAT("Tube", 4), EXC("Air", 0.1), ZHIA("Conservative", -38))),
    ("Master Bass Harmonics", "Subtle", "Low-end harmonics exciter.", "Bass translates to small speakers.",
     merge(EXC("Low-End Harmonics", 0.1))),
    ("Master Tape Bright", "Subtle", "Tape saturation with a 10 kHz shelf lift.", "Bright tape colour.",
     merge(SAT("Tape", 3), POST(hs=10000, hsGain=1))),
    ("Master Soft Ceiling", "Moderate", "Soft saturation with the soft output ceiling at -1 dB.", "Gentle peak control.",
     merge(SAT("Soft", 2), {"ceilingOn": True, "ceiling": -1.0})),
    ("Master Subtle Density", "Subtle", "Soft saturation at minimal drive.", "Barely audible density.",
     merge(SAT("Soft", 2))),
])

# ---------------------------------------------------------------------------------------------
#  CREATIVE
# ---------------------------------------------------------------------------------------------
add("Creative", [
    ("Bitcrusher 8-Bit", "Strong", "8-bit reduction.", "Classic 8-bit crunch.", merge(DIST("Bit Reduction", 0, bits=8))),
    ("Bitcrusher 4-Bit", "Extreme", "4-bit reduction.", "Brutal digital noise.", merge(DIST("Bit Reduction", 0, bits=4))),
    ("Sample Rate Crusher", "Strong", "Sample-rate reduction to 6 kHz.", "Heavy aliasing.",
     merge(DIST("Sample Rate Reduction", 0, rate=6000))),
    ("Radio Transmission", "Strong", "Band-limited (500 Hz - 3 kHz) soft clipping into diode saturation.", "Distant radio.",
     merge(DIST("Soft Clip", 12), SAT("Diode", 10), PRE(hp=500, lp=3000))),
    ("Broken Speaker", "Extreme", "Rectification of a 300 Hz - 4 kHz band.", "Blown, rattling speaker.",
     merge(DIST("Rectifier", 20), PRE(hp=300, lp=4000))),
    ("Wavefold Madness", "Extreme", "Extreme wavefolding.", "Chaotic folded harmonics.", merge(DIST("Wavefold", 24))),
    ("Ring Mod Robot", "Extreme", "Ring modulation at 120 Hz, full depth.", "Robotic voice effect.",
     merge(DIST("Ring Modulation", 0, ring=120, shape=1.0))),
    ("Metallic Ring", "Strong", "Ring modulation at 1.3 kHz, 60 % depth.", "Metallic shimmer.",
     merge(DIST("Ring Modulation", 0, ring=1300, shape=0.6))),
    ("FM Warble", "Strong", "Deep signal-driven delay modulation.", "Warbling, unstable pitch texture.",
     merge(DIST("Frequency Modulation", 6, shape=0.9))),
    ("Feedback Scream", "Extreme", "Feedback distortion near the stability limit with a bright feedback tone.", "Screaming feedback.",
     merge(DIST("Feedback", 20, feedback=0.9, fbTone=4000))),
    ("Destroyed Drums", "Extreme", "Destructive transient mode with very hard clipping.", "Obliterated transients.",
     merge(DIST("Hard Clip", 30), TRANSIENT("Destroy", 1.0))),
    ("Harmonics Doubled", "Strong", "Tube saturation with the generated components scaled by 200 %.", "Exaggerated harmonic content.",
     merge(SAT("Tube", 10), {"harmonics": 2.0})),
    ("Octaver", "Strong", "Full-wave rectification at 50 %.", "Octave-up effect.",
     merge(DIST("Full-Wave Rectification", 10, mix=0.5))),
    ("Swelling Fuzz", "Strong", "Envelope-dependent distortion with more drive on sustained parts.", "Fuzz that swells after each attack.",
     merge(DIST("Dynamic", 24, dynamics=1.0), DYN(0.8, attack=-6, sustain=6))),
    ("Telephone Glitch", "Extreme", "Sample-rate reduction to 4 kHz of a telephone band.", "Glitchy phone line.",
     merge(DIST("Sample Rate Reduction", 0, rate=4000), PRE(hp=400, lp=3400))),
    ("Underwater", "Strong", "Sine shaper into a steep 800 Hz low-pass.", "Muffled, submerged sound.",
     merge(DIST("Sine Shaper", 6), POST(lp=800))),
    ("Crushed Stereo", "Strong", "6-bit reduction with maximum harmonic spread and channel drive offset.", "Wide, unstable crush.",
     merge(DIST("Bit Reduction", 0, bits=6), {"harmonicSpread": 1.0, "channelOffset": 4})),
    ("Split Fuzz Fold", "Extreme", "Split routing: foldback on lane A, extreme driver on lane B.", "Two extreme characters layered.",
     merge(DIST("Foldback", 16), DRV("Extreme", 14, 3), {"topology": "Split", "laneBalance": 0.5}),
     dict(lanes={"Distortion": 0, "Driver": 1, "Exciter": 1, "Saturator": 1})),
    ("Parallel Chaos", "Extreme", "Parallel routing of all four engines at high drive.", "Dense, chaotic wall of harmonics.",
     merge(DIST("Wavefold", 14), DRV("Heavy", 14, 3), EXC("Detail", 0.5), SAT("Diode", 14), {"topology": "Parallel"})),
    ("Multiband Mangle", "Extreme", "Four bands of wavefolding with drive rising towards the top band.", "Frequency-dependent destruction.",
     merge(DIST("Wavefold", 10), BANDS(4, [200, 1000, 4000], b1=dict(drive=-12), b3=dict(drive=6), b4=dict(drive=12)))),
    ("Quantized Glitch", "Extreme", "3-bit quantisation.", "Stepped, glitchy waveform.", merge(DIST("Quantization", 6, bits=3))),
    ("Asym Rectifier", "Strong", "Half-wave rectification at high drive.", "Gated, buzzy texture.",
     merge(DIST("Half-Wave Rectification", 16))),
    ("Chebyshev Bells", "Strong", "Chebyshev targeting with alternating harmonic signs.", "Bell-like timbres.",
     merge(DIST("Chebyshev", 0, h2=-0.5, h3=0.5, h4=-0.3, h5=0.3, h6=0.2))),
    ("Spectral Smear", "Strong", "Spectral distortion at high drive.", "Smeared upper harmonics.", merge(DIST("Spectral", 18))),
    ("Side Destruction", "Strong", "Mid/side: hard clipping of the side signal only.", "Destroyed width, clean centre.",
     merge(MS(), DIST("Hard Clip", 24, target="Right / Side"))),
    ("Mid Fuzz Side Clean", "Strong", "Mid/side: extreme driver on the mid signal only.", "Fuzzy centre, clean sides.",
     merge(MS(), DRV("Extreme", 14, 3, target="Left / Mid"))),
])

# ---------------------------------------------------------------------------------------------
#  MULTI-MODULE
# ---------------------------------------------------------------------------------------------
add("Multi-Module", [
    ("Full Chain Warm", "Moderate", "Warm driver, soft clipping, tape saturation and air excitation in series.", "Rich, warm full chain.",
     merge(DRV("Warm", 6, 2), DIST("Soft Clip", 6), SAT("Tape", 5), EXC("Air", 0.2))),
    ("Full Chain Aggressive", "Strong", "Crunch driver, hard clipping, transistor saturation and presence excitation in series.",
     "Aggressive full chain.",
     merge(DRV("Crunch", 12, 2), DIST("Hard Clip", 10), SAT("Transistor", 8), EXC("Presence", 0.25))),
    ("Saturate Then Excite", "Moderate", "Tube saturation followed by a presence exciter.", "Warm and present.",
     merge(SAT("Tube", 8), EXC("Presence", 0.3))),
    ("Excite Then Saturate", "Moderate", "Presence exciter followed by tube saturation (the saturation softens the excitation).",
     "Smoother, integrated brightness.",
     merge(EXC("Presence", 0.3), SAT("Tube", 8)),
     dict(order=["Driver", "Distortion", "Exciter", "Saturator"])),
    ("Parallel Four", "Moderate", "Parallel routing of all four engines at moderate settings.", "Blended multi-character colour.",
     merge(DIST("Soft Clip", 6), DRV("Warm", 6, 2), EXC("Air", 0.25), SAT("Tape", 6), {"topology": "Parallel"})),
    ("Split Warm Bright", "Moderate", "Split routing: driver and tube saturation on lane A, soft clipping and air on lane B.",
     "Warm body plus bright edge.",
     merge(DRV("Warm", 6, 2), SAT("Tube", 6), DIST("Soft Clip", 6), EXC("Air", 0.3), {"topology": "Split", "laneBalance": 0.4}),
     dict(lanes={"Distortion": 1, "Driver": 0, "Exciter": 1, "Saturator": 0})),
    ("Split Body And Grit", "Moderate", "Split routing: soft saturation on lane A, heavy hard clipping on lane B at 25 %.",
     "Clean body with a layer of grit.",
     merge(SAT("Soft", 3), DIST("Hard Clip", 18), {"topology": "Split", "laneBalance": 0.25}),
     dict(lanes={"Distortion": 1, "Driver": 0, "Exciter": 1, "Saturator": 0})),
    ("Multiband Four Engines", "Strong", "Four bands, one engine per band: saturator, driver, distortion, exciter from low to high.",
     "Each region gets its own harmonic character.",
     merge(SAT("Tape", 8), DRV("Warm", 8, 2), DIST("Soft Clip", 8), EXC("Air", 0.3),
           BANDS(4, [150, 1000, 5000], b1=dict(mods=["Saturator"]), b2=dict(mods=["Driver"]),
                 b3=dict(mods=["Distortion"]), b4=dict(mods=["Exciter"])))),
    ("Low Sat High Excite", "Moderate", "Two bands at 500 Hz: saturation below, excitation above.", "Warm lows, bright highs.",
     merge(SAT("Tube", 8), EXC("Presence", 0.3), BANDS(2, [500], b1=dict(mods=["Saturator"]), b2=dict(mods=["Exciter"])))),
    ("Three-Band Drive", "Moderate", "Three bands (200 Hz, 3 kHz): crunch drive in the mid band only.", "Driven mids, clean lows and highs.",
     merge(DRV("Crunch", 10, 2), BANDS(3, [200, 3000], b1=dict(mods=[]), b3=dict(mods=[])))),
    ("M/S Dual Engines", "Moderate", "Mid/side: tube saturation on the mid, air excitation on the side.", "Dense centre, airy sides.",
     merge(MS(), SAT("Tube", 7, target="Left / Mid"), EXC("Air", 0.3, target="Right / Side"))),
    ("Adaptive Chain", "Moderate", "Driver, tape saturation and presence excitation under an adaptive budget, conflict guard and balanced transients.",
     "Full colour that stays controlled.",
     merge(DRV("Warm", 8, 2), SAT("Tape", 6), EXC("Presence", 0.2), ZHIA("Adaptive", -24, "Flat", "Guard"), TRANSIENT("Balanced", 0.5))),
    ("Creative Chain", "Strong", "Wavefolding and tape saturation with the creative ZHIA mode (wider limits).", "Bold, evolving texture.",
     merge(DIST("Wavefold", 10), SAT("Tape", 8), ZHIA("Creative", -16))),
    ("Conservative Chain", "Subtle", "Tube saturation and air excitation with the conservative ZHIA mode.", "Safe, polished colour.",
     merge(SAT("Tube", 5), EXC("Air", 0.15), ZHIA("Conservative", -32))),
    ("Driver Into Fold", "Strong", "Push driver followed by wavefolding.", "Driven, folded harmonics.",
     merge(DRV("Push", 10, 2), DIST("Wavefold", 6))),
    ("Fold Into Driver", "Strong", "Wavefolding followed by a push driver.", "Folded harmonics smoothed by the driver.",
     merge(DIST("Wavefold", 6), DRV("Push", 10, 2)),
     dict(order=["Distortion", "Driver", "Saturator", "Exciter"])),
    ("Crush Into Tape", "Strong", "8-bit reduction followed by tape saturation.", "Softened digital crunch.",
     merge(DIST("Bit Reduction", 0, bits=8), SAT("Tape", 10))),
    ("Tape Into Crush", "Strong", "Tape saturation followed by 8-bit reduction.", "Harsher crunch on a saturated signal.",
     merge(SAT("Tape", 10), DIST("Bit Reduction", 0, bits=8)),
     dict(order=["Saturator", "Driver", "Distortion", "Exciter"])),
    ("Parallel Exciter Blend", "Moderate", "Parallel routing of an exciter and a saturator.", "Brightness and warmth side by side.",
     merge(EXC("Presence", 0.35), SAT("Tube", 6), {"topology": "Parallel"})),
    ("Dynamic Evolution", "Moderate", "Driver and tape saturation with more drive on attacks and less on sustain.", "Harmonics that bloom on hits.",
     merge(DRV("Warm", 8, 2), SAT("Tape", 6), DYN(1.0, attack=6, sustain=-6))),
    ("Transient Split", "Moderate", "Hard clipping with full transient preservation plus a transient exciter.", "Clean attacks, saturated body.",
     merge(DIST("Hard Clip", 14), EXC("Transient", 0.2), TRANSIENT("Preserve", 1.0))),
    ("Harmonic Tilt Dark", "Moderate", "Crunch and tape with the generated components tilted down and limited to 8 kHz.", "Dark, warm harmonics.",
     merge(DRV("Crunch", 10, 2), SAT("Tape", 6), {"hEqTilt": -6, "hEqHighCut": 8000})),
    ("Harmonic Tilt Bright", "Moderate", "Tube and presence with the generated components tilted up, none below 400 Hz.", "Bright, clean harmonics.",
     merge(SAT("Tube", 8), EXC("Presence", 0.2), {"hEqTilt": 6, "hEqLowCut": 400})),
    ("Low Preserve Chain", "Moderate", "Heavy driver and tube saturation with the content below 150 Hz kept linear.", "Heavy drive, clean low end.",
     merge(DRV("Heavy", 12, 3), SAT("Tube", 6), {"lowPreserve": 150})),
    ("Eight-Band Saturation", "Strong", "Eight bands of tape saturation with alternating band drive.", "Detailed, frequency-dependent saturation.",
     merge(SAT("Tape", 8), BANDS(8, [120, 400, 1200, 3000, 6000, 10000, 15000],
                                 b1=dict(drive=2), b2=dict(drive=-2), b3=dict(drive=2), b4=dict(drive=-2),
                                 b5=dict(drive=2), b6=dict(drive=-2), b7=dict(drive=2), b8=dict(drive=-2)))),
    ("Everything Half Mix", "Moderate", "All four engines in series at strong settings, global mix 50 %.", "Strong colour blended with the dry signal.",
     merge(DRV("Crunch", 12, 2), DIST("Asymmetric Clip", 10), SAT("Tape", 10), EXC("Presence", 0.4), {"mix": 0.5})),
])


# ---- v0.2 features ---------------------------------------------------------------------------
add("Creative", [
    ("FFT Spectral Crush", "Strong", "FFT Spectral: spectral clipping with magnitude crush.", "Flattened, granular spectrum.",
     merge(DIST("FFT Spectral", 18, shape=0.2, density=0.5))),
    ("FFT Spectral Shift", "Strong", "FFT Spectral: clipped spectrum shifted upwards (inharmonic).", "Metallic, detuned colour.",
     merge(DIST("FFT Spectral", 12, bias=0.25, shape=0.1, mix=0.6))),
    ("Spectral Phase Haze", "Moderate", "FFT Spectral: light clipping with phase scramble.", "Diffuse, smeared haze.",
     merge(DIST("FFT Spectral", 6, symmetry=0.7, shape=0.3, mix=0.5))),
    ("Worn Cassette", "Strong", "Tape Hysteresis under-biased, with wow and flutter.", "Gritty, wobbling cassette.",
     merge(SAT("Tape Hysteresis", 9, bias=-0.7, wow=0.6, flutter=0.5), POST(lp=9000.0))),
    ("Tape Wow Lo-Fi", "Moderate", "Tape Hysteresis with strong wow.", "Slowly drifting pitch, warm saturation.",
     merge(SAT("Tape Hysteresis", 6, wow=1.0, flutter=0.2))),
    ("Envelope Grit", "Moderate", "The envelope follower adds drive on loud passages.", "Dynamic grit that follows the performance.",
     merge(SAT("Tube", 3), {"envDrive": 12.0, "envAttack": 5.0, "envRelease": 150.0})),
    ("LFO Pumping Drive", "Moderate", "LFO modulates the drive (2 Hz).", "Rhythmic pulsing saturation.",
     merge(SAT("Soft", 6), {"lfoRate": 2.0, "lfoDrive": 9.0, "lfoShape": "Triangle"})),
    ("Feedback Screamer", "Extreme", "Band feedback with a short loop around hard clipping.", "Screaming, resonant distortion.",
     merge(DIST("Hard Clip", 12, mix=0.7), {"feedback": 0.6, "feedbackDelay": 2.0, "feedbackTone": 3000.0})),
])
add("Guitars", [
    ("Triode Clean Warmth", "Subtle", "One WDF triode stage at low drive.", "Clean tone with tube warmth.",
     merge(DRV("Triode (WDF)", 3, 1))),
    ("Triode Crunch", "Moderate", "Two WDF triode stages into the closed 2x12 cabinet.", "Touch-sensitive tube crunch.",
     merge(DRV("Triode (WDF)", 12, 2), {"cabModel": "Closed 2x12"})),
    ("Triode Lead 4x12", "Strong", "Three WDF triode stages into the vintage 4x12 cabinet.", "Saturated lead tone.",
     merge(DRV("Triode (WDF)", 18, 3, tone=0.2), {"cabModel": "Vintage 4x12"})),
    ("Bright 1x10 Grit", "Moderate", "Crunch driver into the bright 1x10 cabinet.", "Biting small-amp grit.",
     merge(DRV("Crunch", 9, 2), {"cabModel": "Bright 1x10"})),
])
add("Mastering", [
    ("Chebyshev Locked Sheen", "Subtle", "Chebyshev with Level Lock: second and third harmonics at a fixed ratio.",
     "Even sheen independent of the level.",
     merge(DIST("Chebyshev", 0, chebLock=True, h2=0.02, h3=0.01, h4=0.0, h5=0.0, h6=0.0))),
    ("Linear Phase Glue", "Subtle", "Three linear-phase bands with console saturation.", "Glue without phase shift between bands.",
     merge(BANDS(3, [150.0, 4000.0], slope="Linear Phase"), SAT("Console", 3))),
    ("Graphic Smile Drive", "Moderate", "Graphic EQ smile curve before light tape drive.", "Fuller lows and highs into the saturation.",
     merge(SAT("Tape", 4), {"geqOn": True, "geqBands": "10 Bands", "geqPosition": "Pre", "geq03": 3.0, "geq06": 2.0,
                            "geq27": 2.0, "geq30": 3.0, "geq18": -1.0})),
    ("De-Harsh Dynamic Drive", "Moderate", "Tube drive with a dynamic EQ cutting 3.5 kHz when it gets harsh.", "Warm drive without harshness.",
     merge(SAT("Tube", 6), {"deqOn": True, "deq3On": True, "deq3Freq": 3500.0, "deq3Range": -6.0, "deq3Thresh": -30.0, "deq3Q": 1.5})),
])
add("Multi-Module", [
    ("Send Return Crush", "Strong", "Send/Return: hard distortion in the return lane under the dry lane.",
     "Parallel crush without losing the dry body.",
     merge(DIST("Hard Clip", 18), SAT("Tube", 3), {"topology": "Send/Return", "returnAmount": 0.35, "sendPoint": "Pre"}),
     dict(lanes={"Distortion": 1, "Driver": 0, "Exciter": 0, "Saturator": 0})),
    ("Band Stereo Width", "Moderate", "Two bands: the high band in M/S with the exciter on the side.", "Wide top, mono-safe lows.",
     merge(BANDS(2, [2500.0]), EXC("Air", 0.3, target="Right / Side"), {"b2Stereo": "M/S", "b1Exc": False})),
])

# ---------------------------------------------------------------------------------------------
#  Synthetic reference material (deterministic)

# ---------------------------------------------------------------------------------------------
#  0.3.0: circuit models, perceptual ZHIA, tempo modulation, second-order ADAA, low-latency
#  linear phase
# ---------------------------------------------------------------------------------------------
add("Guitars", [
    ("Diode Pedal Drive", "Moderate", "Diode clipper solved as a wave digital filter (two diodes against the input resistor), into a closed 2x12.",
     "Pedal-style overdrive whose clipping follows the diode current, not a fixed curve.",
     merge(DIST("Diode Clipper (WDF)", 18, mix=1.0), {"cabModel": "Closed 2x12"})),
    ("Op-Amp Distortion", "Strong", "Op-amp gain stage with diodes in the feedback loop (WDF), into a vintage 4x12.",
     "Tight, compressed distortion that keeps the attack.",
     merge(DIST("Op-Amp Clipper (WDF)", 24), {"cabModel": "Vintage 4x12"})),
    ("Two-Transistor Fuzz", "Extreme", "Two common-emitter transistor stages solved together (the second loads the first), into an open 1x12.",
     "Thick, sputtering fuzz that cleans up when the input drops.",
     merge(DIST("Transistor Fuzz", 30), {"cabModel": "Open 1x12"})),
    ("Sagging Power Amp", "Strong", "Push-pull power amplifier with negative feedback and a sagging supply: loud passages compress and thicken.",
     "Amp-like bloom and sag on chords; transients stay alive.",
     merge(DRV("Power Amp (Sag)", 12, sag=0.6, feedback=0.3), {"cabModel": "Vintage 4x12"})),
])
add("Bass", [
    ("Fuzz Bass Blend", "Strong", "Transistor fuzz blended at 60 %; the low end below 120 Hz stays clean.",
     "Gritty upper harmonics over a solid fundamental.",
     merge(DIST("Transistor Fuzz", 24, mix=0.6), {"lowPreserve": 120})),
    ("Hysteresis Bass Iron", "Moderate", "Transformer core with magnetic hysteresis: low frequencies saturate first, with the loop's phase memory.",
     "Rounder, heavier low end with soft harmonic density.",
     SAT("Transformer Hysteresis", 8)),
])
add("Piano & Keys", [
    ("Combo Amp Keys", "Moderate", "Power-amp sag on keys: the supply droops on loud chords.",
     "Electric-piano bark that grows with the playing dynamics.",
     DRV("Power Amp (Sag)", 6, sag=0.5, feedback=0.4)),
])
add("Mix Bus", [
    ("Hysteresis Iron Bus", "Subtle", "Transformer hysteresis at low drive on the bus.",
     "Gentle low-end weight and cohesion.",
     SAT("Transformer Hysteresis", 3)),
    ("Perceptual Bus Glue", "Subtle", "Console saturation whose harmonic budget follows the recognised source and the masking model: only harmonics that would be heard count.",
     "Denser mix without audible distortion; the budget adapts to the material.",
     merge(SAT("Console", 4), ZHIA("Adaptive", -30, "Auto (Source)"), {"zhiaMasking": True})),
])
add("Vocals", [
    ("Unmasked Vocal Grit", "Moderate", "Tube saturation with the perceptual budget: the masking model limits the harmonics that would be audible above the voice.",
     "Present, gritty vocal that does not turn harsh.",
     merge(SAT("Tube", 8), ZHIA("Adaptive", -26, "Auto (Source)", "Guard"), {"zhiaMasking": True})),
])
add("Mastering", [
    ("Perceptual Mastering Air", "Subtle", "Mastering exciter with the masking-aware budget, second-order antialiasing.",
     "Open top end without added harshness or aliasing.",
     merge(EXC("Mastering", 0.25), ZHIA("Conservative", -34, "Auto (Source)"), {"zhiaMasking": True, "adaaOrder": "Second"})),
])
add("Drums", [
    ("Alias-Free Clipper", "Moderate", "Hard clipper with second-order antiderivative antialiasing at automatic oversampling.",
     "Louder, flatter peaks with very low aliasing.",
     merge(DIST("Hard Clip", 6, ceiling=-0.3), {"adaaOrder": "Second"})),
])
add("Creative", [
    ("Tempo Tremolo Fuzz", "Strong", "Transistor fuzz whose mix follows a tempo-synced sine LFO (1/8).",
     "Rhythmic pulsing fuzz locked to the song tempo.",
     merge(DIST("Transistor Fuzz", 24), {"lfoSync": True, "lfoDivision": "1/8", "lfoShape": "Sine"}, MOD(1, "LFO 1", "distMix", -0.8))),
    ("Step Sequenced Drive", "Strong", "Sixteen-step sequencer on the distortion drive, sixteenth notes with a little glide.",
     "Gated, rhythmic distortion pattern synchronised to the host.",
     merge(DIST("Tube-Inspired", 18), SEQ([1, -1, 0.5, -1, 1, -0.5, 0.2, -1, 1, -1, 0.6, -1, 0.8, 0.2, -0.5, -1], "1/16", 0.15),
           MOD(1, "Sequencer", "distDrive", 0.6))),
    ("Envelope Swell Saturation", "Moderate", "Input envelope opens the saturator drive: louder passages saturate more.",
     "Dynamic saturation that breathes with the performance.",
     merge(SAT("Tape", 4), MOD(1, "Envelope", "satDrive", 0.5))),
    ("Dual LFO Wobble Drive", "Extreme", "LFO 1 (1/4, triangle) on the driver drive and LFO 2 (1/16 dotted, square) on its output, both tempo-synced.",
     "Polyrhythmic wobble distortion.",
     merge(DRV("Heavy", 12), {"lfoSync": True, "lfoDivision": "1/4", "lfoShape": "Triangle", "lfo2Sync": True,
                              "lfo2Division": "1/16 D", "lfo2Shape": "Square"},
           MOD(1, "LFO 1", "drvDrive", 0.5), MOD(2, "LFO 2", "drvMix", -0.4))),
])
add("Multi-Module", [
    ("Low-Latency Linear Bands", "Moderate", "Three linear-phase bands with the low-latency crossover (about 6 ms instead of 21): tape on the lows, tube on the mids, air on the highs.",
     "Phase-coherent multiband saturation with a short latency.",
     merge(SAT("Tape", 6), DIST("Tube-Inspired", 6, mix=0.5), EXC("Air", 0.3),
           BANDS(3, [200, 3000], "Linear Phase (Low Latency)",
                 b1=dict(mods=["Saturator"]), b2=dict(mods=["Distortion"]), b3=dict(mods=["Exciter"])))),
])

# ---------------------------------------------------------------------------------------------
#  v0.4.0: Clean Chords
# ---------------------------------------------------------------------------------------------
add("Guitars", [
    ("Clean Chord Crunch", "Strong", "Two crunch stages into a vintage 4x12, with Clean Chords: notes that clash are distorted apart.",
     "Full chords through a crunching amp, every note readable.",
     merge(DRV("Crunch", 10), CHORDS(), {"cabModel": "Vintage 4x12"})),
    ("Jazz Chord Drive", "Moderate", "One triode stage into a closed 2x12, with Clean Chords.",
     "Sevenths and ninths break up warmly without turning sour.",
     merge(DRV("Triode (WDF)", 14, 1), CHORDS(), {"cabModel": "Closed 2x12"})),
    ("Full Chord Fuzz", "Extreme", "Transistor fuzz into an open 1x12, with Clean Chords.",
     "A fuzz that plays whole chords, not only power chords.",
     merge(DIST("Transistor Fuzz", 22), CHORDS(), {"cabModel": "Open 1x12"})),
    ("Studio Chord Distortion", "Strong", "Op-amp and diode stage into a vintage 4x12, Clean Chords in Studio mode (85 ms of look-ahead).",
     "Dense rhythm guitars whose chords stay clear from the first instant of the attack.",
     merge(DIST("Op-Amp Clipper (WDF)", 22), CHORDS(mode="Studio"), {"cabModel": "Vintage 4x12"})),
    ("Acoustic Strum Warmth", "Moderate", "Tube saturation with Clean Chords; the lowest octave stays clean.",
     "Fuller strummed chords without a boxy blur.",
     merge(SAT("Tube", 12, bias=0.15, softness=0.4), CHORDS(), {"lowPreserve": 80})),
])
add("Piano & Keys", [
    ("Chord Bark Keys", "Moderate", "Power amp with a sagging supply, with Clean Chords.",
     "Electric-piano bark on full chords.",
     merge(DRV("Power Amp (Sag)", 10, sag=0.4, feedback=0.4), CHORDS())),
    ("Overdriven Grand Chords", "Strong", "Soft clipper with a wide knee, with Clean Chords.",
     "An overdriven piano that keeps its harmony.",
     merge(DIST("Soft Clip", 16, knee=0.7), CHORDS())),
    ("Organ Chord Growl", "Strong", "Two tube driver stages, with Clean Chords.",
     "Organ growl on held chords, without the low rumble between the notes.",
     merge(DRV("Tube", 14), CHORDS())),
])
add("Synths", [
    ("Clear Pad Drive", "Moderate", "Tape hysteresis with Clean Chords.",
     "Pads get harmonics and weight, the chord stays open.",
     merge(SAT("Tape Hysteresis", 14, softness=0.3), CHORDS())),
    ("Hard Chord Stabs", "Extreme", "Hard clipper with Clean Chords in Studio mode (85 ms of look-ahead).",
     "Clipped chord stabs that keep their pitch from the first instant.",
     merge(DIST("Hard Clip", 16), CHORDS(mode="Studio"))),
])
add("Vocals", [
    ("Harmony Stack Edge", "Moderate", "Tube saturation with Clean Chords, for stacked harmonies and choirs on one bus.",
     "Edge on the whole stack, less roughness between the voices.",
     merge(SAT("Tube", 12, bias=0.1), CHORDS(), {"lowPreserve": 100})),
])
add("Creative", [
    ("Chord Destroyer", "Extreme", "Four extreme driver stages with Clean Chords.",
     "Total distortion that still says which chord it is.",
     merge(DRV("Extreme", 16, 4), CHORDS())),
])


# ---------------------------------------------------------------------------------------------
def _fft_band(x: np.ndarray, lo: float, hi: float) -> np.ndarray:
    spec = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1.0 / FS)
    spec[(f < lo) | (f > hi)] = 0.0
    return np.fft.irfft(spec, len(x))


def _additive(f0: np.ndarray, amps, inharm: float = 0.0, max_hz: float = 16000.0) -> np.ndarray:
    phase = 2.0 * np.pi * np.cumsum(f0) / FS
    out = np.zeros_like(f0)
    for k, a in enumerate(amps, start=1):
        stretch = math.sqrt(1.0 + inharm * k * k)
        if k * stretch * float(np.max(f0)) > max_hz:
            break
        out += (a(k) if callable(a) else a) * np.sin(k * stretch * phase)
    return out


def _vocal(n: int, rng) -> np.ndarray:
    t = np.arange(n) / FS
    f0 = 165.0 + 35.0 * np.sin(2 * np.pi * 0.25 * t) + 2.5 * np.sin(2 * np.pi * 5.0 * t)
    phase = 2.0 * np.pi * np.cumsum(f0) / FS
    vowels = [(700, 1200, 2600), (300, 2300, 3000), (500, 900, 2400), (400, 1900, 2600)]
    syll = (t * 4.0).astype(int)
    out = np.zeros(n)
    for k in range(1, 50):
        fk = k * f0
        amp = np.zeros(n)
        for s in range(4):
            mask = (syll % 4) == s
            f1, f2, f3 = vowels[s]
            env = (np.exp(-((fk - f1) / 150) ** 2) + 0.7 * np.exp(-((fk - f2) / 200) ** 2)
                   + 0.35 * np.exp(-((fk - f3) / 300) ** 2))
            amp = np.where(mask, env, amp)
        out += amp * np.sin(k * phase) / k ** 0.6
    pos = (t * 4.0) % 1.0
    env = np.clip(np.sin(np.pi * np.clip(pos / 0.85, 0, 1)), 0, None) ** 0.7
    env *= np.where((t % 3.0) > 2.6, 0.0, 1.0)  # breaths between phrases
    sib = _fft_band(rng.standard_normal(n), 5000, 11000) * np.where(((t * 4.0) % 4.0) < 0.18, 1.0, 0.0)
    return out * env + 0.25 * sib


def _drums(n: int, rng) -> np.ndarray:
    t = np.arange(n) / FS
    out = np.zeros(n)
    beat = 0.5
    for start in np.arange(0.0, n / FS, beat):
        i0 = int(start * FS)
        m = min(n - i0, int(0.6 * FS))
        tt = np.arange(m) / FS
        if int(round(start / beat)) % 2 == 0:  # kick
            f = 45.0 + 110.0 * np.exp(-tt / 0.03)
            out[i0:i0 + m] += np.sin(2 * np.pi * np.cumsum(f) / FS) * np.exp(-tt / 0.25)
        else:  # snare
            noise = _fft_band(rng.standard_normal(m), 900, 9000)
            out[i0:i0 + m] += (0.5 * noise / np.std(noise) * np.exp(-tt / 0.12)
                               + 0.5 * np.sin(2 * np.pi * 190.0 * tt) * np.exp(-tt / 0.08))
    for start in np.arange(0.0, n / FS, beat / 2):
        i0 = int(start * FS)
        m = min(n - i0, int(0.1 * FS))
        tt = np.arange(m) / FS
        hat = _fft_band(rng.standard_normal(m), 7000, 16000)
        out[i0:i0 + m] += 0.2 * hat / (np.std(hat) + 1e-12) * np.exp(-tt / 0.03)
    return out


def _notes(n: int, freqs, dur: float, voice) -> np.ndarray:
    out = np.zeros(n)
    step = int(dur * FS)
    for j, i0 in enumerate(range(0, n, step)):
        m = min(step, n - i0)
        f = freqs[j % len(freqs)]
        out[i0:i0 + m] += voice(f, m)
    return out


def _bass(n: int, rng) -> np.ndarray:
    def voice(f, m):
        tt = np.arange(m) / FS
        tone = _additive(np.full(m, f), [lambda k: 1.0 / k] * 40, max_hz=5000)
        return tone * np.exp(-tt / 0.6) * (1 - np.exp(-tt / 0.004))
    return _notes(n, [41.2, 55.0, 73.4, 49.0], 0.75, voice)


def _guitar(n: int, rng) -> np.ndarray:
    def voice(f, m):
        tt = np.arange(m) / FS
        out = np.zeros(m)
        for ratio in (1.0, 1.5, 2.0):
            out += _additive(np.full(m, f * ratio), [lambda k: 1.0 / k ** 1.2] * 30, inharm=0.0001, max_hz=8000)
        return out * np.exp(-tt / 0.9) * (1 - np.exp(-tt / 0.002))
    return _notes(n, [82.4, 110.0, 98.0, 123.5], 1.0, voice)


def _synth(n: int, rng) -> np.ndarray:
    t = np.arange(n) / FS
    out = np.zeros(n)
    for f in (220.0, 261.6, 329.6):
        for det in (-0.004, 0.004):
            out += _additive(np.full(n, f * (1 + det)), [lambda k: 1.0 / k] * 60, max_hz=14000)
    out *= 0.6 + 0.4 * np.sin(2 * np.pi * 0.2 * t)
    lead = _notes(n, [440.0, 523.3, 587.3, 659.3], 0.25,
                  lambda f, m: _additive(np.full(m, f), [lambda k: 1.0 / k] * 30, max_hz=14000)
                  * np.exp(-np.arange(m) / FS / 0.2))
    return out + 2.0 * lead


def _piano(n: int, rng) -> np.ndarray:
    def voice(f, m):
        tt = np.arange(m) / FS
        out = np.zeros(m)
        for ratio in (1.0, 1.26, 1.5):
            ff = f * ratio
            for k in range(1, 25):
                fk = k * ff * math.sqrt(1 + 0.0004 * k * k)
                if fk > 12000:
                    break
                out += np.sin(2 * np.pi * fk * tt) / k ** 1.3 * np.exp(-tt * (1.2 + 0.25 * k))
        return out * (1 - np.exp(-tt / 0.003))
    return _notes(n, [261.6, 196.0, 220.0, 174.6], 1.5, voice)


def _guitar_chords(n: int) -> np.ndarray:
    """Four strummed chords (Am7, Fmaj7, C, G), 9 ms from string to string."""
    chords = [(110.0, 164.81, 196.0, 261.63, 329.63), (87.31, 130.81, 174.61, 220.0, 329.63),
              (130.81, 164.81, 196.0, 261.63, 329.63), (98.0, 123.47, 146.83, 196.0, 246.94, 392.0)]
    out = np.zeros(n)
    for j, i0 in enumerate(range(0, n, int(1.5 * FS))):
        for k, f in enumerate(chords[j % len(chords)]):
            a = i0 + int(0.009 * FS * k)
            m = min(int(1.5 * FS), n - a)
            tt = np.arange(m) / FS
            out[a:a + m] += (_additive(np.full(m, f), [lambda q: 1.0 / q ** 1.2] * 30, inharm=0.0001, max_hz=8000)
                             * np.exp(-tt / 0.9) * (1 - np.exp(-tt / 0.002)) * np.clip((m - np.arange(m)) / (0.01 * FS), 0, 1))
    return out


def _choir(n: int) -> np.ndarray:
    """Four voices with their own vibrato on two chords (F, C)."""
    t = np.arange(n) / FS
    out = np.zeros(n)
    for k, (a, b) in enumerate([(174.61, 164.81), (220.0, 196.0), (261.63, 261.63), (349.23, 329.63)]):
        f0 = np.where((t % 3.0) < 1.5, a, b) * (1.0 + 0.009 * np.sin(2 * np.pi * (5.0 + 0.23 * k) * t + 1.3 * k))
        phase = 2.0 * np.pi * np.cumsum(f0) / FS
        for h in range(1, 40):
            fh = h * f0
            env = np.exp(-((fh - 650) / 250) ** 2) + 0.5 * np.exp(-((fh - 1100) / 250) ** 2) + 0.2 * np.exp(-((fh - 2700) / 400) ** 2) + 0.02
            out += env * np.sin(h * phase) / h ** 0.4
    pos = t % 1.5
    return out * np.clip(pos / 0.08, 0, 1) * np.clip((1.5 - pos) / 0.12, 0, 1)


def _normalise(x: np.ndarray, rms_db: float) -> np.ndarray:
    x = x - np.mean(x)
    rms = math.sqrt(float(np.mean(x ** 2))) + 1e-12
    y = x * (10 ** (rms_db / 20) / rms)
    peak = float(np.max(np.abs(y)))
    if peak > 0.89:  # keep the reference below -1 dBFS
        y *= 0.89 / peak
    return y


def reference_material() -> dict[str, np.ndarray]:
    rng = np.random.default_rng(20261220)
    n = int(DURATION * FS)
    vocal, drums, bass = _vocal(n, rng), _drums(n, rng), _bass(n, rng)
    guitar, synth, piano = _guitar(n, rng), _synth(n, rng), _piano(n, rng)
    mix = (0.9 * drums / np.std(drums) + 0.6 * bass / np.std(bass) + 0.35 * synth / np.std(synth)
           + 0.6 * vocal / np.std(vocal) + 0.3 * guitar / np.std(guitar))
    mats = {
        "vocal": _normalise(vocal, -20), "drums": _normalise(drums, -20), "bass": _normalise(bass, -20),
        "guitar": _normalise(guitar, -20), "synth": _normalise(synth, -20), "piano": _normalise(piano, -20),
        "mix": _normalise(mix, -18), "master": _normalise(mix, -13),
        "guitar chords": _normalise(_guitar_chords(n), -20), "choir": _normalise(_choir(n), -20),
    }
    out = {}
    for name, mono in mats.items():
        # Slightly decorrelated stereo so that mid/side and spread settings have something to act on.
        right = np.roll(mono, 7) * 0.95
        out[name] = np.stack([mono, right], axis=1).astype(np.float32)
    return out


def write_wav_float(path: Path, data: np.ndarray) -> None:
    frames, channels = data.shape
    payload = data.astype("<f4").tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(payload)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHH", 16, 3, channels, FS, FS * channels * 4, channels * 4, 32))
        f.write(b"data" + struct.pack("<I", len(payload)) + payload)


# ---------------------------------------------------------------------------------------------
#  Rendering / calibration
# ---------------------------------------------------------------------------------------------
def value_text(pid: str, v) -> str:
    if isinstance(v, bool):
        return "1" if v else "0"
    if isinstance(v, str):
        assert pid in CHOICES and v in CHOICES[pid], (pid, v)
        return v
    return repr(float(v))


def render(exe: Path, wav: Path, preset: Preset, params: dict, work: Path, tag: str) -> dict:
    setfile = work / (tag + ".txt")
    setfile.write_text("\n".join("%s=%s" % (k, value_text(k, v)) for k, v in params.items()) + "\n", encoding="utf-8")
    out_wav, report = work / (tag + ".wav"), work / (tag + ".json")
    order, lanes = preset.routing()
    cmd = [str(exe), "--in", str(wav), "--out", str(out_wav), "--block", "512", "--setfile", str(setfile),
           "--order", order, "--lanes", lanes, "--report", str(report)]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("%s: zdist_render failed: %s %s" % (preset.name, r.stdout, r.stderr))
    data = json.loads(report.read_text(encoding="utf-8"))
    for f in (setfile, out_wav, report):
        f.unlink(missing_ok=True)
    return data


def calibrate(exe: Path, wavs: dict[str, Path], preset: Preset, work: Path) -> dict:
    params = preset.full_params()
    material = CATEGORIES[preset.category]["material"]
    if params.get("chordAmount"):  # made for chords: calibrated on chords
        material = {"guitar": "guitar chords", "vocal": "choir", "mix": "guitar chords"}.get(material, material)
    tag = re.sub(r"[^A-Za-z0-9]+", "_", preset.category + "_" + preset.name)
    gain = float(params.get("outputGain", 0.0))
    rep = {}
    for it in range(4):
        params["outputGain"] = round(max(-24.0, min(24.0, gain)), 2)
        rep = render(exe, wavs[material], preset, params, work, tag)
        if not rep.get("finite", False):
            raise RuntimeError(preset.name + ": non-finite output")
        delta = rep["inLufsIntegrated"] - rep["outLufsIntegrated"]
        if abs(delta) <= 0.25:
            break
        gain = params["outputGain"] + delta
    # Peaks at full scale after level matching: enable the soft output ceiling.
    if rep["outPeakDb"] > -0.1 and not params.get("ceilingOn"):
        params["ceilingOn"] = True
        params["ceiling"] = -0.3
        rep = render(exe, wavs[material], preset, params, work, tag)
        delta = rep["inLufsIntegrated"] - rep["outLufsIntegrated"]
        if abs(delta) > 0.25:
            params["outputGain"] = round(max(-24.0, min(24.0, params["outputGain"] + delta)), 2)
            rep = render(exe, wavs[material], preset, params, work, tag)
    preset.params = {k: v for k, v in params.items()}
    return {
        "material": "synthetic " + material + " reference (48 kHz, %.0f s)" % DURATION,
        "inputLufs": round(rep["inLufsIntegrated"], 2),
        "outputLufs": round(rep["outLufsIntegrated"], 2),
        "outputPeakDb": round(rep["outPeakDb"], 2),
        "generatedDb": round(rep["generatedDbIntegrated"], 1),
        "latencySamples48k": rep["latency"],
    }


def file_name(name: str) -> str:
    return re.sub(r"[^A-Za-z0-9 \-]+", "", name).strip() + ".json"


def to_json(preset: Preset, calibration: dict | None) -> str:
    order, lanes = preset.routing()
    params = {}
    for k, v in sorted(preset.full_params().items()):
        params[k] = v if isinstance(v, (bool, str)) else (round(float(v), 4) if not float(v).is_integer() else int(v))
    doc = {
        "schema": SCHEMA, "schemaVersion": 1,
        "name": preset.name, "category": preset.category,
        "description": preset.description,
        "intendedSource": preset.source,
        "intendedResult": preset.result,
        "intensity": preset.intensity,
        "modules": preset.modules(),
        "limitations": preset.limits,
        "author": AUTHOR, "version": VERSION,
        "routing": {"order": order, "lanes": lanes},
        "parameters": params,
    }
    if calibration:
        doc["calibration"] = calibration
    return json.dumps(doc, indent=2, ensure_ascii=False) + "\n"


def validate() -> None:
    names = set()
    files = set()
    for p in PRESETS:
        assert p.name not in names, "duplicate preset name: " + p.name
        names.add(p.name)
        fn = file_name(p.name).lower()
        assert fn not in files, "duplicate file name: " + fn
        files.add(fn)
        assert len(p.name) <= 32, "name too long: " + p.name
        for k, v in p.full_params().items():
            if isinstance(v, str):
                assert k in CHOICES and v in CHOICES[k], (p.name, k, v)
        assert p.modules() or p.params.get("transientMode"), "no module enabled: " + p.name
        assert sorted(p.order) == sorted(MODULE_IDS), p.name
    counts = {}
    for p in PRESETS:
        counts[p.category] = counts.get(p.category, 0) + 1
    print("%d presets" % len(PRESETS), counts)
    assert len(PRESETS) >= 250


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--render", type=Path, help="zdist_render executable: calibrate output gains")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    ap.add_argument("--check", action="store_true", help="validate the recipes and exit")
    args = ap.parse_args()
    validate()
    if args.check:
        return 0

    calibrations: dict[str, dict] = {}
    if args.render:
        work = Path(tempfile.mkdtemp(prefix="zdist_presets_"))
        try:
            wavs = {}
            for name, data in reference_material().items():
                wavs[name] = work / (name.replace(" ", "_") + ".wav")
                write_wav_float(wavs[name], data)
            with futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
                jobs = {pool.submit(calibrate, args.render, wavs, p, work): p for p in PRESETS}
                for done, fut in enumerate(futures.as_completed(jobs), start=1):
                    p = jobs[fut]
                    calibrations[p.name] = fut.result()
                    c = calibrations[p.name]
                    print("[%3d/%d] %-30s in %6.2f out %6.2f LUFS peak %6.2f dBFS gain %+6.2f dB" % (
                        done, len(PRESETS), p.name, c["inputLufs"], c["outputLufs"], c["outputPeakDb"],
                        p.params.get("outputGain", 0.0)), flush=True)
        finally:
            shutil.rmtree(work, ignore_errors=True)

    if FACTORY.exists():
        for f in FACTORY.rglob("*.json"):
            f.unlink()
    for p in PRESETS:
        folder = FACTORY / CATEGORIES[p.category]["folder"]
        folder.mkdir(parents=True, exist_ok=True)
        (folder / file_name(p.name)).write_text(to_json(p, calibrations.get(p.name)), encoding="utf-8", newline="\n")
    print("wrote %d presets to %s" % (len(PRESETS), FACTORY))
    if calibrations:
        worst = max(abs(c["inputLufs"] - c["outputLufs"]) for c in calibrations.values())
        print("largest loudness mismatch after calibration: %.2f LU" % worst)
    return 0


if __name__ == "__main__":
    sys.exit(main())
