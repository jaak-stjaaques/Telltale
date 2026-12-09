/* SPDX-License-Identifier: GPL-3.0-only */
/* TELLTALE: an FM-1 firmware on Dinghy. An Aeolian harp: eight strings that nobody plucks. The wind plays them. The
 * keys only tune the harp; the weather decides which harmonics sing. SEL blows a gust of your own.
 *
 *   HOME  the weather: WIND, GUSTS, TURBULENCE, DIRECTION
 *   EDIT  two pages (EDIT again, or SELECT): STRINGS (MATERIAL, SUSTAIN, BRIGHT, BREATH), HARP (TUNING, GAUGES,
 *         HARMONICS, LOCK)
 *   ENV   SEL's gust: ATTACK, RELEASE, GUST; and GLIDE (how the pegs slide to a new tuning)
 *   FX    SPACE, REVERB, ECHO TIME, ECHO
 *   LFO   TARGET, RATE, DEPTH, SHAPE. LFO again: on / off
 *   ARP   puffs of wind, string by string: PATTERN, RATE, RANGE, GATE. ARP again: on / off
 *   SEQ   32 steps of tunings, and MOTION (4 lanes of recorded knob moves: a recorded weather). RATE, GATE, LENGTH,
 *         MOTION
 *   GLO   KEY, SCALE, SCALE ON / OFF, PURE (GLO again: TEMPO, CONCERT, MIDI CH, SYNC)
 *   SEL   a gust, as long as you hold it
 *   SELECT the EDIT page.  ALGORITHM the strings' MATERIAL.  PRESETS the sounds.  SAVE into a USER slot
 *
 * The files: telltale.h (the strings, the wind, the space, the limiter; the audio interrupt), scale.h (the scales),
 * this file (the tunings, the keys, the sounds, the motion lanes, the pages). platform.c and the kit_*.h are
 * Dinghy's. */
#include <stdint.h>
#define APP_NAME "TELLTALE"
static void app_idle(void);
static void clock_rt(uint32_t st);
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: MIDI in */
#define MIDI_RT_HOOK(st) clock_rt(st)           /* clock and transport as they arrive: kit_clock.h */
#define LCD_MIRROR 1                            /* FM-1 Mirror: kit_mirror.h */
#define CV_MAX (240u * 150u)
#define BACKUP_TAG0 'T'
#define BACKUP_TAG1 'T'
#include "platform.c"
#if BOARD_SMK37
#include "smk_wheel.h"
#endif

#include "kit_clock.h"
#include "telltale.h"
#include "scale.h"

static void live_note(uint32_t on, uint32_t note, uint32_t vel);
static void live_panic(void);
static void midi_program(uint32_t p);
static void midi_cc(uint32_t n, uint32_t v);
#define MIDI_NOTE(on, note, vel) live_note(on, note, vel)
#define MIDI_PANIC() live_panic()
#define MIDI_PROGRAM(p) midi_program(p)
#define MIDI_CC(n, v) midi_cc(n, v)
#include "kit_midi.h"

static void app_audio(int32_t *out, uint32_t frames)
{
    clock_audio(frames);
    telltale_block(out, frames);
    int32_t vol = midi_vol_q15();
    for (uint32_t i = 0; i < 2u * frames; i++) out[i] = (out[i] * (vol >> 2)) >> 13;
}

#include "kit_mirror.h"
#define BACKUP_STOP() (live_panic(), clock_stop())
#include "kit_backup.h"

/* ---------------------------------------------------------------------------------------------- settings
 * How you play, not the sound: the key, the scale, the tempo... SAVE keeps them with the MIDI settings. */
#define LONG_MS 700u
#define SET_VER 1u
static struct {
    uint8_t ver, ch, sync_int, tempo, key, scale, snap, pure;
    int8_t octave, concert;                     /* OCT- / OCT+; CONCERT: the whole instrument, in cents */
    uint8_t pad[2];
} set = {SET_VER, 0, 0, 90, 2, 1, 1, 1, 0, 0, {0, 0}};

