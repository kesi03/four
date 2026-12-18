#!/usr/bin/env python3
"""Generate the FOUR SEASONS preset bank: 40 presets per motor, 160 total.

Source of truth for presets. Each motor has 10 hand-authored core patches
(sparse overrides over that motor's base patch, mirroring patch_default()
in four_motors.c); the generator expands every core into four variants
(base / Bright / Dark / Wild) with clamped transforms, so every named
preset a player can select is a real, playable patch. Patch level is NOT
authored per core: NORMALIZED_LEVELS (measured, below) overrides it for
every preset so the whole bank plays at a consistent, much hotter level.

Outputs:
  firmware/four/presets.generated.h    C array used by the firmware
  firmware/four/editor/presets.generated.js  name list for the Editor page

    python tools/make_presets.py
"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SAW, PULSE, TRI = 0, 1, 2

# Field order must match FourPreset in firmware/four/four_motors.h.
FIELDS = [
    "osc_mix", "detune_cents", "cutoff", "resonance", "filter_env_amount",
    "lfo_rate", "lfo_depth", "pulse_width", "drift", "drive", "poly_mod",
    "pitch_env_amount", "glide", "poles", "wave1", "wave2", "level",
    "amp_attack", "amp_decay", "amp_sustain", "amp_release",
    "filt_attack", "filt_decay", "filt_sustain", "filt_release",
]
INT_FIELDS = {"poles", "wave1", "wave2"}
RANGES = {
    "osc_mix": (0.0, 1.0), "detune_cents": (-50.0, 50.0), "cutoff": (60.0, 12000.0),
    "resonance": (0.0, 1.0), "filter_env_amount": (-6.0, 6.0), "lfo_rate": (0.05, 20.0),
    "lfo_depth": (0.0, 1.0), "pulse_width": (0.08, 0.92), "drift": (0.0, 1.0),
    "drive": (0.0, 3.0), "poly_mod": (0.0, 1.0), "pitch_env_amount": (-2.0, 2.0),
    "glide": (0.0, 0.5), "level": (0.05, 1.6),  # normalized makeup for quiet (dark/resonant) voicings
    "amp_attack": (0.001, 2.0), "amp_decay": (0.005, 4.0), "amp_sustain": (0.0, 1.0),
    "amp_release": (0.02, 4.0), "filt_attack": (0.001, 2.0), "filt_decay": (0.005, 4.0),
    "filt_sustain": (0.0, 1.0), "filt_release": (0.02, 4.0),
}

COMMON = dict(osc_mix=0.5, detune_cents=5.0, cutoff=2400.0, resonance=0.15,
              filter_env_amount=1.2, lfo_rate=4.0, lfo_depth=0.0, pulse_width=0.5,
              drift=0.12, drive=0.0, poly_mod=0.0, pitch_env_amount=0.0, glide=0.0,
              poles=4, wave1=SAW, wave2=PULSE, level=0.85,  # fallback only: NORMALIZED_LEVELS overrides every preset
              amp_attack=0.01, amp_decay=0.3, amp_sustain=0.7, amp_release=0.35,
              filt_attack=0.02, filt_decay=0.4, filt_sustain=0.15, filt_release=0.5)

MOTOR_BASE = [
    # JUPITER
    {**COMMON, "detune_cents": 7.0, "cutoff": 2600.0, "poles": 2, "lfo_depth": 0.10,
     "amp_attack": 0.10, "amp_release": 0.9, "glide": 0.0},
    # MINIMOOG
    {**COMMON, "detune_cents": 3.0, "cutoff": 850.0, "resonance": 0.10, "drive": 1.2,
     "osc_mix": 0.65, "amp_sustain": 0.8, "amp_release": 0.22, "glide": 0.05},
    # UB-XA
    {**COMMON, "detune_cents": 12.0, "cutoff": 1700.0, "poles": 2, "lfo_depth": 0.07,
     "amp_attack": 0.045, "amp_release": 0.75, "glide": 0.02},
    # PROPHET
    {**COMMON, "detune_cents": 4.0, "cutoff": 1450.0, "poly_mod": 0.10,
     "amp_attack": 0.055, "amp_release": 0.55, "glide": 0.015},
]

# (name, category, sparse overrides) -- 10 cores per motor.
CORES = [
    [  # JUPITER -- lush pads, strings, brass (2-pole, PWM)
        ("Glass Pad", "PAD", {}),
        ("Warm Strings", "STRING", dict(wave2=TRI, osc_mix=0.45, detune_cents=9, cutoff=2100, resonance=0.08, filter_env_amount=0.8, amp_attack=0.22, amp_decay=0.5, amp_sustain=0.75, amp_release=1.2)),
        ("Brass Ensemble", "BRASS", dict(cutoff=3200, resonance=0.22, filter_env_amount=2.2, amp_attack=0.06, amp_decay=0.35, amp_sustain=0.6, amp_release=0.6, detune_cents=6, pulse_width=0.42, lfo_depth=0.05)),
        ("Hollow Pulse", "PAD", dict(wave1=PULSE, wave2=PULSE, osc_mix=0.3, pulse_width=0.32, detune_cents=4, cutoff=1800, amp_attack=0.15, amp_decay=0.45, amp_sustain=0.65, amp_release=1.0)),
        ("Slow Sweep", "PAD", dict(cutoff=1400, filter_env_amount=3.5, filt_attack=0.6, filt_decay=1.2, filt_sustain=0.2, filt_release=1.0, amp_attack=0.3, amp_decay=0.6, amp_sustain=0.7, amp_release=1.2, lfo_rate=0.7, lfo_depth=0.18)),
        ("Choir Pad", "PAD", dict(wave2=TRI, detune_cents=14, osc_mix=0.55, cutoff=2400, amp_attack=0.25, amp_decay=0.5, amp_sustain=0.8, amp_release=1.4, lfo_rate=1.2, lfo_depth=0.12, drift=0.2)),
        ("Analog Keys", "KEYS", dict(amp_attack=0.015, amp_decay=0.4, amp_sustain=0.35, amp_release=0.5, cutoff=3000, filter_env_amount=1.8, filt_decay=0.3)),
        ("Night Bells", "KEYS", dict(wave1=TRI, osc_mix=0.35, detune_cents=5, cutoff=4200, resonance=0.3, filter_env_amount=1.4, amp_attack=0.005, amp_decay=0.9, amp_sustain=0.08, amp_release=1.1)),
        ("Sub Glow", "BASS", dict(wave2=TRI, osc_mix=0.25, detune_cents=2, cutoff=900, resonance=0.12, filter_env_amount=0.6, amp_attack=0.08, amp_decay=0.3, amp_sustain=0.85, amp_release=0.5)),
        ("Cosmic Lead", "LEAD", dict(cutoff=3600, resonance=0.28, detune_cents=5, amp_attack=0.03, amp_decay=0.3, amp_sustain=0.7, amp_release=0.45, pulse_width=0.38, lfo_rate=5.0, lfo_depth=0.08, glide=0.04)),
    ],
    [  # MINIMOOG -- mono bass/leads, ladder, drive, 3rd VCO
        ("Fat Bass", "BASS", {}),
        ("Round Bass", "BASS", dict(wave2=TRI, osc_mix=0.4, cutoff=620, drive=0.5, resonance=0.05, amp_attack=0.02, amp_decay=0.25, amp_sustain=0.9, amp_release=0.3, glide=0.03)),
        ("Funk Lead", "LEAD", dict(cutoff=1800, drive=1.6, resonance=0.25, filter_env_amount=2.4, amp_attack=0.008, amp_decay=0.35, amp_sustain=0.55, amp_release=0.3, pulse_width=0.3, glide=0.06)),
        ("Screaming Lead", "LEAD", dict(cutoff=2600, drive=2.4, resonance=0.55, filter_env_amount=3.0, amp_attack=0.01, amp_decay=0.3, amp_sustain=0.8, amp_release=0.35, detune_cents=4, pulse_width=0.45, lfo_rate=6.0, lfo_depth=0.1, glide=0.08)),
        ("Pluck Bass", "BASS", dict(amp_attack=0.005, amp_decay=0.28, amp_sustain=0.12, amp_release=0.25, cutoff=1500, filter_env_amount=3.2, filt_attack=0.005, filt_decay=0.3, filt_sustain=0.05, drive=1.0, glide=0.02)),
        ("Growl", "BASS", dict(cutoff=1100, drive=2.0, resonance=0.4, filter_env_amount=1.6, lfo_rate=3.5, lfo_depth=0.35, pulse_width=0.25, amp_attack=0.02, amp_sustain=0.85, amp_release=0.35, glide=0.05)),
        ("Narrow Lead", "LEAD", dict(wave1=PULSE, wave2=PULSE, pulse_width=0.18, osc_mix=0.5, cutoff=2100, drive=1.4, amp_attack=0.012, amp_decay=0.3, amp_sustain=0.75, amp_release=0.3, glide=0.07)),
        ("Sub Punch", "BASS", dict(wave2=TRI, osc_mix=0.2, detune_cents=1, cutoff=500, drive=0.8, resonance=0.08, amp_attack=0.015, amp_decay=0.2, amp_sustain=1.0, amp_release=0.35, glide=0.02)),
        ("Moog Pad", "LEAD", dict(amp_attack=0.18, amp_decay=0.6, amp_sustain=0.8, amp_release=0.8, cutoff=1200, drive=0.9, detune_cents=6, lfo_rate=1.5, lfo_depth=0.12, glide=0.09)),
        ("Acid Line", "BASS", dict(cutoff=900, resonance=0.5, filter_env_amount=3.8, filt_attack=0.01, filt_decay=0.5, filt_sustain=0.1, drive=1.8, amp_attack=0.008, amp_decay=0.4, amp_sustain=0.25, amp_release=0.3, lfo_rate=8.0, lfo_depth=0.2, glide=0.04)),
    ],
    [  # UB-XA -- wide brass/pads, pitch envelope
        ("Wide Brass", "BRASS", dict(cutoff=2200, resonance=0.18, filter_env_amount=2.0, amp_attack=0.05)),
        ("Warm Pad", "PAD", dict(wave2=TRI, amp_attack=0.2, amp_decay=0.5, amp_sustain=0.75, amp_release=1.1, cutoff=1900, detune_cents=10, pitch_env_amount=0.3)),
        ("Soft Strings", "STRING", dict(amp_attack=0.25, amp_decay=0.5, amp_sustain=0.7, amp_release=1.3, cutoff=1600, detune_cents=14, osc_mix=0.4, filter_env_amount=0.9)),
        ("Punch Keys", "KEYS", dict(amp_attack=0.012, amp_decay=0.35, amp_sustain=0.4, amp_release=0.5, cutoff=2800, filter_env_amount=2.2, pitch_env_amount=0.8, detune_cents=8)),
        ("Silk Pad", "PAD", dict(detune_cents=16, cutoff=1500, resonance=0.1, lfo_rate=1.8, lfo_depth=0.15, amp_attack=0.3, amp_decay=0.6, amp_sustain=0.8, amp_release=1.5, drift=0.2)),
        ("Jump Lead", "LEAD", dict(cutoff=3400, resonance=0.3, filter_env_amount=1.2, amp_attack=0.02, amp_decay=0.3, amp_sustain=0.75, amp_release=0.4, pulse_width=0.4, pitch_env_amount=1.2, glide=0.05, detune_cents=6)),
        ("Funk Stab", "KEYS", dict(amp_attack=0.008, amp_decay=0.22, amp_sustain=0.15, amp_release=0.3, cutoff=3200, filter_env_amount=3.0, pitch_env_amount=0.5, detune_cents=8)),
        ("Dream Keys", "KEYS", dict(wave1=TRI, detune_cents=6, cutoff=2600, amp_attack=0.04, amp_decay=0.8, amp_sustain=0.5, amp_release=0.9, filter_env_amount=1.6)),
        ("Chorus Brass", "BRASS", dict(detune_cents=18, cutoff=2400, osc_mix=0.6, amp_attack=0.08, amp_decay=0.4, amp_sustain=0.7, amp_release=0.8, lfo_rate=2.5, lfo_depth=0.2)),
        ("Big Chords", "PAD", dict(cutoff=2000, detune_cents=10, amp_attack=0.12, amp_decay=0.5, amp_sustain=0.8, amp_release=1.0, resonance=0.15, filter_env_amount=1.4, pulse_width=0.44)),
    ],
    [  # PROPHET -- vintage poly, Poly Mod
        ("Vintage Brass", "BRASS", dict(amp_attack=0.07, amp_decay=0.4, amp_sustain=0.65, amp_release=0.6, cutoff=1900, resonance=0.2, filter_env_amount=1.8, poly_mod=0.15)),
        ("Evolving Pad", "PAD", dict(amp_attack=0.25, amp_decay=0.7, amp_sustain=0.75, amp_release=1.2, cutoff=1600, poly_mod=0.35, detune_cents=6, lfo_rate=1.2, lfo_depth=0.2, drift=0.2)),
        ("Poly Keys", "KEYS", dict(amp_attack=0.02, amp_decay=0.4, amp_sustain=0.45, amp_release=0.5, cutoff=2400, filter_env_amount=2.0, poly_mod=0.2)),
        ("Sharp Stab", "KEYS", dict(amp_attack=0.008, amp_decay=0.25, amp_sustain=0.2, amp_release=0.35, cutoff=3000, resonance=0.35, filter_env_amount=2.8, poly_mod=0.3)),
        ("Hollow Lead", "LEAD", dict(wave1=PULSE, pulse_width=0.28, cutoff=2000, poly_mod=0.25, amp_attack=0.03, amp_decay=0.35, amp_sustain=0.7, amp_release=0.45, glide=0.04)),
        ("Motion Pad", "PAD", dict(lfo_rate=0.8, lfo_depth=0.3, poly_mod=0.35, cutoff=1700, amp_attack=0.35, amp_decay=1.0, amp_sustain=0.7, amp_release=1.4, detune_cents=8, drift=0.2)),
        ("Classic Strings", "STRING", dict(wave2=TRI, amp_attack=0.2, amp_decay=0.5, amp_sustain=0.75, amp_release=1.1, cutoff=1800, detune_cents=9, poly_mod=0.15)),
        ("Glass Lead", "LEAD", dict(cutoff=3800, resonance=0.32, poly_mod=0.2, amp_attack=0.015, amp_decay=0.3, amp_sustain=0.65, amp_release=0.5, detune_cents=4, pulse_width=0.42, filter_env_amount=1.5)),
        ("Night Drive", "LEAD", dict(cutoff=1200, resonance=0.28, poly_mod=0.35, lfo_rate=3.0, lfo_depth=0.25, amp_attack=0.06, amp_decay=0.4, amp_sustain=0.8, amp_release=0.55)),
        ("Sequential", "KEYS", dict(amp_attack=0.01, amp_decay=0.3, amp_sustain=0.5, amp_release=0.4, cutoff=2200, poly_mod=0.3, lfo_rate=6.5, lfo_depth=0.18, pulse_width=0.36)),
    ],
]

def clamp_patch(p):
    out = dict(p)
    for k, (lo, hi) in RANGES.items():
        out[k] = min(hi, max(lo, float(out[k])))
    out["poles"] = 2 if int(out["poles"]) == 2 else 4
    out["wave1"] = min(2, max(0, int(out["wave1"])))
    out["wave2"] = min(2, max(0, int(out["wave2"])))
    return out

def variant(core, kind):
    p = dict(core)
    if kind == 0:
        pass
    elif kind == 1:  # Bright
        p["cutoff"] *= 1.9; p["resonance"] = p["resonance"] + 0.18
        p["filter_env_amount"] += 0.35; p["amp_attack"] *= 0.6
    elif kind == 2:  # Dark (level is normalized afterwards, per preset)
        p["cutoff"] *= 0.42; p["resonance"] *= 0.45; p["filter_env_amount"] *= 0.55
        p["amp_attack"] *= 1.8
    else:  # Wild
        p["detune_cents"] += 8; p["lfo_depth"] = min(1.0, p["lfo_depth"] + 0.3)
        p["drift"] = min(1.0, p["drift"] + 0.22); p["amp_attack"] *= 0.5; p["amp_release"] *= 0.7
        p["drive"] = min(3.0, p["drive"] + 0.7); p["poly_mod"] = min(1.0, p["poly_mod"] + 0.15)
        p["pitch_env_amount"] = min(2.0, p["pitch_env_amount"] + 0.4); p["resonance"] += 0.12
    return clamp_patch(p)

SUFFIX = ["", " Bright", " Dark", " Wild"]

# Supplied starter bank (8 per motor), transcribed verbatim.
# Tuple: name, cat, cutoff, resonance, detune, mix, amp_a, amp_d, amp_s,
# amp_r, filter_env, lfo_depth, pulse_width, drive, wave1, wave2, poles.
# four_load_preset() semantics: start from the motor base patch, override
# those fields; Prophet gets poly_mod=.08+.17*lfo_depth, UB-XA pitch_env=.03.
SUPPLIED = [
    [
        ("Silk Strings", "STRING", 2100, 0.12, 11, 0.52, 0.34, 0.8, 0.8, 1.6, 1.5, 0.16, 0.46, 0.0, SAW, PULSE, 2),
        ("Crystal Pad", "PAD", 3200, 0.09, 7, 0.65, 0.65, 1.1, 0.73, 2.4, 1.3, 0.22, 0.45, 0.0, TRI, PULSE, 2),
        ("Sunrise Brass", "BRASS", 1550, 0.32, 5, 0.64, 0.04, 0.25, 0.76, 0.42, 2.4, 0.08, 0.48, 0.0, SAW, SAW, 4),
        ("Octave Lead", "LEAD", 4200, 0.18, 2, 0.35, 0.008, 0.16, 0.9, 0.22, 1.1, 0.19, 0.47, 0.0, SAW, PULSE, 2),
        ("Velvet Keys", "KEYS", 2950, 0.14, 4, 0.47, 0.012, 0.9, 0.35, 0.52, 2.1, 0.05, 0.55, 0.0, PULSE, TRI, 2),
        ("Wide Ensemble", "PAD", 2600, 0.21, 19, 0.58, 0.21, 0.65, 0.78, 1.5, 1.7, 0.14, 0.5, 0.0, SAW, SAW, 2),
        ("Soft Pluck", "KEYS", 1750, 0.12, 7, 0.42, 0.004, 0.18, 0.03, 0.19, 3.5, 0.03, 0.5, 0.0, SAW, PULSE, 4),
        ("Neon Sweep", "PAD", 950, 0.65, 9, 0.5, 0.46, 0.75, 0.68, 1.9, 3.2, 0.26, 0.44, 0.0, SAW, PULSE, 4),
    ],
    [
        ("Deep Sub Bass", "BASS", 310, 0.05, 0, 0.2, 0.004, 0.22, 0.82, 0.19, 1.5, 0.0, 0.5, 1.3, TRI, SAW, 4),
        ("Fat Ladder Bass", "BASS", 770, 0.27, 4, 0.58, 0.003, 0.27, 0.68, 0.22, 3.1, 0.02, 0.53, 1.6, SAW, PULSE, 4),
        ("Funky Filter Bass", "BASS", 420, 0.62, 2, 0.72, 0.004, 0.18, 0.3, 0.16, 4.6, 0.03, 0.4, 1.5, PULSE, SAW, 4),
        ("Acid Solo", "LEAD", 1100, 0.78, 5, 0.6, 0.007, 0.24, 0.48, 0.22, 4.5, 0.14, 0.48, 1.3, SAW, PULSE, 4),
        ("Vintage Lead", "LEAD", 2300, 0.18, 8, 0.61, 0.015, 0.35, 0.88, 0.4, 2.0, 0.11, 0.5, 0.9, SAW, SAW, 4),
        ("Rubber Bass", "BASS", 570, 0.48, 2, 0.55, 0.004, 0.28, 0.5, 0.18, 3.1, 0.04, 0.39, 1.2, PULSE, TRI, 4),
        ("Warm Synth Flute", "LEAD", 1750, 0.1, 1, 0.1, 0.07, 0.55, 0.76, 0.5, 1.5, 0.07, 0.52, 0.25, TRI, TRI, 4),
        ("Growling Lead", "LEAD", 850, 0.56, 6, 0.59, 0.012, 0.22, 0.84, 0.44, 3.8, 0.27, 0.45, 1.9, SAW, PULSE, 4),
    ],
    [
        ("Classic Brass", "BRASS", 1450, 0.21, 10, 0.55, 0.035, 0.3, 0.75, 0.65, 2.3, 0.06, 0.48, 0.0, SAW, SAW, 2),
        ("Warm Poly Pad", "PAD", 1300, 0.13, 14, 0.62, 0.42, 0.85, 0.79, 2.3, 1.25, 0.12, 0.48, 0.0, SAW, PULSE, 2),
        ("Big Unison Lead", "LEAD", 2850, 0.27, 20, 0.56, 0.009, 0.2, 0.87, 0.5, 1.9, 0.06, 0.43, 0.0, SAW, SAW, 4),
        ("Dark Strings", "STRING", 760, 0.18, 11, 0.67, 0.22, 0.6, 0.76, 1.35, 1.7, 0.14, 0.5, 0.0, SAW, PULSE, 2),
        ("Ober Keys", "KEYS", 3200, 0.12, 6, 0.49, 0.013, 0.52, 0.42, 0.48, 1.7, 0.04, 0.52, 0.0, PULSE, SAW, 2),
        ("Slow Horizon", "PAD", 850, 0.31, 16, 0.42, 1.05, 1.3, 0.69, 3.2, 2.8, 0.18, 0.55, 0.0, TRI, PULSE, 4),
        ("Punchy Synth Comp", "KEYS", 1650, 0.26, 5, 0.53, 0.009, 0.22, 0.55, 0.34, 3.1, 0.06, 0.43, 0.0, SAW, PULSE, 2),
        ("Resonant Sweep", "PAD", 680, 0.71, 13, 0.64, 0.52, 1.0, 0.7, 2.0, 4.6, 0.17, 0.36, 0.0, PULSE, SAW, 4),
    ],
    [
        ("Poly Brass", "BRASS", 1800, 0.24, 6, 0.5, 0.028, 0.29, 0.66, 0.55, 2.4, 0.09, 0.49, 0.0, SAW, PULSE, 4),
        ("Vintage Poly Keys", "KEYS", 2300, 0.21, 4, 0.65, 0.012, 0.47, 0.38, 0.49, 2.1, 0.1, 0.45, 0.0, PULSE, SAW, 4),
        ("Analog Pad", "PAD", 1200, 0.16, 10, 0.48, 0.53, 0.94, 0.76, 2.2, 1.4, 0.18, 0.51, 0.0, SAW, PULSE, 4),
        ("Sync-ish Lead", "LEAD", 2950, 0.38, 3, 0.58, 0.009, 0.32, 0.8, 0.44, 2.1, 0.16, 0.5, 0.0, SAW, SAW, 4),
        ("Prophet Pluck", "KEYS", 2400, 0.26, 1, 0.35, 0.002, 0.13, 0.02, 0.29, 3.3, 0.04, 0.43, 0.0, SAW, PULSE, 4),
        ("Lo-Fi Organ", "KEYS", 1800, 0.08, 1, 0.5, 0.008, 0.22, 0.9, 0.2, 0.55, 0.03, 0.5, 0.0, PULSE, TRI, 2),
        ("Moving Texture", "PAD", 950, 0.55, 8, 0.61, 0.7, 1.15, 0.7, 2.8, 3.4, 0.28, 0.44, 0.0, SAW, PULSE, 4),
        ("Soft Poly Lead", "LEAD", 2800, 0.1, 4, 0.4, 0.02, 0.27, 0.75, 0.38, 1.7, 0.1, 0.55, 0.0, TRI, SAW, 4),
    ],
]

# Two extra cores per motor (full 4-variant treatment), names disjoint
# from the supplied bank: indices into CORES above.
EXTRA_CORES = {0: [5, 7], 1: [6, 8], 2: [4, 7], 3: [1, 9]}

def supplied_patch(m, t):
    (name, cat, cut, res, det, mix, aa, ad, asu, ar, fenv, ldep, pw, drive, w1, w2, poles) = t
    p = dict(MOTOR_BASE[m])
    p.update(cutoff=cut, resonance=res, detune_cents=det, osc_mix=mix,
             amp_attack=aa, amp_decay=ad, amp_sustain=asu, amp_release=ar,
             filter_env_amount=fenv, lfo_depth=ldep, pulse_width=pw, drive=drive,
             wave1=w1, wave2=w2, poles=poles)
    if m == 3:
        p["poly_mod"] = 0.08 + 0.17 * ldep
    if m == 2:
        p["pitch_env_amount"] = 0.03
    return clamp_patch(p)

# Normalized patch levels -- the only source of `level` for the bank.
# Every preset was rendered through four_motors.c at the firmware
# defaults (master=1, mix=1, pan=0; single notes 36/55/72, vel .85,
# 2 s gate) and scaled so the median-pitch gate RMS is 0.15 with no
# single-note peak above 0.60 (per-preset gain = min of the two,
# capped at the 1.6 range max). Median level .36 -> .92 over the old
# bank, plus unity master/mix: ~+11 dB and a far tighter spread.
# Re-measure the same way after changing a core voicing and adjust
# the affected entries by the residual gain.
NORMALIZED_LEVELS = [
    [  # motor 0
        0.6464, 0.5980, 1.1344, 0.7446, 1.0255, 1.0473, 1.2839, 1.0522, 0.7598, 0.6452,
        0.7186, 0.7272, 0.6110, 0.6586, 1.2438, 1.0048, 1.2586, 0.8645, 0.6802, 0.7907,
        1.2126, 0.9235, 1.1862, 1.1001, 0.9711, 0.9837, 1.3656, 1.5248, 1.4037, 1.1374,
        0.9128, 1.0681, 0.9841, 1.1683, 0.9043, 1.0784, 1.5335, 1.5482, 1.2957, 1.6000,
    ],
    [  # motor 1
        0.4169, 0.5591, 1.1369, 1.0356, 0.5144, 0.9488, 0.5557, 0.5644, 0.5040, 0.6225,
        0.4177, 0.6447, 0.4893, 0.5839, 1.1299, 1.2042, 1.0170, 1.0652, 0.8622, 0.9784,
        0.6291, 0.4586, 0.5466, 1.0391, 0.7139, 0.9737, 0.6652, 0.5329, 0.5362, 0.6065,
        0.4364, 0.5799, 0.3771, 0.4541, 0.3839, 0.3944, 0.4006, 0.4857, 0.4167, 0.4087,
    ],
    [  # motor 2
        1.0707, 0.6014, 1.0168, 0.6029, 1.1038, 0.9928, 1.0294, 1.0282, 1.0955, 0.9863,
        1.0932, 0.6845, 0.6030, 0.6479, 1.1277, 0.8927, 1.1136, 0.6867, 0.5818, 0.6207,
        1.1017, 1.0137, 1.0916, 1.0791, 1.0349, 1.0144, 1.1225, 0.8893, 1.0947, 1.2355,
        1.0189, 1.0659, 0.6611, 0.7678, 0.6733, 0.7218, 1.0893, 1.2853, 0.9936, 1.0801,
    ],
    [  # motor 3
        0.8600, 1.1332, 0.6644, 0.9648, 1.3528, 0.4693, 0.7668, 0.7962, 0.9762, 0.7697,
        0.8982, 1.0429, 1.5226, 1.0797, 0.7601, 0.7066, 0.7319, 0.9544, 0.8227, 0.9849,
        1.3059, 1.6000, 1.2946, 0.5678, 0.4480, 0.5446, 0.8147, 0.6932, 0.7930, 0.9700,
        0.7404, 0.9192, 0.6722, 0.7803, 0.6687, 0.7503, 0.9761, 1.1109, 0.9295, 1.1040,
    ],
]

def build():
    motors = []
    for m in range(4):
        rows = []
        supplied = [(t[0], t[1], supplied_patch(m, t)) for t in SUPPLIED[m]]
        # 1-8: the supplied presets exactly as given.
        rows.extend((n, c, p) for n, c, p in supplied)
        # 9-32: Bright/Dark/Wild variants of each supplied preset.
        for n, c, core in supplied:
            for k in (1, 2, 3):
                rows.append((n + SUFFIX[k], c, variant(core, k)))
        # 33-40: two extra cores, all four variants.
        for idx in EXTRA_CORES[m]:
            name, cat, over = CORES[m][idx]
            core = clamp_patch({**MOTOR_BASE[m], **over})
            for k in range(4):
                rows.append((name + SUFFIX[k], cat, variant(core, k)))
        assert len(rows) == 40, (m, len(rows))
        # Measured normalization overrides every authored level (see table).
        rows = [(n, c, {**p, "level": NORMALIZED_LEVELS[m][i]})
                for i, (n, c, p) in enumerate(rows)]
        motors.append(rows)
    return motors

def fmt(v):
    return repr(float(v))

def main():
    motors = build()
    lines = []
    lines.append("/* Generated by tools/make_presets.py -- do not edit by hand.")
    lines.append(" * 40 presets per motor (10 cores x base/Bright/Dark/Wild), 160 total.")
    lines.append(" * Field order: FourPreset in four_motors.h. */")
    lines.append("static const FourPreset FOUR_PRESETS[FM_MOTORS][FM_PRESETS_PER_MOTOR] = {")
    for m in range(4):
        lines.append("  { /* motor %d */" % m)
        for name, cat, p in motors[m]:
            vals = []
            for f in FIELDS:
                vals.append(str(int(p[f])) if f in INT_FIELDS else fmt(p[f]) + "f")
            lines.append("    { %s }, /* %s */" % (", ".join(vals), name))
        lines.append("  },")
    lines.append("};")
    lines.append("static const char *const FOUR_PRESET_NAMES[FM_MOTORS][FM_PRESETS_PER_MOTOR] = {")
    for m in range(4):
        names = ", ".join(json.dumps(n) for n, _, _ in motors[m])
        lines.append("  { %s }," % names)
    lines.append("};")
    lines.append("static const char *const FOUR_PRESET_CATS[FM_MOTORS][FM_PRESETS_PER_MOTOR] = {")
    for m in range(4):
        cats = ", ".join(json.dumps(c) for _, c, _ in motors[m])
        lines.append("  { %s }," % cats)
    lines.append("};")
    out_h = ROOT / "firmware" / "four" / "presets.generated.h"
    out_h.parent.mkdir(parents=True, exist_ok=True)
    out_h.write_text("\n".join(lines) + "\n", encoding="utf-8")

    flat = []
    for m in range(4):
        for i, (n, c, _) in enumerate(motors[m]):
            flat.append({"m": m, "i": i, "name": n, "cat": c})
    out_js = ROOT / "firmware" / "four" / "editor" / "presets.generated.js"
    out_js.parent.mkdir(parents=True, exist_ok=True)
    out_js.write_text("window.FOUR_PRESETS = " + json.dumps(flat) + ";\n", encoding="utf-8")
    print("wrote", out_h.relative_to(ROOT), "and", out_js.relative_to(ROOT))
    print("presets:", sum(len(r) for r in motors))

if __name__ == "__main__":
    main()
