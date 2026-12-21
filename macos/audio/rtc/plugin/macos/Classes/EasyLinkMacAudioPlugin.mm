// SPDX-License-Identifier: Apache-2.0
#import "EasyLinkMacAudioPlugin.h"
#import "ELMicRenderer.h"
#import "EasyLinkMic.h"
#import <AppKit/AppKit.h>
#import <CoreAudio/CoreAudio.h>
#import <WebRTC/RTCAudioSource.h>
#import <flutter_webrtc/FlutterWebRTCPlugin.h>
#include <time.h>

// Only the staged macOS fork implements this. A stock WebRTC plugin cannot
// guarantee silence before its first onTrack notification reaches Dart.
@interface FlutterWebRTCPlugin (EasyLinkIsolation)
+ (BOOL)easylinkIsolatedAudio;
@end

namespace {
constexpr uint64_t lease = 1'500'000'000;
uint64_t now() { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW); }
bool isolated() {
    return [FlutterWebRTCPlugin respondsToSelector:@selector(easylinkIsolatedAudio)] &&
           [FlutterWebRTCPlugin easylinkIsolatedAudio];
}
bool flag(id value) {
    return value == (__bridge id)kCFBooleanTrue || value == (__bridge id)kCFBooleanFalse;
}
NSString* status(OSStatus code, bool writing = false) {
    if (code == kAudioHardwareBadDeviceError) return @"missing";
    if (writing && code == kAudioHardwareIllegalOperationError) return @"busy";
    return code == noErr ? @"ready" : @"unavailable";
}

RTCAudioTrack* remote(RTCPeerConnection* pc, NSString* identifier, NSString** receiverID,
                      bool active) {
    if (!pc || (active && pc.connectionState != RTCPeerConnectionStateConnected)) return nil;
    RTCAudioTrack* found = nil;
    for (RTCRtpReceiver* receiver in pc.receivers) {
        RTCMediaStreamTrack* track = receiver.track;
        if (![track.trackId isEqualToString:identifier]) continue;
        if (found || ![track isKindOfClass:RTCAudioTrack.class] || !receiver.receiverId.length ||
            track.readyState != RTCMediaStreamTrackStateLive || (active && !track.isEnabled))
            return nil;
        *receiverID = receiver.receiverId;
        found = (RTCAudioTrack*)track;
    }
    return found.source ? found : nil;
}
}

@implementation EasyLinkMacAudioPlugin {
    __weak NSObject<FlutterBinaryMessenger>* _messenger;
    RTCPeerConnection* _pc;
    RTCAudioTrack* _track;
    NSString* _connection;
    NSString* _receiverId;
    ELMicRenderer* _renderer;
    NSTimer* _watchdog;
    NSString* _status;
    uint64_t _deadline;
    uint64_t _generation;
    BOOL _monitor;
    BOOL _muted;
}

+ (void)registerWithRegistrar:(NSObject<FlutterPluginRegistrar>*)registrar {
    auto* plugin = [[EasyLinkMacAudioPlugin alloc] init];
    plugin->_messenger = registrar.messenger;
    auto* channel = [FlutterMethodChannel methodChannelWithName:@"EasyLink.AudioOutput"
                                              binaryMessenger:registrar.messenger];
    [registrar addMethodCallDelegate:plugin channel:channel];
    [registrar publish:plugin];
    for (NSString* name in @[NSApplicationWillTerminateNotification,
                             NSApplicationDidHideNotification, NSWindowDidMiniaturizeNotification])
        [NSNotificationCenter.defaultCenter addObserver:plugin selector:@selector(cancel:)
                                                 name:name object:nil];
    [NSWorkspace.sharedWorkspace.notificationCenter addObserver:plugin selector:@selector(cancel:)
        name:NSWorkspaceWillSleepNotification object:nil];
}

- (void)stop {
    ++_generation;
    [_watchdog invalidate];
    _watchdog = nil;
    _track.source.volume = 0.0;
    _monitor = NO;
    [_renderer close];
    if (_renderer) [_track removeRenderer:_renderer];
    _renderer = nil;
    _track = nil;
    _connection = nil;
    _receiverId = nil;
    _pc = nil;
    _deadline = 0;
}

- (void)cancel:(NSNotification*)notification { [self stop]; }
- (void)detachFromEngineForRegistrar:(NSObject<FlutterPluginRegistrar>*)registrar {
    [self stop];
    _messenger = nil;
}
- (void)dealloc { [self stop]; }

- (RTCPeerConnection*)connection:(NSString*)key {
    NSObject<FlutterBinaryMessenger>* messenger = _messenger;
    if (!messenger || !key) return nil;
    return [FlutterWebRTCPlugin instanceForMessenger:messenger].peerConnections[key];
}

- (BOOL)valid {
    NSString* receiver = nil;
    return !NSApp.isHidden && now() < _deadline && _track.isEnabled &&
        _track.readyState == RTCMediaStreamTrackStateLive && _pc == [self connection:_connection] &&
        remote(_pc, _track.trackId, &receiver, true) && [_receiverId isEqualToString:receiver] &&
        (!_renderer || [_renderer valid]);
}

- (void)expire {
    const auto error = [_renderer failure];
    _status = error ? status(error, true) : @"unavailable";
    [self stop];
}

