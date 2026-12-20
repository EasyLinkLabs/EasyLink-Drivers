import 'dart:async';

import 'package:easylink/media_session.dart';
import 'package:easylink_mac_audio/easylink_mac_audio.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
// ignore: implementation_imports
import 'package:flutter_webrtc/src/native/media_stream_track_impl.dart';

void main() {
  test('A phone preview grant alone never allows system audio', () async {
    for (final value in [null, false, 1, 'true', true]) {
      final input = StreamController<SignalMessage>(sync: true);
      final session = PreviewSession(
        phone: false,
        remoteAlias: 'test',
        checkCode: '0000',
        messages: input.stream,
        send: (_) async {},
        disconnect: () async {},
      );
      input.add({
        'type': 'request',
        'camera': false,
        'microphone': true,
        'outputMicrophone': ?value,
      });
      session.approve();
      expect(session.canOutputMicrophone, isFalse);
      session.phase = PreviewPhase.live;
      expect(session.canOutputMicrophone, value == true);
      input.add({'type': 'mute', 'value': true});
      expect(session.canOutputMicrophone, isFalse);
      session.dispose();
      await input.close();
    }
  });

  testWidgets('Requires a gesture and enabled monitoring after each stop', (
    tester,
  ) async {
    debugDefaultTargetPlatformOverride = TargetPlatform.macOS;
    const channel = MethodChannel('EasyLink.AudioOutput');
    final messenger = tester.binding.defaultBinaryMessenger;
    final calls = <String>[];
    bool available = true;
    messenger.setMockMethodCallHandler(channel, (call) async {
      final args = call.arguments as Map;
      expect(call.method, 'easylinkOutput');
      expect(args['kind'], 'audio');
      expect(args['connection'], 'pc');
      expect(args['track'], 'remote');
      expect(args['confirmed'], args['action'] == 'start');
      calls.add(args['action'] as String);
      return available;
    });
    final track = MediaStreamTrackNative('remote', '', 'audio', true, 'pc');
    Future<void> display(bool approved, bool monitor) => tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: MacMicOutput(
            track: track,
            approved: approved,
            monitor: monitor,
          ),
        ),
      ),
    );
    Future<void> tap() async {
      await tester.tap(find.byType(SwitchListTile));
      await tester.pump();
    }

    try {
      await display(false, true);
      await tap();
      await display(true, false);
      await tap();
      await display(true, true);
      expect(calls, isEmpty);
      await tap();
      expect(calls, ['start']);
      await tester.pump(const Duration(milliseconds: 510));
      await display(false, true);
      expect(calls, ['start', 'renew', 'stop']);
      await display(true, true);
      expect(calls.last, 'stop');
      await tap();
      available = false;
      await tester.pump(const Duration(milliseconds: 510));
      expect(calls, ['start', 'renew', 'stop', 'start', 'renew', 'stop']);
      available = true;
      await tap();
      await tester.pumpWidget(const SizedBox.shrink());
      expect(calls.last, 'stop');
    } finally {
      messenger.setMockMethodCallHandler(channel, null);
      debugDefaultTargetPlatformOverride = null;
    }
  });
}
