# FOUR SEASONS

A VIBE FM firmware: **one instrument, four classic-inspired synth engines** —
Jupiter, Minimoog, UB-Xa and Prophet flavour — each with its own 40-preset
bank (**160 presets total**), its own parameters, and its own mixer strip.
One synth plays at a time by default: choose a motor and it sounds from
the keys/MIDI while the others mute. **F5** toggles ALL mode, layering
all four synths together.

These are independent approximations inspired by the original instruments'
architectures, not circuit-accurate emulations and not ports of any
existing synth code.

## The four seasons

| Motor | Character | Engine |
|---|---|---|
| **Jupiter** | Lush pads, strings, brass | Dual oscillators, PWM, detune, 2-pole filter, slow envelopes |
| **Minimoog** | Powerful bass, leads | Mono (legato glide), three oscillators, nonlinear tanh mixer, ladder-inspired 4-pole filter with drive |
| **UB-Xa** | Wide brass, warm pads | Dual oscillators, wide detune, pitch envelope on Osc B, 2-pole filter |
| **Prophet** | Vintage polysynth, evolving textures | Dual oscillators, Poly Mod routing (Osc B + filter env → Osc A/filter), resonant 4-pole filter |

Shared core (based on the supplied portable C core, ported to the SDK's
`vd_*` math and revised where the original sounded wrong): PolyBLEP
saw/pulse/triangle oscillators, per-voice ADSR amp + filter envelopes with
literal segment times, resonant 2/4-pole cascade with effective-cutoff and
level compensation, depth-scaled PWM, mild keyboard tracking on the poly
motors, LFO (pitch, PWM, filter), vintage per-voice drift, stereo
positioning, pitch bend. The Minimoog motor is true legato (held-note
stack + glide); the Prophet's Poly Mod is zero-mean so it settles in tune.

## Presets — 40 per motor

- Presets **1–8** of each motor are the supplied starter bank, verbatim
  (e.g. Jupiter *Silk Strings*, Minimoog *Fat Ladder Bass*, UB-Xa
  *Classic Brass*, Prophet *Poly Brass*).
- Every supplied preset also appears as **Bright / Dark / Wild** variants.
- Two extra core patches per motor complete the bank of 40.

The bank is generated: edit `tools/make_presets.py`, run it, and both
`firmware/four/presets.generated.h` and the Editor's preset list are
regenerated. Parameter ids are stable (`jup_cutoff`, `mini_drive`, …);
each motor has its own full parameter set (25 per motor) plus `master`
and the SDK-11 mixer convention (`mix_1_level` … `mix_4_solo`,
`mix_select` = motor to edit), so DAW automation and the Editor can
address every motor independently.

## Playing it

- **Keys / MIDI / DAW / PC keyboard** play the selected motor.
  In the browser emulator the computer keyboard drives the device keys;
  in the custom Editor page the piano is playable with the mouse, touch,
  or your computer keyboard (Z-row / Q-row, ←/→ octave).
- **K1–K6**: MOTORS · SOUND · ENV · LFO · BANK · HELP.
- **ENCODER A** selects the motor to play/edit (the others mute);
  **DATA / F1 / F2** steps its presets; **ENCODERS 1–4** turn the four
  values shown (on MOTORS: the four motor levels, SHIFT for pans);
  **ENCODER B** pages values.
- **Pads 1–16** play notes C3 up. **F3 / F4** previous/next motor, **F5** toggles ONE/ALL play mode
  (SHIFT+F5 resets the edited motor to preset 1),
  **F6** panic. **HOME** shows the controls; hold **ENTER** for FOCUS.
- **PLAY / STOP** (or the Editor's PLAY DEMO button): starts/stops the demo
  phrase — pad + bass + arpeggio over Cmaj7–Am7–Fmaj7–Gadd9 at the DAW tempo
  (112 BPM standalone). Switch motors/presets while it plays to audition
  them on the phrase. A rendered tour of all four seasons is in
  `screenshots/demo.wav` (script: `firmware/four/wasmtest-demo.json`).

State (all parameters + preset selections) is saved on `VIBE_EV_SAVE`
and restored at startup.

## Repository layout

```
firmware/four/             firmware: main.c (VIBE shell), four_motors.c/.h (DSP core),
                           presets.generated.h, editor/, firmware.json, icon.png, wasmtest.json
tools/make_presets.py      generates presets.generated.h + editor/presets.generated.js
tools/make_icon.py         generates firmware/four/icon.png (stdlib only)
sdk/                       vendored VIBE FM SDK (Apache-2.0), pinned in scripts/fetch-sdk.sh
scripts/build.ps1          Windows build entry point
scripts/build.sh           Linux/macOS build entry point
.github/workflows/build.yml  build, vibe-check and scripted render
```

## Build

Requirements: Zig 0.13.0, Node.js 24, Python 3.

```powershell
python tools/make_presets.py
python tools/make_icon.py
.\scripts\build.ps1
```

That produces `sdk/build/four.wasm` and `sdk/build/four.zip`. Drop the zip
onto the VIBE FM VST window, or load the folder in the emulator.

On Linux / macOS:

```sh
python3 tools/make_presets.py
python3 tools/make_icon.py
sh sdk/tools/build.sh ../firmware/four
```

## Validate

```sh
node sdk/tools/vibe-check.mjs sdk/build/four.wasm --manifest firmware/four/firmware.json --seconds 5
node sdk/tools/wasmtest.mjs sdk/build/four.wasm firmware/four/wasmtest.json sdk/build/four-test
python3 sdk/tools/emulator.py
```

## Standalone DSP demo

The DSP core keeps the supplied desktop demo:

```sh
cc -O2 -std=c11 -DFOUR_DEMO -Isdk/sdk/include firmware/four/four_motors.c sdk/sdk/src/vibe_sdk.c -lm -o four_demo
./four_demo   # renders four_motors_demo.wav
```

## Limitations / next steps

- Mixer strips exist (`mix_*`), but there is no per-motor FX send yet.
- Filter models are simplified cascades, not calibrated ladder/SEM/SSM
  models; oscillator sync and unison stacking are not implemented.
- No sustain-pedal deferral: CC64 note-offs release immediately.
