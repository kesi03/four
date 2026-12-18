/* FOUR SEASONS -- four classic-inspired synth engines in one VIBE FM firmware.
 *
 * Jupiter (lush 2-pole pads), Minimoog (mono ladder bass/lead), UB-Xa
 * (wide brass, pitch envelope) and Prophet (Poly Mod) -- each motor has its
 * own 40-preset bank (160 total) and its own parameter set for the DAW/Editor.
 * Two play modes: ONE synth (default -- the chosen motor plays, the
 * others are muted) and ALL synths layered. F5 toggles the mode;
 * choosing a motor (ENC A, motor tabs, F3/F4) selects it either way.
 *
 * The DSP core is four_motors.c (ported from the supplied portable C core
 * to the SDK's vd_* math). This file is the VIBE shell: parameters, pages,
 * preset application on the control flow, and the note queue + per-block
 * parameter snapshot for the audio flow.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "vibe.h"
#include "vibe_gfx.h"
#include "vibe_dsp.h"
#include "four_motors.h"
#include "presets.generated.h"

VIBE_PARALLEL_AUDIO;

/* ---- patch fields (per motor) ------------------------------------------- */
enum {
  F_OSC_MIX, F_DETUNE, F_CUTOFF, F_RESO, F_FENV,
  F_LFO_RATE, F_LFO_DEP, F_PW, F_DRIFT, F_DRIVE,
  F_POLY, F_PENV, F_GLIDE, F_WAVE1, F_WAVE2,
  F_POLES, F_AA, F_AD, F_AS, F_AR,
  F_FA, F_FD, F_FS, F_FR, F_LEVEL,
  F_COUNT
};
#define P_FIELD(m, f) ((m) * F_COUNT + (f))
#define P_PRESET(m)   (FM_MOTORS * F_COUNT + (m))
#define N_MOTOR_PARAMS (FM_MOTORS * F_COUNT)
#define P_MASTER      (N_MOTOR_PARAMS + FM_MOTORS)
#define P_MIX_LEVEL(m) (P_MASTER + 1 + (m))
#define P_MIX_PAN(m)   (P_MIX_LEVEL(FM_MOTORS) + (m))
#define P_MIX_MUTE(m)  (P_MIX_PAN(FM_MOTORS) + (m))
#define P_MIX_SOLO(m)  (P_MIX_MUTE(FM_MOTORS) + (m))
#define P_MIX_SELECT   (P_MIX_SOLO(FM_MOTORS))
#define P_MODE         (P_MIX_SELECT + 1)
#define P_TOTAL        (P_MODE + 1)

static FourSynth audio_synth; /* audio flow only; initialised in vibe_on_init */
static const char *GROUP_PTRS[P_TOTAL];
static const char *const MOTOR_NAMES[FM_MOTORS] = { "JUPITER", "MINIMOOG", "UB-XA", "PROPHET" };
static const char *const MIX_LEVEL_IDS[FM_MOTORS] = { "mix_1_level", "mix_2_level", "mix_3_level", "mix_4_level" };
static const char *const MIX_PAN_IDS[FM_MOTORS] = { "mix_1_pan", "mix_2_pan", "mix_3_pan", "mix_4_pan" };
static const char *const MIX_MUTE_IDS[FM_MOTORS] = { "mix_1_include", "mix_2_include", "mix_3_include", "mix_4_include" };
static const char *const MIX_SOLO_IDS[FM_MOTORS] = { "mix_1_solo", "mix_2_solo", "mix_3_solo", "mix_4_solo" };
static const char *const MOTOR_IDS[FM_MOTORS] = { "jup", "mini", "ubxa", "prop" };
static const uint32_t MOTOR_COLORS[FM_MOTORS] = { 0xFFB454u, 0xFF5A4Eu, 0x4EA8FFu, 0xB987FFu };
static const char *const WAVE_CHOICES[] = { "SAW", "PULSE", "TRI" };
static const char *const POLE_CHOICES[] = { "2-POLE", "4-POLE" };
static const char *const MODE_CHOICES[] = { "ONE SYNTH", "ALL SYNTHS" };

typedef struct {
  const char *id, *name, *unit;
  float min, max;
  int steps;
  const char *const *choices;
} field_def;
static const field_def FIELDS[F_COUNT] = {
  { "osc_mix",    "Osc Mix",     "",   0.0f,   1.0f,  0, 0 },
  { "detune",     "Detune",      "ct", -50.0f, 50.0f, 0, 0 },
  { "cutoff",     "Cutoff",      "Hz", 60.0f,  12000.0f, 0, 0 },
  { "reso",       "Resonance",   "",   0.0f,   1.0f,  0, 0 },
  { "fenv",       "Filter Env",  "",   -6.0f,  6.0f,  0, 0 },
  { "lfo_rate",   "LFO Rate",    "Hz", 0.05f,  20.0f, 0, 0 },
  { "lfo_depth",  "LFO Depth",   "",   0.0f,   1.0f,  0, 0 },
  { "pw",         "Pulse Width", "",   0.08f,  0.92f, 0, 0 },
  { "drift",      "Drift",       "",   0.0f,   1.0f,  0, 0 },
  { "drive",      "Drive",       "",   0.0f,   3.0f,  0, 0 },
  { "poly_mod",   "Poly Mod",    "",   0.0f,   1.0f,  0, 0 },
  { "pitch_env",  "Pitch Env",   "",   -2.0f,  2.0f,  0, 0 },
  { "glide",      "Glide",       "s",  0.0f,   0.5f,  0, 0 },
  { "wave1",      "Wave 1",      "",   0.0f,   2.0f,  3, WAVE_CHOICES },
  { "wave2",      "Wave 2",      "",   0.0f,   2.0f,  3, WAVE_CHOICES },
  { "poles",      "Poles",       "",   0.0f,   1.0f,  2, POLE_CHOICES },
  { "amp_attack", "Amp Attack",  "s",  0.001f, 2.0f,  0, 0 },
  { "amp_decay",  "Amp Decay",   "s",  0.005f, 4.0f,  0, 0 },
  { "amp_sustain","Amp Sustain", "",   0.0f,   1.0f,  0, 0 },
  { "amp_release","Amp Release", "s",  0.02f,  4.0f,  0, 0 },
  { "filt_attack","Flt Attack",  "s",  0.001f, 2.0f,  0, 0 },
  { "filt_decay", "Flt Decay",   "s",  0.005f, 4.0f,  0, 0 },
  { "filt_sustain","Flt Sustain","",   0.0f,   1.0f,  0, 0 },
  { "filt_release","Flt Release","s",  0.02f,  4.0f,  0, 0 },
  { "level",      "Patch Level", "",   0.05f,  1.6f,  0, 0 }, /* >1 for presets normalized up from dark/resonant voicings */
};

static vibe_param PARAMS[P_TOTAL];
static char p_ids[P_TOTAL][24];
static char p_names[P_TOTAL][26];
static char p_groups[P_TOTAL][24];
static float ui_vals[P_TOTAL];

