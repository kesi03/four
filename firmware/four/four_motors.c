/* FOUR SEASONS: portable DSP core for VIBE FM integration.
 * Inspired by Jupiter-8, Minimoog Model D, UB-Xa and Prophet-5 architectures.
 * Independent approximation, NOT circuit-accurate emulation.
 *
 * Ported from the supplied four_motors.c: libc math (exp2f/expf/tanhf/sinf/
 * floorf/fabsf/sqrtf) replaced by the VIBE FM SDK's vd_* equivalents, the
 * interleaved render replaced by separate L/R buffers, and a glide term
 * (mainly the mono Minimoog) plus a per-block pitch-bend factor added.
 * Everything here is allocation-free and belongs to the audio flow.
 */
#include "four_motors.h"
#include "vibe_dsp.h"

static void fm_zero(void *p, size_t n)
{
  unsigned char *b = (unsigned char *)p;
  while (n--) *b++ = 0;
}
static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static float rnd(FourSynth *s)
{
  uint32_t x = s->rng;
  x ^= x << 13; x ^= x >> 17; x ^= x << 5;
  s->rng = x;
  return (float)(x >> 8) * (2.f / 16777216.f) - 1.f;
}
static float freq_midi(int note) { return 440.f * vd_exp2(((float)note - 69.f) / 12.f); }
static float wrapf(float x)
{
  float i = (float)(int)x; /* truncates toward zero */
  if (x >= 0.f) return x - i;
  i = x - i;                 /* in (-1, 0] */
  return i <= -1.f ? i + 1.f : (i < 0.f ? i + 1.f : i);
}
static float polyblep(float t, float dt)
{
  if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
  if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
  return 0.f;
}
static float osc(Wave type, float phase, float dt, float pw)
{
  float v;
  if (type == WAVE_SAW) return 2.f * phase - 1.f - polyblep(phase, dt);
  if (type == WAVE_PULSE)
  {
    v = (phase < pw ? 1.f : -1.f);
    v += polyblep(phase, dt);
    v -= polyblep(wrapf(phase - pw), dt);
    return v;
  }
  /* A simple triangle without BLEP integration. */
  return 1.f - 4.f * vd_absf(phase - .5f);
}
static void patch_default(Motor m, Patch *p)
{
  fm_zero(p, sizeof(*p));
  p->osc_mix = .5f; p->detune_cents = 5; p->cutoff = 2400; p->resonance = .15f;
  p->filter_env_amount = 1.2f; p->lfo_rate = 4.f; p->pulse_width = .5f;
  p->drift = .12f; p->level = .85f; p->poles = 4; /* ~normalized preset median; firmware applies preset levels anyway */
  p->amp = (ADSR){ .01f, .3f, .7f, .35f };
  p->filter = (ADSR){ .02f, .4f, .15f, .5f };
  p->wave1 = WAVE_SAW; p->wave2 = WAVE_PULSE;
  switch (m)
  {
  case MOTOR_JUPITER:
    p->detune_cents = 7; p->cutoff = 2600; p->poles = 2; p->lfo_depth = .1f;
    p->amp.attack = .10f; p->amp.release = .9f; break;
  case MOTOR_MINIMOOG:
    p->detune_cents = 3; p->cutoff = 850; p->resonance = .1f; p->drive = 1.2f;
    p->osc_mix = .65f; p->amp.sustain = .8f; p->amp.release = .22f; p->glide = .05f; break;
  case MOTOR_UBXA:
    p->detune_cents = 12; p->cutoff = 1700; p->poles = 2;
    p->amp.attack = .045f; p->amp.release = .75f; p->lfo_depth = .07f; p->glide = .02f; break;
  case MOTOR_PROPHET:
    p->detune_cents = 4; p->cutoff = 1450; p->poly_mod = .10f;
    p->amp.attack = .055f; p->amp.release = .55f; p->glide = .015f; break;
  }
}
void four_init(FourSynth *s, float samplerate, uint32_t seed)
{
  int i;
  if (!s) return;
  fm_zero(s, sizeof(*s));
  s->sr = clampf(samplerate, FM_SR_MIN, FM_SR_MAX);
  s->master = 1.f; /* unity: loudness lives in the (normalized) preset levels, not a master trim */
  s->bend_factor = 1.f;
  s->rng = seed ? seed : 0x826ab31u;
  for (i = 0; i < FM_MOTORS; i++)
  {
    MotorState *m = &s->motors[i];
    patch_default((Motor)i, &m->patch);
    m->level = 1.f; m->enabled = 1; m->mono = (i == MOTOR_MINIMOOG);
  }
}
/* Envelopes: attack is linear over exactly `attack` seconds, decay and
 * release reach ~95% in their nominal times -- unlike the original
 * time-constant form, where a 0.34 s attack took ~2.4 s to bloom and a
 * 1.6 s release rang for ~14 s. Coefficients use a series expansion for
 * exp(-y) at the tiny per-sample exponents involved (y < 0.25 here):
 * vd_exp2's polynomial carries ~1e-4 relative error there, which when
 * compounded per sample makes decays/releases several times too fast. */
