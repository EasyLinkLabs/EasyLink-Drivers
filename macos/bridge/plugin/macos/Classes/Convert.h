#ifndef EL_CONVERT_H
#define EL_CONVERT_H
#include "Shared/FramePolicy.h"

// The WebRTC buffer owns these planes, including ceil(width/2) chroma samples
// on each of ceil(height/2) rows. Pointers are borrowed only during the call.
typedef struct {
    int width, height, strideY, strideU, strideV;
    const uint8_t *y, *u, *v;
} ELI420;

bool ELConvert(ELI420 src, int rotation, uint8_t *dst, size_t capacity);
bool ELConvertMirrored(ELI420 src, int rotation, bool mirror, uint8_t *dst, size_t capacity);
#endif