static char *put_num(char *p, int32_t v, int sign)
{
    char tmp[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v > 0) *p++ = '+';
    do { tmp[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static const char *const pc_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* ---------------------------------------------------------------------------------------------- the scale */
/* PURE: each degree of the key as a pure interval (5-limit; the minor 7th 9:5), in cents: then the strings'
 * harmonics meet each other exactly */
static const int8_t pure_cents[12] = {0, 12, 4, 16, -14, -2, -10, 2, 14, -16, 18, -12};

static void scale_apply(void)
{
    scale_select(set.scale);
    scale_now.transpose = (int8_t)set.key;
}

/* a pitch with the scale's own cents in it -> PURE (where the scale has none of its own) and CONCERT */
static int32_t finish_pitch(int32_t p)
{
    int32_t pc = (((p + 128) >> 8) - (SCALE_BASE + set.key) + 1200) % 12;
    if (set.pure && (!set.snap || !scales[scale_now.scale].cents[pc])) p += pure_cents[pc] * 256 / 100;
    return p + set.concert * 256 / 100;
}
/* a played note -> its pitch: SCALE ON, the nearest note of the scale; SCALE OFF, the key as it is */
static int32_t snap_pitch(int32_t note)
{
    if (!set.snap) return finish_pitch(note * 256);
    return finish_pitch(scale_step_pitch(scale_note_step(note)));
}
static int32_t seq_pitch_of(uint8_t note) { return snap_pitch(note); }
static int32_t step_pitch_from(int32_t note, int32_t steps) { return finish_pitch(scale_step_pitch(scale_note_step(note) + steps)); }
static int32_t lowest_note(void) { return 53 + 12 * set.octave; }   /* F3 (the lowest key), by OCT- / OCT+ */

/* ---------------------------------------------------------------------------------------------- the tunings
 * A key tunes the harp: the strings stand two octaves under it (so a middling wind, on the 4th harmonic, sings the
 * note you pressed). How the eight strings share it out is the TUNING. */
enum { TU_UNISON, TU_OCTAVES, TU_FIFTHS, TU_TRIAD, TU_CHORD, TUNINGS };
static const char *const tuning_names[TUNINGS] = {"UNISON", "OCTAVES", "FIFTHS", "TRIAD", "CHORD"};
static const int8_t tu_octaves[NS] = {0, 12, -12, 0, 12, 24, 0, -12};
static const int8_t tu_fifths[NS] = {0, 7, -12, -5, 12, 19, 7, -24};   /* (in the scale, the nearest) */
static const int8_t tu_triad[NS] = {0, 2, 4, 7, -3, 9, 11, -7};        /* scale steps: 1 3 5 8 5 10 12 1 */
#define CHORD_MAX 8u
static uint8_t chord[CHORD_MAX], chord_n = 1, tune_root = 62;   /* the last notes the harp was tuned to */

static int32_t string_pitch(uint32_t i, uint8_t mode)   /* string i's pitch (Q8) */
{
    int32_t r = tune_root, p;
    switch (mode) {
    case TU_OCTAVES: p = snap_pitch(r) + tu_octaves[i] * 256; break;
    case TU_FIFTHS: p = tu_fifths[i] % 12 ? snap_pitch(r + tu_fifths[i]) : snap_pitch(r) + tu_fifths[i] * 256; break;
    case TU_TRIAD: p = step_pitch_from(r, tu_triad[i]); break;
    case TU_CHORD: {
        uint8_t srt[CHORD_MAX], n = chord_n ? chord_n : 1u;
        for (uint32_t k = 0; k < n; k++) srt[k] = chord_n ? chord[k] : (uint8_t)r;
        for (uint32_t a = 1; a < n; a++) { uint8_t t = srt[a]; int32_t b = (int32_t)a - 1; while (b >= 0 && srt[b] > t) { srt[b + 1] = srt[b]; b--; } srt[b + 1] = t; }
        p = snap_pitch(srt[i % n]) + (int32_t)((i / n) % 2u) * 3072;
        break;
    }
    default: p = snap_pitch(r); break;
    }
    p -= 24 * 256;
    while (p < 24 * 256) p += 3072;             /* (C1 .. C7) */
    while (p > 96 * 256) p -= 3072;
    return p;
}

/* ---------------------------------------------------------------------------------------------- the sound
 * Every setting of a sound is one byte in pat.v[]: the pages, SAVE, the motion lanes all work on it by number. */
enum {
    PR_WIND = 0, PR_GUSTS, PR_TURB, PR_DIR,
    PR_MAT, PR_SUSTAIN, PR_BRIGHT, PR_BREATH,
    PR_TUNING, PR_GAUGES, PR_HARMS, PR_LOCK,
    PR_ATK, PR_REL, PR_GUST, PR_GLIDE,
    PR_SPACE, PR_REVERB, PR_ECHO_TIME, PR_ECHO,
    PR_LFO_TGT, PR_LFO_RATE, PR_LFO_DEPTH, PR_LFO_SHAPE, PR_LFO_ON,
    PR_ARP_PAT, PR_ARP_RATE, PR_ARP_OCT, PR_ARP_GATE, PR_ARP_ON,
    NPARAM
};
static const char *const echo_time_names[] = {"1/16", "1/8", "1/8 D", "1/4", "1/4 D", "1/2"};
static const uint16_t echo_quarters_q8[] = {64, 128, 192, 256, 384, 512};
#define ECHO_TIMES 6u
typedef struct { uint8_t lo, hi, step; } pdef_t;
static const pdef_t pdef[NPARAM] = {
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, MATERIALS - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, TUNINGS - 1, 1}, {0, 100, 2}, {0, HARM_SETS - 1, 1}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, ECHO_TIMES - 1, 1}, {0, 100, 2},
    {0, LFO_TARGETS - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, LFO_SHAPES - 1, 1}, {0, 1, 1},
    {0, ARP_PATTERNS - 1, 1}, {0, ARP_RATES - 1, 1}, {1, 3, 1}, {5, 100, 5}, {0, 1, 1},
};
static uint8_t param_discrete(uint8_t id) { return pdef[id].hi - pdef[id].lo < 25u; }

typedef struct { uint8_t v[NPARAM]; uint8_t pad[48 - NPARAM]; } patch_t;
static patch_t pat;

static const uint8_t defaults[NPARAM] = {
    40, 40, 24, 50,
    M_GUT, 60, 50, 14,
    TU_UNISON, 50, H_ALL, 60,
    50, 60, 70, 30,
    56, 36, 3, 0,
    LT_WIND, 20, 30, LS_SINE, 0,
    AP_UP, 2, 2, 80, 0,
};

#define FACTORY 8u
#define USERS 8u
static const char *const factory_names[FACTORY] = {
    "WINDOWSILL", "PYLON", "LIGHTHOUSE", "BOTTLE BAY", "MOORLAND", "SPINDRIFT", "DOLDRUMS", "SQUALL LINE"
};
/* a factory sound: the defaults, then these settings changed (number, value; 0xFF ends it) */
static const uint8_t factory_diff[FACTORY][40] = {
    {0xFF},
    {PR_MAT, M_STEEL, PR_WIND, 62, PR_GUSTS, 20, PR_TURB, 10, PR_LOCK, 20, PR_GAUGES, 12, PR_SUSTAIN, 76,
     PR_BRIGHT, 70, PR_BREATH, 36, PR_SPACE, 80, PR_REVERB, 44, 0xFF},
    {PR_MAT, M_GLASS, PR_TUNING, TU_OCTAVES, PR_WIND, 50, PR_GUSTS, 64, PR_HARMS, H_OPEN, PR_LOCK, 84,
     PR_SUSTAIN, 80, PR_ECHO, 30, PR_ECHO_TIME, 4, PR_SPACE, 76, 0xFF},
    {PR_MAT, M_BOTTLE, PR_TUNING, TU_FIFTHS, PR_WIND, 34, PR_GUSTS, 50, PR_TURB, 40, PR_BREATH, 60, PR_LOCK, 50,
     PR_BRIGHT, 40, 0xFF},
    {PR_TUNING, TU_FIFTHS, PR_WIND, 30, PR_GUSTS, 30, PR_HARMS, H_PURE, PR_LFO_ON, 1, PR_LFO_TGT, LT_WIND,
     PR_LFO_RATE, 12, PR_LFO_DEPTH, 40, PR_DIR, 20, 0xFF},
    {PR_MAT, M_GLASS, PR_TUNING, TU_TRIAD, PR_WIND, 20, PR_GUSTS, 24, PR_ARP_ON, 1, PR_ARP_PAT, AP_UPDOWN,
     PR_ARP_RATE, 4, PR_ARP_GATE, 50, PR_ECHO, 40, PR_ECHO_TIME, 3, PR_LOCK, 90, PR_HARMS, H_PURE, 0xFF},
    {PR_WIND, 24, PR_GUSTS, 70, PR_TURB, 10, PR_SUSTAIN, 90, PR_BRIGHT, 34, PR_SPACE, 96, PR_REVERB, 60,
     PR_LOCK, 76, PR_HARMS, H_LOW, PR_GAUGES, 30, 0xFF},
    {PR_MAT, M_STEEL, PR_TUNING, TU_TRIAD, PR_WIND, 56, PR_GUSTS, 90, PR_TURB, 70, PR_DIR, 80, PR_LOCK, 30,
     PR_LFO_ON, 1, PR_LFO_TGT, LT_DIRECTION, PR_LFO_SHAPE, LS_RANDOM, PR_LFO_RATE, 40, PR_LFO_DEPTH, 60, 0xFF},
};

static struct { uint32_t magic; patch_t user[USERS]; } store;
#define PRESET_MAGIC 0x314C5454u                /* "TTL1" */
#define PRESET_BLOB 0u
static uint8_t preset, last_user = FACTORY;

static void preset_name(uint8_t p, char *b)
{
    if (p < FACTORY) { put_str(b, factory_names[p]); return; }
    put_str(b, "USER ");
    b[5] = (char)('1' + p - FACTORY);
    b[6] = 0;
}

static int patch_ok(const patch_t *s)           /* a sound read from flash, checked value by value */
{
    for (uint32_t i = 0; i < NPARAM; i++) if (s->v[i] < pdef[i].lo || s->v[i] > pdef[i].hi) return 0;
    return 1;
}

static void factory_patch(uint8_t i, patch_t *p)
{
    for (uint32_t k = 0; k < sizeof p->pad; k++) p->pad[k] = 0;
    for (uint32_t k = 0; k < NPARAM; k++) p->v[k] = defaults[k];
    const uint8_t *d = factory_diff[i % FACTORY];
    for (uint32_t k = 0; k + 1u < sizeof factory_diff[0] && d[k] != 0xFF; k += 2) if (d[k] < NPARAM) p->v[d[k]] = d[k + 1];
}

static void preset_load(uint8_t p)
{
    if (p >= FACTORY + USERS) p = 0;
    preset = p;
    patch_t next;
    if (p < FACTORY) factory_patch(p, &next);
    else { next = store.user[p - FACTORY]; if (!patch_ok(&next)) factory_patch(p % FACTORY, &next); }
    pat = next;
    if (p >= FACTORY) last_user = p;
}

static void presets_init(void)
{
    if (blob_load(PRESET_BLOB, &store, sizeof store) < 0 || store.magic != PRESET_MAGIC) {
        store.magic = PRESET_MAGIC;
        for (uint32_t i = 0; i < USERS; i++) factory_patch((uint8_t)i, &store.user[i]);
    }
    for (uint32_t i = 0; i < USERS; i++) if (!patch_ok(&store.user[i])) factory_patch((uint8_t)i, &store.user[i]);
}

static void midi_program(uint32_t p) { preset_load((uint8_t)(p % (FACTORY + USERS))); }

/* ------------------------------------------------------------------------------------- the derived settings */
static uint32_t blocks_of(uint32_t ms) { uint32_t b = ms * 2756u / 1000u; return b ? b : 1u; }
static uint32_t lfo_mhz(void)                   /* 0.02 .. 10 Hz, in thousandths */
{
    uint32_t e = pat.v[PR_LFO_RATE] * 9u * 768u / 100u, oct = e / 768u;
    return ((20u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}
static uint32_t bpm_now(void) { uint32_t b = (clock_bpm10() + 5u) / 10u; return b < 30u ? 30u : b > 300u ? 300u : b; }
static int32_t ring_of(uint8_t v) { return 31900 + v * 820 / 100; }   /* SUSTAIN -> the loop's gain */
static uint32_t ring_ms(void)                   /* about how long a string at A2 rings out (60 dB) */
{
    int32_t r = clampi(ring_of(pat.v[PR_SUSTAIN]) + mat_ring[pat.v[PR_MAT] % MATERIALS] * 16, 20000, 32700);
    return 2055000u / (uint32_t)(32768 - r);
}
static uint32_t glide_ms(void) { return pat.v[PR_GLIDE] ? time_ms[10u + pat.v[PR_GLIDE] * 70u / 100u] : 0u; }   /* an octave */
static const uint8_t seq_div_ix[] = {2, 4, 6};  /* SEQ RATE: 1/8, 1/16, 1/32 (arp_div's) */
static const char *const seq_rate_names[] = {"1/8", "1/16", "1/32"};
enum { MO_OFF, MO_HALF, MO_ONE, MO_DOUBLE, MO_BACK, MOTION_SPEEDS };
static const char *const motion_names[MOTION_SPEEDS] = {"OFF", "HALF", "AS RECORDED", "DOUBLE", "BACKWARDS"};
static struct { uint8_t rate, gate, motion, pad; } seqset = {1, 60, MO_ONE, 0};
static uint32_t echo_samples(void)
{
    uint32_t s = 2646000u / bpm_now() * echo_quarters_q8[pat.v[PR_ECHO_TIME] % ECHO_TIMES] >> 8;   /* 44100 x 60 */
    return s > ECHO_N - 8u ? ECHO_N - 8u : s;
}

static void sound_publish(void)
{
    for (uint32_t i = 0; i < NS; i++) str_target[i] = string_pitch(i, pat.v[PR_TUNING] % TUNINGS);
    wind_q15 = pat.v[PR_WIND] * 327;
    gusts_q15 = pat.v[PR_GUSTS] * 327;
    turb_q15 = pat.v[PR_TURB] * 327;
    dir_q15 = pat.v[PR_DIR] * 327;
    material = pat.v[PR_MAT] % MATERIALS;
    ring_q15 = ring_of(pat.v[PR_SUSTAIN]);
    bright_q8 = (int32_t)(20u + pat.v[PR_BRIGHT] * 60u / 100u) * 256;
    breath_q15 = pat.v[PR_BREATH] * 327;
    gauge_q15 = pat.v[PR_GAUGES] * 327;
    harm_set = pat.v[PR_HARMS] % HARM_SETS;
    lock_q15 = pat.v[PR_LOCK] * 327;
    gust_atk = (int32_t)(32767u / blocks_of(time_ms[pat.v[PR_ATK] * 80u / 100u]));
    gust_rel = (int32_t)(32767u / blocks_of(time_ms[pat.v[PR_REL] * 80u / 100u]));
    if (!gust_atk) gust_atk = 1;
    if (!gust_rel) gust_rel = 1;
    gust_amt_q15 = pat.v[PR_GUST] * 327;
    glide_step = pat.v[PR_GLIDE] ? (int32_t)(3072u / blocks_of(glide_ms())) : 30000;
    if (!glide_step) glide_step = 1;
    lfo_inc = lfo_mhz() * 97392u / 1000u;
    lfo_on_now = pat.v[PR_LFO_ON];
    lfo_depth_q15 = pat.v[PR_LFO_DEPTH] * 327;
    lfo_target = pat.v[PR_LFO_TGT];
    lfo_shape = pat.v[PR_LFO_SHAPE];
    rev_size_q15 = pat.v[PR_SPACE] * 327;
    rev_mix_q15 = pat.v[PR_REVERB] * 327;
    echo_len = (int32_t)echo_samples();
    echo_mix_q15 = pat.v[PR_ECHO] * 327;
    echo_fb_q15 = 6000 + pat.v[PR_ECHO] * 180;  /* (the more echo, the more repeats: 0.18 .. 0.73) */
    level_q15 = 26000;
    arp_on = pat.v[PR_ARP_ON];
    arp_pattern = pat.v[PR_ARP_PAT];
    arp_rate = pat.v[PR_ARP_RATE];
    arp_octaves = pat.v[PR_ARP_OCT];
    arp_gate_q8 = pat.v[PR_ARP_GATE] * 256u / 100u;
    seq_rate = seq_div_ix[seqset.rate % 3u];
    seq_gate_q8 = seqset.gate * 256u / 100u;
    fx_bpm = bpm_now();
}

/* ---------------------------------------------------------------------------------------------- playing
 * A key tunes the harp to it. Keys pressed together (TUNING: CHORD) share the strings out between them. The harp keeps
 * its tuning when you let go: it goes on singing in the wind. */
static uint8_t keys_down;                       /* how many keys (and MIDI notes) are held */
static uint8_t rec_on;
static uint8_t sel = 0;                         /* the EDIT page: 0 STRINGS, 1 HARP (SELECT) */
static uint8_t sel_down;

static void tune_to(uint8_t note, uint8_t add)  /* add: to the chord being held */
{
    if (!add) chord_n = 0;
    uint8_t have = 0;
    for (uint8_t i = 0; i < chord_n; i++) if (chord[i] == note) have = 1;
    if (!have && chord_n < CHORD_MAX) chord[chord_n++] = note;
    tune_root = note;
}

static void seq_record(uint8_t note);
static void play(uint8_t on, uint8_t note)      /* a key or MIDI note */
{
    uint32_t ch_out = midi_out_ch();
    if (on) midi_send(0x90u | ch_out, note, 100u);
    else midi_send(0x80u | ch_out, note, 0);
    if (on) { tune_to(note, keys_down != 0); keys_down++; }
    else if (keys_down) keys_down--;
    if (on && rec_on) seq_record(note);
}

static void all_off(void) { keys_down = 0; }

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }

static void gust_set(uint8_t on)
{
    gust_held = on;
    if (on) say("A GUST");
}

/* ---------------------------------------------------------------------------------------------------- SEQ */
static uint8_t rec_fresh;
static void seq_record(uint8_t note)            /* (0: a rest) stopped: the next step; playing: the step now */
{
    if (clk_run && seq.n && seq_step_pub >= 0) { seq.note[seq_step_pub % seq.n] = note; return; }
    if (rec_fresh) { seq.n = 0; rec_fresh = 0; }
    if (seq.n < SEQ_MAX) { seq.note[seq.n] = note; seq.n++; }
}

/* ---------------------------------------------------------------------------------------------- MOTION
 * Four lanes, each one setting's moves over the loop (the SEQ's length, or two bars with no SEQ): 64 points, played
 * back in straight lines between them (a setting of a few choices: from choice to choice). A knob turned with REC on
 * and PLAY running is written into a lane (its own, or a free one); turned without REC, the lane lets go of it until
 * the loop comes round again. Record the WIND: a weather that comes back every bar. */
#define LANES 4u
#define PTS 64u
static struct { uint8_t id, suspended, pad[2]; uint8_t pt[PTS]; } lane[LANES] = {{0xFF}, {0xFF}, {0xFF}, {0xFF}};
static uint8_t writing = 0xFF;
static uint32_t writing_at, write_last;
static int32_t motion_pos_prev = -1;

static uint32_t motion_loop_ticks(void) { return seq.n ? seq.n * (uint32_t)arp_div[seq_rate % ARP_RATES] : 192u; }
static int32_t motion_pos(void)                 /* where the loop is: 0 .. PTS x 256 - 1 (-1: stopped or OFF) */
{
    if (!clk_run || seqset.motion == MO_OFF) return -1;
    uint32_t L = motion_loop_ticks(), t = clk_tick;
    if (seqset.motion == MO_HALF) L *= 2u;
    if (seqset.motion == MO_DOUBLE) t *= 2u;
    int32_t p = (int32_t)((t % L) * PTS * 256u / L);
    return seqset.motion == MO_BACK ? (int32_t)(PTS * 256u) - 1 - p : p;
}
static uint32_t lanes_used(void) { uint32_t n = 0; for (uint32_t i = 0; i < LANES; i++) n += lane[i].id != 0xFF; return n; }

static void motion_touch(uint8_t id, uint8_t before)
{
    int32_t pos = motion_pos();
    uint32_t i;
    for (i = 0; i < LANES; i++) if (lane[i].id == id) break;
    if (!(rec_on && pos >= 0)) {
        if (i < LANES && pos >= 0) lane[i].suspended = 1;
        return;
    }
    if (i == LANES) {
        for (i = 0; i < LANES; i++) if (lane[i].id == 0xFF) break;
        if (i == LANES) { say("MOTION: 4 LANES FULL (HOLD REC: CLEAR)"); return; }
        lane[i].id = id;
        for (uint32_t k = 0; k < PTS; k++) lane[i].pt[k] = before;
    }
    if (writing != i) write_last = (uint32_t)pos >> 8;
    writing = (uint8_t)i;
    writing_at = fm1_ms;
    lane[i].suspended = 0;
}

static void motion_clear(void)
{
    for (uint32_t i = 0; i < LANES; i++) { lane[i].id = 0xFF; lane[i].suspended = 0; }
    writing = 0xFF;
}

static void motion_poll(uint32_t now)
{
    int32_t pos = motion_pos();
    if (pos < 0) { writing = 0xFF; motion_pos_prev = -1; return; }
    uint8_t wrapped = motion_pos_prev >= 0 && (seqset.motion == MO_BACK ? pos > motion_pos_prev : pos < motion_pos_prev);
    motion_pos_prev = pos;
    if (wrapped) for (uint32_t i = 0; i < LANES; i++) lane[i].suspended = 0;
    if (writing != 0xFF && (!rec_on || now - writing_at > 500u)) writing = 0xFF;
    uint32_t at = (uint32_t)pos >> 8;
    if (writing != 0xFF) {
        uint8_t v = pat.v[lane[writing].id];
        uint32_t k = write_last;
        for (uint32_t n = 0; n < PTS && k != at; n++) { k = seqset.motion == MO_BACK ? (k + PTS - 1u) % PTS : (k + 1u) % PTS; lane[writing].pt[k] = v; }
        lane[writing].pt[at] = v;
        write_last = at;
    }
    for (uint32_t i = 0; i < LANES; i++) {
        if (lane[i].id == 0xFF || lane[i].suspended || i == writing) continue;
        int32_t a = lane[i].pt[at], b = lane[i].pt[(at + 1u) % PTS], f = pos & 255;
        if (seqset.motion == MO_BACK) b = lane[i].pt[(at + PTS - 1u) % PTS], f = 255 - f;
        int32_t v = a + (((b - a) * f + 128) >> 8);
        if (param_discrete(lane[i].id)) v = f < 128 ? a : b;
        pat.v[lane[i].id] = (uint8_t)clampi(v, pdef[lane[i].id].lo, pdef[lane[i].id].hi);
    }
}

/* ---------------------------------------------------------------------------------------------- MIDI in */
static void live_note(uint32_t on, uint32_t note, uint32_t vel)
{
    (void)vel;
    note &= 127u;
    if (on) { tune_to((uint8_t)note, keys_down != 0); keys_down++; }
    else if (keys_down) keys_down--;
    if (on && rec_on) seq_record((uint8_t)note);
}
static void live_panic(void) { all_off(); gust_held = 0; }
static void midi_cc(uint32_t n, uint32_t v)
{
    if (n == 1u) { pat.v[PR_LFO_DEPTH] = (uint8_t)(v * 100u / 127u); if (v) pat.v[PR_LFO_ON] = 1; }   /* the mod wheel */
    if (n == 20u) pat.v[PR_WIND] = (uint8_t)(v * 100u / 127u);
    if (n == 21u) pat.v[PR_GUSTS] = (uint8_t)(v * 100u / 127u);
    if (n == 22u) pat.v[PR_DIR] = (uint8_t)(v * 100u / 127u);
    if (n == 80u && (v >= 64u) != gust_held) gust_set(v >= 64u);              /* CC 80: a gust */
}

/* -------------------------------------------------------------------------------------------- the screen
 * As LOOPHEADS, BUOY, SWELL, SINEFX, LARSEN, BOURDON: IBM Plex Mono, the title and the battery on top, the SOUND LINE
 * under it on every page, a picture, the four knobs numbered underneath, a hint at the bottom. TELLTALE's colours: a
 * sail's two telltales, red (port) for the wind and green (starboard) for the harmonics, pale blue for the strings. */
#include "ui_font.h"
#include "telltale_boot_logo.h"

#define C_BG RGB(14, 19, 27)
#define C_INK RGB(232, 234, 228)
#define C_INK_DIM RGB(112, 118, 124)
#define C_PORT RGB(238, 78, 66)
#define C_PORT_DIM RGB(104, 40, 38)
#define C_STAR RGB(96, 214, 150)
#define C_STAR_DIM RGB(36, 84, 62)
#define C_STRING RGB(158, 206, 236)
#define C_RED RGB(255, 92, 72)
#define C_OFF RGB(132, 140, 156)
#define C_RULE RGB(38, 46, 62)
#define C_GRAPH RGB(26, 33, 46)
#define UI_LEFT 15u
#define UI_WIDTH 210u
#define UI_FOOTER_Y 218u
#define UI_BATTERY_WIDTH 27u
#define LINE_Y 46u
#define PIC_Y 66u
#define PIC_H 64u
#define ROW_Y 136u
#define ROW_H 19u
#define BOOT_LOGO_MS 1800u

enum { P_HOME, P_FX, P_EDIT, P_ENV, P_LFO, P_ARP, P_SEQ, P_GLO };
static uint8_t glo_page2;
static uint8_t page_now;                        /* (the page on screen: for RemoteFM1's knob labels, remotefm1/) */
static const char *const part_names[2] = {"STRINGS", "HARP"};

static void ui_text(uint32_t x, uint32_t y, uint32_t width, const felucca_font_t *font, const char *text, uint16_t color, int align)
{
    draw_text_box_bg(x, y, width, font, text, color, align, C_BG);
}
static void ui_divider(uint32_t y, uint16_t color) { lcd_fill(UI_LEFT, y, UI_WIDTH, 1, color); }
static void ui_footer(const char *hint, uint16_t color) { ui_text(UI_LEFT, UI_FOOTER_Y, UI_WIDTH, &UI_SMALL, hint, color, 1); }

static void ui_row(uint32_t knob, const char *label, const char *value, uint16_t value_colour)
{
    char n[3] = {(char)('1' + knob), ' ', 0};
    cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
    if (*label) {
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        cv_text(x, 0, &UI_BODY, label, C_INK, C_BG);
        cv_text((int32_t)UI_WIDTH - text_w(&UI_BODY, value), 0, &UI_BODY, value, value_colour, C_BG);
    }
    cv_blit(UI_LEFT, ROW_Y + knob * ROW_H);
}

#if !BOARD_SMK37
static uint8_t read_battery_level(uint32_t now)
{
    static uint32_t last_read;
    static int32_t average;
    static uint8_t level = UINT8_MAX;
    if (now - last_read >= 250u) {
        last_read = now;
        int32_t raw = fm1_adc_read(FM1_ADC_BATT);
        if (raw > 0) {
            average = average ? average + (raw * 16 - average) / 4 : raw * 16;
            level = average >= 591 * 16 ? 3 : average >= 561 * 16 ? 2 : average >= 531 * 16 ? 1 : 0;
        }
    }
    return level;
}

static void draw_battery(uint8_t level)
{
    uint16_t outline = level == UINT8_MAX ? C_RULE : C_OFF;
    cv_begin(UI_BATTERY_WIDTH, 12, C_BG);
    cv_rect(0, 0, 24, 12, outline);
    cv_rect(1, 1, 22, 10, C_BG);
    cv_rect(24, 4, 3, 4, outline);
    if (level != UINT8_MAX)
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_STAR);
    cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH, 17);
}
#endif

