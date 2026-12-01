/* audio thread (FIRMWARE §3.2): the only user of the speaker. Prompts from ui, voice clips handed over by ble
 * (svc_voice), rendered in 20 ms pieces; the amplifier is on only while sounding. Publishes when it sounds so the
 * barometer can skip those readings (FIRMWARE §7). */
#include <string.h>
#include "svc.h"
#include "hal_audio.h"

#define PIECE (AUDIO_RATE / 50)

void svc_audio(void *arg)
{
    static __attribute__((section(".bss.l2_non_ret_bss_audio"))) audio_t a;   /* 48 KB of clips: PSRAM */
    static __attribute__((section(".bss.l2_non_ret_bss_voicecopy"))) uint8_t copy[VOICE_MAX_BYTES];   /* 24 KB: PSRAM */
    static int16_t pcm[PIECE];
    audio_init(&a);
    bool dev = hal_audio_init(AUDIO_RATE), amp = false;
    rt_kprintf("audio: speaker %d\n", dev);
    svc_msg_t m;
    for (;;) {
        int32_t wait = audio_playing(&a) ? 0 : -1;
        while (svc_recv(SVC_AUDIO, &m, wait)) {
            if (m.type == MSG_PROMPT) audio_prompt(&a, (audio_prompt_t)m.data[0], m.data[1]);
            else if (m.type == MSG_VOICE) {
                svc_voice_msg_t v;
                memcpy(&v, m.data, sizeof v);
                if (v.slot > 1 || v.n > sizeof copy) continue;
                memcpy(copy, svc_voice[v.slot].rx.buf, v.n);
                if (svc_voice[v.slot].gen != v.gen) continue;   /* ble started a newer clip in that slot meanwhile */
                audio_clip(&a, v.codec, v.purpose, copy, v.n);
            }
            wait = 0;
        }
        uint32_t now = rt_tick_get_millisecond();
        size_t n = audio_render(&a, pcm, PIECE, now);
        if (n && !amp) { hal_audio_amp(true); amp = true; }
        if (n) { if (!dev) rt_thread_mdelay(20); else hal_audio_write(pcm, n); }   /* no speaker: keep real time */
        if (!n && amp) { hal_audio_amp(false); amp = false; }
        audio_view_t view = audio_view(&a);
        snap_publish(&svc_snap_audio, &view, sizeof view);
    }
}
