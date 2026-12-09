/* SPDX-License-Identifier: GPL-3.0-only */
/* TELLTALE's sound: an Aeolian harp. Everything here runs in the audio interrupt (or is set up for it by the main loop).
 *
 *   THE STRINGS   eight, each a waveguide (a delay line one period long, a loss filter, for STEEL and GLASS a little
 *                 stiffness): a string that rings by itself. Nothing plucks it: the wind drives it, all the time.
 *   THE WIND      blows across the strings. Behind a string the air sheds little whirls, left, right, left, right:
 *                 the vortex street. Their rate rises with the wind and falls with the string's thickness. When it
 *                 comes near one of the string's harmonics, the string catches it and sings that harmonic. So the wind
 *                 does not choose notes: it chooses harmonics, and every string (each its own GAUGE) a different one.
 *                 Here the whirls are a tone at the shedding rate, its rate wandering a little (they are never
 *                 quite regular), fed into the string.
 *   LOCK          how strongly a string holds on to its harmonic: 0, the whirls drift through the harmonics (breath,
 *                 whistles, a string speaking only as the wind passes its harmonic); 100, it snaps to the nearest one
 *                 and stays there until the wind has clearly moved on (a real harp's lock-in).
 *   THE WEATHER   WIND (the mean), GUSTS (slow swells and lulls, at random), TURBULENCE (fast flutter, string to
 *                 string), DIRECTION (which side of the harp takes the wind). SEL blows a gust of your own.
 *   THE ARP       puffs of wind, string by string, each locked on a harmonic.
 *   THE SPACE     a reverb and a tempo echo, in parallel after the strings. THE LIMITER last.
 *
 * Every number is an integer (no FPU): pitches in 1/256 semitone (Q8), levels Q15 (32768 = 1.0). The strings hold Q17
 * (Q15 x 4: room for a string ringing up), worked in 32 bits. The control rate is a block of 16 frames; the strings run at 44.1 kHz. */
#include "telltale_tables.h"

#define SUB 16u
#define Q15 32767
#define NS 8u                                   /* the strings */
#define SL 2048u                                /* a string's line: down to 21.5 Hz */
#define ECHO_N 65536u                           /* 1.49 s */
#define HMAX 16u                                /* the harmonics a string can sing */

#ifdef DINGHY_HOST
#define POOL
#else
#define POOL __attribute__((section(".pool")))
#endif

static inline int32_t sinq(uint32_t ph)         /* 2^32 a cycle -> -32767..32767 */
{
    uint32_t i = ph >> 22, f = (ph >> 6) & 0xFFFFu;
    int32_t a = sine1k[i], b = sine1k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 16);
}
static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static inline int32_t softq(int32_t v)          /* tanh-like, Q15 in (+-4.0 = +-131072) -> Q15 out (+-32767) */
{
    v = clampi(v, -131072, 131071) + 131072;
    uint32_t i = (uint32_t)v >> 8, f = (uint32_t)v & 255u;
    int32_t a = soft_tab[i], b = soft_tab[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 8);
}
static uint32_t rnd_next(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 16; }   /* 0..65535 */

static uint32_t pitch_inc(int32_t p)            /* a pitch (Q8 semitones) -> the phase step a 44.1 kHz frame */
{
    p = clampi(p, 0, 135 * 256);
    uint32_t oct = (uint32_t)p / 3072u, r = (uint32_t)p - oct * 3072u, i = r >> 2, f = r & 3u;
    uint32_t a = exp2_q30[i], ratio = a + (((exp2_q30[i + 1u] - a) * f) >> 2);
    return (uint32_t)(((uint64_t)INC_NOTE0 * ratio) >> 30) << oct;
}
static uint32_t pitch_hz_q8(int32_t p)          /* a pitch -> Hz (Q8) */
{
    p = clampi(p, 0, 127 * 256 + 255);
    uint32_t n = (uint32_t)p >> 8, f = (uint32_t)p & 255u;
    return (uint32_t)(((uint64_t)hz_q8[n] * exp2_q30[f >> 2]) >> 30);
}
static int32_t lpk_at(int32_t p)                /* a cutoff (Q8 pitch) -> a one-pole low-pass's coefficient (Q16) */
{
    p = clampi(p, 0, 136 * 256 - 1);
    uint32_t i = (uint32_t)p >> 6, f = (uint32_t)p & 63u;
    int32_t a = (int32_t)lp_k[i], b = (int32_t)lp_k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 6);
}

