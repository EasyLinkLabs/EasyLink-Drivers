#pragma once

#include "CameraPipe.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace easylink {
#ifdef EASYLINK_LAB_AUDIO
// One 10 ms signed PCM16 stereo block for the dedicated WASAPI input.
struct AudioBlock {
    std::array<int16_t, 960> samples;
};

inline bool ToStereo(const void* data, int bits, int rate, size_t channels,
                   size_t frames, AudioBlock& output) {
    if (!data || bits != 16 || (channels != 1 && channels != 2) ||
        rate < 8000 || rate > 96000 || frames * 100 != static_cast<size_t>(rate) ||
        frames > 960) return false;
    const auto* src = static_cast<const int16_t*>(data);
    for (size_t i = 0; i < 480; ++i) {
        const size_t index = i * frames / 480;
        const size_t next = std::min(index + 1, frames - 1);
        const int weight = static_cast<int>(i * frames % 480);
        for (size_t channel = 0; channel < 2; ++channel) {
            const size_t c = channels == 1 ? 0 : channel;
            output.samples[i * 2 + channel] = static_cast<int16_t>((
                src[index * channels + c] * (480 - weight) + src[next * channels + c] * weight) / 480);
        }
    }
    return true;
}

#endif

struct VideoBlock {
    camera::FrameHeader header;
    std::array<uint8_t, camera::kFrameBytes> pixels;
};
static_assert(sizeof(VideoBlock) == sizeof(camera::FrameHeader) + camera::kFrameBytes);

struct I420 {
    int w, h, angle;
    const uint8_t *y, *u, *v;
    int dy, du, dv;
};

// Respect padded strides and rotation. Fit portrait cameras without cropping,
// stretching faces or leaving pixels from the previous frame in the bars.
inline bool ToNv12(const I420& src, VideoBlock& output, bool mirror = false) {
    if (src.w < 2 || src.w > 8192 || src.h < 2 || src.h > 8192 ||
        !src.y || !src.u || !src.v || src.dy < src.w ||
        src.du < (src.w + 1) / 2 || src.dv < (src.w + 1) / 2 ||
        src.dy > 32768 || src.du > 32768 || src.dv > 32768 ||
        src.angle < 0 || src.angle > 270 || src.angle % 90 != 0) return false;
    constexpr int width = camera::kWidth, height = camera::kHeight;
    auto* y = output.pixels.data();
    auto* uv = y + width * height;
    if (src.angle == 0 && src.w == width && src.h == height) {
        for (int i = 0; i < height; ++i) {
            const auto* row = src.y + i * src.dy;
            if (mirror) std::reverse_copy(row, row + width, y + i * width);
            else std::memcpy(y + i * width, row, width);
        }
        for (int i = 0; i < height / 2; ++i) {
            for (int j = 0; j < width / 2; ++j) {
                const int x = mirror ? width - 2 - j * 2 : j * 2;
                uv[i * width + x] = src.u[i * src.du + j];
                uv[i * width + x + 1] = src.v[i * src.dv + j];
            }
        }
        return true;
    }
    std::memset(y, 16, width * height);
    std::memset(uv, 128, width * height / 2);
    const bool swap = src.angle == 90 || src.angle == 270;
    const int w = swap ? src.h : src.w, h = swap ? src.w : src.h;
    const int dw = std::min(width, height * w / h) & ~1;
    const int dh = std::min(height, width * h / w) & ~1;
    if (!dw || !dh) return false;
    const int left = ((width - dw) / 2) & ~1;
    const int top = ((height - dh) / 2) & ~1;
    for (int j = 0; j < dh; ++j) {
        const int b = j * h / dh;
        for (int i = 0; i < dw; ++i) {
            const int a = i * w / dw;
            int sx = a, sy = b;
            if (src.angle == 90) { sx = b; sy = src.h - 1 - a; }
            if (src.angle == 180) { sx = src.w - 1 - a; sy = src.h - 1 - b; }
            if (src.angle == 270) { sx = src.w - 1 - b; sy = a; }
            // Mirror after rotation and fitting. Move each UV pair together.
            const int x = mirror ? width - 1 - left - i : left + i;
            y[(top + j) * width + x] = src.y[sy * src.dy + sx];
            if (((i | j) & 1) == 0) {
                auto* pair = uv + (top + j) / 2 * width + (x & ~1);
                pair[0] = src.u[sy / 2 * src.du + sx / 2];
                pair[1] = src.v[sy / 2 * src.dv + sx / 2];
            }
        }
    }
    return true;
}
} // namespace easylink
