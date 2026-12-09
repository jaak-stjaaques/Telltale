/* SPDX-License-Identifier: GPL-3.0-only */
/* The TELLTALE core for RemoteFM1 (an .rfm1: FM1VST's Dinghy family glue, Quixotic7/FM1VST core-glue/dinghy, after
 * its core_conductor.c). TELLTALE (https://github.com/jaak-stjaaques/Telltale), a Dinghy app, built as its host mode
 * (DINGHY_HOST). platform.c then includes "../../tests/host.c", a program (script, WAV, main()): core_telltale.cmake
 * maps that path to telltale_host.c (clang's -ivfsoverlay), whose platform_poll is the coroutine's yield. The family
 * glue (dinghy_pre.h, dinghy_glue.h) runs the main loop:
 *
 *   the input      into the shim's fm1_in, edges (host_edges / host_rel) and encoder steps (host_enc); the keys are
 *                  switches
 *   the flash      the device's own layout in the NOR image (telltale_host.c): the settings and the USER sounds
 *   SysEx          in: every frame goes to ota.c's ota_service, as the device's platform_poll hands them: the
 *                  M-UPGRADE identity FM-1_815364 (tools/build.py FM1_PRODUCT); out: its replies
 *   the LEDs       host_leds per id (0..13 buttons, 14 + k keys) lit, host_glow dim
 *   the labels     the four knobs' names and values as the page shows them (common/rd_cols.h), after each frame
 * MASTER is the glue's (the device's curve, after app_audio, the block zeroed first). Not here: USB audio, the TRS
 * MIDI in, the rescue, the boot guard, the FM-1 Mirror and the backup (the device branch's). */
#define DINGHY_HOST 1
#include "dinghy_pre.h"
/* the host no-ops of the transport the FM-1 Mirror (kit_mirror.h) takes frames from: renamed, so they stay idle and
 * dinghy_glue.h's ota_frame_get / ota_frame_done are the ones ota.c uses (as FM1VST's core_obervave.c) */
#define ota_frame_get fm1core_tt_host_frame_get
#define ota_frame_done fm1core_tt_host_frame_done

#include "dinghy.c"

#undef ota_frame_get
#undef ota_frame_done
#include "exit_end.h"

/* the ISR: the block zeroed first (platform.c hands app_audio a zeroed half), then MASTER and the clip */
static void fm1core_tt_render(int32_t *o, uint32_t frames, int32_t q12)
{
    uint32_t i;
    memset(o, 0, (size_t)frames * 2u * sizeof *o);
    app_audio(o, frames);
    for (i = 0; i < 2u * frames; i++) {
        const int32_t v = (int32_t)(((int64_t)o[i] * q12) >> 12);
        o[i] = v > 32767 ? 32767 : v < -32767 ? -32767 : v;
    }
}
#define FM1CORE_DG_RENDER(o, frames, q12) fm1core_tt_render((o), (frames), (q12))

/* ---- the hooks (dinghy_glue.h) */
static void fm1core_dg_hal_in(uint32_t notes, uint32_t held, uint32_t down, uint32_t up, const int32_t *enc)
{
    uint32_t i;
    fm1_in.notes = notes;
    fm1_in.buttons = held;
    host_edges |= down;
    host_rel |= up;
    for (i = 0; i < HOST_NENC; i++)
        host_enc[i] += enc[i];
}
static uint8_t fm1core_dg_led_level(uint32_t id)
{
    return id >= 64u ? FM1P_LED_OFF : host_leds >> id & 1u ? FM1P_LED_LIT : host_glow >> id & 1u ? FM1P_LED_DIM : FM1P_LED_OFF;
}
static int fm1core_dg_midi_put(uint8_t st, uint8_t d1, uint8_t d2)
{
    if (mq_w - mq_r >= 64u)
        return 0;
    mq[mq_w % 64u][0] = st;
    mq[mq_w % 64u][1] = d1;
    mq[mq_w % 64u][2] = d2;
    mq_w++;
    return 1;
}
/* the stores are the NOR image itself (telltale_host.c): nothing to copy; SAVE writes at once */
static void fm1core_dg_stores_load(void) {}
static void fm1core_dg_stores_poll(void) {}
static int fm1core_dg_sync(void) { return 1; }
static void fm1core_dg_info(char *buf, uint32_t n)
{
    snprintf(buf, n, "page %u, sound %u, wind %d%%", (unsigned)page_now, (unsigned)preset + 1u, (int)(wind_pub * 100 / 32768));
}

/* the M-UPGRADE identity: platform.c's platform_poll gives every frame to ota_service */
#define FELUCCA_ID "FM-1_815364"          /* tools/build.py FM1_PRODUCT (fixed across versions) */
#define FM1CORE_DG_OTA_C "../../cores/telltale/firmware/src/ota.c"
#define FM1CORE_DG_SYSEX_IN(p, n) fm1core_dg_ota_frame((p), (n))

/* the live knob labels (common/rd_cols.h): the page's four rows as dinghy.c draws them */
#include "rd_cols.h"
static void fm1core_tt_rd(void)
{
    static const char *const glo1[4] = {"KEY", "SCALE", "SCALE ON", "PURE"};
    static const char *const glo2[4] = {"TEMPO", "CONCERT", "MIDI CH", "SYNC"};
    static const char *const seqn[4] = {"RATE", "GATE", "LENGTH", "MOTION"};
    uint32_t k;
    char v[24];
    rdc_begin();
    for (k = 0; k < 4u; k++) {
        int8_t id = knob_param(page_now, k);
        v[0] = 0;
        if (id >= 0) {
            fmt_param(v, (uint8_t)id);
            rdc_col(k, param_label((uint8_t)id), v);
        } else if (page_now == P_SEQ) {
            if (k == 0) put_str(v, seq_rate_names[seqset.rate % 3u]);
            if (k == 1) fmt(v, seqset.gate, "%");
            if (k == 2) { if (seq.n) fmt(v, seq.n, " STEPS"); else put_str(v, "2 BARS"); }
            if (k == 3) put_str(v, motion_names[seqset.motion % MOTION_SPEEDS]);
            rdc_col(k, seqn[k], v);
        } else if (glo_page2) {
            if (k == 0) fmt(v, (int32_t)bpm_now(), " BPM");
            if (k == 1) put_str(put_num(v, set.concert, 1), " CENTS");
            if (k == 2) { if (set.ch) fmt(v, set.ch, ""); else put_str(v, "OMNI"); }
            if (k == 3) put_str(v, set.sync_int ? "INTERNAL" : "AUTO");
            rdc_col(k, glo2[k], v);
        } else {
            if (k == 0) put_str(v, pc_names[set.key % 12u]);
            if (k == 1) put_str(v, scales[scale_now.scale].name);
            if (k == 2) put_str(v, set.snap ? "ON" : "OFF");
            if (k == 3) put_str(v, set.pure ? "ON" : "OFF");
            rdc_col(k, glo1[k], v);
        }
    }
}
#define FM1CORE_DG_AFTER_FRAME fm1core_tt_rd
#include "dinghy_glue.h"