static float preset_field(const FourPreset *p, int f)
{
  switch (f)
  {
  case F_OSC_MIX: return p->osc_mix;
  case F_DETUNE: return p->detune_cents;
  case F_CUTOFF: return p->cutoff;
  case F_RESO: return p->resonance;
  case F_FENV: return p->filter_env_amount;
  case F_LFO_RATE: return p->lfo_rate;
  case F_LFO_DEP: return p->lfo_depth;
  case F_PW: return p->pulse_width;
  case F_DRIFT: return p->drift;
  case F_DRIVE: return p->drive;
  case F_POLY: return p->poly_mod;
  case F_PENV: return p->pitch_env_amount;
  case F_GLIDE: return p->glide;
  case F_WAVE1: return (float)p->wave1;
  case F_WAVE2: return (float)p->wave2;
  case F_POLES: return p->poles == 2 ? 0.0f : 1.0f;
  case F_AA: return p->amp_attack;
  case F_AD: return p->amp_decay;
  case F_AS: return p->amp_sustain;
  case F_AR: return p->amp_release;
  case F_FA: return p->filt_attack;
  case F_FD: return p->filt_decay;
  case F_FS: return p->filt_sustain;
  case F_FR: return p->filt_release;
  default: return p->level;
  }
}

static void copy_str(char *dst, const char *src, int cap)
{
  int i = 0;
  while (src[i] && i < cap - 1) { dst[i] = src[i]; i++; }
  dst[i] = 0;
}
static void cat_str(char *dst, const char *a, const char *b, int cap)
{
  int i = 0, j = 0;
  while (a[j] && i < cap - 1) dst[i++] = a[j++];
  j = 0;
  while (b[j] && i < cap - 1) dst[i++] = b[j++];
  dst[i] = 0;
}

static int edit_motor;
static int applying;
static int shift_on;
static int play_all; /* 0 = one synth (selected motor), 1 = all synths layered */

static void write_param(int id, float v)
{
  const vibe_param *d;
  if (id < 0 || id >= P_TOTAL) return;
  d = &PARAMS[id];
  v = vd_clamp(v, d->min, d->max);
  if (d->steps > 1)
  {
    int k = (int)((v - d->min) + 0.5f);
    if (k < 0) k = 0;
    if (k >= d->steps) k = d->steps - 1;
    v = d->min + (float)k;
  }
  ui_vals[id] = v;
  vibe_param_set(id, v);
}

static void apply_preset(int m, int idx)
{
  int f;
  if (m < 0 || m >= FM_MOTORS) return;
  if (idx < 0) idx = 0;
  if (idx >= FM_PRESETS_PER_MOTOR) idx = FM_PRESETS_PER_MOTOR - 1;
  applying = 1;
  for (f = 0; f < F_COUNT; f++)
    write_param(P_FIELD(m, f), preset_field(&FOUR_PRESETS[m][idx], f));
  write_param(P_PRESET(m), (float)idx);
  applying = 0;
}

static void apply_mode_mutes(void);

static void set_param(int id, float v)
{
  int m;
  if (id < 0 || id >= P_TOTAL) return;
  write_param(id, v);
  if (applying) return;
  if (id == P_MODE)
  {
    play_all = ui_vals[id] > 0.5f ? 1 : 0;
    apply_mode_mutes();
  }
  else if (id >= N_MOTOR_PARAMS && id < N_MOTOR_PARAMS + FM_MOTORS)
    apply_preset(id - N_MOTOR_PARAMS, (int)(ui_vals[id] + 0.5f));
  else if (id == P_MIX_SELECT)
  {
    int e = (int)(ui_vals[id] + 0.5f) - 1;
    if (e < 0) e = 0;
    if (e >= FM_MOTORS) e = FM_MOTORS - 1;
    edit_motor = e;
  }
  (void)m;
}

/* ONE mode: only the chosen motor is included. ALL mode: every motor included. */
static void apply_mode_mutes(void)
{
  int k;
  for (k = 0; k < FM_MOTORS; k++)
  {
    write_param(P_MIX_MUTE(k), (play_all || k == edit_motor) ? 1.0f : 0.0f);
    write_param(P_MIX_SOLO(k), 0.0f);
  }
}

static void select_edit_motor(int m)
{
  if (m < 0) m = 0;
  if (m >= FM_MOTORS) m = FM_MOTORS - 1;
  edit_motor = m;
  write_param(P_MIX_SELECT, (float)(m + 1));
  /* don't force-mute others here; per-motor INCLUDE checkboxes control sound */
}

static void set_play_all(int all)
{
  play_all = all ? 1 : 0;
  write_param(P_MODE, (float)play_all);
  apply_mode_mutes();
}

static void step_preset(int m, int delta)
{
  int idx = (int)(ui_vals[P_PRESET(m)] + 0.5f) + delta;
  if (idx < 0) idx = 0;
  if (idx >= FM_PRESETS_PER_MOTOR) idx = FM_PRESETS_PER_MOTOR - 1;
  apply_preset(m, idx);
}

/* ---- state -------------------------------------------------------------- */
#define STATE_MAGIC 0x464F5556u /* FOU6: per-motor include toggles (1=included). */
typedef struct {
  uint32_t magic;
  int32_t val[P_TOTAL];
} fm_state;

static void save_state(void)
{
  fm_state st;
  int i;
  st.magic = STATE_MAGIC;
  for (i = 0; i < P_TOTAL; i++)
    st.val[i] = (int32_t)(ui_vals[i] * 1000.0f + (ui_vals[i] < 0 ? -0.5f : 0.5f));
  vibe_store_write("four.state", &st, (int)sizeof(st));
}
static void load_state(void)
{
  fm_state st;
  int i, n = vibe_store_read("four.state", &st, (int)sizeof(st));
  if (n != (int)sizeof(st) || st.magic != STATE_MAGIC) return;
  applying = 1;
  for (i = 0; i < P_TOTAL; i++) write_param(i, (float)st.val[i] * 0.001f);
  applying = 0;
  play_all = ui_vals[P_MODE] > 0.5f ? 1 : 0;
  select_edit_motor((int)(ui_vals[P_MIX_SELECT] + 0.5f) - 1);
}

/* ---- cross-flow handover: notes, bend, panic ---------------------------- */
#define QN 64
static struct { uint8_t note, vel; } q[QN];
static volatile uint32_t qw, qr;
static volatile int32_t bend_milli;
static volatile uint32_t panic_req, panic_done;
static volatile uint32_t audio_voices; /* audio writes, draw reads (editor status) */

static volatile uint32_t demo_wanted_req; /* control writes 0/1, audio follows */
static int demo_wanted;                   /* control-flow mirror for LED/labels */

static void post_note(int note, int vel)
{
  uint32_t w = qw;
  if (w - qr >= QN) return;
  if (note < 0) note = 0;
  if (note > 127) note = 127;
  if (vel < 0) vel = 0;
  if (vel > 127) vel = 127;
  q[w % QN].note = (uint8_t)note;
  q[w % QN].vel = (uint8_t)vel;
  VIBE_RELEASE();
  qw = w + 1;
}

/* ---- pages -------------------------------------------------------------- */
#define PAGE_MOTORS 0
#define PAGE_SOUND  1
#define PAGE_ENV    2
#define PAGE_LFO    3
#define PAGE_BANK   4
#define PAGE_HELP   5
#define PAGE_COUNT  6

static int page = PAGE_MOTORS;
static int help;
static int slot_off[3]; /* SOUND / ENV / LFO lists */
static int status_tick;

