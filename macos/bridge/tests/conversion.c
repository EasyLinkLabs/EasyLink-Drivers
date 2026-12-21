#include "Convert.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t image[ELRow * ELHeight], mirror[ELRow * ELHeight];
static uint8_t blue(int x, int y) {
    assert(image[y * ELRow + x * 4 + 3] == 255);
    return image[y * ELRow + x * 4];
}

int main(void) {
    // Odd luma and chroma sizes, non-contiguous rows, bright upper-left corner.
    uint8_t y[] = {235, 16, 16, 0, 16, 16, 16, 0, 16, 16, 16, 0};
    uint8_t u[] = {128, 128, 0, 128, 128};
    uint8_t v[] = {128, 128, 128, 128};
    ELI420 src = {3, 3, 4, 3, 2, y, u, v};
    for (int rotation = 0; rotation < 360; rotation += 90) {
        memset(image, 255, sizeof image);
        assert(ELConvert(src, rotation, image, sizeof image));
        assert(ELConvertMirrored(src, rotation, true, mirror, sizeof mirror));
        for (int row = 0; row < ELHeight; ++row)
            for (int col = 0; col < ELWidth; ++col)
                assert(!memcmp(image + row * ELRow + col * 4,
                               mirror + row * ELRow + (ELWidth - 1 - col) * 4, 4));
        assert(blue(0, 0) == 0 && blue(1279, 719) == 0);
        assert(blue(280, 0) == (rotation == 0 ? 255 : 0));
        assert(blue(999, 0) == (rotation == 90 ? 255 : 0));
        assert(blue(999, 719) == (rotation == 180 ? 255 : 0));
        assert(blue(280, 719) == (rotation == 270 ? 255 : 0));
    }
    // Approximate red BT.601 in BGRA byte order.
    y[0] = 81; u[0] = 90; v[0] = 240;
    assert(ELConvert(src, 0, image, sizeof image));
    assert(blue(280, 0) == 0 && image[280 * 4 + 2] >= 254);
    assert(!ELConvert(src, 45, image, sizeof image));
    assert(!ELConvert(src, 0, image, sizeof image - 1));
    src.strideU = 1;
    assert(!ELConvert(src, 0, image, sizeof image));
    src.width = INT32_MAX;
    assert(!ELConvert(src, 0, image, sizeof image));
    puts("PASS: I420 layout, color, letterbox, rotation, mirror and invalid inputs");
}
