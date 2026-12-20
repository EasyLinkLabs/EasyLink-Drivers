#ifndef EL_FRAME_POLICY_H
#define EL_FRAME_POLICY_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum { ELWidth = 1280, ELHeight = 720, ELRow = ELWidth * 4, ELFPS = 30 };

// All timestamps use Core Media's host time clock, expressed in nanoseconds.
// Do not let a slow writer renew a stale frame by delivering it repeatedly.
static inline bool ELFrameIsCurrent(uint64_t pts, uint64_t now, uint64_t since) {
    return pts != 0 && pts >= since && pts <= now && now - pts < UINT64_C(200000000);
}

static inline bool ELValidLayout(size_t stride, size_t length) {
    return stride >= ELRow && length / ELHeight >= stride;
}
#endif