static const int SOUND_SLOTS[] = { F_WAVE1, F_WAVE2, F_OSC_MIX, F_DETUNE, F_CUTOFF, F_RESO, F_FENV, F_POLES, F_DRIVE, F_LEVEL };
static const int ENV_SLOTS[] = { F_AA, F_AD, F_AS, F_AR, F_FA, F_FD, F_FS, F_FR };
static const int LFO_SLOTS[] = { F_LFO_RATE, F_LFO_DEP, F_PW, F_DRIFT, F_POLY, F_PENV, F_GLIDE };
#define N_SOUND_SLOTS ((int)(sizeof(SOUND_SLOTS) / sizeof(SOUND_SLOTS[0])))
#define N_ENV_SLOTS ((int)(sizeof(ENV_SLOTS) / sizeof(ENV_SLOTS[0])))
#define N_LFO_SLOTS ((int)(sizeof(LFO_SLOTS) / sizeof(LFO_SLOTS[0])))

static const int *slot_list(int pg, int *count)
{
  if (pg == PAGE_SOUND) { *count = N_SOUND_SLOTS; return SOUND_SLOTS; }
  if (pg == PAGE_ENV) { *count = N_ENV_SLOTS; return ENV_SLOTS; }
  *count = N_LFO_SLOTS;
  return LFO_SLOTS;
}
static int slot_page(int pg) { return pg == PAGE_SOUND ? 0 : pg == PAGE_ENV ? 1 : 2; }
static const char *page_name(int pg)
{
  static const char *const names[PAGE_COUNT] = { "MOTORS", "SOUND", "ENV", "LFO", "BANK", "HELP" };
  return names[pg];
}
static float field_step(int f)
{
  const field_def *d = &FIELDS[f];
  float range = d->max - d->min;
  if (d->steps > 1) return 1.0f;
  switch (f)
  {
  case F_CUTOFF: return range / 400.0f;
  case F_DETUNE: return 1.0f;
  case F_LFO_RATE: case F_AA: case F_AD: case F_AR:
  case F_FA: case F_FD: case F_FR: case F_GLIDE: return range / 200.0f;
  default: return range / 100.0f;
  }
}

/* ---- display ------------------------------------------------------------ */
#define C_BG    0x141018u
#define C_PANEL 0x201824u
#define C_PANEL2 0x2C2233u
#define C_CREAM 0xFFF3DCu
#define C_MUTED 0xB09A8Au
#define C_DIM   0x6E5F70u

static void value_text(int param, char *buf)
{
  float v = ui_vals[param];
  if (PARAMS[param].steps > 1 && PARAMS[param].choices)
  {
    int k = (int)(v - PARAMS[param].min + 0.5f);
    if (k < 0) k = 0;
    if (k >= PARAMS[param].steps) k = PARAMS[param].steps - 1;
    copy_str(buf, PARAMS[param].choices[k], 24);
    return;
  }
  if (param < N_MOTOR_PARAMS && (param % F_COUNT) == F_CUTOFF)
  {
    vg_itoa((int)(v + 0.5f), buf);
    return;
  }
  if (param < N_MOTOR_PARAMS && (param % F_COUNT) == F_DETUNE)
  {
    vg_itoa((int)(v + (v < 0 ? -0.5f : 0.5f)), buf);
    return;
  }
  vg_ftoa(v, 2, buf);
}

static void draw_param(int param, int y)
{
  char buf[24], name[26];
  float v = ui_vals[param], t;
  const vibe_param *d = &PARAMS[param];
  copy_str(name, d->name, (int)sizeof(name));
  t = (d->max > d->min) ? (v - d->min) / (d->max - d->min) : 0.0f;
  t = vd_clamp(t, 0.0f, 1.0f);
  vg_text(name, 18, y + 6, VG_SMALL, C_MUTED, 0);
  vg_rect(176, y + 7, 190, 9, C_PANEL2);
  vg_rect(176, y + 7, (int)(190.0f * t), 9, MOTOR_COLORS[edit_motor]);
  if (d->choices && d->steps > 1)
  {
    value_text(param, buf);
    vg_text(buf, 462, y + 4, VG_BOLD, C_CREAM, VG_RIGHT);
  }
  else
  {
    value_text(param, buf);
    vg_text(buf, 462, y + 4, VG_BIG, C_CREAM, VG_RIGHT);
  }
  vf_value(param, 12, y, 456, 38, &ui_vals[param], d->min, d->max,
           (param < N_MOTOR_PARAMS) ? field_step(param % F_COUNT) : (d->max - d->min) / 100.0f);
}

static int motor_effective_on(int m)
{
  int any_solo = 0, i;
  for (i = 0; i < FM_MOTORS; i++)
    if (ui_vals[P_MIX_SOLO(i)] > 0.5f) any_solo = 1;
  if (any_solo) return ui_vals[P_MIX_SOLO(m)] > 0.5f;
  return ui_vals[P_MIX_MUTE(m)] > 0.5f; /* 1 = included */
}

static void draw_motor_tabs(int y)
{
  int m, x = 10;
  for (m = 0; m < FM_MOTORS; m++)
  {
    uint32_t col = m == edit_motor ? MOTOR_COLORS[m] : C_PANEL2;
    vg_round(x, y, 110, 20, 4, col);
    vg_text(MOTOR_NAMES[m], x + 55, y + 3, VG_SMALL, m == edit_motor ? C_BG : C_MUTED, VG_CENTER);
    vf_button(300 + m, x, y, 110, 20);
    x += 116;
  }
}

static void draw_param_page(int pg)
{
  int i, count, off;
  const int *list = slot_list(pg, &count);
  int sp = slot_page(pg);
  int maxoff = count - 4;
  if (maxoff < 0) maxoff = 0;
  if (slot_off[sp] > maxoff) slot_off[sp] = maxoff;
  if (slot_off[sp] < 0) slot_off[sp] = 0;
  off = slot_off[sp];
  draw_motor_tabs(76);
  for (i = 0; i < 4; i++)
  {
    if (off + i < count) draw_param(P_FIELD(edit_motor, list[off + i]), 104 + i * 40);
    else vg_text("--", 18, 110 + i * 40, VG_SMALL, C_DIM, 0);
  }
  vg_text("ENC A: MOTOR  ENC B: MORE", 18, 270, VG_SMALL, C_DIM, 0);
}

