#include "../Shared/Frame.h"
#include "../Host/Writer.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    // No activation, stream lookup, real capture hardware, or user data.
    assert(ELCameraOpen(false) == NULL);
    const size_t stride = ELRow + 64, length = stride * ELHeight;
    uint8_t *raw = calloc(1, length);
    assert(raw);
    assert(!ELNewImage(raw, stride, length - 1));
    raw[stride + 1] = 208;
    CVPixelBufferRef original = ELNewImage(raw, stride, length);
    assert(original);
    free(raw);
    CMTime stamp = CMTimeMake(1, 30);
    CMSampleBufferRef sample = ELNewSample(original, stamp);
    CFRelease(original);
    assert(sample && CMTimeCompare(CMSampleBufferGetPresentationTimeStamp(sample), stamp) == 0);
    CVPixelBufferRef copy = ELCopyImage(sample);
    assert(copy && copy != CMSampleBufferGetImageBuffer(sample));
    CFRelease(sample);
    assert(CVPixelBufferLockBaseAddress(copy, kCVPixelBufferLock_ReadOnly) == kCVReturnSuccess);
    const uint8_t *data = CVPixelBufferGetBaseAddress(copy);
    assert(data[CVPixelBufferGetBytesPerRow(copy) + 1] == 208 && data[3] == 255);
    CVPixelBufferUnlockBaseAddress(copy, kCVPixelBufferLock_ReadOnly);
    CFRelease(copy);

    CVPixelBufferRef blank = ELNewImage(NULL, 0, 0);
    assert(blank);
    assert(CVPixelBufferLockBaseAddress(blank, kCVPixelBufferLock_ReadOnly) == kCVReturnSuccess);
    data = CVPixelBufferGetBaseAddress(blank);
    for (size_t y = 0; y < ELHeight; ++y) {
        for (size_t x = 0; x < ELRow; x += 4) {
            size_t i = y * CVPixelBufferGetBytesPerRow(blank) + x;
            assert(!data[i] && !data[i + 1] && !data[i + 2] && data[i + 3] == 255);
        }
    }
    CVPixelBufferUnlockBaseAddress(blank, kCVPixelBufferLock_ReadOnly);
    CFRelease(blank);
    puts("PASS BGRA independent storage, stride, timestamp and opaque black");
}
