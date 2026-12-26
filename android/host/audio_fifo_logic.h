#ifndef CRYO_AUDIO_FIFO_LOGIC_H
#define CRYO_AUDIO_FIFO_LOGIC_H

#include <stdint.h>

#define CRYO_AUDIO_FADE_FRAMES 240u

static inline uint32_t cryo_audio_prefill_target(uint32_t boot_target, uint32_t low_water)
{
    return boot_target < low_water ? boot_target : low_water;
}

static inline int cryo_audio_prefill_ready(uint32_t level, uint32_t target,
                                           uint64_t waited_ns, uint64_t timeout_ns)
{
    return level >= target || waited_ns >= timeout_ns;
}

/* Callback-thread only. Missing FIFO frames become a short endpoint fade, not
 * a hard edge; the next real block fades back in. */
static inline void cryo_audio_fade(int16_t *pcm, uint32_t frames, uint32_t consumed,
                                   uint32_t missing, int *after_silence, int last[2])
{
    if (missing) {
        if (*after_silence && consumed) {
            uint32_t fade_in = consumed < CRYO_AUDIO_FADE_FRAMES ? consumed : CRYO_AUDIO_FADE_FRAMES;
            for (uint32_t i = 0; i < fade_in; ++i) {
                int32_t gain = (int32_t)(i + 1u);
                for (unsigned ch = 0; ch < 2; ++ch)
                    pcm[2u * i + ch] = (int16_t)((int32_t)pcm[2u * i + ch] * gain / (int32_t)fade_in);
            }
        }
        uint32_t fade = consumed < CRYO_AUDIO_FADE_FRAMES ? consumed : CRYO_AUDIO_FADE_FRAMES;
        if (fade) {
            uint32_t start = consumed - fade;
            for (uint32_t i = 0; i < fade; ++i) {
                int32_t gain = (int32_t)(fade - i - 1u);
                for (unsigned ch = 0; ch < 2; ++ch)
                    pcm[2u * (start + i) + ch] = (int16_t)((int32_t)pcm[2u * (start + i) + ch] * gain / (int32_t)fade);
            }
        } else if (frames && *after_silence == 0) {
            uint32_t fade = missing < CRYO_AUDIO_FADE_FRAMES ? missing : CRYO_AUDIO_FADE_FRAMES;
            for (uint32_t i = 0; i < fade; ++i) {
                int32_t gain = (int32_t)(fade - i - 1u);
                for (unsigned ch = 0; ch < 2; ++ch)
                    pcm[2u * i + ch] = (int16_t)((int32_t)last[ch] * gain / (int32_t)fade);
            }
        }
        *after_silence = 1;
    } else if (*after_silence && consumed) {
        uint32_t fade = consumed < CRYO_AUDIO_FADE_FRAMES ? consumed : CRYO_AUDIO_FADE_FRAMES;
        for (uint32_t i = 0; i < fade; ++i) {
            int32_t gain = (int32_t)(i + 1u);
            for (unsigned ch = 0; ch < 2; ++ch)
                pcm[2u * i + ch] = (int16_t)((int32_t)pcm[2u * i + ch] * gain / (int32_t)fade);
        }
        *after_silence = 0;
    }
    if (frames) {
        last[0] = pcm[2u * frames - 2u];
        last[1] = pcm[2u * frames - 1u];
    }
}

#endif
