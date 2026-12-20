// Exercise a real WebRTC frame and conversion. The sink is an in-process
// recorder so this test cannot request camera access or start a CMIO device.
#import "ELRemoteRenderer.h"
#import "Host/Writer.h"
#import <WebRTC/RTCCVPixelBuffer.h>
#import <WebRTC/RTCVideoFrame.h>
#include <assert.h>
#include <stdio.h>

struct ELWriter { unsigned pushes; };
static struct ELWriter sink;
static unsigned opened, closed;

ELWriter *ELCameraOpen(bool approved) {
    assert(approved);
    ++opened;
    return &sink;
}
bool ELCameraPush(ELWriter *writer, const uint8_t *pixels, size_t stride, size_t length) {
    assert(writer == &sink && ELValidLayout(stride, length));
    // Input left half white, right half black. Rotate clockwise to portrait.
    assert(pixels[640 * 4] > 245 && pixels[640 * 4 + 3] == 255);
    assert(pixels[640 * 4 + 719 * stride] < 5);
    assert(pixels[0] == 0 && pixels[3] == 255);
    ++writer->pushes;
    return true;
}
void ELCameraClose(ELWriter *writer) {
    assert(writer == &sink);
    ++closed;
}

static RTCVideoFrame *frame(int64_t time) {
    CVPixelBufferRef image = NULL;
    CVReturn rc = CVPixelBufferCreate(NULL, 32, 16,
        kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, NULL, &image);
    assert(rc == kCVReturnSuccess && image);
    assert(!CVPixelBufferLockBaseAddress(image, 0));
    for (int y = 0; y < 16; ++y) {
        uint8_t *row = CVPixelBufferGetBaseAddressOfPlane(image, 0);
        row += y * CVPixelBufferGetBytesPerRowOfPlane(image, 0);
        memset(row, 235, 16);
        memset(row + 16, 16, 16);
    }
    memset(CVPixelBufferGetBaseAddressOfPlane(image, 1), 128,
           8 * CVPixelBufferGetBytesPerRowOfPlane(image, 1));
    CVPixelBufferUnlockBaseAddress(image, 0);
    RTCCVPixelBuffer *buffer = [[RTCCVPixelBuffer alloc] initWithPixelBuffer:image];
    CFRelease(image);
    return [[RTCVideoFrame alloc] initWithBuffer:buffer rotation:RTCVideoRotation_90
                                    timeStampNs:time];
}

int main(void) {
    @autoreleasepool {
        assert(![[ELRemoteRenderer alloc] initWithApproval:NO] && !opened);
        ELRemoteRenderer *renderer = [[ELRemoteRenderer alloc] initWithApproval:YES];
        assert(opened == 1 && [renderer isCurrent]);
        [renderer renderFrame:frame(1000000000)];
        [renderer renderFrame:frame(1000000000)]; // duplicate
        [renderer renderFrame:frame(900000000)];  // out of order
        assert(sink.pushes == 1 && [renderer renew]);
        [renderer renderFrame:frame(2000000000)];
        [renderer invalidate];
        [renderer renderFrame:frame(3000000000)];
        assert(sink.pushes == 2 && ![renderer renew] && closed == 1);
        renderer = [[ELRemoteRenderer alloc] initWithApproval:YES];
        [NSThread sleepForTimeInterval:1.6];
        [renderer renderFrame:frame(4000000000)];
        assert(![renderer renew] && sink.pushes == 2);
        [renderer invalidate];
        assert(closed == 2);
        puts("PASS: WebRTC NV12 frame, rotation, duplicate rejection, stop and lease expiry");
    }
}
