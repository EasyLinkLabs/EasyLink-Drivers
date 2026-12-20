// SPDX-License-Identifier: Apache-2.0
import 'dart:async';
import 'package:flutter/foundation.dart';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_webrtc/flutter_webrtc.dart';
// The locked plugin only exposes the owner connection on the native class.
// ignore: implementation_imports
import 'package:flutter_webrtc/src/native/media_stream_track_impl.dart';

class MacMicOutput extends StatefulWidget {
  const MacMicOutput({
    super.key,
    required this.track,
    required this.approved,
    required this.monitor,
  });

  final MediaStreamTrack track;
  final bool approved;
  final bool monitor;

  @override
  State<MacMicOutput> createState() => _MacMicOutputState();
}

class _MacMicOutputState extends State<MacMicOutput>
    with WidgetsBindingObserver {
  static const _channel = MethodChannel('EasyLink.AudioOutput');
  Timer? _timer;
  bool _starting = false;
  bool _renewing = false;
  bool _active = false;
  String? _error;
  int _generation = 0;

  bool get _allowed =>
      widget.approved && widget.monitor && widget.track.enabled;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
  }

  Future<bool> _send(String action, MediaStreamTrack track) async {
    if (defaultTargetPlatform != TargetPlatform.macOS ||
        track is! MediaStreamTrackNative ||
        track.peerConnectionId.isEmpty ||
        track.peerConnectionId == 'local' ||
        track.kind != 'audio') {
      return false;
    }
    try {
      return await _channel
              .invokeMethod<bool>('easylinkOutput', {
                'connection': track.peerConnectionId,
                'track': track.id,
                'kind': 'audio',
                'action': action,
                'confirmed': action == 'start',
              })
              .timeout(const Duration(seconds: 2)) ??
          false;
    } catch (_) {
      return false;
    }
  }

  Future<void> _start() async {
    if (!_allowed || _active || _starting) return;
    final generation = ++_generation;
    final track = widget.track;
    setState(() {
      _starting = true;
      _error = null;
    });
    final started = await _send('start', track);
    if (!mounted || generation != _generation) return;
    setState(() {
      if (!started || !_allowed) {
        _stop(track);
        _error = '无法启动，请检查 EasyLink Microphone 安装与试听状态。';
        return;
      }
      _starting = false;
      _active = true;
      _timer = Timer.periodic(const Duration(milliseconds: 500), (_) async {
        if (_renewing || generation != _generation) return;
        _renewing = true;
        final ok = _allowed && await _send('renew', track);
        if (!mounted || generation != _generation) return;
        _renewing = false;
        if (!ok) {
          setState(() {
            _stop(track);
            _error = '声音输出已停止，请检查连接与组件签名后重新启用。';
          });
        }
      });
    });
  }

  void _stop(MediaStreamTrack track) {
    _generation++;
    _timer?.cancel();
    if (_starting || _active) unawaited(_send('stop', track));
    _starting = _renewing = _active = false;
  }

  @override
  void didUpdateWidget(MacMicOutput oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (!identical(widget.track, oldWidget.track) || !_allowed) {
      _stop(oldWidget.track);
      _error = null;
    }
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.detached ||
        state == AppLifecycleState.hidden ||
        state == AppLifecycleState.paused) {
      setState(() => _stop(widget.track));
    }
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _stop(widget.track);
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    if (defaultTargetPlatform != TargetPlatform.macOS) {
      return const SizedBox.shrink();
    }
    return SwitchListTile(
      contentPadding: EdgeInsets.zero,
      title: const Text('输出到 EasyLink Microphone'),
      subtitle: Text(
        _error ??
            (!widget.monitor
                ? '请先戴上耳机并打开试听，避免扬声器回声。'
                : '开启后，同一用户下有麦克风权限的其他应用可访问这路声音。'),
      ),
      value: _active,
      onChanged: !_allowed || _starting
          ? null
          : (v) =>
                v ? unawaited(_start()) : setState(() => _stop(widget.track)),
    );
  }
}