static void draw_motors_page(void)
{
  int m;
  char buf[24];
  for (m = 0; m < FM_MOTORS; m++)
  {
    int y = 78 + m * 48;
    int idx = (int)(ui_vals[P_PRESET(m)] + 0.5f);
    int on = motor_effective_on(m);
    float lvl = ui_vals[P_MIX_LEVEL(m)], pan = ui_vals[P_MIX_PAN(m)];
    uint32_t col = MOTOR_COLORS[m];
    vg_round(10, y, 460, 42, 5, m == edit_motor ? C_PANEL2 : C_PANEL);
    vg_rect(10, y, 6, 42, col);
    vf_button(500 + m, 10, y, 460, 42); /* registered first: values below stay reachable */
    vg_text(MOTOR_NAMES[m], 24, y + 3, VG_BOLD, on ? col : C_DIM, 0);
    if (idx < 0) idx = 0;
    if (idx >= FM_PRESETS_PER_MOTOR) idx = FM_PRESETS_PER_MOTOR - 1;
    vg_text(FOUR_PRESET_NAMES[m][idx], 24, y + 23, VG_SMALL, on ? C_CREAM : C_DIM, 0);
    vg_itoa(idx + 1, buf);
    vg_text(buf, 150, y + 23, VG_SMALL, C_DIM, 0);
    /* include checkbox */
    vg_round(448, y + 12, 16, 16, 3, on ? col : C_BG);
    vg_frame(448, y + 12, 16, 16, 1, on ? col : C_DIM);
    if (on) vg_text("X", 452, y + 13, VG_SMALL, C_BG, 0);
    vf_button(800 + m, 444, y + 8, 24, 24);
    vg_text("IN", 446, y + 30, VG_SMALL, on ? 0x7BE382u : C_DIM, 0);
    /* level bar (encoder 1-4 / FOCUS) */
    vg_rect(196, y + 9, 140, 9, C_BG);
    vg_rect(196, y + 9, (int)(140.0f * vd_clamp(lvl, 0, 1)), 9, col);
    vf_value(600 + m, 190, y + 3, 152, 24, &ui_vals[P_MIX_LEVEL(m)], 0.0f, 1.0f, 0.02f);
    /* pan slider (SHIFT + encoder, or FOCUS) */
    vg_rect(352, y + 9, 88, 9, C_BG);
    vg_rect(352, y + 9, (int)(88.0f * vd_clamp((pan + 1.0f) * 0.5f, 0, 1)), 9, col);
    vf_value(700 + m, 346, y + 3, 100, 24, &ui_vals[P_MIX_PAN(m)], -1.0f, 1.0f, 0.04f);
    vg_text("LVL", 196, y + 24, VG_SMALL, C_DIM, 0);
    vg_text("PAN", 352, y + 24, VG_SMALL, C_DIM, 0);
  }
  vg_text("CHECK = INCLUDE MOTOR IN SOUND   F5: ALL/ONE   ENC A: MOTOR", 10, 268, VG_SMALL, C_DIM, 0);
}

static void draw_bank_page(void)
{
  int i, m = edit_motor;
  char buf[8];
  draw_motor_tabs(76);
  for (i = 0; i < FM_PRESETS_PER_MOTOR; i++)
  {
    int x = 10 + (i % 8) * 58;
    int y = 102 + (i / 8) * 36;
    int sel = (int)(ui_vals[P_PRESET(m)] + 0.5f) == i;
    const char *nm = FOUR_PRESET_NAMES[m][i];
    char shortname[8];
    int n = 0;
    while (nm[n] && n < 7) { shortname[n] = nm[n]; n++; }
    shortname[n] = 0;
    vg_round(x, y, 54, 32, 4, sel ? MOTOR_COLORS[m] : C_PANEL2);
    vg_itoa(i + 1, buf);
    vg_text(buf, x + 4, y + 2, VG_SMALL, sel ? C_BG : C_DIM, 0);
    vg_text(shortname, x + 4, y + 16, VG_SMALL, sel ? C_BG : C_CREAM, 0);
    vf_button(1000 + m * FM_PRESETS_PER_MOTOR + i, x, y, 54, 32);
  }
}

static void draw_tabs_and_soft(void)
{
  static const char *const soft[] = { "<PRESET", "PRESET>", "MOTOR -", "MOTOR +", "MODE", "PANIC" };
  int i;
  for (i = 0; i < PAGE_COUNT; i++)
  {
    vg_text(page_name(i), 24 + i * 74, 62, VG_SMALL, i == page ? C_CREAM : C_DIM, 0);
    vf_key(VB_K1 + i, 14 + i * 74, 56, 70, 20);
  }
  for (i = 0; i < 6; i++)
  {
    vg_text(soft[i], 16 + i * 78, 294, VG_SMALL, C_MUTED, 0);
    vf_key(VB_F1 + i, 10 + i * 78, 286, 74, 30);
  }
}

static const char *const HELP_ROWS[] = {
  "KEYS / MIDI / DAW", "selected motor",
  "ENCODER A", "motor to play",
  "DATA / ENC B", "preset - / +",
  "ENCODER 1-4", "4 values shown",
  "SHIFT + ENC 1-4", "MOTORS: pan",
  "PADS 1-16", "notes C3 up",
  "F1 / F2", "preset - / +", "F3", "previous motor",
  "F4", "next motor", "F5", "one / all synths",
  "F6", "panic: notes off", "PLAY", "demo phrase on/off",
  "K1-K6", "page tabs",
  "HOME", "this overview", "RETURN", "back to MOTORS", "ENTER held", "FOCUS walk",
};

static void set_demo(int on)
{
  demo_wanted = on ? 1 : 0;
  VIBE_RELEASE();
  demo_wanted_req = (uint32_t)demo_wanted;
  vibe_led_button(VB_PLAY, 0x7BE382u, demo_wanted ? 0.9f : 0.0f);
}

static void soft_action(int i)
{
  int m = edit_motor;
  if (i == 0) step_preset(m, -1);
  else if (i == 1) step_preset(m, 1);
  else if (i == 2)
  {
    int p = m - 1;
    if (p < 0) p = FM_MOTORS - 1;
    select_edit_motor(p);
  }
  else if (i == 3)
  {
    int p = m + 1;
    if (p >= FM_MOTORS) p = 0;
    select_edit_motor(p);
  }
  else if (i == 4)
  {
    if (shift_on) apply_preset(m, 0); /* SHIFT+F5: reset edited motor to preset 1 */
    else set_play_all(!play_all);    /* F5: ONE synth <-> ALL synths */
  }
  else if (i == 5) panic_req++;
}

/* ---- init ---------------------------------------------------------------- */
static const char *field_card(int f)
{
  if (f == F_OSC_MIX || f == F_DETUNE || f == F_WAVE1 || f == F_WAVE2 || f == F_LEVEL) return "OSC";
  if (f >= F_AA && f <= F_FR) return "ENVELOPE";
  if (f == F_LFO_RATE || f == F_LFO_DEP || f == F_PW || f == F_DRIFT ||
      f == F_POLY || f == F_PENV || f == F_GLIDE) return "MOD";
  return "FILTER";
}

