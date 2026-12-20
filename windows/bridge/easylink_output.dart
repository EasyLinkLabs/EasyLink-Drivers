// Copyright EasyLink contributors. Apache-2.0
// Copied into the isolated flutter_webrtc fork by prepare.py.
import 'dart:async';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:webrtc_interface/webrtc_interface.dart';

import 'src/native/media_stream_track_impl.dart';

/// Mount for an approved remote track on the foreground preview page only.
/// Never enable in initState. Each new track requires a new user gesture.
class EasyLinkOutput extends StatefulWidget {
  const EasyLinkOutput({
    super.key,
    required this.track,
    required this.approved,
  });
  final MediaStreamTrack track;
  final bool approved;

  @override
  State<EasyLinkOutput> createState() => _EasyLinkOutputState();
}

class _EasyLinkOutputState extends State<EasyLinkOutput>
    with WidgetsBindingObserver {
  static const _channel = MethodChannel('FlutterWebRTC.Method');
  Timer? _heartbeat;
  bool _pending = false;
  bool _active = false;
  int _attempt = 0;
  String? _error;

  bool get _video => widget.track.kind == 'video';

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
  }

  Future<bool> _call(String action, MediaStreamTrack track) async {
    if (!Platform.isWindows ||
        track is! MediaStreamTrackNative ||
        track.peerConnectionId.isEmpty ||
        track.peerConnectionId == 'local') {
      return false;
    }
    try {
      return await _channel
              .invokeMethod<bool>('easylinkOutput', {
                'action': action,
                'connection': track.peerConnectionId,
                'track': track.id,
                'kind': track.kind,
                'confirmed': action == 'start',
              })
              .timeout(const Duration(seconds: 3)) ??
          false;
    } catch (_) {
      return false;
    }
  }

  Future<void> _start() async {
    if (_active || _pending || !widget.approved) return;
    final attempt = ++_attempt;
    final track = widget.track;
    setState(() {
      _error = null;
      _pending = true;
    });
    final ok = await _call('start', track);
    if (!mounted || attempt != _attempt) return;
    setState(() {
      _pending = false;
      _active = ok;
      if (!ok) {
        _error = _video
            ? '无法输出画面。请确认预览仍在运行，关闭其他易连实例后重试。'
            : '无法输出声音。请确认已安装专用 EasyLink Feed，且未将其设为系统默认播放设备。';
      }
    });
    if (!ok) {
      unawaited(_call('stop', track));
      return;
    }
    _heartbeat = Timer.periodic(const Duration(milliseconds: 500), (_) async {
      final valid =
          widget.approved && track.enabled && await _call('renew', track);
      if (!valid && mounted && attempt == _attempt) {
        setState(() {
          _stop(track);
          _error = '设备或预览已断开。请重新确认后再启用。';
        });
      }
    });
  }

  void _stop(MediaStreamTrack track) {
    ++_attempt;
    _heartbeat?.cancel();
    if (_active || _pending) unawaited(_call('stop', track));
    _active = _pending = false;
  }

  @override
  void didUpdateWidget(EasyLinkOutput oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (!identical(widget.track, oldWidget.track) ||
        !widget.approved ||
        !widget.track.enabled) {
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

  String get _status {
    if (_pending) return '正在开启…';
    if (!_active) return '开启后，电脑上有权限的其他应用可以使用这路内容。';
    return _video
        ? '正在发送画面。请在会议软件中选择已安装的 EasyLink Camera。'
        : '正在发送声音。请在会议软件中选择 EasyLink Microphone。';
  }

  @override
  Widget build(BuildContext context) {
    if (!Platform.isWindows) return const SizedBox.shrink();
    return SwitchListTile(
      title: Text(_video ? '输出到 EasyLink Camera' : '输出到 EasyLink Microphone'),
      subtitle: Text(_error ?? _status),
      value: _active,
      onChanged: !widget.approved || !widget.track.enabled || _pending
          ? null
          : (value) => value
                ? unawaited(_start())
                : setState(() => _stop(widget.track)),
    );
  }
}