static void draw_boot_logo(void)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    uint32_t run = 0, remaining = 0;
    uint16_t color = 0;
    for (uint32_t y = 0; y < BOOT_LOGO_HEIGHT; y += cv_h) {
        cv_begin(BOOT_LOGO_WIDTH, BOOT_LOGO_HEIGHT - y, C_BG);
        uint16_t *pixel = cv_px;
        uint32_t pixels = cv_w * cv_h;
        while (pixels) {
            if (!remaining) {
                remaining = boot_logo_runs[run++];
                color = swap16(boot_logo_runs[run++]);
            }
            uint32_t count = remaining < pixels ? remaining : pixels;
            remaining -= count;
            pixels -= count;
            while (count--) *pixel++ = color;
        }
        cv_blit(BOOT_LOGO_X, BOOT_LOGO_Y + y);
    }
    ui_text(UI_LEFT, 214, UI_WIDTH, &UI_SMALL, "v" APP_VER, C_OFF, 1);
}

static void fmt(char *b, int32_t v, const char *unit) { put_str(put_num(b, v, 0), unit); }
static void fmt_ms(char *b, uint32_t ms)
{
    if (ms < 1000u) { fmt(b, (int32_t)ms, " MS"); return; }
    char *p = put_num(b, (int32_t)(ms / 1000u), 0);
    if (ms < 10000u && ms % 1000u) { *p++ = '.'; *p++ = (char)('0' + ms % 1000u / 100u); }
    put_str(p, " S");
}
static void fmt_hz(char *b, uint32_t mhz)
{
    char *p;
    if (mhz < 1000u) { p = put_str(b, "0."); *p++ = (char)('0' + mhz / 100u); *p++ = (char)('0' + mhz / 10u % 10u); put_str(p, " HZ"); return; }
    p = put_num(b, (int32_t)(mhz / 1000u), 0);
    *p++ = '.'; *p++ = (char)('0' + mhz % 1000u / 100u);
    put_str(p, " HZ");
}
static char *put_note(char *b, int32_t pitch)   /* "A3" (the nearest note, CONCERT taken out) */
{
    int32_t n = (pitch - set.concert * 256 / 100 + 128) >> 8;
    if (n < 0) n = 0;
    char *p = put_str(b, pc_names[n % 12]);
    return put_num(p, n / 12 - 1, 0);
}

