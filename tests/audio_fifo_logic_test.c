#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "audio_fifo_logic.h"

int main(void)
{
    assert(!cryo_audio_prefill_ready(4607, 4608, 1999999999u, 2000000000u));
    assert(cryo_audio_prefill_ready(4608, 4608, 0, 2000000000u));
    assert(cryo_audio_prefill_ready(100, 4608, 2000000000u, 2000000000u));
    uint32_t reopen_target = cryo_audio_prefill_target(4608, 1728);
    assert(reopen_target == 1728 && cryo_audio_prefill_ready(1728, reopen_target, 0, 2000000000u));

    int16_t pcm[2 * 100];
    int after_silence = 0, last[2] = {0, 0};
    for (unsigned i = 0; i < 100; ++i) pcm[2 * i] = pcm[2 * i + 1] = 12000;
    cryo_audio_fade(pcm, 100, 100, 10, &after_silence, last);
    assert(after_silence && pcm[0] > 0 && pcm[0] < 12000 && pcm[198] == 0 && pcm[199] == 0);

    for (unsigned i = 0; i < 100; ++i) pcm[2 * i] = pcm[2 * i + 1] = 12000;
    cryo_audio_fade(pcm, 100, 100, 0, &after_silence, last);
    assert(!after_silence && pcm[0] > 0 && pcm[0] < 12000 && pcm[198] == 12000);

    int16_t empty[2 * 32] = {0};
    last[0] = last[1] = 9000;
    cryo_audio_fade(empty, 32, 0, 32, &after_silence, last);
    assert(after_silence && empty[0] > empty[62] && empty[62] == 0);

    int16_t partial[2 * 100];
    for (unsigned i = 0; i < 40; ++i) partial[2 * i] = partial[2 * i + 1] = 12000;
    for (unsigned i = 40; i < 100; ++i) partial[2 * i] = partial[2 * i + 1] = 0;
    cryo_audio_fade(partial, 100, 40, 60, &after_silence, last);
    assert(after_silence && partial[0] > 0 && partial[0] < partial[2]);
    assert(partial[78] == 0 && partial[80] == 0 && partial[198] == 0);
    printf("model at 48 kHz / 65 ms answer: old 32 ms margin + 4 ms burst deficit=%.1f ms; new 96 ms prefill headroom=%.1f ms; settled floor=32 ms\n",
           65.0 - 32.0 - 4.0, 96.0 - 65.0);
    puts("PASS FIFO prefill threshold/timeout/reopen and full/partial fade cases");
    return 0;
}
