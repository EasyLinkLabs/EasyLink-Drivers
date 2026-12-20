# 原始视频帧与 PCM 验证

两套验证分别确认解码后的内容和 Windows C++ 回调。仅使用程序生成的图案和音调，未连接手机或会议应用。首次准备依赖需要联网，媒体测试不依赖公网服务。测试失败时进程以非零码退出。

## 浏览器内两个 WebRTC 端点

使用 Node.js 22 及以上，在仓库根目录运行。也可以在 [GitHub Actions](https://github.com/EasyLinkLabs/EasyLink-Drivers/actions/workflows/media.yml) 查看 `loopback` 日志。

```sh
npm install --no-save --ignore-scripts playwright@1.62.1
npx --no-install playwright install chromium --only-shell
node tools/webrtc/check.cjs
```

已有兼容浏览器时可通过 `CHROMIUM_PATH` 指定可执行文件。若受管环境禁用直接 UDP，出现 `no local ICE candidates` 时应保留原策略，改查 CI 日志。

- 每个场景新建一对 `RTCPeerConnection`。交换本机 SDP，验证实际选中的 ICE 候选均为 host，两端不配置 STUN/TURN。Playwright 只在内存中提供页面，页面禁止相机和麦克风权限。不调用 `getUserMedia`。
- 分别运行仅视频、仅音频、音视频同时发送，核对接收轨道集合和入站 RTP 包数。视频源请求 1280×720、30 fps，预热后测量 2.5 秒。逐帧检查尺寸，用 `MediaStreamTrackProcessor` 读取解码帧，检查中心像素在红蓝间变化。低于 24 fps 判失败，实际帧率单独报告。
- 音频使用 440 Hz 正弦波。在接收端用 48 kHz Web Audio 的 `AudioWorklet` 统计首通道的 Float32 PCM、均方根和上行过零次数，要求正常窗口均方根大于 0.04，估计频率偏差小于 20 Hz。静音后均方根需小于 0.01，恢复后须再次测到音调。
- 同时发送时，静音期间要继续收到变化的视频。停止视频后音频要继续。停用会停止本地源和收发器、重新协商，检查远端轨道结束，等待 450 ms 排空后观察 650 ms，确认没有新增视频帧或可听信号。RTP 填充包不作为媒体内容。

## Windows 原生回调

Windows x64 安装 Visual Studio 2022 的 C++ 桌面开发工具和 CMake 3.21 以上。使用 Release 配置匹配预编译库。

```powershell
cmake -S tools/webrtc/native -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release -V
```

CMake 下载 [webrtc-sdk m150.7871.10](https://github.com/webrtc-sdk/webrtc-build/releases/tag/m150.7871.10) 并校验固定 SHA-256。原生程序给真实的本地自定义视频源和音频源注入 I420 图案和 1 kHz 方波，验证视频亮度、色度、步长和 PCM 每个采样点。音频为 48 kHz、16 位、单声道、每块 480 帧。移除视频回调后继续注入 9 块音频，移除音频回调后再注入两路并检查计数不再增加。此项不建立远端连接，无法验证远端音频解码或会议软件可见性。

## 接入边界

以 [flutter_webrtc 1.8.0](https://pub.dev/packages/flutter_webrtc/versions/1.8.0) 发布包为准。Windows 的 `third_party/libwebrtc_version.ini` 固定上述 SDK，插件构建定义 `RTC_DESKTOP_DEVICE` 和 `LIB_WEBRTC_API_DLL`。升级插件需同步核对 SDK、编译宏及 DLL 哈希。

1. 在 `common/cpp/src/flutter_peerconnection.cc` 的 `FlutterPeerConnectionObserver::OnTrack` 获取 `receiver()->track()`。由已授权的会话和远端轨道 ID 选择输入，避免误订阅本机轨道。Dart 处理控制状态，持续帧数据留在原生层。
2. 视频可参照 `flutter_video_renderer.cc`，通过 `RTCVideoTrack::AddRenderer` 注册 `OnFrame`。确认支持 I420 后按各平面步长读取，处理旋转及尺寸变化。音频另接 `RTCAudioTrack::AddSink`，在 `AudioTrackSink::OnData` 核对位深、采样率、通道和每通道帧数。不能从 Flutter 预览纹理或音量统计恢复 PCM。
3. 回调数据只在有效期内读取，跨线程传递前复制到有界缓冲。视频保留新帧，音频按设备时钟消费，欠载补静音。记录单调接收时间用于诊断，跨流同步仍需验证时间戳来源。避免在回调中等待 IPC、写日志或调用 Dart。
4. 从控制线程调用 `RemoveRenderer`、`RemoveSink`，等待在途回调退出再释放对象。处理远端移除轨道、换轨、断网、撤销授权和进程退出。下一步在 Android→Windows 真机确认远端两类回调、无扬声器播放时的 PCM、持续帧率及关停延迟。
5. macOS 使用 WebRTC.xcframework。此插件的 Swift Package 固定 150.7871.10，CocoaPods 声明 150.7871.09。按实际解析版本单独验证 Darwin 渲染和音频接口，Windows 结果不外推至 Mac。

## 已验证的基线

[Actions 运行 50647201283](https://github.com/EasyLinkLabs/EasyLink-Drivers/actions/runs/50647201283) 使用提交 `b4420d0`。下表是一次短时合成测试的实测值，不能代表手机采集、局域网传输延迟或持续运行表现。

| 环境与场景 | 观察结果 |
| --- | --- |
| Ubuntu 24.04，Chromium 151.0.7922.34，仅视频 | 2.5 秒读取 75 帧，1280×720、30 fps，停用通过 |
| 同上，仅音频 | 首通道 121600 个采样点，440 Hz、RMS 0.17727，静音 RMS 0，恢复 440 Hz |
| 同上，音视频同时发送 | 75 帧、30 fps，119168 个采样点、440 Hz，静音 RMS 0，恢复 440 Hz。停止视频后音频继续，再停音频通过 |
| Windows Server 2022，MSVC x64，原生自定义轨道 | 10 帧 I420、30 个 PCM 块，移除视频后又收到 9 个 PCM 块，无内容不匹配，移除两路后计数不变 |

组合模式先添加持续使用的音轨。此前先添加视频的实验在停视频后曾测得接近静音的 PCM，需在客户端对照不同的轨道顺序、双方协商和换轨流程。受管工作区的 Chromium 156 没有本地 ICE 候选，三组检查均按预期非零退出。未修改浏览器或网络策略。