static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2) cv_pset(cx + dx, cy + dy, c);
}
static void cv_ring(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++) {
            int32_t d = dx * dx + dy * dy;
            if (d <= r * r + r && d >= (r - 1) * (r - 1)) cv_pset(cx + dx, cy + dy, c);
        }
}
static uint32_t isqrt32(uint32_t v)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}
static uint16_t blend(uint16_t a, uint16_t b, int32_t t)   /* RGB565: a .. b, t 0 .. 256 */
{
    int32_t ra = a >> 11, ga = (a >> 5) & 63, ba = a & 31, rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
    return (uint16_t)(((ra + (rb - ra) * t / 256) << 11) | ((ga + (gb - ga) * t / 256) << 5) | (ba + (bb - ba) * t / 256));
}

/* --- values as words */
static const char *wind_word(int32_t w)         /* the wind now (Q15, up to 1.5), as a sailor might say it */
{
    if (w < 1600) return "CALM";
    if (w < 7000) return "LIGHT AIR";
    if (w < 16000) return "BREEZE";
    if (w < 26000) return "FRESH WIND";
    if (w < 36000) return "STRONG WIND";
    return "GALE";
}
static void fmt_param(char *b, uint8_t id)
{
    uint8_t v = pat.v[id];
    switch (id) {
    case PR_DIR:
        if (v < 45u) { fmt(b, (50 - v) * 2, "% LEFT"); return; }
        if (v > 55u) { fmt(b, (v - 50) * 2, "% RIGHT"); return; }
        put_str(b, "AHEAD");
        return;
    case PR_MAT: put_str(b, material_names[v % MATERIALS]); return;
    case PR_SUSTAIN: fmt_ms(b, ring_ms()); return;
    case PR_TUNING: put_str(b, tuning_names[v % TUNINGS]); return;
    case PR_HARMS: put_str(b, harm_names[v % HARM_SETS]); return;
    case PR_ATK: case PR_REL: fmt_ms(b, time_ms[v * 80u / 100u]); return;
    case PR_GLIDE: if (!v) put_str(b, "OFF"); else fmt_ms(b, glide_ms()); return;
    case PR_ECHO_TIME: put_str(b, echo_time_names[v % ECHO_TIMES]); return;
    case PR_LFO_TGT: put_str(b, lfo_target_names[v % LFO_TARGETS]); return;
    case PR_LFO_RATE: fmt_hz(b, lfo_mhz()); return;
    case PR_LFO_SHAPE: put_str(b, lfo_shape_names[v % LFO_SHAPES]); return;
    case PR_ARP_PAT: put_str(b, arp_pattern_names[v % ARP_PATTERNS]); return;
    case PR_ARP_RATE: put_str(b, arp_rate_names[v % ARP_RATES]); return;
    case PR_ARP_OCT: fmt(b, v, v == 1u ? " OCTAVE" : " OCTAVES"); return;
    default: fmt(b, v, "%"); return;
    }
}
static const char *param_label(uint8_t id)
{
    switch (id) {
    case PR_WIND: return "WIND";
    case PR_GUSTS: return "GUSTS";
    case PR_TURB: return "TURBULENCE";
    case PR_DIR: return "DIRECTION";
    case PR_MAT: return "MATERIAL";
    case PR_SUSTAIN: return "SUSTAIN";
    case PR_BRIGHT: return "BRIGHT";
    case PR_BREATH: return "BREATH";
    case PR_TUNING: return "TUNING";
    case PR_GAUGES: return "GAUGES";
    case PR_HARMS: return "HARMONICS";
    case PR_LOCK: return "LOCK";
    case PR_ATK: return "ATTACK";
    case PR_REL: return "RELEASE";
    case PR_GUST: return "GUST";
    case PR_GLIDE: return "GLIDE";
    case PR_SPACE: return "SPACE";
    case PR_REVERB: return "REVERB";
    case PR_ECHO_TIME: return "ECHO TIME";
    case PR_ECHO: return "ECHO";
    case PR_LFO_TGT: return "TARGET";
    case PR_LFO_RATE: case PR_ARP_RATE: return "RATE";
    case PR_LFO_DEPTH: return "DEPTH";
    case PR_LFO_SHAPE: return "SHAPE";
    case PR_LFO_ON: return "LFO";
    case PR_ARP_PAT: return "PATTERN";
    case PR_ARP_OCT: return "RANGE";
    case PR_ARP_GATE: return "GATE";
    default: return "ARP";
    }
}

/* --- the SOUND LINE, on every page: the sound's name, the harp's note, the wind, the output level */
static void draw_sound_line(void)
{
    char b[32];
    cv_begin(UI_WIDTH, 16, C_BG);
    preset_name(preset, b);
    int32_t x = cv_text(0, 1, &UI_SMALL, b, C_INK, C_BG);
    put_note(b, snap_pitch(tune_root));
    cv_text(x + 8, 1, &UI_SMALL, b, C_STRING, C_BG);
    int32_t wv = clampi(wind_pub * 16 / 49152, 0, 16);   /* (the wind: a little bar) */
    cv_rect((int32_t)UI_WIDTH - 70, 7, 16, 3, C_GRAPH);
    cv_rect((int32_t)UI_WIDTH - 70, 7, wv, 3, gust_held ? C_INK : C_PORT);
    int32_t w = 44, x0 = (int32_t)UI_WIDTH - w, lv = clampi(out_lev_pub * w / 20000, 0, w);
    cv_rect(x0, 6, w, 5, C_GRAPH);
    cv_rect(x0, 6, lv, 5, lim_pub < 30000 ? C_RED : C_STAR_DIM);
    cv_rect(x0 + 12000 * w / 20000, 3, 1, 11, C_OFF);
    cv_blit(UI_LEFT, LINE_Y);
}

/* --- the telltale: a ribbon on a stay. It hangs in a calm, streams out flat in a gale, away from where the wind
 * comes from (straight at you: short, foreshortened), and flutters with the gusts and the turbulence */