void vibe_on_init(float sample_rate)
{
  int m, f, i;
  static const float pan_def[FM_MOTORS] = { -0.63f, -0.21f, 0.21f, 0.63f };
  /* preset-select choices need the generated name arrays, filled below */
  for (m = 0; m < FM_MOTORS; m++)
  {
    for (f = 0; f < F_COUNT; f++)
    {
      int id = P_FIELD(m, f);
      const field_def *fd = &FIELDS[f];
      cat_str(p_ids[id], MOTOR_IDS[m], "_", 24);
      cat_str(p_ids[id], p_ids[id], fd->id, 24);
      copy_str(p_names[id], fd->name, (int)sizeof(p_names[id]));
      copy_str(p_groups[id], MOTOR_NAMES[m], (int)sizeof(p_groups[id]));
      cat_str(p_groups[id], p_groups[id], " \xC2\xB7 ", 24);
      cat_str(p_groups[id], p_groups[id], field_card(f), 24);
      PARAMS[id].id = p_ids[id];
      PARAMS[id].name = p_names[id];
      PARAMS[id].min = fd->min;
      PARAMS[id].max = fd->max;
      PARAMS[id].def = preset_field(&FOUR_PRESETS[m][0], f);
      PARAMS[id].unit = fd->unit;
      PARAMS[id].steps = fd->steps;
      PARAMS[id].choices = fd->choices;
      ui_vals[id] = PARAMS[id].def;
    }
    {
      int id = P_PRESET(m);
      cat_str(p_ids[id], "preset_", MOTOR_IDS[m], 24);
      copy_str(p_names[id], MOTOR_NAMES[m], (int)sizeof(p_names[id]));
      cat_str(p_names[id], p_names[id], " Preset", (int)sizeof(p_names[id]));
      copy_str(p_groups[id], MOTOR_NAMES[m], (int)sizeof(p_groups[id]));
      cat_str(p_groups[id], p_groups[id], " \xC2\xB7 BANK", 24);
      PARAMS[id].id = p_ids[id];
      PARAMS[id].name = p_names[id];
      PARAMS[id].min = 0.0f;
      PARAMS[id].max = (float)(FM_PRESETS_PER_MOTOR - 1);
      PARAMS[id].def = 0.0f;
      PARAMS[id].unit = "";
      PARAMS[id].steps = FM_PRESETS_PER_MOTOR;
      PARAMS[id].choices = FOUR_PRESET_NAMES[m];
      ui_vals[id] = 0.0f;
    }
    {
      int il = P_MIX_LEVEL(m), ip = P_MIX_PAN(m), im = P_MIX_MUTE(m), is = P_MIX_SOLO(m);
      static const char *const lv_suffix[4] = { " CH1 Level", " CH2 Level", " CH3 Level", " CH4 Level" };
      (void)lv_suffix;
      copy_str(p_ids[il], "mix_", 24); cat_str(p_ids[il], p_ids[il], MOTOR_IDS[m], 24);
      cat_str(p_ids[il], p_ids[il], "_level", 24);
      copy_str(p_names[il], MOTOR_NAMES[m], (int)sizeof(p_names[il]));
      cat_str(p_names[il], p_names[il], " Level", (int)sizeof(p_names[il]));
      copy_str(p_ids[ip], "mix_", 24); cat_str(p_ids[ip], p_ids[ip], MOTOR_IDS[m], 24);
      cat_str(p_ids[ip], p_ids[ip], "_pan", 24);
      copy_str(p_names[ip], MOTOR_NAMES[m], (int)sizeof(p_names[ip]));
      cat_str(p_names[ip], p_names[ip], " Pan", (int)sizeof(p_names[ip]));
      copy_str(p_ids[im], "mix_", 24); cat_str(p_ids[im], p_ids[im], MOTOR_IDS[m], 24);
      cat_str(p_ids[im], p_ids[im], "_include", 24);
      copy_str(p_names[im], MOTOR_NAMES[m], (int)sizeof(p_names[im]));
      cat_str(p_names[im], p_names[im], " Include", (int)sizeof(p_names[im]));
      copy_str(p_ids[is], "mix_", 24); cat_str(p_ids[is], p_ids[is], MOTOR_IDS[m], 24);
      cat_str(p_ids[is], p_ids[is], "_solo", 24);
      copy_str(p_names[is], MOTOR_NAMES[m], (int)sizeof(p_names[is]));
      cat_str(p_names[is], p_names[is], " Solo", (int)sizeof(p_names[is]));
      for (i = 0; i < 4; i++)
      {
        int ids4[4] = { il, ip, im, is };
        copy_str(p_groups[ids4[i]], "MIXER", (int)sizeof(p_groups[ids4[i]]));
        cat_str(p_groups[ids4[i]], p_groups[ids4[i]], " \xC2\xB7 MOTORS", 24);
      }
      PARAMS[il].id = MIX_LEVEL_IDS[m]; PARAMS[il].name = p_names[il];
      PARAMS[il].min = 0.0f; PARAMS[il].max = 1.0f; PARAMS[il].def = 1.0f;
      PARAMS[il].unit = ""; PARAMS[il].steps = 0; PARAMS[il].choices = 0;
      PARAMS[ip].id = MIX_PAN_IDS[m]; PARAMS[ip].name = p_names[ip];
      PARAMS[ip].min = -1.0f; PARAMS[ip].max = 1.0f; PARAMS[ip].def = pan_def[m];
      PARAMS[ip].unit = ""; PARAMS[ip].steps = 0; PARAMS[ip].choices = 0;
      PARAMS[im].id = MIX_MUTE_IDS[m]; PARAMS[im].name = p_names[im];
      PARAMS[im].min = 0.0f; PARAMS[im].max = 1.0f; PARAMS[im].def = (m == 0) ? 1.0f : 0.0f;
      PARAMS[im].unit = ""; PARAMS[im].steps = 2; PARAMS[im].choices = 0;
      PARAMS[is].id = MIX_SOLO_IDS[m]; PARAMS[is].name = p_names[is];
      PARAMS[is].min = 0.0f; PARAMS[is].max = 1.0f; PARAMS[is].def = 0.0f;
      PARAMS[is].unit = ""; PARAMS[is].steps = 2; PARAMS[is].choices = 0;
      ui_vals[il] = 1.0f; ui_vals[ip] = pan_def[m]; ui_vals[im] = (m == 0) ? 1.0f : 0.0f; ui_vals[is] = 0.0f;
    }
  }
  copy_str(p_ids[P_MASTER], "master", 24);
  copy_str(p_names[P_MASTER], "Master", (int)sizeof(p_names[P_MASTER]));
  copy_str(p_groups[P_MASTER], "MASTER", (int)sizeof(p_groups[P_MASTER]));
  cat_str(p_groups[P_MASTER], p_groups[P_MASTER], " \xC2\xB7 OUTPUT", 24);
  PARAMS[P_MASTER].id = p_ids[P_MASTER];
  PARAMS[P_MASTER].name = p_names[P_MASTER];
  PARAMS[P_MASTER].min = 0.0f; PARAMS[P_MASTER].max = 1.0f; PARAMS[P_MASTER].def = 1.0f;
  PARAMS[P_MASTER].unit = ""; PARAMS[P_MASTER].steps = 0; PARAMS[P_MASTER].choices = 0;
  ui_vals[P_MASTER] = 1.0f;

  copy_str(p_ids[P_MIX_SELECT], "mix_select", 24);
  copy_str(p_names[P_MIX_SELECT], "Edit Motor", (int)sizeof(p_names[P_MIX_SELECT]));
  copy_str(p_groups[P_MIX_SELECT], "MIXER", (int)sizeof(p_groups[P_MIX_SELECT]));
  cat_str(p_groups[P_MIX_SELECT], p_groups[P_MIX_SELECT], " \xC2\xB7 MOTORS", 24);
  PARAMS[P_MIX_SELECT].id = p_ids[P_MIX_SELECT];
  PARAMS[P_MIX_SELECT].name = p_names[P_MIX_SELECT];
  PARAMS[P_MIX_SELECT].min = 1.0f; PARAMS[P_MIX_SELECT].max = (float)FM_MOTORS;
  PARAMS[P_MIX_SELECT].def = 1.0f;
  PARAMS[P_MIX_SELECT].unit = ""; PARAMS[P_MIX_SELECT].steps = FM_MOTORS;
  PARAMS[P_MIX_SELECT].choices = MOTOR_NAMES;
  ui_vals[P_MIX_SELECT] = 1.0f;

  copy_str(p_ids[P_MODE], "play_mode", 24);
  copy_str(p_names[P_MODE], "Play Mode", (int)sizeof(p_names[P_MODE]));
  copy_str(p_groups[P_MODE], "MASTER", (int)sizeof(p_groups[P_MODE]));
  cat_str(p_groups[P_MODE], p_groups[P_MODE], " \xC2\xB7 OUTPUT", 24);
  PARAMS[P_MODE].id = p_ids[P_MODE];
  PARAMS[P_MODE].name = p_names[P_MODE];
  PARAMS[P_MODE].min = 0.0f; PARAMS[P_MODE].max = 1.0f; PARAMS[P_MODE].def = 0.0f;
  PARAMS[P_MODE].unit = ""; PARAMS[P_MODE].steps = 2; PARAMS[P_MODE].choices = MODE_CHOICES;
  ui_vals[P_MODE] = 0.0f;

  {
    for (i = 0; i < P_TOTAL; i++) GROUP_PTRS[i] = p_groups[i];
    vibe_notes(VIBE_NOTES);
    vibe_params(PARAMS, P_TOTAL);
    vibe_param_groups(GROUP_PTRS);
  }
  {
    static const vibe_card CARDS[] = {
      { "OSC", 4, "Oscillators: wave, mix, detune, patch level" },
      { "FILTER", 4, "Cutoff, resonance, filter envelope, drive, poles" },
      { "ENVELOPE", 4, "Amplifier and filter ADSRs" },
      { "MOD", 4, "LFO, pulse width, drift, Poly Mod, pitch env, glide" },
      { "BANK", 6, "40 presets per motor" },
      { "MOTORS", 6, "Per-motor include checkboxes, level, pan, solo" },
      { "OUTPUT", 4, "Master level" },
    };
    vibe_editor_cards(CARDS, (int)(sizeof(CARDS) / sizeof(CARDS[0])));
  }
  vibe_editor_accent(0xFFB454);
  vibe_editor_tab_color("JUPITER", 0xFFB454);
  vibe_editor_tab_color("MINIMOOG", 0xFF5A4E);
  vibe_editor_tab_color("UB-XA", 0x4EA8FF);
  vibe_editor_tab_color("PROPHET", 0xB987FF);
  vibe_editor_tab_color("MIXER", 0x7BE382);
  vibe_editor_tab_color("MASTER", 0xFFF3DC);
  for (i = 0; i < P_TOTAL; i++)
  {
    if (i == P_MIX_SELECT) vibe_editor_control(i, VIBE_CTL_MENU);
    else if (PARAMS[i].steps == 2) vibe_editor_control(i, VIBE_CTL_TOGGLE);
    else if (PARAMS[i].steps > 2 && PARAMS[i].choices) vibe_editor_control(i, VIBE_CTL_MENU);
    else if (PARAMS[i].min < 0.0f && PARAMS[i].max > 0.0f) vibe_editor_control(i, VIBE_CTL_BIPOLAR);
  }
  vibe_param_help(P_FIELD(0, F_CUTOFF), "Filter cutoff of the edited motor (each motor has its own).");
  vibe_param_help(P_FIELD(1, F_DRIVE), "Minimoog ladder drive and nonlinear mixer amount.");
  vibe_param_help(P_FIELD(3, F_POLY), "Prophet Poly Mod: osc/filter modulation by Osc B and the filter envelope.");
  vibe_param_help(P_FIELD(2, F_PENV), "UB-Xa pitch envelope amount on oscillator 2.");

  vibe_label(VB_F1, "<PRESET");
  vibe_label(VB_F2, "PRESET>");
  vibe_label(VB_F3, "MOTOR -");
  vibe_label(VB_F4, "MOTOR +");
  vibe_label(VB_F5, "MODE");
  vibe_label(VB_F6, "PANIC");
  vibe_label(VB_K1, "MOTORS");
  vibe_label(VB_K2, "SOUND");
  vibe_label(VB_K3, "ENV");
  vibe_label(VB_K4, "LFO");
  vibe_label(VB_K5, "BANK");
  vibe_label(VB_K6, "HELP");

  four_init(&audio_synth, sample_rate, 12345);
  for (m = 0; m < FM_MOTORS; m++) apply_preset(m, 0);
  load_state();
  select_edit_motor(edit_motor); /* one motor plays at a time */
  vf_mode(VF_ON_HOLD);
  vf_shift_walk(1);
  vf_clicks(1);
  for (i = 0; i < 16; i++) vibe_led_pad(i, MOTOR_COLORS[0], 0.22f);
}

