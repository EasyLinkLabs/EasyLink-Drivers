// SPDX-License-Identifier: Apache-2.0
#import "ELMicRenderer.h"
#include "EasyLinkMic.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <time.h>

namespace {
constexpr uint64_t lease = 1'500'000'000;
constexpr uint64_t maxAge = 30'000'000;
using Frame = std::array<int16_t, 480>;

uint64_t now() { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW); }

// WebRTC supplies one decoded 10 ms block. Accept native mono/stereo
// interleaved or planar buffers without allocating on the render thread.
bool convert(AVAudioPCMBuffer* buffer, Frame& out) {
    AVAudioFormat* format = buffer.format;
    const auto count = buffer.frameLength;
    const auto channels = format.channelCount;
    if (count < 80 || count > 480 || format.sampleRate != count * 100.0 ||
        (channels != 1 && channels != 2))
        return false;
    auto pcm = buffer.int16ChannelData;
    auto floats = buffer.floatChannelData;
    if ((!pcm && !floats) || !buffer.stride)
        return false;
    const auto stride = buffer.stride;
    auto sample = [&](size_t i) {
        float total = 0;
        for (size_t ch = 0; ch < channels; ++ch) {
            const float value = pcm ? pcm[ch][i * stride] : floats[ch][i * stride] * 32768.f;
            total += std::isfinite(value) ? std::clamp(value, -32768.f, 32767.f) : 0.f;
        }
        return total / channels;
    };
    for (size_t i = 0; i < out.size(); ++i) {
        const size_t at = i * count / out.size();
        const float weight = float(i * count % out.size()) / out.size();
        out[i] = static_cast<int16_t>(sample(at) * (1.f - weight) +
                                     sample(std::min<size_t>(at + 1, count - 1)) * weight);
    }
    return true;
}
}

@implementation ELMicRenderer {
    uint32_t _device;
    dispatch_queue_t _queue;
    dispatch_source_t _signal;
    std::atomic<uint64_t> _deadline;
    std::atomic<uint64_t> _lastGood;
    std::atomic_flag _busy;
    Frame _latest;
    uint64_t _arrival;
}

- (instancetype)initWithDevice:(uint32_t)device {
    if (!(self = [super init]) || !device) return nil;
    _device = device;
    _deadline.store(now() + lease);
    _lastGood.store(now());
    _busy.clear();
    _queue = dispatch_queue_create("io.easylinklabs.mic.sender", DISPATCH_QUEUE_SERIAL);
    _signal = dispatch_source_create(DISPATCH_SOURCE_TYPE_DATA_ADD, 0, 0, _queue);
    __weak ELMicRenderer* weakSelf = self;
    dispatch_source_set_event_handler(_signal, ^{ [weakSelf drain]; });
    dispatch_resume(_signal);
    return self;
}

- (BOOL)valid {
    const auto time = now();
    return time < _deadline.load() && time < _lastGood.load() + lease;
}

- (BOOL)renew {
    auto previous = _deadline.load();
    if (![self valid]) return NO;
    return _deadline.compare_exchange_strong(previous, now() + lease);
}

- (void)renderPCMBuffer:(AVAudioPCMBuffer*)buffer {
    Frame frame;
    if (![self valid] || !convert(buffer, frame) ||
        _busy.test_and_set(std::memory_order_acquire)) return;
    if (_deadline.load()) {
        _latest = frame;
        _arrival = now();
    }
    _busy.clear(std::memory_order_release);
    // GCD coalesces notifications. Never enqueue one block per packet.
    dispatch_source_merge_data(_signal, 1);
}

- (void)drain {
    if (_busy.test_and_set(std::memory_order_acquire)) return;
    const Frame frame = _latest;
    const auto arrival = _arrival;
    _arrival = 0;
    _busy.clear(std::memory_order_release);
    if (![self valid] || !arrival || now() - arrival > maxAge) return;
    if (el_mic_write(_device, frame.data(), frame.size()) != 0) {
        _deadline.store(0);
        el_mic_stop(_device);
    } else {
        _lastGood.store(now());
    }
}

- (void)close {
    if (!_signal || dispatch_source_testcancel(_signal)) return;
    _deadline.store(0);
    dispatch_source_cancel(_signal);
    // A final synchronous barrier ensures that no pending write can overtake
    // stop. This method runs on the control thread, never the audio callback.
    const auto device = _device;
    dispatch_sync(_queue, ^{ el_mic_stop(device); });
}
@end
