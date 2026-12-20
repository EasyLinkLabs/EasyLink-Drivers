// Copyright EasyLink contributors. Apache-2.0
import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_webrtc/flutter_webrtc.dart';
// 1.8.0 exposes the owning connection only on native tracks.
// ignore: implementation_imports
import 'package:flutter_webrtc/src/native/media_stream_track_impl.dart';

/// Mount for an approved remote track on the foreground preview page only.
/// Never enable in initState. Each new track requires a new user gesture.
class EasyLinkCameraOutput extends StatefulWidget {
  const EasyLinkCameraOutput({
    super.key,
    required this.track,
    required this.approved,
  });
  final MediaStreamTrack track;
  final bool approved;

  @override
  State<EasyLinkCameraOutput> createState() => _EasyLinkCameraOutputState();
}

class _EasyLinkCameraOutputState extends State<EasyLinkCameraOutput>
    with WidgetsBindingObserver {
  static const _channel = MethodChannel('EasyLink.VideoOutput');
  Timer? _heartbeat;
  bool _pending = false;
  bool _active = false;
  int _attempt = 0;
  String? _error;

  bool get _eligible {
    final track = widget.track;
    return widget.approved &&
        track is MediaStreamTrackNative &&
        track.kind == 'video' &&
        track.enabled &&
        track.id.isNotEmpty &&
        track.peerConnectionId.isNotEmpty &&
        track.peerConnectionId != 'local';
  }

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
  }

  Future<bool> _call(String action, MediaStreamTrack track) async {
    if (track.kind != 'video' ||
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
    if (_active || _pending || !_eligible) return;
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
        _error = '无法开启。请检查预览连接及 EasyLink Camera 扩展的安装和授权。';
      }
    });
    if (!ok) {
      unawaited(_call('stop', track));
      return;
    }
    _heartbeat = Timer.periodic(const Duration(milliseconds: 500), (_) async {
      final valid = _eligible && await _call('renew', track);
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
  void didUpdateWidget(EasyLinkCameraOutput oldWidget) {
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

  @override
  Widget build(BuildContext context) {
    return SwitchListTile(
      title: const Text('输出到 EasyLink Camera'),
      subtitle: Text(
        _error ??
            (_active
                ? '其他有权限的应用可以使用画面。隐藏易连或退出预览将停止输出。'
                : '开启后，其他有权限的应用可以使用这路内容。'),
      ),
      value: _active,
      onChanged: !_eligible || _pending
          ? null
          : (value) => value
                ? unawaited(_start())
                : setState(() => _stop(widget.track)),
    );
  }
}