/* ---- events -------------------------------------------------------------- */
void vibe_on_event(const vibe_event *e)
{
  int id, r = vf_event(e, &id);
  int p;

  if (r == VF_CHANGED)
  {
    if (id >= 600 && id < 600 + FM_MOTORS) set_param(P_MIX_LEVEL(id - 600), ui_vals[P_MIX_LEVEL(id - 600)]);
    else if (id >= 700 && id < 700 + FM_MOTORS) set_param(P_MIX_PAN(id - 700), ui_vals[P_MIX_PAN(id - 700)]);
    else if (id >= 0 && id < P_TOTAL) set_param(id, ui_vals[id]);
    return;
  }
  if (r == VF_PRESS)
  {
    if (id >= 1000 && id < 1000 + FM_MOTORS * FM_PRESETS_PER_MOTOR)
    {
      int m = (id - 1000) / FM_PRESETS_PER_MOTOR;
      int idx = (id - 1000) % FM_PRESETS_PER_MOTOR;
      select_edit_motor(m);
      apply_preset(m, idx);
    }
    else if (id >= 300 && id < 300 + FM_MOTORS) select_edit_motor(id - 300);
    else if (id >= 500 && id < 500 + FM_MOTORS) select_edit_motor(id - 500);
    else if (id >= 800 && id < 800 + FM_MOTORS)
    {
      int m = id - 800;
      set_param(P_MIX_MUTE(m), ui_vals[P_MIX_MUTE(m)] > 0.5f ? 0.0f : 1.0f);
    }
    else if (id >= 400 && id < 406) soft_action(id - 400);
    return;
  }
  if (r != VF_NO) return;
  if (!e) return;

  if (e->type == VIBE_EV_NOTE)
  {
    post_note((int)e->id, e->down ? (int)(e->value * 127.0f + 0.5f) : 0);
    return;
  }
  if (e->type == VIBE_EV_MIDI)
  {
    int st = e->midi[0] & 0xF0;
    if (st == 0xE0)
    {
      int v = (int)e->midi[1] | ((int)e->midi[2] << 7);
      bend_milli = (int32_t)(((float)(v - 8192) / 8192.0f) * 2000.0f);
    }
    else if (st == 0x90 && e->midi[2] > 0) post_note(e->midi[1], e->midi[2]);
    else if (st == 0x80 || st == 0x90) post_note(e->midi[1], 0);
    else if (e->midi[0] == 0xB0 && (e->midi[1] == 123 || e->midi[1] == 120)) panic_req++;
    return;
  }
  if (e->type == VIBE_EV_PAD)
  {
    int note = 36 + (int)e->id;
    if (e->down)
    {
      post_note(note, 108);
      vibe_led_pad((int)e->id, 0xFFFFFFu, 0.9f);
    }
    else
    {
      post_note(note, 0);
      vibe_led_pad((int)e->id, MOTOR_COLORS[edit_motor], 0.22f);
    }
    return;
  }
  if (e->type == VIBE_EV_PARAM)
  {
    p = (int)e->id;
    if (p < 0 || p >= P_TOTAL) return;
    /* Re-set through vibe_param_set: real hosts store the value before the
     * event, but hosts that deliver it as a plain event do not -- setting
     * it here is idempotent either way and keeps audio (vibe_param_get)
     * in step with the shadow values. */
    write_param(p, e->value);
    if (!applying)
    {
      if (p == P_MODE)
      {
        play_all = ui_vals[p] > 0.5f ? 1 : 0;
        apply_mode_mutes();
      }
      else if (p >= N_MOTOR_PARAMS && p < N_MOTOR_PARAMS + FM_MOTORS)
        apply_preset(p - N_MOTOR_PARAMS, (int)(e->value + 0.5f));
      else if (p == P_MIX_SELECT)
      {
        int ed = (int)(e->value + 0.5f) - 1;
        if (ed < 0) ed = 0;
        if (ed >= FM_MOTORS) ed = FM_MOTORS - 1;
        edit_motor = ed;
      }
    }
    return;
  }
  if (e->type == VIBE_EV_EDITOR_DATA)
  {
    const uint8_t *d8 = vibe_editor_data();
    if (e->value >= 1 && d8 && d8[0] == 0x44) { set_demo(!demo_wanted); return; }
    if (e->value >= 2 && d8 && d8[0] == 0x46)
    {
      int m = (int)d8[1];
      if (m >= 0 && m < FM_MOTORS)
      {
        select_edit_motor(m);
        if (e->value >= 3) apply_preset(m, (int)d8[2]);
      }
    }
    return;
  }
  if (e->type == VIBE_EV_SAVE) { save_state(); return; }
  if (e->type == VIBE_EV_BUTTON)
  {
    if (e->id == VB_SHIFT) { shift_on = e->down ? 1 : 0; return; }
    if (!e->down) return;
    switch ((int)e->id)
    {
    case VB_HOME: help = !help; return;
    case VB_RETURN: help = 0; page = PAGE_MOTORS; return;
    case VB_F1: soft_action(0); return;
    case VB_F2: soft_action(1); return;
    case VB_F3: soft_action(2); return;
    case VB_F4: soft_action(3); return;
    case VB_F5: soft_action(4); return;
    case VB_F6: soft_action(5); return;
    case VB_K1: page = PAGE_MOTORS; help = 0; return;
    case VB_K2: page = PAGE_SOUND; help = 0; return;
    case VB_K3: page = PAGE_ENV; help = 0; return;
    case VB_K4: page = PAGE_LFO; help = 0; return;
    case VB_K5: page = PAGE_BANK; help = 0; return;
    case VB_K6: page = PAGE_HELP; help = 1; return;
    case VB_PLAY: set_demo(!demo_wanted); return;
    case VB_STOP: set_demo(0); return;
    default: return;
    }
  }
  if (e->type == VIBE_EV_ENCODER)
  {
    if (e->id == VE_DATA)
    {
      if (!vf_active()) step_preset(edit_motor, e->value > 0 ? 1 : -1);
      return;
    }
    if (e->id == VE_A)
    {
      int m = edit_motor + (e->value > 0 ? 1 : -1);
      if (m < 0) m = FM_MOTORS - 1;
      if (m >= FM_MOTORS) m = 0;
      select_edit_motor(m);
      return;
    }
    if (e->id == VE_B)
    {
      if (page == PAGE_SOUND || page == PAGE_ENV || page == PAGE_LFO)
      {
        int sp = slot_page(page), count;
        slot_list(page, &count);
        slot_off[sp] += (e->value > 0 ? 4 : -4);
      }
      else step_preset(edit_motor, e->value > 0 ? 1 : -1);
      return;
    }
    if (e->id <= VE_4)
    {
      int enc = (int)e->id;
      if (page == PAGE_MOTORS)
      {
        if (shift_on) set_param(P_MIX_PAN(enc), ui_vals[P_MIX_PAN(enc)] + e->value * 0.04f);
        else set_param(P_MIX_LEVEL(enc), ui_vals[P_MIX_LEVEL(enc)] + e->value * 0.03f);
        return;
      }
      if (page == PAGE_SOUND || page == PAGE_ENV || page == PAGE_LFO)
      {
        int count, off = slot_off[slot_page(page)];
        const int *list = slot_list(page, &count);
        int param;
        if (off + enc >= count) return;
        param = P_FIELD(edit_motor, list[off + enc]);
        set_param(param, ui_vals[param] + e->value * field_step(list[off + enc]));
      }
    }
  }
}

