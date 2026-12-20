#include "FrameCache.h"
#include <algorithm>
#include <memory>

using namespace easylink::camera;

static bool IsBlack(const Image& image) {
    const auto split = image.begin() + kWidth * kHeight;
    return std::all_of(image.begin(), split, [](auto b) { return b == 16; }) &&
           std::all_of(split, image.end(), [](auto b) { return b == 128; });
}

int main() {
    auto cache = std::make_unique<FrameCache>();
    auto packet = std::make_unique<Packet>();
    if (!IsBlack(cache->At(1))) return 1;
    packet->pixels.fill(72);
    packet->header.captureTickMs = 1234;
    if (!cache->Accept(*packet, 1234) || cache->At(1311) != packet->pixels) return 2;
    if (!IsBlack(cache->At(2235))) return 3;
    if (cache->Accept(*packet, 1233) || cache->Accept(*packet, 2235)) return 4;
    if (!cache->Accept(*packet, 1311)) return 5;
    packet->header.payloadBytes--;
    if (cache->Accept(*packet, 1311) || !IsBlack(cache->At(1311))) return 6;
    packet->header.payloadBytes++;
    packet->header.magic = 0;
    if (cache->Accept(*packet, 1311)) return 7;
    return 0;
}
