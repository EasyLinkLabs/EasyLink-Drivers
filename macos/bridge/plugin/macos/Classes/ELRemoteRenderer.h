#import <WebRTC/WebRTC.h>

// One renderer per user gesture. Never retarget a renderer to another track.
@interface ELRemoteRenderer : NSObject<RTCVideoRenderer>
- (instancetype)initWithApproval:(BOOL)approved;
- (BOOL)isCurrent;
- (BOOL)renew;
- (void)invalidate;
@end
