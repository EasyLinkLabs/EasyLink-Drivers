// SPDX-License-Identifier: Apache-2.0
#import "ELMicRenderer.h"
#include "EasyLinkMic.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failure line %d: %s\n", \
    __LINE__, #x); std::abort(); } } while (false)

namespace {
std::atomic<int> writes{0}, stops{0}, expected{8192};
std::atomic<bool> fail{false};
dispatch_semaphore_t received;
}

// Replace only the HAL boundary. Test never opens a physical or virtual device.
int32_t el_mic_write(uint32_t id, const int16_t* pcm, uint32_t count) {
    CHECK(id == 21 && count == 480);
    CHECK(std::all_of(pcm, pcm + count, [](int value) { return value == expected.load(); }));
    ++writes;
    dispatch_semaphore_signal(received);
    return fail ? -1 : 0;
}

int32_t el_mic_stop(uint32_t id) {
    CHECK(id == 21);
    ++stops;
    return 0;
}

static void waitForWrite() {
    CHECK(dispatch_semaphore_wait(received, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC)) == 0);
}

int main() {
    @autoreleasepool {
        received = dispatch_semaphore_create(0);
        ELMicRenderer* sink = [[ELMicRenderer alloc] initWithDevice:21];
        id<RTCAudioRenderer> callback = sink;
        auto* stereo = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatInt16
            sampleRate:16000 channels:2 interleaved:YES];
        auto* input = [[AVAudioPCMBuffer alloc] initWithPCMFormat:stereo frameCapacity:160];
        input.frameLength = 160;
        for (int i = 0; i < 160; ++i) {
            input.int16ChannelData[0][i * 2] = 0;
            input.int16ChannelData[0][i * 2 + 1] = 16384;
        }
        [callback renderPCMBuffer:input];
        waitForWrite();
        CHECK([sink renew]);
        expected = -16384;
        auto* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000 channels:1];
        auto* mono = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:480];
        mono.frameLength = 480;
        std::fill_n(mono.floatChannelData[0], 480, -0.5f);
        [callback renderPCMBuffer:mono];
        waitForWrite();
        mono.frameLength = 1;
        [callback renderPCMBuffer:mono]; // malformed sample count
        [sink close];
        [sink close];
        CHECK(![sink renew] && writes == 2 && stops == 1);
        mono.frameLength = 480;
        [callback renderPCMBuffer:mono]; // stale callback after stop

        sink = [[ELMicRenderer alloc] initWithDevice:21];
        usleep(1'600'000);
        CHECK(![sink renew]);
        [sink renderPCMBuffer:mono];
        [sink close];
        CHECK(writes == 2 && stops == 2);

        sink = [[ELMicRenderer alloc] initWithDevice:21];
        CHECK([sink renewMuted:YES]);
        const int before = writes;
        for (int i = 0; i < 4; ++i) {
            [sink renderPCMBuffer:mono];
            usleep(420'000);
            CHECK([sink renewMuted:YES] && writes == before);
        }
        CHECK([sink renewMuted:NO]);
        [sink renderPCMBuffer:mono];
        waitForWrite();
        CHECK(writes == before + 1);
        [sink close];
        [sink renderPCMBuffer:mono];
        CHECK(![sink renewMuted:NO] && writes == before + 1);

        fail = true;
        sink = [[ELMicRenderer alloc] initWithDevice:21];
        [sink renderPCMBuffer:mono];
        waitForWrite();
        for (int i = 0; [sink valid] && i < 100; ++i) usleep(1'000);
        CHECK(![sink renew] && writes == 4 && [sink failure] == -1);
        [sink close];
        CHECK(stops >= 3);
        puts("Real RTCAudioRenderer, PCM conversion, explicit stop, lease and write failure passed.");
    }
}
