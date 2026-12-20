import 'dart:async';

import 'package:easylink/media_session.dart';
import 'package:easylink_camera/easylink_camera.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
// ignore: implementation_imports
import 'package:flutter_webrtc/src/native/media_stream_track_impl.dart';

void main() {
  test(
    'only explicit boolean true for an offered camera permits forwarding',
    () async {
      for (final value in [null, false, 'true', 1, true]) {
        final bus = StreamController<SignalMessage>(sync: true);
        final session = PreviewSession(
          phone: false,
          remoteAlias: 'phone',
          checkCode: '0000',
          messages: bus.stream,
          send: (_) async {},
          disconnect: () async {},
        );
        bus.add({
          'type': 'request',
          'camera': true,
          'microphone': false,
          'outputCamera': ?value,
        });
        expect(session.allowCamera, value == true);
        expect(session.canOutputCamera, isFalse);
        session.dispose();
        await bus.close();
      }
    },
  );

  testWidgets('explicit switch, renewal, revocation, no automatic restart', (
    tester,
  ) async {
    const channel = MethodChannel('EasyLink.VideoOutput');
    final messenger =
        TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    final commands = <String>[];
    messenger.setMockMethodCallHandler(channel, (call) async {
      expect(call.method, 'easylinkOutput');
      final args = call.arguments as Map;
      expect(args['connection'], 'pc');
      expect(args['track'], 'rx');
      expect(args['kind'], 'video');
      expect(args['confirmed'], args['action'] == 'start');
      commands.add(args['action'] as String);
      return true;
    });
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
    final video = MediaStreamTrackNative('rx', 'phone', 'video', true, 'pc');
    Future<void> display(Object? track, bool approved) => tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: track == null
              ? null
              : EasyLinkCameraOutput(
                  track: track as MediaStreamTrackNative,
                  approved: approved,
                ),
        ),
      ),
    );
    for (final invalid in [
      video,
      MediaStreamTrackNative('rx', 'local', 'video', true, 'local'),
      MediaStreamTrackNative('rx', 'audio', 'audio', true, 'pc'),
    ]) {
      await display(invalid, invalid != video);
      expect(
        tester.widget<SwitchListTile>(find.byType(SwitchListTile)).onChanged,
        isNull,
      );
    }
    await display(video, true);
    expect(commands, isEmpty);
    await tester.tap(find.byType(SwitchListTile));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 520));
    expect(commands, ['start', 'renew']);
    await display(video, false);
    await display(video, true);
    await tester.pump(const Duration(seconds: 2));
    expect(commands, ['start', 'renew', 'stop']);
    await tester.tap(find.byType(SwitchListTile));
    await tester.pump();
    await display(null, false);
    expect(commands, ['start', 'renew', 'stop', 'start', 'stop']);
  });
}
