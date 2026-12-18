# Third-party notices - four

Version 1.0.0. Original work: Copyright (c) 2026 Kester Simm, licensed under Apache-2.0
(see `LICENSE`). The firmware zip also contains the full text of the notices
below under `licenses/`, plus this file and the cheat sheet.

The four-motor DSP core (`firmware/four/four_motors.c`) is adapted from the
supplied portable C11 four-motor core by the author (Jupiter-8 / Minimoog /
UB-Xa / Prophet-5 inspired, independent approximation, not circuit-accurate
emulation), ported to the VIBE FM SDK math. Its starter preset bank
(8 presets per motor) is included verbatim as presets 1-8 of each motor.

| Component | Licence | Notice in this repository |
| --- | --- | --- |
| VIBE FM SDK | Apache-2.0 | NOTICE.txt and sdk/LICENSE |

The VIBE FM SDK is Copyright 2026 Sven Trogus (zvenson), Apache-2.0. "VIBE FM"
is a trademark of Sven Trogus; see `sdk/NOTICE` for the trademark note. Display
font glyphs in the SDK are JetBrains Mono and Archivo, SIL Open Font License 1.1.

The `sounds` value in `fmhub.json` describes every sound carried by this
repository and firmware. No other recorded audio is bundled. Instrument names
(Jupiter, Minimoog, UB-Xa, Prophet) refer to the architectures that inspired
the engines; no code, presets or samples from those instruments are used.
