// SPDX-License-Identifier: Apache-2.0
#include "EasyLinkMic.h"
#include "Microphone.hpp"
#include "Property.hpp"
#include <cstdio>
#include <cstdlib>

extern "C" void* EasyLinkMicFactory(CFAllocatorRef, CFUUIDRef) noexcept;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed at line %d: %s\n", \
    __LINE__, #x); std::abort(); } } while (false)

int main() {
    CHECK(!EasyLinkMicFactory(nullptr, nullptr));
    CHECK(EasyLinkMicFactory(nullptr, kAudioServerPlugInTypeUUID));
    CHECK(!easy::systemChecks().verifiedWriter(getpid()).valid());
    CHECK(!easy::systemChecks().verifiedWriter(0).valid());
    CHECK(el_mic_open(nullptr) != noErr);
    CHECK(el_mic_write(0, nullptr, 0) != noErr);
    CHECK(el_mic_stop(kAudioObjectUnknown) != noErr);

    // Only this test executable supplies synthetic client identities. No
    // registration, device enumeration, physical capture or daemon restart.
    const easy::IdentityChecks testChecks{
        [](pid_t pid) -> std::uint32_t { return pid == 400 ? 502 : 501; },
        [](pid_t pid) -> easy::Source {
            return pid == 100 ? easy::Source{501, pid} : easy::Source{};
        }
    };
    auto context = std::make_shared<aspl::Context>(
        std::make_shared<aspl::Tracer>(aspl::Tracer::Mode::Noop));
    auto device = easy::makeMicrophone(context, testChecks);
    const auto id = device->GetID();
    CHECK(device->GetName() == "EasyLink Microphone");
    CHECK(device->GetDeviceUID() == EASYLINK_MIC_UID);
    CHECK(device->GetStreamCount(aspl::Direction::Input) == 1);
    CHECK(device->GetStreamCount(aspl::Direction::Output) == 0);
    auto stream = device->GetStreamByIndex(aspl::Direction::Input, 0);
    CHECK(stream);
    const auto format = stream->GetPhysicalFormat();
    CHECK(format.mSampleRate == 48000 && format.mChannelsPerFrame == 1);
    CHECK(format.mBytesPerFrame == 2 && format.mBitsPerChannel == 16);

    for (pid_t pid : {200, 300, 400}) {
        AudioServerPlugInClientInfo info{};
        info.mClientID = pid;
        info.mProcessID = pid;
        info.mIsNativeEndian = true;
        info.mBundleID = CFSTR("io.easylinklabs.test");
        CHECK(device->AddClient(id, &info) == noErr);
    }
    CHECK(device->HasProperty(id, 100, &easy::pcmAddress));
    Boolean settable = false;
    CHECK(device->IsPropertySettable(id, 100, &easy::pcmAddress, &settable) == noErr);
    CHECK(settable);
    auto submit = [&](pid_t pid, CFPropertyListRef data) {
        return device->SetPropertyData(id, pid, &easy::pcmAddress, 0, nullptr,
                                       sizeof(data), &data);
    };
    std::array<std::int16_t, easy::samples> pcm{};
    pcm.fill(8192);
    auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(pcm.data()), sizeof(pcm));
    auto stop = CFDataCreate(nullptr, nullptr, 0);
    CHECK(submit(200, data) != noErr);
    CHECK(submit(100, CFSTR("not PCM")) != noErr);
    CHECK(submit(100, data) == noErr);

    CFPropertyListRef value = nullptr;
    UInt32 size = 0;
    CHECK(device->GetPropertyData(id, 200, &easy::pcmAddress, 0, nullptr,
                                   sizeof(value), &size, &value) == noErr);
    CHECK(value && size == sizeof(value) && CFGetTypeID(value) == CFDataGetTypeID());
    CHECK(CFDataGetLength(static_cast<CFDataRef>(value)) == 0);
    CFRelease(value);

    AudioServerPlugInIOCycleInfo cycle{};
    std::array<std::int16_t, easy::samples> raw;
    raw.fill(123);
    CHECK(device->DoIOOperation(id, stream->GetID(), 0,
        kAudioServerPlugInIOOperationReadInput, easy::samples, &cycle,
        raw.data(), nullptr) == noErr);
    CHECK(std::all_of(raw.begin(), raw.end(), [](auto v) { return v == 0; }));

    auto render = [&](UInt32 client, float expected) {
        std::array<Float32, easy::samples> out;
        out.fill(10);
        CHECK(device->DoIOOperation(id, stream->GetID(), client,
            kAudioServerPlugInIOOperationProcessInput, easy::samples, &cycle,
            out.data(), nullptr) == noErr);
        CHECK(std::all_of(out.begin(), out.end(), [&](auto v) { return v == expected; }));
    };
    render(400, 0); // different UID
    render(0, 0);   // unknown client
    render(200, .25f);
    render(300, .25f);
    render(200, 0); // underrun
    CHECK(submit(100, data) == noErr);
    CHECK(submit(100, stop) == noErr);
    render(300, 0);
    CFRelease(stop);
    CFRelease(data);
    std::puts("Input-only HAL device, synthetic client isolation and stop passed.");
}
