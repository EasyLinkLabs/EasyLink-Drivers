#include "Frame.h"
#include <string.h>

CVPixelBufferRef ELNewImage(const uint8_t *bgra, size_t stride, size_t length) {
    if (bgra && !ELValidLayout(stride, length)) return NULL;
    const void *keys[] = {kCVPixelBufferIOSurfacePropertiesKey};
    // Core Video can populate a mutable copy before invoking IOSurfaceCreate.
    // Even an empty dictionary must retain the keys and values it receives.
    CFDictionaryRef empty = CFDictionaryCreate(NULL, NULL, NULL, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!empty) return NULL;
    const void *values[] = {empty};
    CFDictionaryRef attrs = CFDictionaryCreate(
        NULL, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(empty);
    if (!attrs) return NULL;
    CVPixelBufferRef image = NULL;
    CVReturn status = CVPixelBufferCreate(NULL, ELWidth, ELHeight, kCVPixelFormatType_32BGRA,
                                         attrs, &image);
    CFRelease(attrs);
    if (status != kCVReturnSuccess) return NULL;
    if (CVPixelBufferLockBaseAddress(image, 0) != kCVReturnSuccess) {
        CFRelease(image);
        return NULL;
    }
    uint8_t *pixels = CVPixelBufferGetBaseAddress(image);
    size_t row = CVPixelBufferGetBytesPerRow(image);
    if (!pixels || row < ELRow) {
        CVPixelBufferUnlockBaseAddress(image, 0);
        CFRelease(image);
        return NULL;
    }
    for (size_t y = 0; y < ELHeight; y++) {
        uint8_t *line = pixels + y * row;
        memset(line, 0, row);
        if (bgra) memcpy(line, bgra + y * stride, ELRow);
        for (size_t x = 3; x < ELRow; x += 4) line[x] = 255;
    }
    CVPixelBufferUnlockBaseAddress(image, 0);
    return image;
}

CMSampleBufferRef ELNewSample(CVPixelBufferRef image, CMTime when) {
    CMVideoFormatDescriptionRef format = NULL;
    if (!image || CMVideoFormatDescriptionCreateForImageBuffer(NULL, image, &format) != noErr)
        return NULL;
    CMSampleTimingInfo timing = {CMTimeMake(1, ELFPS), when, kCMTimeInvalid};
    CMSampleBufferRef sample = NULL;
    OSStatus err = CMSampleBufferCreateReadyWithImageBuffer(NULL, image, format, &timing, &sample);
    CFRelease(format);
    return err == noErr ? sample : NULL;
}

CVPixelBufferRef ELCopyImage(CMSampleBufferRef sample) {
    CVPixelBufferRef image = CMSampleBufferGetImageBuffer(sample);
    if (!image || CVPixelBufferGetPixelFormatType(image) != kCVPixelFormatType_32BGRA ||
        CVPixelBufferGetWidth(image) != ELWidth || CVPixelBufferGetHeight(image) != ELHeight ||
        CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
        return NULL;
    const uint8_t *pixels = CVPixelBufferGetBaseAddress(image);
    CVPixelBufferRef copy = pixels ? ELNewImage(pixels, CVPixelBufferGetBytesPerRow(image),
                                               CVPixelBufferGetDataSize(image)) : NULL;
    CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
    return copy;
}