/* ============================================================================ the main loop's settings (published) */
enum { M_GUT, M_STEEL, M_GLASS, M_BOTTLE, MATERIALS };
static const char *const material_names[MATERIALS] = {"GUT", "STEEL", "GLASS", "BOTTLE"};
/* each material: its stiffness (an allpass in the loop, Q15), how its brightness sits, how steady its whirls are
 * (how far their rate wanders, Q15: lower is steadier), how long it rings (added to SUSTAIN) */
static const int16_t mat_stiff[MATERIALS] = {0, 7000, 17000, 0};
static const int16_t mat_bright[MATERIALS] = {0, 9 * 256, 14 * 256, -6 * 256};
static const int16_t mat_q[MATERIALS] = {14000, 9000, 6000, 22000};
static const int16_t mat_ring[MATERIALS] = {0, 6, 10, -8};

enum { H_ALL, H_PURE, H_OPEN, H_ODD, H_LOW, HARM_SETS };
static const char *const harm_names[HARM_SETS] = {"ALL", "PURE", "OPEN", "ODD", "LOW"};
static const uint32_t harm_mask[HARM_SETS] = {   /* bit h: harmonic h may sound (1..16) */
    0x1FFFEu,
    0x1FFFEu & ~((1u << 7) | (1u << 11) | (1u << 13) | (1u << 14)),   /* no 7th, 11th, 13th, 14th: no "blue" notes */
    (1u << 1) | (1u << 2) | (1u << 3) | (1u << 4) | (1u << 6) | (1u << 8) | (1u << 12) | (1u << 16),   /* octaves, fifths */
    0x0AAAAu,                                   /* 1 3 5 7 9 11 13 15: a clarinet's, a bottle's */
    0x001FEu,                                   /* 1 .. 8 */
};

enum { LT_WIND, LT_DIRECTION, LT_TENSION, LT_BRIGHT, LT_LOCK, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"WIND", "DIRECTION", "TENSION", "BRIGHT", "LOCK"};
enum { LS_SINE, LS_TRIANGLE, LS_SQUARE, LS_RANDOM, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "SQUARE", "RANDOM"};

static volatile int32_t str_target[NS];         /* each string's pitch (Q8), the main loop's: the TUNING of the keys */
static volatile uint32_t material = M_GUT;
static volatile int32_t ring_q15 = 32440;       /* the loop's gain: how long a string rings */
static volatile int32_t bright_q8 = 60 * 256;   /* the loss filter's cutoff, above the string's own pitch (Q8 pitch) */
static volatile int32_t breath_q15 = 4000;      /* the whirls themselves, heard */
static volatile int32_t gauge_q15 = 16000;      /* how different the strings' thicknesses are */
static volatile uint32_t harm_set = H_ALL;
static volatile int32_t lock_q15 = 20000;
static volatile int32_t wind_q15 = 14000, gusts_q15 = 12000, turb_q15 = 6000, dir_q15 = 16384;
static volatile int32_t gust_atk = 40, gust_rel = 12, gust_amt_q15 = 16000;   /* SEL's gust */
static volatile int32_t glide_step = 40;        /* the pegs: Q8 pitch a block */
static volatile uint32_t gust_held;             /* SEL is down */
static volatile uint32_t lfo_inc, lfo_on_now;
static volatile int32_t lfo_depth_q15, lfo_target, lfo_shape;
static volatile int32_t rev_size_q15 = 16000, rev_mix_q15 = 9000;
static volatile int32_t echo_len = 22050, echo_fb_q15, echo_mix_q15;
static volatile int32_t level_q15 = 26000;
static volatile uint32_t fx_bpm = 120;