static void draw_telltale(int32_t sx, int32_t sy, int32_t len, uint32_t now)
{
    int32_t wn = clampi(wind_pub * 256 / 32768, 0, 256);   /* 0 hanging .. 256 flat out */
    int32_t side = (16384 - dir_pub) / 64;                  /* -256 (from the right) .. 256 (from the left) */
    int32_t sgn = side >= 0 ? 1 : -1, mag = side < 0 ? -side : side;
    mag = 190 + mag * 66 / 256;                             /* (straight on: towards you, a little shorter) */
    int32_t flut = 30 + pat.v[PR_TURB] + pat.v[PR_GUSTS] / 2;
    int32_t px = sx, py = sy;
    for (int32_t k = 1; k <= len; k++) {
        int32_t along = k * 256 / len;
        int32_t dx = sgn * k * mag / 256 * wn / 256;
        int32_t dy = k * (256 - wn) / 256;
        uint32_t ph = (uint32_t)(now * 3000000u) - (uint32_t)k * 160000000u;
        int32_t wig = sinq(ph) * flut / 100 * along / 256 * (wn + 60) / 256 / 6000;
        int32_t x = sx + dx - wig * (256 - wn) / 256, y = sy + dy + wig * wn / 256;
        cv_line(px, py, x, y, C_PORT);
        if (k < len - 6) cv_line(px, py + 1, x, y + 1, C_PORT);   /* (the tail: thinner) */
        if (k < len / 2) cv_line(px, py + 2, x, y + 2, C_PORT);
        px = x; py = y;
    }
}

/* --- HOME: the harp in the wind. Eight strings, each drawn as the standing wave it sings (as many loops as its
 * harmonic), as wide as it is loud; its harmonic under it. The telltale on the left */
static void draw_home_pic(uint32_t now)
{
    cv_begin(224, PIC_H, C_BG);
    cv_rect(38, 0, 1, PIC_H - 16, C_OFF);                   /* the stay */
    cv_rect(36, 4, 3, 2, C_OFF);
    draw_telltale(39, 5, 38, now);
    cv_text(0, PIC_H - 12, &UI_SMALL, wind_word(wind_pub), man_pub > 2000 ? C_INK : C_PORT, C_BG);
    int32_t top = 2, len = PIC_H - 18, x0 = 98, gap = 17;
    char b[4];
    for (uint32_t i = 0; i < NS; i++) {
        int32_t x = x0 + (int32_t)i * gap, h = str_lock_pub[i], lev = str_lev_pub[i];
        int32_t amp = clampi(lev * 7 / 9000, 0, 7);
        uint16_t c = blend(C_INK_DIM, C_STRING, clampi(lev / 40, 0, 256));
        int32_t hh = h ? h : 1;
        uint32_t sw_ph = (uint32_t)(now * 9000000u) + i * 600000000u;
        int32_t sway = sinq(sw_ph);
        int32_t prev = x;
        for (int32_t y = 0; y <= len; y++) {
            int32_t d = sinq((uint32_t)(y * hh) * (0x80000000u / (uint32_t)len)) * amp / 32768;
            int32_t xx = x + d * sway / 32768;
            if (y) cv_line(prev, top + y - 1, xx, top + y, c);
            prev = xx;
        }
        cv_rect(x - 1, top - 1, 3, 1, C_OFF);
        cv_rect(x - 1, top + len + 1, 3, 1, C_OFF);
        if (h) { put_num(b, h, 0); cv_text(x - text_w(&UI_SMALL, b) / 2, PIC_H - 12, &UI_SMALL, b, lev > 1500 ? C_STAR : C_STAR_DIM, C_BG); }
        else cv_text(x - 2, PIC_H - 12, &UI_SMALL, "-", C_INK_DIM, C_BG);
    }
    cv_blit(8, PIC_Y);
}

static void param_row(uint32_t knob, uint8_t id, uint16_t colour)
{
    char v[24];
    fmt_param(v, id);
    ui_row(knob, param_label(id), v, colour);
}

/* --- EDIT STRINGS: which harmonics the string can sing, and how readily: a bar for each of the first 16 (taller,
 * the longer it rings there), at its real place (STEEL and GLASS stretch them), BOTTLE only the odd ones */
static void draw_strings_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint8_t m = pat.v[PR_MAT] % MATERIALS;
    int32_t base = PIC_H - 4, W = (int32_t)UI_WIDTH, p = 45 * 256;   /* (a string at A2) */
    cv_rect(0, base, W, 1, C_RULE);
    int32_t ring = clampi(ring_of(pat.v[PR_SUSTAIN]) + mat_ring[m] * 16, 20000, 32700);
    int32_t kq = clampi(lpk_at(p + (int32_t)(20u + pat.v[PR_BRIGHT] * 60u / 100u) * 256 + mat_bright[m]), 9000, 65535) >> 1;
    int32_t c = mat_stiff[m];
    for (int32_t h = 1; h <= (int32_t)HMAX; h++) {
        if (m == M_BOTTLE && !(h & 1)) { cv_rect((h - 1) * (W - 6) / 15 + 1, base - 2, 3, 2, C_RULE); continue; }
        uint32_t ph = (uint32_t)h * 10712000u;              /* (2^32 x 110 / 44100: A2's harmonic h, a frame) */
        int32_t co = sinq(ph + 0x40000000u);                /* cos */
        int32_t a = 32768 - kq;                             /* |H|^2 = k^2 / (1 - 2 a cos w + a^2), a = 1 - k */
        int32_t den = 32768 - (int32_t)(((int64_t)2 * a * co) >> 15) + (int32_t)(((int64_t)a * a) >> 15);   /* (Q15) */
        uint32_t h2 = (uint32_t)kq * (uint32_t)kq / (uint32_t)(den > 1 ? den : 1);   /* (Q15) */
        int32_t mag = (int32_t)isqrt32((h2 > 65536u ? 65536u : h2) << 15);
        mag = clampi(mag, 0, 32767);                        /* |H| (Q15) */
        int32_t g = mul15(ring, mag), res = (32768 - ring) * 1024 / (32768 - g + 1);   /* (1024 at the top) */
        int32_t hgt = clampi(res * (PIC_H - 18) / 1024, 2, PIC_H - 18);
        int32_t stretch = c ? h * h * c / 60000 : 0;        /* (the stiffness: the upper ones a little sharp) */
        int32_t x = clampi((h - 1) * (W - 6) / 15 + stretch, 0, W - 4);
        cv_rect(x, base - hgt, 4, hgt, blend(C_STRING, C_STAR, h * 12));
    }
    cv_text(0, 0, &UI_SMALL, material_names[m], C_STRING, C_BG);
    static const char *const say_m[MATERIALS] = {"WARM, ROUND", "BRIGHT, A LITTLE STRETCHED", "CLEAR, STRETCHED", "HOLLOW: ODD ONES ONLY"};
    cv_text(W - text_w(&UI_SMALL, say_m[m]), 0, &UI_SMALL, say_m[m], C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- EDIT HARP: the ladder of harmonics, 1 to 16 (the allowed ones bright), and on it each string's whirls: where
 * the wind has them now (a dot), the harmonic the string holds (a ring) */
static void draw_harp_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH, y0 = 14;
    uint32_t mask = harm_mask[pat.v[PR_HARMS] % HARM_SETS];
    if (pat.v[PR_MAT] == M_BOTTLE) mask &= 0x0AAAAu;
    char b[4];
    for (int32_t h = 1; h <= (int32_t)HMAX; h++) {
        int32_t x = 4 + (h - 1) * (W - 9) / 15;
        uint8_t ok = (uint8_t)(mask >> h & 1u);
        cv_rect(x, y0 - 2, 1, PIC_H - y0, ok ? C_STAR_DIM : C_GRAPH);
        if (ok && (h <= 4 || h == 6 || h == 8 || h == 12 || h == 16)) {
            put_num(b, h, 0);
            cv_text(clampi(x - text_w(&UI_SMALL, b) / 2, 0, W - text_w(&UI_SMALL, b)), 0, &UI_SMALL, b, C_STAR, C_BG);
        }
    }
    for (uint32_t i = 0; i < NS; i++) {
        int32_t y = y0 + 4 + (int32_t)i * 6;
        int32_t hp = str_h_pub[i], hl = str_lock_pub[i];
        if (hl) cv_ring(4 + (hl - 1) * (W - 9) / 15, y, 3, C_STAR);
        if (hp >= 128) cv_disc(clampi(4 + (hp - 256) * (W - 9) / (15 * 256), 1, W - 2), y, 2, C_PORT);
    }
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_edit_rows(void)
{
    uint8_t base = sel ? PR_TUNING : PR_MAT;
    for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(base + k), sel ? (k ? C_STAR : C_STRING) : C_STRING);
}

/* --- ENV: SEL's gust: it rises (ATTACK), stays while SEL is held, falls (RELEASE); GUST how strong. And GLIDE: how a
 * new tuning slides in */
