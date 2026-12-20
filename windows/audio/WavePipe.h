// Copyright EasyLink contributors. Apache-2.0
#pragma once
#include "Pipe.h"

// One queue per nonpaged adapter. Never call into PortCls or touch user
// addresses under this lock. A stale or protected stream supplies silence.
class EasyLinkWavePipe {
    KSPIN_LOCK lock;
    EasyLinkPcmQueue pcm;
    bool protectedAudio;
public:
    void Init() {
        KeInitializeSpinLock(&lock);
        protectedAudio = false;
        pcm.clear();
    }
    void Reset() {
        KIRQL level;
        KeAcquireSpinLock(&lock, &level);
        pcm.clear();
        KeReleaseSpinLock(&lock, level);
    }
    void Protect(bool block) {
        KIRQL level;
        KeAcquireSpinLock(&lock, &level);
        protectedAudio = block;
        pcm.clear();
        KeReleaseSpinLock(&lock, level);
    }
    void Write(const BYTE* source, ULONG count) {
        KIRQL level;
        KeAcquireSpinLock(&lock, &level);
        if (!protectedAudio) pcm.push(source, count, KeQueryInterruptTime() / 10000);
        KeReleaseSpinLock(&lock, level);
    }
    void Read(BYTE* dest, ULONG count) {
        KIRQL level;
        KeAcquireSpinLock(&lock, &level);
        pcm.pop(dest, count, KeQueryInterruptTime() / 10000);
        KeReleaseSpinLock(&lock, level);
    }
};