static float env_coef(float t, float sr)
{
  float y = 3.f / (t * sr); /* exp(-y): ~95% of the way in t seconds */
  if (y < .25f)
  {
    float y2 = y * y;
    return 1.f - y + y2 * .5f - y2 * y * (1.f / 6.f);
  }
  return vd_exp2(-y * 1.442695f);
}
static void env_set_fm(FourEnv *e, float a, float d, float s, float r, float sr)
{
  e->a_inc = a > .0005f ? 1.f / (a * sr) : 1.f;
  e->d_coef = env_coef(d, sr);
  e->r_coef = env_coef(r, sr);
  e->sustain = s;
}
static void env_gate_fm(FourEnv *e, int on) { e->stage = on ? 1 : (e->stage ? 3 : 0); }
static float env_next_fm(FourEnv *e)
{
  switch (e->stage)
  {
  case 1:
    e->level += e->a_inc;
    if (e->level >= 1.f) { e->level = 1.f; e->stage = 2; }
    break;
  case 2:
    e->level = e->sustain + (e->level - e->sustain) * e->d_coef;
    break;
  case 3:
    e->level *= e->r_coef;
    if (e->level < .0001f) { e->level = 0; e->stage = 0; }
    break;
  default:
    e->level = 0;
  }
  return e->level;
}
static void voice_envs_set(Voice *v, const Patch *p, float sr)
{
  env_set_fm(&v->amp_env, clampf(p->amp.attack, .001f, 30.f),
             clampf(p->amp.decay, .005f, 30.f), clampf(p->amp.sustain, 0, 1),
             clampf(p->amp.release, .02f, 30.f), sr);
  env_set_fm(&v->filt_env, clampf(p->filter.attack, .001f, 30.f),
             clampf(p->filter.decay, .005f, 30.f), clampf(p->filter.sustain, 0, 1),
             clampf(p->filter.release, .02f, 30.f), sr);
}
static void voice_trigger(FourSynth *s, MotorState *m, Voice *v, int note, float velocity)
{
  int i;
  float old_glide = (v->active && v->glide_freq > 0.f) ? v->glide_freq : 0.f;
  fm_zero(v, sizeof(*v));
  v->note = note;
  v->velocity = clampf(velocity, 0, 1);
  v->active = 1; v->gate = 1; v->age = ++s->counter;
  v->drift = rnd(s) * clampf(m->patch.drift, 0, 1);
  for (i = 0; i < 3; i++) v->phase[i] = wrapf(.5f + .13f * i * v->drift);
  v->base_freq = freq_midi(note) * vd_exp2(v->drift * 0.04f);
  v->glide_freq = (old_glide > 0.f && m->patch.glide > .01f) ? old_glide : v->base_freq;
  voice_envs_set(v, &m->patch, s->sr);
  env_gate_fm(&v->amp_env, 1);
  env_gate_fm(&v->filt_env, 1);
}
static int held_find(MotorState *m, int note)
{
  int i;
  for (i = 0; i < m->held_n; i++)
    if (m->held[i] == (uint8_t)note) return i;
  return -1;
}
static void held_remove(MotorState *m, int idx)
{
  int i;
  for (i = idx; i + 1 < m->held_n; i++)
  {
    m->held[i] = m->held[i + 1];
    m->held_vel[i] = m->held_vel[i + 1];
  }
  if (m->held_n > 0) m->held_n--;
}
void four_note_on(FourSynth *s, int motor, int note, float velocity)
{
  MotorState *m;
  Voice *v;
  int idx = -1, i, h;
  if (!s || motor < 0 || motor >= FM_MOTORS || note < 0 || note > 127) return;
  m = &s->motors[motor];
  if (m->mono)
  {
    h = held_find(m, note);
    if (h >= 0) held_remove(m, h);
    if (m->held_n < FM_VOICES)
    {
      m->held[m->held_n] = (uint8_t)note;
      m->held_vel[m->held_n] = (uint8_t)(clampf(velocity, 0, 1) * 127.f + .5f);
      m->held_n++;
    }
    v = &m->voices[0];
    if (v->active && v->gate)
    {
      /* Legato: keep envelopes, filter and phases running; only pitch
       * (gliding from the old note) and velocity change. */
      v->note = note;
      v->velocity = clampf(velocity, 0, 1);
      v->age = ++s->counter;
      v->base_freq = freq_midi(note) * vd_exp2(v->drift * 0.04f);
      voice_envs_set(v, &m->patch, s->sr);
      return;
    }
    voice_trigger(s, m, v, note, velocity);
    return;
  }
  for (i = 0; i < FM_VOICES; i++)
    if (m->voices[i].active && m->voices[i].note == note) { idx = i; break; }
  if (idx < 0)
    for (i = 0; i < FM_VOICES; i++)
      if (!m->voices[i].active) { idx = i; break; }
  if (idx < 0)
  {
    uint64_t oldest = UINT64_MAX;
    for (i = 0; i < FM_VOICES; i++)
      if (m->voices[i].age < oldest) { oldest = m->voices[i].age; idx = i; }
  }
  voice_trigger(s, m, &m->voices[idx], note, velocity);
}
void four_note_off(FourSynth *s, int motor, int note)
{
  MotorState *m;
  Voice *v;
  int i, h;
  if (!s || motor < 0 || motor >= FM_MOTORS) return;
  m = &s->motors[motor];
  if (m->mono)
  {
    h = held_find(m, note);
    if (h >= 0) held_remove(m, h);
    v = &m->voices[0];
    if (!v->active) return;
    if (m->held_n > 0)
    {
      int top = m->held[m->held_n - 1];
      if (v->gate)
      {
        v->note = top; /* legato back to the newest still-held note */
        v->velocity = (float)m->held_vel[m->held_n - 1] * (1.f / 127.f);
        v->base_freq = freq_midi(top) * vd_exp2(v->drift * 0.04f);
        return;
      }
      voice_trigger(s, m, v, top, (float)m->held_vel[m->held_n - 1] * (1.f / 127.f));
      return;
    }
    v->gate = 0;
    env_gate_fm(&v->amp_env, 0);
    env_gate_fm(&v->filt_env, 0);
    return;
  }
  for (i = 0; i < FM_VOICES; i++)
    if (m->voices[i].active && m->voices[i].note == note)
    {
      m->voices[i].gate = 0;
      env_gate_fm(&m->voices[i].amp_env, 0);
      env_gate_fm(&m->voices[i].filt_env, 0);
    }
}
void four_all_notes_off(FourSynth *s)
{
  int m, i;
  if (!s) return;
  for (m = 0; m < FM_MOTORS; m++)
  {
    s->motors[m].held_n = 0;
    for (i = 0; i < FM_VOICES; i++)
    {
      s->motors[m].voices[i].gate = 0;
      env_gate_fm(&s->motors[m].voices[i].amp_env, 0);
      env_gate_fm(&s->motors[m].voices[i].filt_env, 0);
    }
  }
}
void four_set_patch(FourSynth *s, int motor, const Patch *p)
{
  if (s && p && motor >= 0 && motor < FM_MOTORS) s->motors[motor].patch = *p;
}
int four_active_voices(const FourSynth *s)
{
  int n = 0, m, v;
  if (!s) return 0;
  for (m = 0; m < FM_MOTORS; m++)
    for (v = 0; v < FM_VOICES; v++)
      if (s->motors[m].voices[v].active) n++;
  return n;
}
/* Four-pole feedback cascade: deliberately simplified, not a calibrated
 * hardware topology. g = 1 - exp(-2*pi*c/sr)
 *                  == 1 - vd_exp2(-9.064720*c/sr)  (9.064720 = 2*pi*log2(e)).
 * A cascade of n identical one-poles reaches -3 dB at
 * fc0*sqrt(2^(1/n)-1) (0.64*fc0 for 2 poles, 0.43*fc0 for 4), so the stage
 * frequency is pre-scaled to make the effective cutoff match the nominal
 * one, and the output is partly compensated for the feedback loss. */