static void draw_env_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH, base = PIC_H - 6, top = 18;
    int32_t ga = 8 + pat.v[PR_ATK] * 50 / 100, gr = 8 + pat.v[PR_REL] * 70 / 100, hold = 50;
    int32_t peak = base - 4 - (base - top - 4) * pat.v[PR_GUST] / 100;
    cv_rect(0, base, W, 1, C_RULE);
    int32_t x0 = 4, prev = base;
    for (int32_t x = x0; x < W && x < x0 + ga + hold + gr; x++) {
        int32_t t = x - x0, y;
        if (t < ga) y = base - (base - peak) * t / ga;
        else if (t < ga + hold) y = peak;
        else y = peak + (base - peak) * (t - ga - hold) / gr;
        uint16_t c = t >= ga && t < ga + hold ? C_INK : C_PORT;
        if (x > x0) cv_line(x - 1, prev, x, y, c);
        prev = y;
    }
    cv_text(x0 + ga + 2, peak - 13 > 0 ? peak - 13 : 0, &UI_SMALL, "SEL HELD", C_OFF, C_BG);
    int32_t lv = man_pub * 40 / 32768;                       /* the gust now */
    cv_rect(W - 8, base - 40, 6, 40, C_GRAPH);
    cv_rect(W - 8, base - lv, 6, lv, C_PORT);
    cv_text(0, 0, &UI_SMALL, "A GUST OF YOUR OWN", C_PORT, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- FX: the space (an arch, wider for a bigger SPACE, filled by REVERB) and the echo's repeats */
static void draw_fx_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t base = PIC_H - 4, W = (int32_t)UI_WIDTH;
    int32_t r = 14 + pat.v[PR_SPACE] * 28 / 100, cx = 50;
    uint16_t c = blend(C_GRAPH, C_STRING, 60 + pat.v[PR_REVERB] * 196 / 100);
    for (int32_t dx = -r; dx <= r; dx++) {
        int32_t hgt = (int32_t)isqrt32((uint32_t)(r * r - dx * dx));
        cv_rect(cx + dx, base - hgt, 1, 2, c);
    }
    cv_rect(0, base, W, 1, C_RULE);
    int32_t step = 10 + pat.v[PR_ECHO_TIME] * 5, x = 108, h = 26;
    cv_rect(x, base - h, 5, h, C_INK);
    x += step;
    h = 4 + 22 * pat.v[PR_ECHO] / 100;
    int32_t fb = 6000 + pat.v[PR_ECHO] * 180;
    for (uint32_t k = 0; k < 12u && x < W - 5 && h > 1 && pat.v[PR_ECHO]; k++) {
        cv_rect(x, base - h, 5, h, C_STRING);
        x += step;
        h = h * fb >> 15;
    }
    cv_text(0, 0, &UI_SMALL, "SPACE", C_OFF, C_BG);
    cv_text(108, 0, &UI_SMALL, "ECHO", C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- LFO: its shape, a dot where it is */
static int32_t lfo_shape_at(uint32_t ph, uint8_t shape)
{
    switch (shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM: { uint32_t s = (ph >> 29) * 2654435761u; return (int32_t)(s >> 16) - 32768; }
    default: return sinq(ph);
    }
}
static void draw_lfo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint8_t shape = pat.v[PR_LFO_SHAPE];
    int32_t mid = PIC_H / 2, depth = pat.v[PR_LFO_ON] ? pat.v[PR_LFO_DEPTH] : 0, prev = mid, amp = depth ? 4 + depth * 24 / 100 : 14;
    uint16_t c = depth ? C_INK : C_INK_DIM;
    for (uint32_t x = 0; x < UI_WIDTH; x++) {
        int32_t y = mid - lfo_shape_at(x * (0xFFFFFFFFu / UI_WIDTH), shape) * amp / 32768;
        if (x) cv_line((int32_t)x - 1, prev, (int32_t)x, y, c);
        prev = y;
    }
    uint32_t ph = lfo_ph_pub;
    int32_t x = (int32_t)((ph >> 16) * UI_WIDTH >> 16);
    cv_disc(x, mid - lfo_shape_at(ph, shape) * amp / 32768, 3, C_PORT);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ARP: the eight strings, the one the puff is on lit, its harmonic */
static void draw_arp_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (!pat.v[PR_ARP_ON]) cv_text(0, 0, &UI_SMALL, "ARP: START THE PUFFS", C_PORT, C_BG);
    else cv_text(0, 0, &UI_SMALL, "PUFFS, STRING BY STRING", C_OFF, C_BG);
    int32_t W = (int32_t)UI_WIDTH, gap = W / (int32_t)NS;
    char b[4];
    for (uint32_t i = 0; i < NS; i++) {
        int32_t x = (int32_t)i * gap + gap / 2;
        uint8_t cur = pat.v[PR_ARP_ON] && (arp_step_pub == (int32_t)i || arp_step_pub == (int32_t)NS);
        cv_rect(x, 16, cur ? 3 : 1, PIC_H - 30, cur ? C_INK : C_INK_DIM);
        if (cur) cv_disc(x + 1, 22, 3, C_PORT);
        if (str_lock_pub[i]) { put_num(b, str_lock_pub[i], 0); cv_text(x - text_w(&UI_SMALL, b) / 2 + 1, PIC_H - 12, &UI_SMALL, b, cur ? C_STAR : C_STAR_DIM, C_BG); }
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- SEQ: the steps on top, the motion lanes under them */
static uint16_t lane_colour(uint8_t id)
{
    if (id <= PR_DIR || id == PR_GUST) return C_PORT;
    if (id >= PR_TUNING && id <= PR_LOCK) return C_STAR;
    if (id >= PR_MAT && id <= PR_BREATH) return C_STRING;
    return C_INK;
}
static void draw_seq_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t ntop = 0, nh = 30;
    if (!seq.n) {
        cv_text(0, 2, &UI_SMALL, rec_on ? "PLAY TUNINGS, ONE BY ONE" : "TUNINGS: REC, THEN KEYS", rec_on ? C_PORT : C_OFF, C_BG);
        if (!lanes_used()) cv_text(0, 16, &UI_SMALL, "WEATHER: PLAY, REC, TURN KNOBS", C_OFF, C_BG);
    } else {
        int32_t lo = 127, hi = 0;
        for (uint32_t i = 0; i < seq.n; i++) if (seq.note[i]) { if (seq.note[i] < lo) lo = seq.note[i]; if (seq.note[i] > hi) hi = seq.note[i]; }
        uint32_t shown = (seq.n + 7u) & ~7u;
        int32_t cw = (int32_t)UI_WIDTH / (int32_t)shown;
        for (uint32_t i = 0; i < shown; i++) {
            int32_t x = (int32_t)i * cw;
            uint8_t cur = seq_step_pub == (int32_t)i;
            if (i >= seq.n) { cv_rect(x + 1, ntop + nh - 2, cw - 2, 1, C_RULE); continue; }
            if (!seq.note[i]) { cv_rect(x + 1, ntop + nh - 2, cw - 2, 2, cur ? C_INK : C_OFF); continue; }
            int32_t y = ntop + nh - 7 - (seq.note[i] - lo) * (nh - 10) / (hi - lo ? hi - lo : 1);
            cv_rect(x + 1, y, cw - 2, 4, cur ? C_INK : C_STRING);
        }
    }
    int32_t ly = 34, lh = 28, W = (int32_t)UI_WIDTH;
    cv_rect(0, ly - 2, W, 1, C_RULE);
    for (uint32_t i = 0; i < LANES; i++) {
        if (lane[i].id == 0xFF) continue;
        const pdef_t *d = &pdef[lane[i].id];
        int32_t span = d->hi - d->lo ? d->hi - d->lo : 1, prev = 0;
        uint16_t c = lane[i].suspended ? C_INK_DIM : lane_colour(lane[i].id);
        for (int32_t x = 0; x < W; x++) {
            uint32_t k = (uint32_t)x * PTS / (uint32_t)W;
            int32_t y = ly + lh - 1 - (lane[i].pt[k] - d->lo) * (lh - 2) / span;
            if (x) cv_line(x - 1, prev, x, y, c);
            prev = y;
        }
    }
    int32_t pos = motion_pos();
    if (pos >= 0 && lanes_used()) cv_rect(pos * W / (int32_t)(PTS * 256u), ly, 1, lh, C_INK);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_seq_rows(void)
{
    char v[16];
    ui_row(0, "RATE", seq_rate_names[seqset.rate % 3u], C_PORT);
    fmt(v, seqset.gate, "%");
    ui_row(1, "GATE", v, C_PORT);
    fmt(v, seq.n, seq.n == 1u ? " STEP" : " STEPS");
    ui_row(2, "LENGTH", seq.n ? v : "2 BARS", C_PORT);
    ui_row(3, "MOTION", motion_names[seqset.motion % MOTION_SPEEDS], lanes_used() ? C_PORT : C_OFF);
}

/* --- GLO: the key, its scale on a keyboard (dimmed when the scale is off: every key tunes as it is) */
static void draw_glo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t x = cv_text(0, 0, &UI_LARGE, pc_names[set.key % 12u], C_PORT, C_BG);
    cv_text(x + 8, 4, &UI_SMALL, set.snap ? scales[scale_now.scale].name : "SCALE OFF: KEYS AS THEY ARE", set.snap ? C_INK : C_OFF, C_BG);
    static const uint8_t white[7] = {0, 2, 4, 5, 7, 9, 11}, black[5] = {1, 3, 6, 8, 10};
    static const uint8_t black_at[5] = {1, 2, 4, 5, 6};
    int32_t ww = 14, y = 26, kh = 34;
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 7u; i++) {
            int32_t kx = (int32_t)(o * 7u + i) * (ww + 1);
            uint8_t in = !set.snap || scale_contains(white[i]), root = white[i] == set.key % 12u;
            cv_rect(kx, y, ww, kh, root ? C_PORT : in ? C_INK : C_INK_DIM);
        }
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 5u; i++) {
            int32_t kx = (int32_t)(o * 7u + black_at[i]) * (ww + 1) - 5;
            uint8_t in = !set.snap || scale_contains(black[i]), root = black[i] == set.key % 12u;
            cv_rect(kx, y, 9, 20, C_BG);
            cv_rect(kx + 1, y, 7, 19, root ? C_PORT : in ? C_STRING : C_GRAPH);
        }
    if (set.pure) cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, "PURE"), 13, &UI_SMALL, "PURE", C_STAR, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_glo_rows(void)
{
    char v[24];
    if (glo_page2) {
        fmt(v, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
        ui_row(0, "TEMPO", v, C_INK);
        put_str(put_num(v, set.concert, 1), " CENTS");
        ui_row(1, "CONCERT", set.concert ? v : "A = 440", set.concert ? C_PORT : C_INK);
        if (set.ch) fmt(v, set.ch, "");
        ui_row(2, "MIDI CH", set.ch ? v : "OMNI", C_INK);
        ui_row(3, "SYNC", set.sync_int ? "INTERNAL" : "AUTO", C_INK);
        return;
    }
    ui_row(0, "KEY", pc_names[set.key % 12u], C_PORT);
    const char *sn = scales[scale_now.scale].name;
    uint32_t len = 0;
    while (sn[len]) len++;
    ui_row(1, len > 12u ? "" : "SCALE", sn, set.snap ? C_INK : C_INK_DIM);
    ui_row(2, "SCALE", set.snap ? "ON" : "OFF", set.snap ? C_PORT : C_OFF);
    ui_row(3, "PURE", set.pure ? "ON" : "OFF", set.pure ? C_STAR : C_OFF);
}

/* ------------------------------------------------------------------------------------- knobs and keys */
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi)
{
    v += d;
    return v < lo ? lo : v > hi ? hi : v;
}

