#include "Convert.h"

static uint8_t clip(int value) {
    return value < 0 ? 0 : value > 255 * 256 ? 255 : (uint8_t)(value / 256);
}

// Inverse-map a centered, aspect-fitted 0/90/180/270 degree clockwise rotation.
// Do not crop, sample outside odd planes, or reuse letterbox pixels.
bool ELConvert(ELI420 src, int rotation, uint8_t *dst, size_t capacity) {
    return ELConvertMirrored(src, rotation, false, dst, capacity);
}

bool ELConvertMirrored(ELI420 src, int rotation, bool mirror, uint8_t *dst, size_t capacity) {
    const int w = src.width, h = src.height;
    if (!src.y || !src.u || !src.v || !dst || capacity < ELRow * ELHeight ||
        w < 1 || w > 8192 || h < 1 || h > 8192 ||
        src.strideY < w || src.strideY > 32768 ||
        src.strideU < (w + 1) / 2 || src.strideU > 32768 ||
        src.strideV < (w + 1) / 2 || src.strideV > 32768 ||
        (rotation != 0 && rotation != 90 && rotation != 180 && rotation != 270))
        return false;
    bool swap = rotation == 90 || rotation == 270;
    int rw = swap ? h : w, rh = swap ? w : h;
    int dw = ELWidth, dh = ELHeight;
    if (rw * ELHeight <= rh * ELWidth) dw = ELHeight * rw / rh;
    else dh = ELWidth * rh / rw;
    if (dw < 1 || dh < 1) return false;
    int left = (ELWidth - dw) / 2, top = (ELHeight - dh) / 2;
    int columns[ELWidth];
    for (int i = 0; i < dw; ++i) columns[i] = (2 * i + 1) * rw / (2 * dw);
    for (int y = 0; y < ELHeight; ++y) {
        int ry = (2 * (y - top) + 1) * rh / (2 * dh);
        for (int outX = 0; outX < ELWidth; ++outX, dst += 4) {
            // Mirror the displayed frame, after rotation and fitting.
            int x = mirror ? ELWidth - 1 - outX : outX;
            dst[3] = 255;
            if (x < left || x >= left + dw || y < top || y >= top + dh) {
                dst[0] = dst[1] = dst[2] = 0;
                continue;
            }
            int rx = columns[x - left];
            int sx = swap ? ry : rx, sy = swap ? rx : ry;
            if (rotation == 180 || rotation == 270) sx = w - 1 - sx;
            if (rotation == 90 || rotation == 180) sy = h - 1 - sy;
            // Limited range BT.601, BGRA in byte order.
            int luma = (src.y[sy * src.strideY + sx] - 16) * 298 + 128;
            int u = src.u[(sy / 2) * src.strideU + sx / 2] - 128;
            int v = src.v[(sy / 2) * src.strideV + sx / 2] - 128;
            dst[0] = clip(luma + 516 * u);
            dst[1] = clip(luma - 100 * u - 208 * v);
            dst[2] = clip(luma + 409 * v);
        }
    }
    return true;
}
