#include "MediaBlocks.h"
#include <iostream>
#include <memory>
#include <vector>

int main() {
    using namespace easylink;
    // No camera or microphone access. Exercise the 720p direct path with padding.
    constexpr int stride = 1296, height = 720, uv = stride / 2;
    auto frame = std::make_unique<VideoBlock>();
    std::vector<uint8_t> y(stride * height, 91), u(uv * height / 2, 41),
                         v(uv * height / 2, 201);
    for (int i = 0; i < height; ++i) y[i * stride + 1280] = 18;
    I420 source{1280, height, 0, y.data(), u.data(), v.data(), stride, uv, uv};
    if (!ToNv12(source, *frame) || !camera::ValidHeader(frame->header)) return 1;
    constexpr int offset = 1280 * height;
    for (int i = 0; i < offset; ++i) if (frame->pixels[i] != 91) return 2;
    for (int i = 0; i < offset / 2; i += 2) {
        if (frame->pixels[offset + i] != 41 || frame->pixels[offset + i + 1] != 201) return 3;
    }
    source.angle = 90;
    for (int i = 0; i < height; ++i) {
        std::fill_n(&y[i * stride], 640, 65);
        std::fill_n(&y[i * stride + 640], 640, 190);
    }
    if (!ToNv12(source, *frame) || frame->pixels[0] != 16 ||
        frame->pixels[offset] != 128 || frame->pixels[640] != 65 ||
        frame->pixels[offset - 640] != 190) return 4;
    source.angle = 270;
    if (!ToNv12(source, *frame) || frame->pixels[640] != 190 ||
        frame->pixels[offset - 640] != 65) return 5;
    source.dv = 16;
    if (ToNv12(source, *frame)) return 6;
    auto mirrored = std::make_unique<VideoBlock>();
    for (const int w : {1280, 1920}) {
        const int h = w * 9 / 16;
        const int p = w + 16, c = p / 2;
        y.resize(p * h);
        u.resize(c * h / 2);
        v.resize(c * h / 2);
        for (int i = 0; i < p * h; ++i)
            y[i] = static_cast<uint8_t>(16 + ((i / p + i % p) % 200));
        for (int i = 0; i < c * h / 2; ++i) {
            u[i] = static_cast<uint8_t>(16 + ((i / c + i % c) % 80));
            v[i] = static_cast<uint8_t>(150 + ((i / c + i % c) % 80));
        }
        for (const int angle : {0, 90, 180, 270}) {
            const I420 input{w, h, angle, y.data(), u.data(), v.data(), p, c, c};
            if (!ToNv12(input, *frame) || !ToNv12(input, *mirrored, true)) return 12;
            for (int i = 0; i < offset; ++i) {
                const int x = i % 1280;
                if (frame->pixels[i] != mirrored->pixels[i + 1279 - x * 2]) return 13;
            }
            for (int i = offset; i < offset * 3 / 2; i += 2) {
                const int other = i + 1278 - (i % 1280) * 2;
                if (frame->pixels[i] != mirrored->pixels[other] ||
                    frame->pixels[i + 1] != mirrored->pixels[other + 1]) return 14;
            }
        }
    }
    std::array<int16_t, 960> pcm{};
    AudioBlock audio;
    for (int i = 0; i < 960; ++i) pcm[i] = static_cast<int16_t>(i - 480);
    if (!ToStereo(pcm.data(), 16, 48000, 2, 480, audio) || audio.samples != pcm) return 7;
    if (!ToStereo(pcm.data(), 16, 48000, 1, 480, audio)) return 8;
    for (int i = 0; i < 480; ++i) {
        if (audio.samples[2 * i] != pcm[i] || audio.samples[2 * i + 1] != pcm[i]) return 9;
    }
    if (ToStereo(pcm.data(), 32, 48000, 1, 480, audio) ||
        ToStereo(nullptr, 16, 48000, 1, 480, audio) ||
        ToStereo(pcm.data(), 16, 48000, 1, 0, audio)) return 10;
    if (!ToStereo(pcm.data(), 16, 16000, 1, 160, audio) ||
        audio.samples[6] != pcm[1] || audio.samples[959] != pcm[159]) return 11;
    std::cout << "Padded 720/1080 I420, rotated and mirrored NV12, letterbox, mono/stereo PCM and malformed input OK\n";
}
