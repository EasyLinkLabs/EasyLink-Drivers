// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>

#define EASYLINK_MIC_UID "io.easylinklabs.easylink.microphone.v1"
namespace easy {
constexpr AudioObjectPropertyAddress pcmAddress = {
    0x656c7031, // 'elp1', one CFData frame or empty stop
    kAudioObjectPropertyScopeGlobal,
    kAudioObjectPropertyElementMain
};
}
