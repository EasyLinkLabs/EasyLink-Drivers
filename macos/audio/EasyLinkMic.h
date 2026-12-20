// SPDX-License-Identifier: Apache-2.0
#ifndef EASYLINK_MIC_H
#define EASYLINK_MIC_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Returns 0 or OSStatus. Call on one serial, non-realtime worker, only for
// a user-approved remote track. Never enqueue old frames after stop.
// open resolves the exact device UID and never changes the system default.
int32_t el_mic_open(uint32_t* device);
int32_t el_mic_write(uint32_t device, const int16_t* mono_48khz, uint32_t samples);
int32_t el_mic_stop(uint32_t device);

#ifdef __cplusplus
}
#endif
#endif
