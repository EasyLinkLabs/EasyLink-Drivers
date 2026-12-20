#pragma once
#include "CameraPipe.h"
#include <array>
#include <cstring>

namespace easylink::camera {
using Image = std::array<std::uint8_t, kFrameBytes>;
struct Packet {
    FrameHeader header;
    Image pixels;
};
static_assert(sizeof(Packet) == 32 + kFrameBytes);

// Shared by the Media Foundation DLL and the hardware-free protocol tests.
// Use fixed-size storage irrespective of what a pipe server declares.
class FrameCache {
    Image image_;
    std::uint64_t tick_ = 0;

public:
    FrameCache() noexcept { Clear(); }

    void Clear() noexcept {
        image_.fill(128);
        std::memset(image_.data(), 16, kWidth * kHeight);
        tick_ = 0;
    }

    bool Accept(const Packet& packet, std::uint64_t now) noexcept {
        if (!ValidHeader(packet.header) || !Fresh(packet.header.captureTickMs, now) ||
            packet.header.captureTickMs < tick_) {
            Clear();
            return false;
        }
        image_ = packet.pixels;
        tick_ = packet.header.captureTickMs;
        return true;
    }

    const Image& At(std::uint64_t now) noexcept {
        if (tick_ && !Fresh(tick_, now)) Clear();
        return image_;
    }
};
} // namespace easylink::camera
