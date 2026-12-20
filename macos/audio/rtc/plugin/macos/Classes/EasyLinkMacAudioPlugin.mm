// SPDX-License-Identifier: Apache-2.0
#import "EasyLinkMacAudioPlugin.h"
#import "ELMicRenderer.h"
#import "EasyLinkMic.h"
#import <flutter_webrtc/FlutterWebRTCPlugin.h>

@implementation EasyLinkMacAudioPlugin {
    __weak NSObject<FlutterBinaryMessenger>* _messenger;
    RTCPeerConnection* _pc;
    RTCAudioTrack* _track;
    NSString* _connection;
    NSString* _receiverId;
    ELMicRenderer* _renderer;
    NSTimer* _watchdog;
}

+ (void)registerWithRegistrar:(NSObject<FlutterPluginRegistrar>*)registrar {
    auto* plugin = [[EasyLinkMacAudioPlugin alloc] init];
    plugin->_messenger = registrar.messenger;
    auto* channel = [FlutterMethodChannel methodChannelWithName:@"EasyLink.AudioOutput"
                                              binaryMessenger:registrar.messenger];
    [registrar addMethodCallDelegate:plugin channel:channel];
}

- (void)stop {
    [_watchdog invalidate];
    _watchdog = nil;
    [_renderer close];
    if (_renderer) [_track removeRenderer:_renderer];
    _renderer = nil;
    _track = nil;
    _connection = nil;
    _receiverId = nil;
    _pc = nil;
}

- (void)dealloc {
    [self stop];
}

- (RTCPeerConnection*)connection:(NSString*)key {
    NSObject<FlutterBinaryMessenger>* messenger = _messenger;
    if (!messenger) return nil;
    auto* plugin = [FlutterWebRTCPlugin instanceForMessenger:messenger];
    RTCPeerConnection* pc = plugin.peerConnections[key];
    return pc && pc.connectionState == RTCPeerConnectionStateConnected ? pc : nil;
}

- (BOOL)stillConnected {
    if (![_renderer valid] || !_track.isEnabled ||
        _track.readyState != RTCMediaStreamTrackStateLive ||
        _pc != [self connection:_connection]) return NO;
    for (RTCRtpReceiver* receiver in _pc.receivers) {
        if ([receiver.receiverId isEqualToString:_receiverId] &&
            [receiver.track.trackId isEqualToString:_track.trackId]) return YES;
    }
    return NO;
}

- (BOOL)command:(NSDictionary*)args {
    NSString* key = args[@"connection"];
    NSString* trackId = args[@"track"];
    NSString* action = args[@"action"];
    if (![key isKindOfClass:NSString.class] || key.length == 0 || [key isEqual:@"local"] ||
        ![trackId isKindOfClass:NSString.class] || trackId.length == 0 ||
        ![args[@"kind"] isEqual:@"audio"]) return NO;

    if ([action isEqual:@"stop"] || [action isEqual:@"renew"]) {
        if (![_connection isEqual:key] || ![_track.trackId isEqual:trackId]) return NO;
        if ([action isEqual:@"stop"]) {
            [self stop];
            return YES;
        }
        if ([self stillConnected] && [_renderer renew]) return YES;
        [self stop];
        return NO;
    }

    // Flutter's StandardMessageCodec decodes true as kCFBooleanTrue.
    if (_renderer || ![action isEqual:@"start"] ||
        args[@"confirmed"] != (__bridge id)kCFBooleanTrue) return NO;
    RTCPeerConnection* pc = [self connection:key];
    for (RTCRtpReceiver* receiver in pc.receivers) {
        auto* track = (RTCAudioTrack*)receiver.track;
        if (![track isKindOfClass:RTCAudioTrack.class] ||
            ![track.trackId isEqual:trackId] || !track.isEnabled ||
            track.readyState != RTCMediaStreamTrackStateLive) continue;

        uint32_t device = 0;
        if (el_mic_open(&device) != 0) return NO;
        _renderer = [[ELMicRenderer alloc] initWithDevice:device];
        if (!_renderer) return NO;
        _connection = [key copy];
        _pc = pc;
        _receiverId = [receiver.receiverId copy];
        _track = track;
        [_track addRenderer:_renderer];
        __weak EasyLinkMacAudioPlugin* weakSelf = self;
        _watchdog = [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES
            block:^(NSTimer* timer) {
                auto* owner = weakSelf;
                if (![owner stillConnected]) {
                    [timer invalidate];
                    [owner stop];
                }
            }];
        return YES;
    }
    return NO;
}

- (void)handleMethodCall:(FlutterMethodCall*)call result:(FlutterResult)result {
    if (![call.method isEqual:@"easylinkOutput"]) {
        result(FlutterMethodNotImplemented);
        return;
    }
    if (@available(macOS 13.0, *)) {
        result(@([call.arguments isKindOfClass:NSDictionary.class] &&
                 [self command:call.arguments]));
    } else {
        result(@NO);
    }
}
@end