- (BOOL)reserve:(NSString*)key track:(NSString*)identifier {
    if (_track || NSApp.isHidden) return NO;
    RTCPeerConnection* pc = [self connection:key];
    NSString* receiver = nil;
    RTCAudioTrack* track = remote(pc, identifier, &receiver, true);
    if (!track) return NO;
    track.source.volume = 0.0;
    _pc = pc;
    _track = track;
    _connection = [key copy];
    _receiverId = [receiver copy];
    _deadline = now() + lease;
    ++_generation;
    __weak EasyLinkMacAudioPlugin* weakSelf = self;
    _watchdog = [NSTimer timerWithTimeInterval:0.25 repeats:YES block:^(NSTimer* timer) {
        auto* owner = weakSelf;
        if (![owner valid]) {
            [timer invalidate];
            [owner expire];
        }
    }];
    [NSRunLoop.mainRunLoop addTimer:_watchdog forMode:NSRunLoopCommonModes];
    return YES;
}

- (BOOL)matches:(NSString*)key track:(NSString*)identifier {
    return [_connection isEqualToString:key] && [_track.trackId isEqualToString:identifier];
}

- (BOOL)monitor:(NSString*)key track:(NSString*)identifier enabled:(BOOL)enabled {
    const BOOL same = [self matches:key track:identifier];
    if (!enabled) {
        if (_monitor && same) { [self stop]; return YES; }
        // The initial mute acknowledgement can precede the connected state.
        NSString* receiver = nil;
        RTCAudioTrack* track = remote([self connection:key], identifier, &receiver, false);
        track.source.volume = 0.0;
        return track != nil;
    }
    if (_track) {
        if (!_monitor || !same) return NO;
        if (![self valid]) { [self expire]; return NO; }
        _deadline = now() + lease;
        return YES;
    }
    if (![self reserve:key track:identifier]) return NO;
    _monitor = YES;
    _track.source.volume = 1.0;
    return YES;
}

// el_mic_open only checks the authorized device ID, package and signature.
// Re-check ownership, connection and lease on the platform thread before
// attaching. A late result can never restart a stopped or superseded grant.
- (void)probe:(BOOL)start result:(FlutterResult)result {
    const auto expected = _generation;
    __weak EasyLinkMacAudioPlugin* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        uint32_t device = 0;
        const auto error = el_mic_open(&device);
        dispatch_async(dispatch_get_main_queue(), ^{
            EasyLinkMacAudioPlugin* owner = weakSelf;
            if (!owner || !owner->_messenger) return;
            if (!start) { result(status(error)); return; }
            if (owner->_generation != expected) { result(@NO); return; }
            if (error || !device || ![owner valid]) {
                owner->_status = error ? status(error) : @"unavailable";
                [owner stop];
                result(@NO);
                return;
            }
            owner->_renderer = [[ELMicRenderer alloc] initWithDevice:device];
            if (![owner->_renderer renewMuted:owner->_muted]) {
                [owner expire];
                result(@NO);
                return;
            }
            owner->_deadline = now() + lease;
            [owner->_track addRenderer:owner->_renderer];
            owner->_status = @"ready";
            result(@YES);
        });
    });
}

- (void)handleMethodCall:(FlutterMethodCall*)call result:(FlutterResult)result {
    NSString* method = call.method;
    NSDictionary* args = [call.arguments isKindOfClass:NSDictionary.class] ? call.arguments : nil;
    if ([method isEqual:@"easylinkIsolatedAudio"]) {
        result(@(isolated()));
        return;
    }
    if ([method isEqual:@"easylinkAudioStatus"]) {
        if (@available(macOS 13.0, *)) {
            if (!isolated()) result(@"unavailable");
            else if (args[@"last"] == (__bridge id)kCFBooleanTrue)
                result(_status ?: @"unavailable");
            else [self probe:NO result:result];
        } else result(@"unsupported");
        return;
    }
    const BOOL monitor = [method isEqual:@"easylinkMonitorAudio"];
    if (!monitor && ![method isEqual:@"easylinkOutput"]) {
        result(FlutterMethodNotImplemented);
        return;
    }
    NSString* key = args[@"connection"];
    NSString* track = args[@"track"];
    if (!isolated() || ![key isKindOfClass:NSString.class] || !key.length || [key isEqual:@"local"] ||
        ![track isKindOfClass:NSString.class] || !track.length) {
        result(@NO);
        return;
    }
    if (monitor) {
        result(@([self monitor:key track:track enabled:args[@"enabled"] == (__bridge id)kCFBooleanTrue]));
        return;
    }
    if (@available(macOS 13.0, *)) {
        if (![args[@"kind"] isEqual:@"audio"]) { result(@NO); return; }
        NSString* action = args[@"action"];
        const BOOL muted = args[@"muted"] == (__bridge id)kCFBooleanTrue;
        if ([action isEqual:@"start"]) {
            _status = _track ? @"busy" : @"unavailable";
            if (args[@"confirmed"] != (__bridge id)kCFBooleanTrue || !flag(args[@"muted"]) ||
                ![self reserve:key track:track]) { result(@NO); return; }
            _muted = muted;
            [self probe:YES result:result];
            return;
        }
        if (_monitor || ![self matches:key track:track]) { result(@NO); return; }
        if ([action isEqual:@"stop"]) { [self stop]; result(@YES); return; }
        if ([action isEqual:@"renew"] && flag(args[@"muted"]) && [self valid] &&
            (!_renderer || [_renderer renewMuted:muted])) {
            _muted = muted;
            _deadline = now() + lease;
            result(@YES);
            return;
        }
        [self expire];
    }
    result(@NO);
}
@end
