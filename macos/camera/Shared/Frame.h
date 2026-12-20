#ifndef EL_FRAME_H
#define EL_FRAME_H

#include "FramePolicy.h"
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>

// The returned IOSurface owns its storage. The raw input may be reused
// immediately. A null input requests an opaque black image.
CVPixelBufferRef ELNewImage(const uint8_t *bgra, size_t stride, size_t length)
    CF_RETURNS_RETAINED;

CMSampleBufferRef ELNewSample(CVPixelBufferRef image, CMTime when)
    CF_RETURNS_RETAINED;

CVPixelBufferRef ELCopyImage(CMSampleBufferRef sample) CF_RETURNS_RETAINED;
#endif