/* for the screen */
static volatile int32_t wind_pub, dir_pub, man_pub;          /* the wind now (Q15, up to 1.5), its direction, SEL's gust */
static volatile int32_t str_h_pub[NS];          /* each string's whirls: the harmonic they are at (Q8) */
static volatile int32_t str_lock_pub[NS];       /* the harmonic it holds (0: none) */
static volatile int32_t str_lev_pub[NS];        /* how loud it sings (Q15) */
static volatile int32_t str_pitch_pub[NS];      /* its pitch now (Q8) */
static volatile int32_t out_lev_pub, lim_pub = Q15;
static volatile uint32_t lfo_ph_pub;
static volatile int32_t seq_tune_req = -1;      /* a SEQ step's note, for the main loop to tune the harp to */

/* ================================================================================== notes: the SEQ retunes */
static void voice_on(uint8_t note, int32_t pitch, int32_t vel) { (void)pitch; (void)vel; seq_tune_req = note; }
static void voice_off(uint8_t note) { (void)note; }

/* ---- the ARP: puffs of wind, string by string (in the ISR: on the clock's ticks while it runs, else at the tempo) */
enum { AP_UP, AP_DOWN, AP_UPDOWN, AP_RANDOM, AP_ALL, ARP_PATTERNS };
static const char *const arp_pattern_names[ARP_PATTERNS] = {"UP", "DOWN", "UP DOWN", "RANDOM", "ALL"};
static const uint8_t arp_div[] = {24, 16, 12, 8, 6, 4, 3};      /* ticks of 24 a quarter */
static const char *const arp_rate_names[] = {"1/4", "1/4 T", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"};
#define ARP_RATES (sizeof arp_div)
static volatile uint32_t arp_on, arp_pattern, arp_rate = 4, arp_octaves = 1, arp_gate_q8 = 128;
static uint32_t arp_pos, arp_rnd = 0x2545F491u, arp_grid, arp_last_clk = ~0u;
static volatile int32_t arp_step_pub = -1;
static int32_t puff_env[NS];                    /* Q15: a puff on that string */
static uint32_t puff_left[NS];                  /* frames before it lets go */
static uint8_t puff_h[NS];                      /* the harmonic it blows */
static int32_t str_hold_h[NS];                  /* (the block's: the harmonic a string holds, for its puff) */

static void arp_fire(uint32_t gate_frames)
{
    uint32_t len = NS, i;
    uint32_t oct = arp_octaves ? arp_octaves : 1u, p = arp_pos++;
    switch (arp_pattern) {
    case AP_DOWN: i = NS - 1u - p % len; break;
    case AP_UPDOWN: { uint32_t per = 2u * len - 2u, q = p % per; i = q < len ? q : per - q; break; }
    case AP_RANDOM: i = rnd_next(&arp_rnd) % len; break;
    case AP_ALL: i = NS; break;
    default: i = p % len; break;
    }
    uint32_t pass = (arp_pattern == AP_ALL ? p : p / (arp_pattern == AP_UPDOWN ? 2u * len - 2u : len)) % oct;
    for (uint32_t s = 0; s < NS; s++) {
        if (i != NS && s != i) continue;
        int32_t h = str_hold_h[s] ? str_hold_h[s] : 2;
        while (h > 1 && h * 2 > (int32_t)HMAX && pass) h /= 2;   /* (room for the octaves above) */
        h <<= pass;
        puff_h[s] = (uint8_t)clampi(h, 1, (int32_t)HMAX);
        puff_left[s] = gate_frames;
    }
    arp_step_pub = (int32_t)i;
}

/* ---- the SEQ: 32 steps, a note each (0 = a rest), played while the transport runs: each step tunes the harp */
#define SEQ_MAX 32u
static struct { uint8_t note[SEQ_MAX]; uint8_t n; } seq;   /* (the main loop writes; the ISR reads) */
static volatile uint32_t seq_rate = 4, seq_gate_q8 = 160;
static volatile int32_t seq_step_pub = -1;
static uint32_t seq_last_step = ~0u;
static int32_t seq_pitch_of(uint8_t note);      /* (the scale: dinghy.c) */

static void seq_arp_block(uint32_t n)
{
    uint32_t bpm = fx_bpm ? fx_bpm : 120u;
    uint32_t step_frames = 110250u * arp_div[arp_rate % ARP_RATES] / bpm;   /* 44100 x 60 / 24 / bpm x ticks */
    uint8_t tick = 0;
    if (clk_run) {
        uint32_t t = clk_tick / arp_div[arp_rate % ARP_RATES];
        if (t != arp_last_clk) { arp_last_clk = t; tick = 1; arp_grid = 0; } else arp_grid += n;
    } else {
        arp_last_clk = ~0u;
        arp_grid += n;
        if (arp_grid >= step_frames) { arp_grid -= step_frames; if (arp_grid >= step_frames) arp_grid = 0; tick = 1; }
    }
    static uint8_t was_on;
    if (arp_on && !was_on) { arp_pos = 0; tick = 1; }
    if (!arp_on) arp_step_pub = -1;
    was_on = (uint8_t)arp_on;
    if (arp_on && tick) arp_fire(step_frames * arp_gate_q8 >> 8);

    if (clk_run && seq.n) {
        uint32_t per = arp_div[seq_rate % ARP_RATES], abs = clk_tick / per, s = abs % seq.n;
        if (abs != seq_last_step) {
            seq_last_step = abs;
            seq_step_pub = (int32_t)s;
            if (seq.note[s]) voice_on(seq.note[s], seq_pitch_of(seq.note[s]), 0);
        }
    } else {
        seq_step_pub = -1;
        seq_last_step = ~0u;
    }
}

/* ============================================================================================== the LFO */
static uint32_t lfo_ph, lfo_rnd = 0x1234567u;
static int32_t lfo_hold, lfo_prev_half;
static int32_t lfo_value(uint32_t ph)           /* -32767 .. 32767 */
{
    switch (lfo_shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM:
        if ((int32_t)(ph >> 31) != lfo_prev_half) { lfo_prev_half = (int32_t)(ph >> 31); lfo_hold = (int32_t)rnd_next(&lfo_rnd) - 32768; }
        return lfo_hold;
    default: return sinq(ph);
    }
}

/* =========================================================================================== the strings */
static int32_t sline[NS][SL] POOL;           /* (Q17: Q15 x 4, up to +-30)  */
/* each string's thickness, against the others (Q12 off 1.0 at GAUGES 100%): no two alike, no order */
static const int16_t gauge_off[NS] = {0, 1270, -900, 2290, -1600, 610, 3100, -330};
static const int16_t pan_l[NS] = {28300, 26700, 24800, 22600, 20100, 17400, 14400, 11100};   /* (left to right) */
static const int16_t pan_r[NS] = {11100, 14400, 17400, 20100, 22600, 24800, 26700, 28300};

typedef struct {
    int32_t pitch;                              /* Q8, gliding to str_target */
    int32_t lp, ax, ay;                         /* the loss filter, the stiffness allpass */
    uint32_t vph;                               /* the whirls' phase */
    int32_t fj;                                 /* their rate's wander */
    int32_t turb, veer;                         /* its flutter */
    int32_t held;                               /* the harmonic it holds (0: none) */
    uint32_t rnd;
    int32_t lev;
} string_t;
static string_t st[NS];

typedef struct {                                /* a string's numbers for one block */
    uint32_t dint, frac;                        /* the line's length: whole frames, 1/256 */
    int32_t k, c, g;                            /* loss (Q16), stiffness (Q15), loop gain (Q15, negative: BOTTLE) */
    uint32_t inc;                               /* the whirls' rate (a phase step) */
    int32_t dv;                                 /* how far it wanders (a phase step, / 2^13) */
    int32_t e0, e1, e_step;                     /* the whirls' strength, ramped over the block */
    uint8_t live;
} sblock_t;

static uint32_t wrnd = 0x9E3779B9u;
static int32_t gust, gust_goal, gust_left, man;
static int32_t breath_lp, breath_lp2, breath_hp, breath_amt;   /* the wind's own noise, and how loud the wind is */

/* ============================================================================================== the space */
#define RV_C 4u
#define RV_A 4u
static const uint16_t rv_comb_len[RV_C] = {3203, 3407, 2957, 3613};   /* (the longest, at SIZE 100) */
static const uint16_t rv_ap_len[RV_A] = {556, 441, 579, 337};
static int16_t rv_comb[RV_C][4096] POOL;
static int16_t rv_ap[RV_A][1024] POOL;
static uint32_t rv_w;
static int32_t rv_lp[RV_C];
static int16_t echo_buf[ECHO_N] POOL;
static uint32_t echo_w;
static int32_t echo_lp;

static inline int32_t allpass(uint32_t i, int32_t x)
{
    uint32_t L = rv_ap_len[i];
    int32_t d = rv_ap[i][(rv_w - L) & 1023u];
    int32_t v = x + (d >> 1);
    rv_ap[i][rv_w & 1023u] = (int16_t)clampi(v, -32767, 32767);
    return d - (v >> 1);
}

/* ================================================================================================ the block */
static int32_t out_dc[2], lim_env;
static uint32_t sw;                             /* the strings' write position */

/* the harmonic of an allowed set nearest to h (Q8); 0 under half the fundamental */
static int32_t nearest_harm(int32_t h, uint32_t mask)
{
    if (h < 128) return 0;
    int32_t best = 0, bd = 1 << 30;
    for (int32_t k = 1; k <= (int32_t)HMAX; k++) {
        if (!(mask >> k & 1u)) continue;
        int32_t d = h - k * 256;
        if (d < 0) d = -d;
        if (d < bd) { bd = d; best = k; }
    }
    return best;
}

static void telltale_block(int32_t *out, uint32_t frames)
{
    for (uint32_t b = 0; b < frames; b += SUB) {
        uint32_t n = frames - b < SUB ? frames - b : SUB;
        seq_arp_block(n);

        /* ---- the LFO */
        lfo_ph += lfo_inc * n;
        lfo_ph_pub = lfo_ph;
        int32_t lfo = lfo_on_now ? mul15(lfo_value(lfo_ph), lfo_depth_q15) : 0;
        int32_t l_wind = 0, l_dir = 0, l_ten = 0, l_bright = 0, l_lock = 0;
        switch (lfo_target) {
        case LT_WIND: l_wind = lfo >> 1; break;
        case LT_DIRECTION: l_dir = lfo >> 1; break;
        case LT_TENSION: l_ten = (lfo * 128) >> 15; break;          /* (half a semitone either way) */
        case LT_BRIGHT: l_bright = (lfo * 24) >> 7; break;          /* (two octaves either way: Q8 pitch) */
        default: l_lock = lfo; break;
        }

        /* ---- the weather: the mean, the gusts (a new goal now and then: a swell or a lull), SEL's gust */
        int32_t gq = gusts_q15;
        if (gust_left <= 0) {
            int32_t r = (int32_t)rnd_next(&wrnd);
            gust_left = 1100 + (int32_t)((uint32_t)r * (uint32_t)(9000 - (gq >> 2)) >> 16);   /* (0.4 .. 3.7 s) */
            gust_goal = (int32_t)rnd_next(&wrnd) - 22000;   /* (more swells than lulls) */
        } else gust_left--;
        gust += (mul15(gust_goal, gq) * 5 / 4 - gust) * (6 + (gq >> 11)) >> 12;
        if (gust_held) { man += gust_atk; if (man > Q15) man = Q15; }
        else { man -= gust_rel; if (man < 0) man = 0; }
        man_pub = man;
        int32_t wind = clampi(wind_q15 + gust + l_wind + mul15(mul15(man, man), gust_amt_q15), 0, 49152);
        wind_pub = wind;
        breath_amt = clampi(mul15(wind, wind) * 2, 0, Q15);
        int32_t dir = clampi(dir_q15 + l_dir, 0, Q15);
        dir_pub = dir;
        int32_t side = dir > 16384 ? (dir - 16384) * 2 : (16384 - dir) * 2;   /* 0 straight on .. 1 from a side */
        uint32_t mask = harm_mask[harm_set % HARM_SETS];
        if (material == M_BOTTLE) mask &= 0x0AAAAu;                 /* (a closed pipe: odd harmonics only) */
        int32_t lock = clampi(lock_q15 + l_lock, 0, Q15);
        int32_t ring = clampi(ring_q15 + mat_ring[material % MATERIALS] * 16, 20000, 32700);
        int32_t ekeep = clampi((Q15 - ring) * 100, 0, Q15);              /* (the whirls' gain: a string rings up to 1 / (1 - ring)) */

        /* ---- each string: its pitch, its wind, its whirls, its harmonic */
        sblock_t sb[NS];
        for (uint32_t i = 0; i < NS; i++) {
            string_t *s = &st[i];
            sblock_t *q = &sb[i];
            int32_t t = str_target[i];
            if (t <= 0) { q->live = 0; s->held = 0; str_lev_pub[i] = 0; continue; }
            if (!s->pitch) s->pitch = t;
            else s->pitch += clampi(t - s->pitch, -glide_step, glide_step);
            int32_t p = s->pitch + l_ten;
            str_pitch_pub[i] = s->pitch;
            /* the line: one period (half, inverted, for BOTTLE), less the filters' own delay */
            uint32_t hz = pitch_hz_q8(p);
            uint32_t per = (44100u << 16) / (hz ? hz : 1u);         /* (Q8 frames) */
            int32_t k = lpk_at(p + bright_q8 + mat_bright[material % MATERIALS] + l_bright);
            k = clampi(k, 9000, 65535);
            int32_t c = mat_stiff[material % MATERIALS];
            int32_t d = (int32_t)per;
            if (material == M_BOTTLE) d >>= 1;
            d -= (65536 - k) * 256 / k;                             /* (the loss filter's delay) */
            if (c) d -= (Q15 - c) * 256 / (Q15 + c);                /* (the allpass's) */
            d = clampi(d, 3 * 256, (int32_t)(SL - 4u) * 256);
            q->dint = (uint32_t)d >> 8;
            q->frac = (uint32_t)d & 255u;
            q->k = k;
            q->c = c;
            q->g = material == M_BOTTLE ? -ring : ring;
            /* the wind on this string: its side of the harp, its flutter */
            s->turb += (((int32_t)rnd_next(&s->rnd) - 32768) - s->turb) >> 5;
            s->veer += (((int32_t)rnd_next(&s->rnd) - 32768) - s->veer) >> 9;
            int32_t x = (int32_t)i * Q15 / (int32_t)(NS - 1u);
            int32_t far = x > dir ? x - dir : dir - x;
            int32_t w = Q15 - mul15(mul15(side, far), 26000);
            int32_t v = mul15(wind, w);
            v += mul15(v, mul15(s->turb * 5 + s->veer, turb_q15));
            if (v < 0) v = 0;
            /* the whirls: their rate as a harmonic of the string (Q8): the wind over the string's thickness */
            int32_t gauge = 4096 + mul15(gauge_off[i], gauge_q15);
            int32_t h = (int32_t)(((int64_t)v * 10 * 256 >> 15) * gauge >> 12);   /* (WIND 40%: the 4th) */
            /* LOCK: the string holds its harmonic until the whirls have moved half a harmonic past it (more, locked
             * harder); then it takes the nearest one */
            int32_t near = nearest_harm(h, mask);
            if (!s->held || !near) s->held = near;
            else {
                int32_t dd = h - s->held * 256;
                if (dd < 0) dd = -dd;
                if (dd > 136 + mul15(lock, 72)) s->held = near;
            }
            str_hold_h[i] = s->held;
            int32_t he = s->held ? h + mul15(s->held * 256 - h, lock) : h;
            int32_t e = mul15(clampi((h - 96) * 200, 0, Q15), v);   /* (too slow a wind: no whirls) */
            /* a puff of the ARP: the whirls on its harmonic, and stronger */
            if (puff_left[i]) {
                puff_env[i] += 6000; if (puff_env[i] > Q15) puff_env[i] = Q15;
                puff_left[i] = puff_left[i] > n ? puff_left[i] - n : 0;
            } else { puff_env[i] -= 900; if (puff_env[i] < 0) puff_env[i] = 0; }
            if (puff_env[i]) {
                he += mul15(puff_h[i] * 256 - he, puff_env[i]);
                e += mul15(puff_env[i], 24000);
            }
            str_h_pub[i] = he;
            str_lock_pub[i] = puff_env[i] > 16000 ? puff_h[i] : s->held;
            /* the whirls' rate, up to 5 kHz */
            uint32_t ic = pitch_inc(p);
            if (material == M_BOTTLE) ic >>= 1;                     /* (its harmonics count from the bottle's own) */
            uint64_t icc = ((uint64_t)ic * (uint32_t)clampi(he, 64, (int32_t)HMAX * 256)) >> 8;
            if (material == M_BOTTLE) icc <<= 1;
            if (icc > 486957000u) icc = 486957000u;
            q->inc = (uint32_t)icc;
            q->dv = (int32_t)(((uint64_t)icc * (uint32_t)mat_q[material % MATERIALS]) >> 28);
            q->e1 = mul15(e, ekeep);
            q->live = 1;
        }

        /* the whirls' strength glides from last block's to this one's */
        static int32_t e_prev[NS];
        for (uint32_t i = 0; i < NS; i++) {
            if (!sb[i].live) { e_prev[i] = 0; continue; }
            sb[i].e0 = e_prev[i];
            sb[i].e_step = (sb[i].e1 - e_prev[i]) / (int32_t)SUB;
            e_prev[i] = sb[i].e1;
        }

        int32_t rsize = rev_size_q15, rmix = rev_mix_q15;
        int32_t rfb = 22938 + (int32_t)(((int64_t)rsize * 8520) >> 15);   /* (0.70 .. 0.96) */
        int32_t rdamp = 9000 + (int32_t)(((int64_t)(Q15 - rsize) * 12000) >> 15);
        uint32_t rlen[RV_C];
        for (uint32_t c = 0; c < RV_C; c++) rlen[c] = 900u + (uint32_t)(((uint64_t)(rv_comb_len[c] - 900u) * (uint32_t)rsize) >> 15);
        uint32_t elen = (uint32_t)clampi(echo_len, 64, (int32_t)ECHO_N - 4);
        int32_t efb = echo_fb_q15, emix = echo_mix_q15, lvl = level_q15, br = breath_q15;
        int32_t blk_abs[NS] = {0};

        for (uint32_t smp = 0; smp < n; smp++) {
            int32_t L = 0, R = 0, whirl = 0;
            for (uint32_t i = 0; i < NS; i++) {
                const sblock_t *q = &sb[i];
                if (!q->live) continue;
                string_t *s = &st[i];
                int32_t *ln = sline[i];
                uint32_t r = (sw - q->dint) & (SL - 1u);
                int32_t x0 = ln[r], x1 = ln[(r - 1u) & (SL - 1u)];
                int32_t x = x0 + (((x1 - x0) * (int32_t)q->frac) >> 8);
                s->lp += (((x - s->lp) >> 8) * q->k) >> 8;     /* (32-bit throughout: the chip has no 64-bit multiply) */
                int32_t y = s->lp;
                if (q->c) { int32_t a = ((((y - s->ay) >> 6) * q->c) >> 9) + s->ax; s->ax = y; s->ay = a; y = a; }
                y = ((y >> 6) * q->g) >> 9;
                /* the whirls: a tone at the shedding rate, the rate wandering */
                int32_t nz = (int32_t)rnd_next(&s->rnd) - 32768;
                s->fj += (nz - s->fj) >> 6;
                s->vph += q->inc + (uint32_t)((q->dv * s->fj) >> 2);
                int32_t e = q->e0 + q->e_step * (int32_t)smp;
                int32_t ex = (sinq(s->vph) * e) >> 17;  /* (Q15 x Q15, into the line's Q17 at a quarter) */
                ln[sw & (SL - 1u)] = clampi(y + ex, -1000000, 1000000);
                int32_t o = y >> 2;                     /* (Q15) */
                L += ((o >> 2) * pan_l[i]) >> 13;
                R += ((o >> 2) * pan_r[i]) >> 13;
                blk_abs[i] += o < 0 ? -o : o;
            }
            sw++;
            { int32_t nz = (int32_t)rnd_next(&wrnd) - 32768;      /* the wind itself: noise, a little dark */
              breath_lp += (nz - breath_lp) >> 3; breath_lp2 += (breath_lp - breath_lp2) >> 2;
              whirl = mul15(breath_lp2 - (breath_hp += (breath_lp2 - breath_hp) >> 7), mul15(br, breath_amt)) >> 1; }
            L = (L + whirl) * 3 >> 2;
            R = (R + whirl) * 3 >> 2;
            int32_t dry = (L + R) >> 1;
            /* the reverb: four combs (damped), then two allpasses a side */
            int32_t rin = dry >> 2, racc = 0;
            for (uint32_t c = 0; c < RV_C; c++) {
                int32_t d = rv_comb[c][(rv_w - rlen[c]) & 4095u];
                rv_lp[c] += (int32_t)(((int64_t)(d - rv_lp[c]) * (Q15 - rdamp)) >> 15);
                rv_comb[c][rv_w & 4095u] = (int16_t)clampi(rin + mul15(rv_lp[c], rfb), -32767, 32767);
                racc += d;
            }
            racc >>= 1;
            int32_t rl = allpass(1, allpass(0, racc)), rr = allpass(3, allpass(2, racc));
            rv_w++;
            /* the echo */
            int32_t ec = echo_buf[(echo_w - elen) & (ECHO_N - 1u)] * 2;
            echo_lp += (ec - echo_lp) >> 2;
            ec = echo_lp;
            echo_buf[echo_w & (ECHO_N - 1u)] = (int16_t)(softq(dry + mul15(ec, efb)) >> 1);
            echo_w++;
            int32_t o[2];
            int32_t wet_e = mul15(ec, emix);
            o[0] = L + mul15(rl, rmix) * 2 + wet_e;
            o[1] = R + mul15(rr, rmix) * 2 + wet_e;
            /* the end of the line: DC, the limiter (quick up, slow down), the soft ceiling */
            int32_t pk = 0;
            for (uint32_t c = 0; c < 2u; c++) {
                o[c] = mul15(o[c], lvl);
                out_dc[c] += o[c] - (out_dc[c] >> 9);
                o[c] -= out_dc[c] >> 9;
                int32_t a = o[c] < 0 ? -o[c] : o[c];
                if (a > pk) pk = a;
            }
            if (pk > lim_env) lim_env += (pk - lim_env) >> 1; else lim_env -= lim_env >> 12;
            int32_t lg = lim_env > 12000 ? (int32_t)(393216000u / (uint32_t)lim_env) : Q15;
            for (uint32_t c = 0; c < 2u; c++) {
                int32_t v = mul15(o[c], lg);
                out[2u * (b + smp) + c] += mul15(softq(v * 2), 16000);
            }
        }
        for (uint32_t i = 0; i < NS; i++) {
            int32_t a = blk_abs[i] / (int32_t)n;
            st[i].lev += (a * 3 - st[i].lev) >> 6;
            str_lev_pub[i] = clampi(st[i].lev, 0, Q15);
        }
        /* ---- once in a while: the levels */
        static uint32_t win;
        win += n;
        if (win >= 2048u) {
            win = 0;
            out_lev_pub = lim_env;
            lim_pub = lim_env > 12000 ? (int32_t)(393216000u / (uint32_t)lim_env) : Q15;
        }
    }
}
