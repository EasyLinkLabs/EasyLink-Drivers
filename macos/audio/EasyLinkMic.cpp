// SPDX-License-Identifier: Apache-2.0
#include "EasyLinkMic.h"
#include "PcmBuffer.hpp"
#include "Property.hpp"

namespace {
OSStatus sendFrame(AudioDeviceID device, const void* bytes, UInt32 count) {
    if (device == kAudioObjectUnknown)
        return kAudioHardwareBadDeviceError;
    CFDataRef data = CFDataCreate(nullptr, static_cast<const UInt8*>(bytes), count);
    if (!data)
        return kAudioHardwareUnspecifiedError;
    CFPropertyListRef value = data;
    const auto status = AudioObjectSetPropertyData(device, &easy::pcmAddress, 0,
                                                   nullptr, sizeof(value), &value);
    CFRelease(data);
    return status;
}
}

int32_t el_mic_open(uint32_t* device) {
    if (!device)
        return kAudioHardwareIllegalOperationError;
    *device = kAudioObjectUnknown;
    const AudioObjectPropertyAddress query = {
        kAudioHardwarePropertyTranslateUIDToDevice, kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain
    };
    CFStringRef uid = CFSTR(EASYLINK_MIC_UID);
    AudioDeviceID found = kAudioObjectUnknown;
    UInt32 size = sizeof(found);
    const auto status = AudioObjectGetPropertyData(kAudioObjectSystemObject, &query,
                                                   sizeof(uid), &uid, &size, &found);
    if (status != noErr)
        return status;
    if (size != sizeof(found) || found == kAudioObjectUnknown ||
        !AudioObjectHasProperty(found, &easy::pcmAddress))
        return kAudioHardwareBadDeviceError;
    *device = found;
    return noErr;
}

int32_t el_mic_write(uint32_t device, const int16_t* pcm, uint32_t count) {
    if (!pcm || count != easy::samples)
        return kAudioHardwareBadPropertySizeError;
    return sendFrame(device, pcm, easy::frameBytes);
}

int32_t el_mic_stop(uint32_t device) {
    return sendFrame(device, nullptr, 0);
}
