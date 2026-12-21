#ifndef EL_CAMERA_WRITER_H
#define EL_CAMERA_WRITER_H

#include "../Shared/FramePolicy.h"

typedef struct ELWriter ELWriter;

// Read-only. No stream, buffer queue or physical camera is opened.
bool ELCameraAvailable(void);

// Call on a single serial queue. Each handle belongs to ONE approved video
// session. Never open for audio-only sessions. Stop on revocation or disconnect.
ELWriter *ELCameraOpen(bool videoSharingApproved);

// Push a newly decoded 1280x720 BGRA frame. No image data is retained in this
// caller's address space. false means drop this frame, never retry stale input.
bool ELCameraPush(ELWriter *writer, const uint8_t *pixels, size_t stride, size_t length);
void ELCameraClose(ELWriter *writer);
#endif
