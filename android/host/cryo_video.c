/* Logos go through AVIFIL32 and DrawDib. The port skips them (r.showlogos 0)
 * and these calls fail cleanly if a video is opened anyway. No DirectShow. */
#include "host.h"

#define AVIERR_FILEOPEN_ 0x8004406Du

WINAPI_EXPORT("avifil32.dll", AVIStreamOpenFromFileA, 5) { return AVIERR_FILEOPEN_; }
WINAPI_EXPORT("avifil32.dll", AVIStreamRelease, 1) { return 0; }
WINAPI_EXPORT("avifil32.dll", AVIStreamInfoA, 3) { return AVIERR_FILEOPEN_; }
WINAPI_EXPORT("avifil32.dll", AVIStreamLength, 1) { return 0; }
WINAPI_EXPORT("avifil32.dll", AVIStreamGetFrameOpen, 2) { return 0; }
WINAPI_EXPORT("avifil32.dll", AVIStreamGetFrame, 2) { return 0; }
WINAPI_EXPORT("avifil32.dll", AVIStreamGetFrameClose, 1) { return 0; }
WINAPI_EXPORT("avifil32.dll", AVIStreamSampleToTime, 2) { return 0; }

WINAPI_EXPORT("msvfw32.dll", DrawDibOpen, 0) { return 0x760001u; }
WINAPI_EXPORT("msvfw32.dll", DrawDibClose, 1) { return 1; }
WINAPI_EXPORT("msvfw32.dll", DrawDibDraw, 13) { return 1; }