static void param_turn(uint8_t id, int32_t d)   /* a knob on a setting of the sound: the motion lanes hear it */
{
    if (!d || id >= NPARAM) return;
    uint8_t before = pat.v[id];
    pat.v[id] = (uint8_t)step_clamp(before, d * pdef[id].step, pdef[id].lo, pdef[id].hi);
    if (id == PR_LFO_DEPTH && d > 0) pat.v[PR_LFO_ON] = 1;
    motion_touch(id, before);
}

static int8_t knob_param(uint8_t page, uint32_t k)   /* the setting a knob turns on a page (-1: not a sound's) */
{
    switch (page) {
    case P_HOME: return (int8_t)(PR_WIND + k);
    case P_FX: return (int8_t)(PR_SPACE + k);
    case P_EDIT: return (int8_t)((sel ? PR_TUNING : PR_MAT) + k);
    case P_ENV: return (int8_t)(PR_ATK + k);
    case P_LFO: return (int8_t)(PR_LFO_TGT + k);
    case P_ARP: return (int8_t)(PR_ARP_PAT + k);
    default: return -1;
    }
}

static void edit_page(uint8_t page, const int32_t s[4])
{
    for (uint32_t k = 0; k < 4u; k++) {
        if (!s[k]) continue;
        int8_t id = knob_param(page, k);
        if (id >= 0) { param_turn((uint8_t)id, s[k]); continue; }
        if (page == P_SEQ) {
            if (k == 0) seqset.rate = (uint8_t)step_clamp(seqset.rate, s[k], 0, 2);
            if (k == 1) seqset.gate = (uint8_t)step_clamp(seqset.gate, s[k] * 5, 5, 100);
            if (k == 2 && seq.n) seq.n = (uint8_t)step_clamp(seq.n, s[k], 1, SEQ_MAX);
            if (k == 3) seqset.motion = (uint8_t)step_clamp(seqset.motion, s[k], 0, MOTION_SPEEDS - 1);
        } else if (glo_page2) {
            if (k == 0) { set.tempo = (uint8_t)step_clamp(set.tempo, s[k], 40, 240); clk_tempo = set.tempo; }
            if (k == 1) set.concert = (int8_t)step_clamp(set.concert, s[k], -50, 50);
            if (k == 2) { set.ch = (uint8_t)step_clamp(set.ch, s[k], 0, 16); midi_ch = set.ch; }
            if (k == 3) { set.sync_int = s[k] > 0; clock_set_sync(set.sync_int); }
        } else {
            if (k == 0) set.key = (uint8_t)((set.key + 120 + s[k]) % 12);
            if (k == 1) set.scale = (uint8_t)(((int32_t)set.scale + (int32_t)SCALE_COUNT * 4 + s[k]) % (int32_t)SCALE_COUNT);
            if (k == 2) set.snap = s[k] > 0;
            if (k == 3) set.pure = s[k] > 0;
            scale_apply();
        }
    }
}

static uint8_t button_page(uint32_t button)
{
    switch (button) {
    case BTN_HOME: return P_HOME;
    case BTN_FX: return P_FX;
    case BTN_EDIT: return P_EDIT;
    case BTN_ENV: return P_ENV;
    case BTN_LFO: return P_LFO;
    case BTN_ARP: return P_ARP;
    case BTN_SEQ: return P_SEQ;
    case BTN_GLO: return P_GLO;
    default: return 0xFF;
    }
}

static const char *page_title(uint8_t page, char *b)
{
    switch (page) {
    case P_HOME: return "TELLTALE";
    case P_FX: return "SPACE";
    case P_EDIT: put_str(put_str(b, "EDIT  "), part_names[sel % 2u]); return b;
    case P_ENV: return "ENV  GUST";
    case P_LFO: return pat.v[PR_LFO_ON] ? "LFO  ON" : "LFO  OFF";
    case P_ARP: return pat.v[PR_ARP_ON] ? "ARP  ON" : "ARP  OFF";
    case P_SEQ: return rec_on ? "SEQ  REC" : clk_run ? "SEQ  >" : "SEQ";
    default: return glo_page2 ? "GLO  2" : "GLO";
    }
}

static uint16_t title_colour(uint8_t page)
{
    switch (page) {
    case P_HOME: return C_PORT;
    case P_EDIT: return sel ? C_STAR : C_STRING;
    case P_ENV: return C_PORT;
    case P_SEQ: return rec_on ? C_RED : C_INK;
    default: return C_INK;
    }
}

static void draw_footer(uint8_t page)
{
    switch (page) {
    case P_HOME: ui_footer("HOLD SEL: A GUST   KEYS: TUNE", C_OFF); break;
    case P_FX: ui_footer("SPACE: A ROOM TO A VALLEY", C_OFF); break;
    case P_EDIT: ui_footer("EDIT: STRINGS  HARP", C_OFF); break;
    case P_ENV: ui_footer("HOLD SEL: BLOW", C_PORT); break;
    case P_LFO: ui_footer("LFO: ON / OFF", C_OFF); break;
    case P_ARP: ui_footer(pat.v[PR_ARP_ON] ? "ARP: OFF" : "ARP: ON", C_OFF); break;
    case P_SEQ:
        ui_footer(rec_on ? (clk_run ? "TURN KNOBS: MOTION" : "REC: DONE   SEL: A REST") :
                  seq.n || lanes_used() ? "PLAY, THEN REC: KNOBS" : "REC: RECORD TUNINGS", rec_on ? C_RED : C_OFF);
        break;
    default: ui_footer(glo_page2 ? "GLO: KEY AND SCALE" : "GLO: TEMPO, CONCERT, MIDI", C_OFF); break;
    }
}

#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
static uint32_t page_state(uint8_t page, uint32_t now)
{
    uint32_t h = 2166136261u;
    MIX(sel); MIX(set.key); MIX(set.scale); MIX(set.snap); MIX(set.pure); MIX(set.concert); MIX(set.octave);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    switch (page) {
    case P_HOME: MIX(now / 60u); break;         /* (the strings and the telltale move: about 16 pictures a second) */
    case P_EDIT:
        if (sel) for (uint32_t i = 0; i < NS; i++) { MIX(str_h_pub[i] >> 4); MIX(str_lock_pub[i]); }
        break;
    case P_ENV: MIX(man_pub >> 10); break;
    case P_LFO: MIX(lfo_ph_pub >> 25); break;
    case P_ARP: MIX(arp_step_pub); for (uint32_t i = 0; i < NS; i++) MIX(str_lock_pub[i]); break;
    case P_SEQ:
        MIX(seq.n); MIX(seq_step_pub); MIX(rec_on); for (uint32_t i = 0; i < seq.n; i++) MIX(seq.note[i]);
        MIX(motion_pos() >> 8);
        for (uint32_t i = 0; i < LANES; i++) { MIX(lane[i].id); MIX(lane[i].suspended); if (lane[i].id != 0xFF) for (uint32_t k = 0; k < PTS; k++) MIX(lane[i].pt[k]); }
        break;
    default: break;
    }
    return h;
}

static uint32_t row_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(glo_page2); MIX(sel); MIX(set.key); MIX(set.concert);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    if (page == P_SEQ) { MIX(seqset.rate); MIX(seqset.gate); MIX(seq.n); MIX(seqset.motion); MIX(lanes_used()); }
    if (page == P_GLO) { MIX(set.scale); MIX(set.snap); MIX(set.pure); MIX(set.tempo); MIX(set.ch); MIX(set.sync_int); MIX(bpm_now()); MIX(clk_ext()); }
    return h;
}
#undef MIX

static void draw_page(uint8_t page, uint8_t whole, uint32_t now)
{
    switch (page) {
    case P_HOME: draw_home_pic(now); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_WIND + k), C_PORT); break;
    case P_FX: draw_fx_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_SPACE + k), C_STRING); break;
    case P_EDIT: if (sel) draw_harp_pic(); else draw_strings_pic(); if (whole) draw_edit_rows(); break;
    case P_ENV: draw_env_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_ATK + k), k < 3u ? C_PORT : C_STRING); break;
    case P_LFO: draw_lfo_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_LFO_TGT + k), C_INK); break;
    case P_ARP: draw_arp_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_ARP_PAT + k), C_PORT); break;
    case P_SEQ: draw_seq_pic(); if (whole) draw_seq_rows(); break;
    default: draw_glo_pic(); if (whole) draw_glo_rows(); break;
    }
}

static uint32_t idle_ok;
static void app_idle(void) { if (idle_ok) midi_poll(1); }

