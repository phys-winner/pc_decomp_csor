#ifndef ETC2_REFERENCE_DECODE_H
#define ETC2_REFERENCE_DECODE_H
#include <stdint.h>
/* Independent spec decoder: all five ETC2 colour modes, punchthrough and all
 * EAC alpha tables. Returns 0 on invalid transparent-planar blocks. */
int etc2_reference_decode(const uint8_t *blocks,int w,int h,int fmt,uint8_t *rgba);
#endif
