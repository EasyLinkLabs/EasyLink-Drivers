// SPDX-License-Identifier: Apache-2.0
#include "Microphone.hpp"
#include "Property.hpp"
#include <time.h>

namespace easy {
namespace {

std::uint64_t now() {
    return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
}

class Reader final : public aspl::Client {
public:
    const std::uint32_t uid;
    Cursor cursor;
    Reader(const aspl::ClientInfo& client, std::uint32_t uid)
        : Client(client), uid(uid) {}
};

class Input final : public aspl::ControlRequestHandler, public aspl::IORequestHandler {
    IdentityChecks checks_;

public:
    PcmBuffer buffer;

    explicit Input(IdentityChecks checks) : checks_(checks) {}

    std::shared_ptr<aspl::Client> OnAddClient(const aspl::ClientInfo& client) override {
        return std::make_shared<Reader>(client, checks_.readerUID(client.ProcessID));
    }

    // ReadInput may be shared by multiple applications. Its default libASPL
    // implementation always writes zeros. Supply PCM only in ProcessInput,
    // where HAL supplies a specific, registered client and a Float32 buffer.
    void OnProcessClientInput(const std::shared_ptr<aspl::Client>& client,
                              const std::shared_ptr<aspl::Stream>&,
                              Float64, Float64, Float32* frames,
                              UInt32 count, UInt32 channels) override {
        auto* reader = static_cast<Reader*>(client.get());
        if (!reader || channels != 1) {
            std::fill_n(frames, std::size_t(count) * channels, 0.0f);
            return;
        }
        buffer.render(reader->uid, reader->cursor, frames, count, now());
    }
};

class Microphone final : public aspl::Device {
    const IdentityChecks checks_;
    const std::shared_ptr<Input> input_;

public:
    Microphone(const std::shared_ptr<aspl::Context>& context,
               const aspl::DeviceParameters& parameters, IdentityChecks checks)
        : Device(context, parameters), checks_(checks), input_(std::make_shared<Input>(checks)) {
        SetControlHandler(input_);
        SetIOHandler(input_);
        // HAL needs the property's type and settable flag. Reads disclose only
        // an empty CFData. SetPropertyData below handles every actual write.
        RegisterCustomProperty(pcmAddress.mSelector,
            []() -> CFPropertyListRef { return CFDataCreate(nullptr, nullptr, 0); },
            [](CFPropertyListRef) {});
    }

    OSStatus SetPropertyData(AudioObjectID object, pid_t pid,
                             const AudioObjectPropertyAddress* address,
                             UInt32 qualifierSize, const void* qualifier,
                             UInt32 size, const void* data) override {
        if (!address)
            return kAudioHardwareUnknownPropertyError;
        if (address->mSelector != pcmAddress.mSelector)
            return Device::SetPropertyData(object, pid, address, qualifierSize,
                                           qualifier, size, data);
        if (object != GetID() || address->mScope != pcmAddress.mScope ||
            address->mElement != pcmAddress.mElement || qualifierSize)
            return kAudioHardwareIllegalOperationError;
        if (!data || size != sizeof(CFPropertyListRef))
            return kAudioHardwareBadPropertySizeError;

        CFPropertyListRef value;
        std::memcpy(&value, data, sizeof(value));
        if (!value || CFGetTypeID(value) != CFDataGetTypeID())
            return kAudioHardwareIllegalOperationError;
        const auto packet = static_cast<CFDataRef>(value);
        const auto length = CFDataGetLength(packet);
        if (length != 0 && length != frameBytes)
            return kAudioHardwareBadPropertySizeError;
        const auto source = checks_.verifiedWriter(pid);
        if (!input_->buffer.submit(source, CFDataGetBytePtr(packet), length, now()))
            return kAudioHardwareIllegalOperationError;
        return noErr;
    }
};
}

std::shared_ptr<aspl::Device> makeMicrophone(
    const std::shared_ptr<aspl::Context>& context, IdentityChecks checks) {
    aspl::DeviceParameters parameters;
    parameters.Manufacturer = "EasyLink Labs";
    parameters.Name = "EasyLink Microphone";
    parameters.DeviceUID = EASYLINK_MIC_UID;
    parameters.ModelUID = "io.easylinklabs.easylink.microphone";
    parameters.SampleRate = rate;
    parameters.ChannelCount = 1;
    parameters.CanBeDefaultForSystemSounds = false;
    auto device = std::make_shared<Microphone>(context, parameters, checks);
    device->AddStreamAsync(aspl::Direction::Input);
    return device;
}

} // namespace easy
