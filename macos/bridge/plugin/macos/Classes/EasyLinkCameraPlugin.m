#import "EasyLinkCameraPlugin.h"
#import "ELRemoteRenderer.h"
#import "Host/Writer.h"
#import <flutter_webrtc/FlutterWebRTCPlugin.h>
#import <AppKit/AppKit.h>

// Never use trackForId or a global singleton. They can resolve local capture
// and tracks from unrelated Flutter engines.
static RTCVideoTrack *remoteVideo(RTCPeerConnection *pc, NSString *identifier,
                                  NSString **receiverID) {
    if (!pc || pc.connectionState != RTCPeerConnectionStateConnected) return nil;
    RTCVideoTrack *found = nil;
    for (RTCRtpReceiver *receiver in pc.receivers) {
        RTCMediaStreamTrack *track = receiver.track;
        if (![track.trackId isEqualToString:identifier]) continue;
        if (found || ![track isKindOfClass:RTCVideoTrack.class] ||
            !track.isEnabled || track.readyState != RTCMediaStreamTrackStateLive)
            return nil;
        if (!receiver.receiverId.length) return nil;
        *receiverID = receiver.receiverId;
        found = (RTCVideoTrack *)track;
    }
    return found;
}

@implementation EasyLinkCameraPlugin {
    __weak NSObject<FlutterBinaryMessenger> *_messenger;
    NSString *_connection;
    NSString *_receiver;
    RTCPeerConnection *_pc;
    RTCVideoTrack *_video;
    ELRemoteRenderer *_renderer;
    NSTimer *_watchdog;
    NSString *_status;
}

+ (void)registerWithRegistrar:(NSObject<FlutterPluginRegistrar> *)registrar {
    EasyLinkCameraPlugin *plugin = [self new];
    plugin->_messenger = registrar.messenger;
    FlutterMethodChannel *channel = [FlutterMethodChannel
        methodChannelWithName:@"EasyLink.VideoOutput" binaryMessenger:registrar.messenger];
    [registrar addMethodCallDelegate:plugin channel:channel];
    [registrar publish:plugin];
    [NSWorkspace.sharedWorkspace.notificationCenter addObserver:plugin selector:@selector(cancel:)
        name:NSWorkspaceWillSleepNotification object:nil];
    for (NSString *name in @[NSApplicationWillTerminateNotification, NSApplicationDidHideNotification,
                             NSWindowDidMiniaturizeNotification])
        [NSNotificationCenter.defaultCenter addObserver:plugin selector:@selector(cancel:)
                                                  name:name object:nil];
}

- (void)stop {
    [_watchdog invalidate];
    _watchdog = nil;
    [_renderer invalidate];
    if (_renderer) [_video removeRenderer:_renderer];
    _renderer = nil;
    _video = nil;
    _connection = nil;
    _receiver = nil;
    _pc = nil;
}

- (void)cancel:(NSNotification *)notification { [self stop]; }
- (void)detachFromEngineForRegistrar:(NSObject<FlutterPluginRegistrar> *)registrar {
    [self stop];
    _messenger = nil;
}
- (void)dealloc { [self stop]; }

- (RTCPeerConnection *)peer:(NSString *)key {
    NSObject<FlutterBinaryMessenger> *messenger = _messenger;
    if (!messenger) return nil;
    return [FlutterWebRTCPlugin instanceForMessenger:messenger].peerConnections[key];
}

// Main thread only. A blocked main thread cannot extend the render lease.
- (BOOL)valid {
    NSString *receiver = nil;
    return _renderer && [self peer:_connection] == _pc &&
        _video.isEnabled && _video.readyState == RTCMediaStreamTrackStateLive &&
        remoteVideo(_pc, _video.trackId, &receiver) && [_receiver isEqualToString:receiver];
}

- (BOOL)command:(NSDictionary *)args {
    if (![args isKindOfClass:NSDictionary.class] || ![args[@"kind"] isEqual:@"video"])
        return NO;
    NSString *connection = args[@"connection"], *track = args[@"track"];
    if (![connection isKindOfClass:NSString.class] || !connection.length ||
        [connection isEqualToString:@"local"] ||
        ![track isKindOfClass:NSString.class] || !track.length) return NO;
    id action = args[@"action"];
    BOOL mirror = args[@"mirror"] == (__bridge id)kCFBooleanTrue;
    if ([action isEqual:@"start"]) {
        // StandardMessageCodec uses CFBoolean for Dart true. Reject 1 and strings.
        _status = _renderer ? @"busy" : @"unavailable";
        if (_renderer || args[@"confirmed"] != (__bridge id)kCFBooleanTrue ||
            NSApp.isHidden) return NO;
        RTCPeerConnection *pc = [self peer:connection];
        NSString *receiver = nil;
        RTCVideoTrack *video = remoteVideo(pc, track, &receiver);
        if (!video) return NO;
        ELRemoteRenderer *renderer = [[ELRemoteRenderer alloc] initWithApproval:YES];
        if (!renderer || ![renderer renewMirror:mirror]) {
            _status = ELCameraAvailable() ? @"unavailable" : @"missing";
            return NO;
        }
        _status = @"ready";
        _pc = pc;
        _connection = [connection copy];
        _receiver = [receiver copy];
        _video = video;
        _renderer = renderer;
        [_video addRenderer:_renderer];
        __weak EasyLinkCameraPlugin *weakSelf = self;
        _watchdog = [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES
            block:^(NSTimer *timer) {
                EasyLinkCameraPlugin *strong = weakSelf;
                if (!strong || ![strong valid] || ![strong->_renderer isCurrent]) {
                    [timer invalidate];
                    if (strong) strong->_status = @"unavailable";
                    [strong stop];
                }
            }];
        return YES;
    }
    // Late events for an older session cannot stop or renew a different track.
    if (![_connection isEqualToString:connection] || ![_video.trackId isEqualToString:track])
        return NO;
    if ([action isEqual:@"stop"]) {
        [self stop];
        return YES;
    }
    if ([action isEqual:@"renew"]) {
        if ([self valid] && [_renderer renewMirror:mirror]) return YES;
        _status = @"unavailable";
        [self stop];
    }
    return NO;
}

- (void)handleMethodCall:(FlutterMethodCall *)call result:(FlutterResult)result {
    if ([call.method isEqualToString:@"easylinkVideoStatus"]) {
        if (@available(macOS 13.0, *)) {
            NSDictionary *args = [call.arguments isKindOfClass:NSDictionary.class] ? call.arguments : nil;
            if (args[@"last"] == (__bridge id)kCFBooleanTrue) result(_status ?: @"unavailable");
            else result(ELCameraAvailable() ? @"ready" : @"missing");
        } else result(@"unsupported");
        return;
    }
    if (![call.method isEqualToString:@"easylinkOutput"]) {
        result(FlutterMethodNotImplemented);
        return;
    }
    if (@available(macOS 13.0, *)) {
        result(@([self command:call.arguments]));
    } else {
        result(@NO);
    }
}
@end
