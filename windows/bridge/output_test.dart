import 'dart:async';
import 'dart:io';

import 'package:easylink/media_session.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:flutter_webrtc/easylink_output.dart';
// The fixture is pinned to this fork and deliberately exercises a native track.
// ignore: implementation_imports
import 'package:flutter_webrtc/src/native/media_stream_track_impl.dart';

class _Peer {
  _Peer(this.phone) {
    session = PreviewSession(
      phone: phone,
      remoteAlias: 'lab',
      checkCode: '0000 0000 0000 · 0000',
      messages: input.stream,
      send: (message) async => sent.add(message),
      disconnect: () async {},
    );
    addTearDown(() async {
      session.dispose();
      await input.close();
    });
  }
  final bool phone;
  final input = StreamController<SignalMessage>(sync: true);
  final sent = <SignalMessage>[];
  late final PreviewSession session;
}

void main() {
  test('ordinary previews and malformed grants cannot enable output', () {
    for (final flag in [null, false, 'true', 1]) {
      final win = _Peer(false);
      win.input.add({
        'type': 'request',
        'camera': true,
        'microphone': true,
        'outputCamera': ?flag,
        'outputMicrophone': ?flag,
      });
      win.session.approve();
      expect(win.session.allowCamera, isFalse);
      expect(win.session.allowMicrophone, isFalse);
    }
  });

  test('phone grants cannot add a source, start a device or survive mute', () {
    final android = _Peer(true);
    android.session.request(
      (camera: false, microphone: true),
      outputCamera: true,
      outputMicrophone: true,
    );
    expect(android.sent.single, {
      'type': 'request',
      'camera': false,
      'microphone': true,
      'outputMicrophone': true,
    });
    final win = _Peer(false);
    win.input.add({...android.sent.single, 'outputCamera': true});
    expect(win.session.allowCamera, isFalse);
    expect(win.session.allowMicrophone, isTrue);
    expect(win.session.canOutputMicrophone, isFalse);
    win.session.approve();
    expect(win.session.canOutputMicrophone, isFalse);
    expect(win.session.rtc, isNull);
    // Simulate the native connection callback without accessing sensors.
    win.session.phase = PreviewPhase.live;
    expect(win.session.canOutputMicrophone, isTrue);
    win.input.add({'type': 'mute', 'value': true});
    expect(win.session.canOutputMicrophone, isFalse);
    expect(win.session.muteEpoch, 1);
    win.session.end();
    expect(win.session.allowMicrophone, isFalse);
  });

  testWidgets(
    'only a new click can start each session or resume output',
    (tester) async {
      final messenger = tester.binding.defaultBinaryMessenger;
      const channel = MethodChannel('FlutterWebRTC.Method');
      final calls = <String>[];
      var renewOk = true;
      messenger.setMockMethodCallHandler(channel, (call) async {
        expect(call.method, 'easylinkOutput');
        final args = call.arguments as Map;
        final action = args['action'] as String;
        expect(args['confirmed'], action == 'start');
        expect(args['connection'], 'pc');
        expect(args['track'], 'remote');
        calls.add(action);
        return action != 'renew' || renewOk;
      });
      addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
      final track = MediaStreamTrackNative(
        'remote',
        'lab',
        'video',
        true,
        'pc',
      );
      Widget host(bool approved) => MaterialApp(
        home: Scaffold(
          body: EasyLinkOutput(track: track, approved: approved),
        ),
      );
      await tester.pumpWidget(host(false));
      expect(
        tester.widget<SwitchListTile>(find.byType(SwitchListTile)).onChanged,
        isNull,
      );
      await tester.pumpWidget(host(true));
      expect(calls, isEmpty);
      Future<void> click() async {
        await tester.tap(find.byType(SwitchListTile));
        await tester.pump();
      }

      await click();
      await tester.pump(const Duration(milliseconds: 500));
      expect(calls, ['start', 'renew']);
      await tester.pumpWidget(host(false));
      expect(calls.last, 'stop');
      await tester.pumpWidget(host(true));
      await tester.pump(const Duration(seconds: 1));
      expect(calls, hasLength(3));
      await click();
      renewOk = false;
      await tester.pump(const Duration(milliseconds: 500));
      expect(calls.last, 'stop');
      await click();
      tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.hidden);
      await tester.pump();
      expect(calls.last, 'stop');
      tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.resumed);
      await tester.pump();
      expect(calls.where((v) => v == 'start'), hasLength(3));
      await click();
      await tester.pumpWidget(const SizedBox.shrink());
      expect(calls.last, 'stop');
      expect(calls.where((v) => v == 'start'), hasLength(4));
    },
    skip: !Platform.isWindows,
  );

  testWidgets(
    'local IDs and missing audio devices cannot activate output',
    (tester) async {
      final messenger = tester.binding.defaultBinaryMessenger;
      const channel = MethodChannel('FlutterWebRTC.Method');
      final calls = <String>[];
      messenger.setMockMethodCallHandler(channel, (call) async {
        calls.add((call.arguments as Map)['action'] as String);
        return false;
      });
      addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
      for (final peer in ['local', '', 'pc']) {
        final track = MediaStreamTrackNative(
          'audio',
          'lab',
          'audio',
          true,
          peer,
        );
        await tester.pumpWidget(
          MaterialApp(
            home: Scaffold(body: EasyLinkOutput(track: track, approved: true)),
          ),
        );
        await tester.tap(find.byType(SwitchListTile));
        await tester.pumpAndSettle();
        expect(find.textContaining('无法输出声音'), findsOneWidget);
        expect(
          tester.widget<SwitchListTile>(find.byType(SwitchListTile)).value,
          isFalse,
        );
        expect(calls, peer == 'pc' ? ['start', 'stop'] : isEmpty);
      }
    },
    skip: !Platform.isWindows,
  );
}
