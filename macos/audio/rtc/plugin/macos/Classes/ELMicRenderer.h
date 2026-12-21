// SPDX-License-Identifier: Apache-2.0
#import <WebRTC/RTCAudioRenderer.h>

// One instance per explicit grant. Closing it permanently invalidates that grant.
@interface ELMicRenderer : NSObject <RTCAudioRenderer>
- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithDevice:(uint32_t)device;
- (BOOL)renew;
- (BOOL)renewMuted:(BOOL)muted;
- (int32_t)failure;
- (BOOL)valid;
- (void)close;
@end