static float filter_sample(Voice *v, const Patch *p, Motor model, float x, float cutoff, float sr)
{
  int poles = p->poles == 2 ? 2 : 4;
  float c = clampf(cutoff * (poles == 2 ? 1.55f : 2.30f), 20.f, sr * .40f);
  float g = 1.f - vd_exp2(-9.064720f * c / sr);
  float res = clampf(p->resonance, 0, 1) * 3.5f;
  /* Stability: this sequential cascade with feedback from stage 4 goes
   * unstable (exponential blow-up) when g > ~.85 and res > ~2.3, which
   * bright high-resonance presets hit during filter-envelope peaks
   * (g reaches .92 at the sr*.40 clamp above). Taper the feedback only
   * in that extreme-cutoff region so every (g, res) pair stays stable. */
  if (g > .80f)
  {
    float t = (g - .80f) * (1.f / .12f);
    float rmax;
    if (t > 1.f) t = 1.f;
    rmax = 3.5f - 2.5f * t;
    if (res > rmax) res = rmax;
  }
  float input = x - res * clampf(v->filter_stage[3], -8.f, 8.f);
  float out;
  if (model == MOTOR_MINIMOOG) input = vd_tanh(input * (1.f + clampf(p->drive, 0, 4)));
  for (int i = 0; i < 4; i++)
  {
    v->filter_stage[i] += g * (input - v->filter_stage[i]);
    /* Safety bound (legitimate peaks are far below 8): keeps the
     * feedback loop finite even outside the tapered region. */
    v->filter_stage[i] = clampf(v->filter_stage[i], -8.f, 8.f);
    input = v->filter_stage[i];
  }
  out = poles == 2 ? v->filter_stage[1] : v->filter_stage[3];
  return out * (1.f + res * 0.35f);
}
static float voice_sample(FourSynth *s, Motor model, MotorState *m, Voice *v, float lfo)
{
  const Patch *p = &m->patch;
  float sr = s->sr;
  float a = env_next_fm(&v->amp_env);
  float fe = env_next_fm(&v->filt_env);
  float f, det, phaseMod = 0.f, pitchmod, f1, f2, d1, d2, pw, x1, x2, x, cutoff, pwm_amt;
  if (v->amp_env.stage == 0) { v->active = 0; return 0; }
  if (m->glide_coeff > 0.f)
  {
    if (v->glide_freq <= 0.f) v->glide_freq = v->base_freq;
    v->glide_freq += (v->base_freq - v->glide_freq) * m->glide_coeff;
    if (vd_absf(v->base_freq - v->glide_freq) < .02f) v->glide_freq = v->base_freq;
  }
  else v->glide_freq = v->base_freq;
  f = v->glide_freq * s->bend_factor;
  det = m->detune_factor;
  pitchmod = 1.f + clampf(p->lfo_depth, 0, 1) * .015f * lfo;
  f1 = clampf(f * pitchmod, 10.f, sr * .22f);
  f2 = clampf(f * det * pitchmod, 10.f, sr * .22f);
  if (model == MOTOR_UBXA)
    f2 = clampf(f2 * vd_exp2(clampf(p->pitch_env_amount, -2, 2) * fe), 10.f, sr * .22f);
  if (model == MOTOR_PROPHET)
  {
    /* Poly Mod (revised): Osc B -> Osc A is audio-rate FM around zero
     * (no pitch bias), and the filter envelope term is centred on the
     * sustain level, so it is a decaying attack chirp that settles back
     * to concert pitch. The previous form,
     * exp2(poly * (.3*OscB + .7*fe)), held Osc A up to ~2 semitones sharp. */
    float pm = clampf(p->poly_mod, 0, 1);
    float env_term = fe - clampf(p->filter.sustain, 0, 1);
    f1 = clampf(f1 * vd_exp2(pm * (.08f * env_term + .04f * v->last_b)), 10.f, sr * .22f);
  }
  d1 = f1 / sr; d2 = f2 / sr;
  v->phase[0] = wrapf(v->phase[0] + d1);
  v->phase[1] = wrapf(v->phase[1] + d2);
  pwm_amt = model == MOTOR_JUPITER ? .12f : model == MOTOR_UBXA ? .07f : model == MOTOR_PROPHET ? .05f : .03f;
  /* PWM follows the LFO depth (a quiet baseline wobble, deeper with depth),
   * instead of swinging the full amount on every pulse preset. */
  pwm_amt *= .3f + 1.4f * clampf(p->lfo_depth, 0, 1);
  if (pwm_amt > .22f) pwm_amt = .22f;
  pw = clampf(p->pulse_width + pwm_amt * lfo, .08f, .92f);
  x1 = osc(p->wave1, v->phase[0], d1, pw);
  x2 = osc(p->wave2, v->phase[1], d2, pw);
  v->last_b = x2;
  x = (1.f - clampf(p->osc_mix, 0, 1)) * x1 + clampf(p->osc_mix, 0, 1) * x2;
  if (model == MOTOR_MINIMOOG)
  { /* Additional third VCO and nonlinear mixer. */
    float f3 = clampf(f * .501f, 10.f, sr * .22f), d3 = f3 / sr;
    v->phase[2] = wrapf(v->phase[2] + d3);
    x = vd_tanh((x + .42f * osc(WAVE_TRIANGLE, v->phase[2], d3, .5f)) * 1.55f);
  }
  if (model == MOTOR_PROPHET) phaseMod = clampf(p->poly_mod, 0, 1) * x2;
  cutoff = clampf(p->cutoff, 20, 18000) *
           vd_exp2(clampf(p->filter_env_amount, -6, 6) * fe + .12f * phaseMod + .4f * p->lfo_depth * lfo);
  if (model != MOTOR_MINIMOOG)
  {
    /* Mild keyboard tracking ((f/440)^0.25) on the polysynth motors, so
     * high notes keep their brightness. The Mini has none, like the
     * original. */
    float kf = vd_sqrt(vd_sqrt(f * 0.002272727f));
    cutoff *= clampf(kf, 0.5f, 2.0f);
  }
  x = filter_sample(v, p, model, x, cutoff, sr);
  x *= a * v->velocity * clampf(p->level, 0, 1.6f); /* >1: normalized quiet presets (dark/high-resonance) need makeup */
  /* Small extra make-up for the Prophet's 4-pole feedback loss. */
  return model == MOTOR_PROPHET ? x * 1.15f : x;
}
void four_render(FourSynth *s, float *out_l, float *out_r, int frames)
{
  int i, m;
  if (!s || !out_l || !out_r || frames <= 0) return;
  s->bend_factor = vd_exp2(clampf(s->bend_semi, -12.f, 12.f) / 12.f);
  for (m = 0; m < FM_MOTORS; m++)
  {
    MotorState *ms = &s->motors[m];
    const Patch *p = &ms->patch;
    ms->detune_factor = vd_exp2(clampf(p->detune_cents, -100, 100) / 1200.f);
    ms->glide_coeff = p->glide > .01f ? 1.f - vd_coef(p->glide, s->sr) : 0.f;
  }
  for (i = 0; i < frames; i++)
  {
    float l = 0, r = 0;
    for (m = 0; m < FM_MOTORS; m++)
    {
      MotorState *ms = &s->motors[m];
      float rate, lfo, sum = 0, pan, gl, gr;
      int v;
      if (!ms->enabled) continue;
      rate = clampf(ms->patch.lfo_rate, .01f, 40.f);
      ms->lfo_phase = wrapf(ms->lfo_phase + rate / s->sr);
      lfo = vd_sin(ms->lfo_phase);
      for (v = 0; v < FM_VOICES; v++)
        if (ms->voices[v].active) sum += voice_sample(s, (Motor)m, ms, &ms->voices[v], lfo);
      sum *= clampf(ms->level, 0, 1);
      pan = clampf(ms->pan, -1.f, 1.f);
      gl = vd_sqrt(.5f * (1.f - pan));
      gr = vd_sqrt(.5f * (1.f + pan));
      l += sum * gl;
      r += sum * gr;
    }
    out_l[i] = vd_tanh(l * clampf(s->master, 0, 1));
    out_r[i] = vd_tanh(r * clampf(s->master, 0, 1));
  }
}

