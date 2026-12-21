#pragma once

#include <cstdint>
#include <type_traits>

// v1: byte-mode Windows named pipe. Little-endian header followed by a full
// top-down, tightly packed BT.709 limited-range NV12 image (Y, then UV).
namespace easylink::camera {
// Append the canonical TokenUser SID on each end. The name routes only.
// Authorization still depends on the ACL and owner verification.
inline constexpr wchar_t kPipeName[] = LR"(\\.\pipe\EasyLinkCamera-v1-)";
#ifdef EL_CAMERA_TEST_PIPE
inline constexpr wchar_t kTestPipe[] = LR"(\\.\pipe\EasyLinkCamera-UnitTest-v1)";
#endif

inline constexpr std::uint32_t kWidth = 1280;
inline constexpr std::uint32_t kHeight = 720;
inline constexpr std::uint32_t kFrameBytes = kWidth * kHeight * 3 / 2;
inline constexpr std::uint32_t kFps = 30;
inline constexpr std::uint32_t kMagic = 0x31434C45; // ELC1
inline constexpr std::uint64_t kMaxAgeMs = 1000;

struct FrameHeader {
    std::uint32_t magic = kMagic;
    std::uint32_t version = 1;
    std::uint32_t width = kWidth;
    std::uint32_t height = kHeight;
    std::uint32_t payloadBytes = kFrameBytes;
    std::uint32_t reserved = 0;
    std::uint64_t captureTickMs = 0; // GetTickCount64() on this host
};
static_assert(sizeof(FrameHeader) == 32 && std::is_trivially_copyable_v<FrameHeader>);

inline bool ValidHeader(const FrameHeader& h) noexcept {
    return h.magic == kMagic && h.version == 1 && h.width == kWidth &&
           h.height == kHeight && h.payloadBytes == kFrameBytes && h.reserved == 0;
}

inline bool Fresh(std::uint64_t tick, std::uint64_t now) noexcept {
    return tick != 0 && tick <= now && now - tick <= kMaxAgeMs;
}
} // namespace easylink::camera