/* ---- audio --------------------------------------------------------------- */
static Patch read_patch(int m)
{
  Patch p;
  p.osc_mix = vibe_param_get(P_FIELD(m, F_OSC_MIX));
  p.detune_cents = vibe_param_get(P_FIELD(m, F_DETUNE));
  p.cutoff = vibe_param_get(P_FIELD(m, F_CUTOFF));
  p.resonance = vibe_param_get(P_FIELD(m, F_RESO));
  p.filter_env_amount = vibe_param_get(P_FIELD(m, F_FENV));
  p.lfo_rate = vibe_param_get(P_FIELD(m, F_LFO_RATE));
  p.lfo_depth = vibe_param_get(P_FIELD(m, F_LFO_DEP));
  p.pulse_width = vibe_param_get(P_FIELD(m, F_PW));
  p.drift = vibe_param_get(P_FIELD(m, F_DRIFT));
  p.drive = vibe_param_get(P_FIELD(m, F_DRIVE));
  p.poly_mod = vibe_param_get(P_FIELD(m, F_POLY));
  p.pitch_env_amount = vibe_param_get(P_FIELD(m, F_PENV));
  p.glide = vibe_param_get(P_FIELD(m, F_GLIDE));
  p.wave1 = (Wave)(int)(vibe_param_get(P_FIELD(m, F_WAVE1)) + 0.5f);
  p.wave2 = (Wave)(int)(vibe_param_get(P_FIELD(m, F_WAVE2)) + 0.5f);
  p.poles = vibe_param_get(P_FIELD(m, F_POLES)) > 0.5f ? 4 : 2;
  p.level = vibe_param_get(P_FIELD(m, F_LEVEL));
  p.amp.attack = vibe_param_get(P_FIELD(m, F_AA));
  p.amp.decay = vibe_param_get(P_FIELD(m, F_AD));
  p.amp.sustain = vibe_param_get(P_FIELD(m, F_AS));
  p.amp.release = vibe_param_get(P_FIELD(m, F_AR));
  p.filter.attack = vibe_param_get(P_FIELD(m, F_FA));
  p.filter.decay = vibe_param_get(P_FIELD(m, F_FD));
  p.filter.sustain = vibe_param_get(P_FIELD(m, F_FS));
  p.filter.release = vibe_param_get(P_FIELD(m, F_FR));
  return p;
}

/* ---- demo phrase --------------------------------------------------------- */
/* PLAY starts a looping phrase (pad chord + bass + 16th arpeggio over
 * Cmaj7 - Am7 - Fmaj7 - Gadd9) on every enabled motor, so switching motors
 * or presets while it plays auditions them on the same phrase. It follows
 * the DAW tempo when the host provides one, else 112 BPM. Audio-flow only. */
static const int DEMO_ROOT[4] = { 36, 33, 41, 43 };
static const int DEMO_CHORD[4][4] = {
  { 48, 52, 55, 59 }, /* Cmaj7 */
  { 45, 48, 52, 55 }, /* Am7   */
  { 53, 57, 60, 64 }, /* Fmaj7 */
  { 50, 55, 59, 62 }, /* Gadd9 */
};
static const int DEMO_ARP[16] = { 0, 2, 1, 3, 2, 3, 1, 2, 0, 2, 3, 1, 2, 3, 2, 1 };