#ifdef FOUR_DEMO
/* Desktop demo only: cc -O2 -std=c11 -DFOUR_DEMO four_motors.c <sdk vibe_sdk.c>
 * -lm -o four_demo  (the SDK provides vd_* without libc/libm). */
#include <stdio.h>
static void w16(FILE *f, uint16_t x) { fputc(x & 255, f); fputc(x >> 8, f); }
static void w32(FILE *f, uint32_t x) { w16(f, (uint16_t)x); w16(f, (uint16_t)(x >> 16)); }
int main(void)
{
  static FourSynth s;
  float bl[256], br[256];
  uint32_t frames = 48000 * 4, pos = 0;
  int m;
  FILE *f;
  four_init(&s, 48000, 1234);
  for (m = 0; m < 4; m++) s.motors[m].pan = (m - 1.5f) * .42f;
  f = fopen("four_motors_demo.wav", "wb");
  if (!f) return 1;
  fwrite("RIFF", 1, 4, f); w32(f, 36 + frames * 4); fwrite("WAVEfmt ", 1, 8, f);
  w32(f, 16); w16(f, 1); w16(f, 2); w32(f, 48000); w32(f, 192000); w16(f, 4); w16(f, 16);
  fwrite("data", 1, 4, f); w32(f, frames * 4);
  while (pos < frames)
  {
    uint32_t n = frames - pos < 256 ? frames - pos : 256, j;
    if (pos == 0)
      for (m = 0; m < 4; m++) four_note_on(&s, m, 48 + m * 4, .7f);
    if (pos == 48000 * 2) four_all_notes_off(&s);
    four_render(&s, bl, br, (int)n);
    for (j = 0; j < n; j++)
    {
      float a = clampf(bl[j], -1, 1) * 32767.f, b = clampf(br[j], -1, 1) * 32767.f;
      w16(f, (uint16_t)(int16_t)(a < 0 ? a - .5f : a + .5f));
      w16(f, (uint16_t)(int16_t)(b < 0 ? b - .5f : b + .5f));
    }
    pos += n;
  }
  fclose(f);
  puts("Generated four_motors_demo.wav");
  return 0;
}
#endif
