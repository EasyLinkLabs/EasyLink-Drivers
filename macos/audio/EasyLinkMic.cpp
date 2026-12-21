// SPDX-License-Identifier: Apache-2.0
#include "EasyLinkMic.h"
#include "PcmBuffer.hpp"
#include "Property.hpp"
#include <Security/Security.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstring>

namespace {
constexpr const char path[] = "/Library/Audio/Plug-Ins/HAL/EasyLinkMicrophone.driver";

template<class T>
struct Ref {
    T value = nullptr;
    ~Ref() { if (value) CFRelease(value); }
};

// The driver checks the writer independently. Also reject a look-alike
// device in the client before any consented PCM leaves this process.
bool trustedInstallation() {
    Ref<SecCodeRef> running;
    Ref<SecStaticCodeRef> app, plugin;
    Ref<CFDictionaryRef> info;
    if (SecCodeCopySelf(kSecCSDefaultFlags, &running.value) ||
        SecCodeCopyStaticCode(running.value, kSecCSDefaultFlags, &app.value) ||
        SecCodeCopySigningInformation(app.value, kSecCSSigningInformation, &info.value))
        return false;
    auto team = static_cast<CFStringRef>(CFDictionaryGetValue(info.value, kSecCodeInfoTeamIdentifier));
    char id[11]{};
    if (!team || CFGetTypeID(team) != CFStringGetTypeID() ||
        !CFStringGetCString(team, id, sizeof(id), kCFStringEncodingASCII) ||
        std::strspn(id, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ") != 10) return false;
    Ref<CFURLRef> url;
    url.value = CFURLCreateFromFileSystemRepresentation(nullptr,
        reinterpret_cast<const UInt8*>(path), sizeof(path) - 1, true);
    if (!url.value || SecStaticCodeCreateWithPath(url.value, kSecCSDefaultFlags, &plugin.value))
        return false;
    for (bool host : {true, false}) {
        Ref<CFStringRef> expression;
        expression.value = CFStringCreateWithFormat(nullptr, nullptr,
            CFSTR("anchor apple generic and certificate leaf[subject.OU] = \"%@\" "
                  "and identifier \"%@\""), team, host ? CFSTR("io.easylinklabs.easylink") :
                  CFSTR("io.easylinklabs.easylink.microphone.driver"));
        Ref<SecRequirementRef> rule;
        if (!expression.value ||
            SecRequirementCreateWithString(expression.value, kSecCSDefaultFlags, &rule.value))
            return false;
        const auto status = host
            ? SecCodeCheckValidity(running.value, kSecCSDefaultFlags, rule.value)
            : SecStaticCodeCheckValidity(plugin.value, kSecCSDefaultFlags, rule.value);
        if (status != errSecSuccess) return false;
    }
    return true;
}

bool ownedByPlugin(AudioDeviceID device) {
    const AudioObjectPropertyAddress translate = {
        kAudioHardwarePropertyTranslateBundleIDToPlugIn, kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain
    };
    const AudioObjectPropertyAddress owner = {
        kAudioObjectPropertyOwner, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
    };
    CFStringRef bundle = CFSTR("io.easylinklabs.easylink.microphone.driver");
    AudioObjectID plugin = kAudioObjectUnknown, actual = kAudioObjectUnknown;
    UInt32 size = sizeof(plugin);
    return AudioObjectGetPropertyData(kAudioObjectSystemObject, &translate, sizeof(bundle),
               &bundle, &size, &plugin) == noErr && size == sizeof(plugin) && plugin &&
           AudioObjectGetPropertyData(device, &owner, 0, nullptr, &size, &actual) == noErr &&
           size == sizeof(actual) && actual == plugin;
}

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
    struct stat st{};
    if (lstat(path, &st) != 0)
        return errno == ENOENT ? kAudioHardwareBadDeviceError : kAudioHardwareIllegalOperationError;
    if (!S_ISDIR(st.st_mode) || st.st_uid != 0 || (st.st_mode & (S_IWGRP | S_IWOTH)) ||
        !trustedInstallation())
        return kAudioHardwareIllegalOperationError;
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
        !AudioObjectHasProperty(found, &easy::pcmAddress) || !ownedByPlugin(found))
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