static uint64_t audio_frame;
static int demo_on;
static uint32_t demo_seen;
static uint64_t demo_next;
static int demo_step;
static int demo_arp_note = -1;

static void demo_notes(const int *enabled, int note, int on, float vel, int skip_mini)
{
  int m;
  for (m = 0; m < FM_MOTORS; m++)
  {
    if (!enabled[m]) continue;
    if (skip_mini && m == MOTOR_MINIMOOG) continue; /* mono: bass+arp only, no pad stack */
    if (on) four_note_on(&audio_synth, m, note, vel);
    else four_note_off(&audio_synth, m, note);
  }
}

static void demo_do_step(const int *enabled, int step)
{
  int bar = (step >> 4) & 3, pos = step & 15, i;
  const int *chord = DEMO_CHORD[bar];
  int root = DEMO_ROOT[bar];
  if (demo_arp_note >= 0)
  {
    demo_notes(enabled, demo_arp_note, 0, 0.f, 0);
    demo_arp_note = -1;
  }
  if (pos == 0)
  {
    for (i = 0; i < 4; i++) demo_notes(enabled, chord[i], 1, .42f, 1);
    demo_notes(enabled, root, 1, .75f, 0);
  }
  else if (pos == 6 || pos == 14)
  {
    demo_notes(enabled, root, 0, 0.f, 0);
    if (pos == 14)
      for (i = 0; i < 4; i++) demo_notes(enabled, chord[i], 0, 0.f, 1);
  }
  if (pos == 8) demo_notes(enabled, root, 1, .7f, 0);
  demo_arp_note = chord[DEMO_ARP[pos]] + 12;
  demo_notes(enabled, demo_arp_note, 1, .36f, 0);
}

static void demo_service(const int *enabled, int frames)
{
  uint32_t dw = demo_wanted_req;
  const vibe_transport_info *tp;
  float bpm;
  uint64_t step_frames;
  if (dw != demo_seen)
  {
    demo_seen = dw;
    if (dw && !demo_on)
    {
      demo_on = 1;
      demo_step = 0;
      demo_next = audio_frame;
      demo_arp_note = -1;
    }
    else if (!dw && demo_on)
    {
      demo_on = 0;
      demo_arp_note = -1;
      four_all_notes_off(&audio_synth);
    }
  }
  if (!demo_on) return;
  tp = vibe_transport();
  bpm = (tp->has && tp->bpm > 0.f) ? tp->bpm : 112.f;
  step_frames = (uint64_t)(audio_synth.sr * 15.f / bpm); /* 16th note = beat/4 */
  if (step_frames < 1) step_frames = 1;
  while (demo_next < audio_frame + (uint64_t)frames)
  {
    demo_do_step(enabled, demo_step);
    demo_step++;
    demo_next += step_frames;
  }
}

void vibe_on_audio(const float *in, float *out_l, float *out_r, int frames)
{
  uint32_t w = qw, pr = panic_req;
  int m, any_solo = 0;
  int enabled[FM_MOTORS];
  (void)in;
  if (frames > VIBE_MAX_BLOCK) frames = VIBE_MAX_BLOCK;
  if (frames <= 0) return;

  for (m = 0; m < FM_MOTORS; m++)
    if (vibe_param_get(P_MIX_SOLO(m)) > 0.5f) any_solo = 1;
  for (m = 0; m < FM_MOTORS; m++)
  {
    MotorState *ms = &audio_synth.motors[m];
    ms->patch = read_patch(m);
    ms->level = vibe_param_get(P_MIX_LEVEL(m));
    ms->pan = vibe_param_get(P_MIX_PAN(m));
    enabled[m] = any_solo ? (vibe_param_get(P_MIX_SOLO(m)) > 0.5f)
                           : (vibe_param_get(P_MIX_MUTE(m)) > 0.5f); /* include */
    ms->enabled = enabled[m];
  }
  audio_synth.master = vibe_param_get(P_MASTER);
  audio_synth.bend_semi = (float)bend_milli * 0.001f;

  VIBE_ACQUIRE();
  if (pr != panic_done) { four_all_notes_off(&audio_synth); panic_done = pr; }
  for (uint32_t k = qr; k != w; k++)
  {
    int note = q[k % QN].note;
    int vel = q[k % QN].vel;
    for (m = 0; m < FM_MOTORS; m++)
    {
      if (vel > 0)
      {
        if (enabled[m]) four_note_on(&audio_synth, m, note, (float)vel * (1.0f / 127.0f));
      }
      else four_note_off(&audio_synth, m, note);
    }
  }
  VIBE_RELEASE();
  qr = w;

  demo_service(enabled, frames);
  four_render(&audio_synth, out_l, out_r, frames);
  audio_frame += (uint64_t)frames;
  audio_voices = (uint32_t)four_active_voices(&audio_synth);
}

/* ---- draw ---------------------------------------------------------------- */
void vibe_on_draw(uint16_t *fb)
{
  int i, m;
  char buf[32];
  uint8_t msg[10];
  int idx;
  (void)fb;
  if (help || page == PAGE_HELP)
  {
    vg_controls("FOUR SEASONS", HELP_ROWS, (int)(sizeof(HELP_ROWS) / sizeof(HELP_ROWS[0]) / 2));
    return;
  }
  vf_begin();
  vg_clear(C_BG);
  vg_rect(0, 0, 480, 52, C_PANEL);
  vg_rect(0, 50, 480, 2, MOTOR_COLORS[edit_motor]);
  vg_text("FOUR SEASONS", 14, 8, VG_BIG, C_CREAM, 0);
  idx = (int)(ui_vals[P_PRESET(edit_motor)] + 0.5f);
  if (idx < 0) idx = 0;
  if (idx >= FM_PRESETS_PER_MOTOR) idx = FM_PRESETS_PER_MOTOR - 1;
  vg_text(MOTOR_NAMES[edit_motor], 466, 8, VG_BOLD, MOTOR_COLORS[edit_motor], VG_RIGHT);
  vg_itoa(idx + 1, buf);
  cat_str(buf, buf, "/40 ", 32);
  cat_str(buf, buf, FOUR_PRESET_NAMES[edit_motor][idx], 32);
  vg_text(buf, 466, 28, VG_SMALL, C_MUTED, VG_RIGHT);

  if (page == PAGE_MOTORS) draw_motors_page();
  else if (page == PAGE_BANK) draw_bank_page();
  else draw_param_page(page);

  draw_tabs_and_soft();
  for (i = 0; i < 6; i++) vf_key(VB_F1 + i, 10 + i * 78, 286, 74, 30);

  if (++status_tick % 12 == 0)
  {
    msg[0] = 0x46;
    msg[1] = (uint8_t)edit_motor;
    for (m = 0; m < FM_MOTORS; m++) msg[2 + m] = (uint8_t)(int)(ui_vals[P_PRESET(m)] + 0.5f);
    msg[6] = (uint8_t)page;
    msg[7] = (uint8_t)audio_voices;
    msg[8] = (uint8_t)play_all;
    msg[9] = (uint8_t)demo_wanted;
    vibe_editor_post(msg, (int)sizeof(msg));
  }
  vf_end(MOTOR_COLORS[edit_motor]);
}
