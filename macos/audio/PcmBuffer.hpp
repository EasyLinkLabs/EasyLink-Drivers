// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <thread>

namespace easy {

constexpr unsigned rate = 48000;
constexpr unsigned samples = rate / 100; // WebRTC 10 ms
constexpr unsigned frameBytes = samples * sizeof(std::int16_t);
constexpr unsigned capacity = 6;
constexpr std::uint64_t expiryNs = 80'000'000;

struct Source {
    std::uint32_t uid;
    std::int32_t pid;

    bool valid() const { return uid != 0 && pid > 0; }
    bool operator==(Source other) const { return uid == other.uid && pid == other.pid; }
};

// Each meeting application has its own cursor. A slow reader never blocks a writer.
struct Cursor {
    std::uint64_t position = 0;
};

class PcmBuffer {
    struct Packet {
        std::array<std::int16_t, samples> pcm{};
        std::uint64_t arrival = 0;
    };

    std::array<Packet, capacity> ring_{};
    std::uint64_t head_ = 0;
    std::uint64_t tail_ = 0;
    Source source_{};
    std::atomic_flag busy_ = ATOMIC_FLAG_INIT;

    // Only the non-realtime property setter may wait. The audio callback
    // attempts a single atomic exchange and falls back to silence.
    void lockWriter() {
        while (busy_.test_and_set(std::memory_order_acquire))
            std::this_thread::yield();
    }

    void unlock() { busy_.clear(std::memory_order_release); }

    void clear() {
        ring_ = {};
        source_ = {};
        head_ = tail_; // absolute offsets never rewind when a session changes
    }

    void expire(std::uint64_t now) {
        while (head_ < tail_) {
            auto& oldest = ring_[head_ % capacity];
            // A callback can sample the clock and be preempted before
            // taking the flag. A newer write must not look expired.
            if (now < oldest.arrival || now - oldest.arrival < expiryNs)
                break;
            oldest = {};
            ++head_;
        }
        if (head_ == tail_)
            source_ = {};
    }

public:
    // The wire format is exactly one little-endian mono Int16 frame.
    // An empty packet is the authenticated sender's stop command.
    bool submit(Source source, const void* data, std::size_t bytes, std::uint64_t now) {
        if (!source.valid() || (bytes && (!data || bytes != frameBytes)))
            return false;

        lockWriter();
        expire(now);
        if (source_.valid() && !(source_ == source)) {
            unlock();
            return false;
        }
        if (!bytes) {
            clear();
        } else {
            source_ = source;
            if (tail_ - head_ == capacity)
                ++head_;
            auto& next = ring_[tail_++ % capacity];
            std::memcpy(next.pcm.data(), data, frameBytes);
            next.arrival = now;
        }
        unlock();
        return true;
    }

    // Core Audio ProcessInput uses canonical interleaved Float32.
    void render(std::uint32_t uid, Cursor& cursor, float* out, std::size_t count,
                std::uint64_t now) {
        std::fill_n(out, count, 0.0f);
        if (!uid || busy_.test_and_set(std::memory_order_acquire))
            return;

        expire(now);
        if (source_.uid == uid) {
            cursor.position = std::max(cursor.position, head_ * samples);
            while (count && cursor.position / samples < tail_) {
                const auto& current = ring_[(cursor.position / samples) % capacity];
                const auto offset = cursor.position % samples;
                const auto take = std::min<std::size_t>(count, samples - offset);
                for (std::size_t i = 0; i < take; ++i)
                    *out++ = current.pcm[offset + i] / 32768.0f;
                cursor.position += take;
                count -= take;
            }
        }
        unlock();
    }
};

} // namespace easy