/* ----------------------------------------------------------------------------------------------- the loop */
#define NBTN 18u
static void app_main(void)
{
    uint32_t held_since[NBTN] = {0};
    uint32_t long_done = 0, was_on_page = 0;
    uint8_t page = P_HOME, drawn_page = 0xFF;
    uint32_t prev_keys = 0, drawn_state = 0, drawn_rows = 0, drawn_footer = ~0u, title_state = ~0u, drawn_line = ~0u;
    static char msg[48];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif

    if (settings_load(&set, sizeof set) || set.ver != SET_VER) {
        set.ver = SET_VER; set.ch = 0; set.sync_int = 0; set.tempo = 90; set.key = 2; set.scale = 1;
        set.snap = 1; set.pure = 1; set.octave = 0; set.concert = 0;
    }
    if (set.ch > 16u) set.ch = 0;
    if (set.tempo < 40u || set.tempo > 240u) set.tempo = 90;
    if (set.key > 11u) set.key = 0;
    if (set.scale >= SCALE_COUNT) set.scale = 1;
    if (set.octave < -2 || set.octave > 2) set.octave = 0;
    if (set.concert < -50 || set.concert > 50) set.concert = 0;
    set.sync_int &= 1u;
    set.snap &= 1u;
    set.pure &= 1u;
    midi_ch = set.ch;
    clk_tempo = set.tempo;
    clock_set_sync(set.sync_int);
    scale_apply();
    tune_root = (uint8_t)(60 + set.key);
    chord[0] = tune_root;
    chord_n = 1;
    presets_init();
    preset_load(0);
    sound_publish();

    draw_boot_logo();
    uint32_t boot_started = fm1_ms;
    for (;;) {
        if (mirror_poll()) drawn_page = 0xFF;
        if (backup_poll()) { platform_poll(); continue; }
        platform_poll();
        clock_poll();
        uint32_t now = fm1_ms, rel;
        uint32_t b = fm1_input_edges(&rel);
        uint32_t held_b = fm1_in.buttons;

        /* ---- buttons: pages on press; holds; taps on release. SEL: a gust while it is held */
        for (uint32_t i = 0; i < NBTN; i++) {
            uint32_t bit = 1u << i;
            if (b & bit) {
                held_since[i] = now;
                long_done &= ~bit;
                uint8_t to = button_page(i);
                if (to != 0xFF) {
                    if (page == to) was_on_page |= bit; else was_on_page &= ~bit;
                    page = to;
                }
                if (i == BTN_OCT_DOWN || i == BTN_OCT_UP) {
                    set.octave = (int8_t)step_clamp(set.octave, i == BTN_OCT_UP ? 1 : -1, -2, 2);
                    char *p = put_str(msg, "OCTAVE ");
                    if (set.octave) put_num(p, set.octave, 1); else put_str(p, "0");
                    say(msg);
                }
                if (i == BTN_SEL) {
                    if (rec_on && !clk_run) { seq_record(0); say("A REST"); }
                    else { sel_down = 1; gust_set(1); }
                }
            }
            if ((held_b & bit) && !(long_done & bit) && now - held_since[i] >= LONG_MS && !(b & bit)) {
                if (i == BTN_SEQ && page == P_SEQ) { long_done |= bit; seq.n = 0; say("SEQ CLEARED"); }
                if (i == BTN_REC) { long_done |= bit; motion_clear(); say("MOTION CLEARED"); }
            }
            if (i == BTN_SEL && sel_down && !(held_b & bit)) { sel_down = 0; gust_set(0); }
            if ((rel & bit) && !(long_done & bit)) {
                if (i == BTN_EDIT && (was_on_page & bit)) sel = (uint8_t)((sel + 1u) % 2u);
                if (i == BTN_GLO && (was_on_page & bit)) glo_page2 = !glo_page2;
                if (i == BTN_LFO && (was_on_page & bit)) { pat.v[PR_LFO_ON] = !pat.v[PR_LFO_ON]; say(pat.v[PR_LFO_ON] ? "LFO ON" : "LFO OFF"); }
                if (i == BTN_ARP && (was_on_page & bit)) {
                    pat.v[PR_ARP_ON] = !pat.v[PR_ARP_ON];
                    say(pat.v[PR_ARP_ON] ? "ARP ON: PUFFS" : "ARP OFF");
                }
                if (i == BTN_PLAY) clock_toggle();
                if (i == BTN_REC) {
                    rec_on = !rec_on;
                    rec_fresh = rec_on && !clk_run;
                    if (rec_on) page = P_SEQ;
                    say(rec_on ? (clk_run ? "REC: TURN KNOBS, PLAY KEYS" : "REC: PLAY THE TUNINGS") : "RECORDED");
                }
            }
        }
        if (b & (1u << BTN_SAVE)) {             /* SAVE: the sound into a USER slot, and the settings */
            uint8_t slot = preset >= FACTORY ? preset : last_user;
            store.user[slot - FACTORY] = pat;
            store.magic = PRESET_MAGIC;
            int ok = blob_save(PRESET_BLOB, &store, sizeof store) >= 0;
            settings_save(&set, sizeof set);
            preset = last_user = slot;
            char *p = put_str(msg, ok ? "SAVED TO " : "COULD NOT SAVE ");
            preset_name(slot, p);
            say(msg);
        }

        /* ---- encoders: SELECT the EDIT page; ALGORITHM the material; PRESETS a sound */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) {
            sel = (uint8_t)step_clamp(sel, e, 0, 1);
            page = P_EDIT;
            say(part_names[sel]);
        }
        e = fm1_enc_take(ENC_ALGORITHM);
        if (e) {
            param_turn(PR_MAT, e);
            put_str(put_str(msg, "MATERIAL: "), material_names[pat.v[PR_MAT] % MATERIALS]);
            say(msg);
        }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) {
            preset_load((uint8_t)step_clamp(preset, e, 0, FACTORY + USERS - 1));
            preset_name(preset, msg);
            say(msg);
        }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys: each tunes the harp */
        uint32_t keys = fm1_in.notes, down = keys & ~prev_keys, up = prev_keys & ~keys;
        prev_keys = keys;
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t note = lowest_note() + (int32_t)k;
            if (up >> k & 1u) play(0, (uint8_t)note);
            if (down >> k & 1u) play(1, (uint8_t)note);
        }
        int32_t sq = seq_tune_req;              /* a SEQ step: the harp to its note */
        if (sq >= 0) { seq_tune_req = -1; if (!keys_down) tune_to((uint8_t)sq, 0); }

        midi_poll(0);
        motion_poll(now);
        sound_publish();
        if (message && now - message_at > 1500u) message = 0;

        /* ---- LEDs: the keys held lit; the notes the harp is tuned to glow */
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t n = lowest_note() + (int32_t)k, pc = (n + 1200) % 12;
            uint8_t tuned = 0;
            for (uint32_t i = 0; i < NS; i++) if ((((str_target[i] + 128) >> 8) + 1200) % 12 == pc) tuned = 1;
            fm1_led_key(KEY_LED(k), keys >> k & 1u);
            fm1_led_key_glow(KEY_LED(k), tuned);
        }
        static uint32_t beat_seen, beat_t;
        if (clk_ui_beat != beat_seen) { beat_seen = clk_ui_beat; beat_t = now; }
        fm1_led_key(BTN_FX, page == P_FX);
        fm1_led_key_glow(BTN_FX, pat.v[PR_REVERB] || pat.v[PR_ECHO]);
        fm1_led_key(BTN_SEL, man_pub > 1000);
        fm1_led_key(BTN_OCT_UP, set.octave > 0);
        fm1_led_key(BTN_OCT_DOWN, set.octave < 0);
        fm1_led_key(BTN_PLAY, clk_run && now - beat_t > 90u);
        fm1_led_key(BTN_REC, rec_on && (now / 300u) % 2u == 0);
        fm1_led_key_glow(BTN_REC, lanes_used() != 0);
        fm1_led_key(BTN_HOME, page == P_HOME || lim_pub < 26000);
        fm1_led_key(BTN_SEQ, page == P_SEQ);
        fm1_led_key_glow(BTN_SEQ, seq.n != 0);
        fm1_led_key(BTN_EDIT, page == P_EDIT);
        fm1_led_key(BTN_ENV, page == P_ENV);
        fm1_led_key(BTN_LFO, page == P_LFO);
        fm1_led_key_glow(BTN_LFO, pat.v[PR_LFO_ON] && pat.v[PR_LFO_DEPTH]);
        fm1_led_key(BTN_ARP, page == P_ARP);
        fm1_led_key_glow(BTN_ARP, pat.v[PR_ARP_ON]);
        fm1_led_key(BTN_GLO, page == P_GLO);
        fm1_led_key(BTN_SAVE, message && message == msg && now - message_at < 1500u && preset >= FACTORY);

        /* ---- the screen */
        page_now = page;
        if (drawn_page == 0xFF && now - boot_started < BOOT_LOGO_MS && !b && !keys) continue;
        idle_ok = 1;
        uint8_t whole = page != drawn_page;
        if (whole) {
            lcd_fill(0, 0, 240, 240, C_BG);
            ui_divider(40, C_RULE);
            ui_divider(211, C_RULE);
            drawn_page = page;
            drawn_footer = drawn_line = title_state = ~0u;
#if !BOARD_SMK37
            battery_drawn = UINT8_MAX - 1u;
#endif
        }
        char tb[32];
        const char *title = page_title(page, tb);
        uint32_t ts = 2166136261u;
        for (const char *c = title; *c; c++) ts = (ts ^ (uint8_t)*c) * 16777619u;
        ts ^= (uint32_t)page << 24 ^ (uint32_t)title_colour(page) * 31u;
        if (ts != title_state) {
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 8u, &UI_LARGE, title, title_colour(page), 0);
            title_state = ts;
        }
        uint32_t ls = (uint32_t)(out_lev_pub >> 9) ^ (uint32_t)preset << 12 ^ (uint32_t)tune_root << 17 ^
                      (uint32_t)(wind_pub >> 11) << 5 ^ (uint32_t)gust_held << 24 ^ (uint32_t)(lim_pub < 30000) << 22 ^
                      (uint32_t)set.key << 25 ^ (uint32_t)page << 29;
        if (ls != drawn_line) { draw_sound_line(); drawn_line = ls; }
        uint32_t ps = page_state(page, now), rs = row_state(page);
        if (whole || ps != drawn_state || rs != drawn_rows) {
            draw_page(page, whole || rs != drawn_rows, now);
            drawn_state = ps;
            drawn_rows = rs;
        }
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)page << 3 ^ (uint32_t)pat.v[PR_ARP_ON] << 9 ^
                      (uint32_t)rec_on << 10 ^ (uint32_t)sel << 11 ^ (uint32_t)glo_page2 << 13 ^
                      (uint32_t)clk_run << 15 ^ (uint32_t)(seq.n != 0) << 16 ^ lanes_used() << 17;
        if (fs != drawn_footer) {
            if (message) ui_footer(message, C_INK); else draw_footer(page);
            drawn_footer = fs;
        }
#if !BOARD_SMK37
        uint8_t battery_level = read_battery_level(now);
        if (battery_drawn != battery_level) { draw_battery(battery_level); battery_drawn = battery_level; }
#endif
        idle_ok = 0;
    }
}
