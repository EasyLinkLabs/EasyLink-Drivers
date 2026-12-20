#define __STDC_WANT_LIB_EXT1__ 1
#import "ELRemoteRenderer.h"
#import "Convert.h"
#import "Host/Writer.h"
#import <WebRTC/RTCI420Buffer.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>

// CLOCK_MONOTONIC_RAW on macOS advances across sleep. Enforce expiry on the
// decoder thread too, even if neither the Dart nor the Cocoa event loop runs.
static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW); }
static const uint64_t lease = 1500000000;

@implementation ELRemoteRenderer {
    NSLock *_lock;
    ELWriter *_writer;
    uint8_t *_pixels;
    uint64_t _deadline;
}

- (instancetype)initWithApproval:(BOOL)approved {
    if (!(self = [super init]) || !approved) return nil;
    _lock = [NSLock new];
    _pixels = malloc(ELRow * ELHeight);
    if (!_pixels || !(_writer = ELCameraOpen(true))) return nil;
    _deadline = now() + lease;
    return self;
}

- (BOOL)isCurrent {
    [_lock lock];
    BOOL valid = _writer && now() < _deadline;
    [_lock unlock];
    return valid;
}

- (BOOL)renew {
    [_lock lock];
    uint64_t time = now();
    BOOL valid = _writer && time < _deadline;
    if (valid) _deadline = time + lease;
    [_lock unlock];
    return valid;
}

- (void)setSize:(CGSize)size { (void)size; }

- (void)renderFrame:(RTCVideoFrame *)frame {
    if (!frame || ![_lock tryLock]) return;
    @autoreleasepool {
        uint64_t start = now();
        if (_writer && start < _deadline) {
            id<RTCI420Buffer> src = [frame.buffer toI420];
            ELI420 input = {src.width, src.height, src.strideY, src.strideU, src.strideV,
                            src.dataY, src.dataU, src.dataV};
            if (ELConvert(input, (int)frame.rotation, _pixels, ELRow * ELHeight)) {
                uint64_t end = now();
                if (end < _deadline && end - start < 100000000)
                    ELCameraPush(_writer, _pixels, ELRow, ELRow * ELHeight);
                // Wipe staging memory immediately, including failed/dropped pushes.
                memset_s(_pixels, ELRow * ELHeight, 0, ELRow * ELHeight);
            }
        }
    }
    [_lock unlock];
}

- (void)invalidate {
    [_lock lock];
    ELWriter *writer = _writer;
    _writer = NULL;
    free(_pixels);
    _pixels = NULL;
    [_lock unlock];
    if (writer) ELCameraClose(writer);
}

- (void)dealloc { [self invalidate]; }
@end
