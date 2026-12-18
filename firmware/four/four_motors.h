/* FOUR SEASONS -- portable DSP core for VIBE FM.
 * Inspired by Jupiter-8, Minimoog Model D, OB-Xa, Prophet-5 architectures.
 * Independent approximation, NOT circuit-accurate emulation.
 *
 * Based on the supplied four_motors.c core, ported to the VIBE FM SDK's
 * no-libc math, then revised where the original sounded wrong:
 *  - ADSRs use literal segment times (the original exponential time
 *    constants made attacks take ~7x and releases ~9x their nominal
 *    times, smearing every note; coefficients are series-accurate --
 *    see FourEnv in this header).
 *  - The filter cascade compensates its effective cutoff (a cascade of
 *    identical one-poles reaches -3 dB well below the stage frequency)
 *    and the resonance feedback level loss.
 *  - PWM scales with LFO depth; Jupiter/UB-Xa/Prophet get mild keyboard
 *    tracking (the Mini, like the original, has none); the mono Mini is
 *    true legato with a held-note stack and glide.
 *  - Plus a Prophet Poly Mod that is zero-mean (settles in tune), a glide
 *    term, and a block-rate pitch-bend factor.
 * No heap, no libc calls: safe inside vibe_on_audio.
 *
 * Host demo (desktop only, NOT the firmware build):
 *   cc -O2 -std=c11 -DFOUR_DEMO four_motors.c -lm -o four_demo
 *   ./four_demo   ->  four_motors_demo.wav
 */
#ifndef FOUR_MOTORS_H
#define FOUR_MOTORS_H

#include <stdint.h>
#include <stddef.h>

#define FM_PI 3.14159265358979323846f
#define FM_VOICES 8
#define FM_MOTORS 4
#define FM_PRESETS_PER_MOTOR 40
#define FM_SR_MIN 8000.f
#define FM_SR_MAX 192000.f

typedef enum { MOTOR_JUPITER, MOTOR_MINIMOOG, MOTOR_UBXA, MOTOR_PROPHET } Motor;
typedef enum { WAVE_SAW, WAVE_PULSE, WAVE_TRIANGLE } Wave;
typedef struct {
  float attack, decay, sustain, release;
} ADSR;
typedef struct {
  float osc_mix, detune_cents, cutoff, resonance, filter_env_amount;
  float lfo_rate, lfo_depth, pulse_width, drift, drive;
  float poly_mod, pitch_env_amount, glide, level;
  int poles; /* 2 or 4 */
  Wave wave1, wave2;
  ADSR amp, filter;
} Patch;
/* Preset storage: same values as Patch, in the generator's fixed order. */
typedef struct {
  float osc_mix, detune_cents, cutoff, resonance, filter_env_amount;
  float lfo_rate, lfo_depth, pulse_width, drift, drive;
  float poly_mod, pitch_env_amount, glide;
  int poles;
  int wave1, wave2;
  float level;
  float amp_attack, amp_decay, amp_sustain, amp_release;
  float filt_attack, filt_decay, filt_sustain, filt_release;
} FourPreset;
/* ADSR with literal segment times (linear attack; decay/release reach
 * ~95% in their nominal time). Coefficients are computed with a series
 * for exp(-y) at tiny per-sample y -- vd_exp2/vd_coef polynomials carry
 * ~1e-4 relative error there, which compounds per sample and makes
 * decays/releases several times too fast. See env_coef() in the .c. */
typedef struct {
  float level, a_inc, d_coef, r_coef, sustain;
  int stage; /* 0 off, 1 attack, 2 decay/sustain, 3 release */
} FourEnv;
typedef struct {
  int note, active, gate;
  uint64_t age;
  float phase[3], filter_stage[4], last_b, glide_freq, base_freq;
  float drift, velocity;
  FourEnv amp_env, filt_env;
} Voice;
typedef struct {
  Patch patch;
  Voice voices[FM_VOICES];
  float lfo_phase, level, pan;
  /* Per-block coefficient cache (computed in four_render, audio flow only). */
  float detune_factor, glide_coeff;
  int enabled, mono;
  /* Mono (Minimoog) held-note stack for legato / last-note priority. */
  uint8_t held[FM_VOICES];
  uint8_t held_vel[FM_VOICES];
  int held_n;
} MotorState;
typedef struct {
  float sr, master;
  float bend_semi;    /* pitch bend, semitones (-12..12), set once per block */
  float bend_factor;  /* vd_exp2(bend_semi/12), computed once per render block */
  uint32_t rng;
  uint64_t counter;
  MotorState motors[FM_MOTORS];
} FourSynth;

void four_init(FourSynth *s, float samplerate, uint32_t seed);
void four_note_on(FourSynth *s, int motor, int note, float velocity);
void four_note_off(FourSynth *s, int motor, int note);
void four_all_notes_off(FourSynth *s);
void four_set_patch(FourSynth *s, int motor, const Patch *p);
int four_active_voices(const FourSynth *s);
/* Stereo interleaved output (out[2*i], out[2*i+1]); overwrites each call. */
void four_render(FourSynth *s, float *out_l, float *out_r, int frames);

#endif
