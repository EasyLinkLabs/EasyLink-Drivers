# Mac 远程麦克风接入实验

适用 macOS 13 及以上。目标客户端为 [EasyLink 87f4a93](https://github.com/EasyLinkLabs/EasyLink/tree/87f4a930b41a4f222918d02fcd00a4e59ba60b03) 的隔离副本。只在副本中增加本地 Flutter 插件，不改正式客户端、pub 缓存、系统输出或默认设备。此目录不提供可安装的驱动和发行包。

## 使用边界

1. 安卓端需要先在[实验客户端](../../../windows/bridge/)选择麦克风并单独允许电脑将声音提供给其他应用。原版手机只授权预览，不能启用系统输出。
2. Mac 用户核对配对信息、接受预览后，戴好耳机并打开「在电脑上试听」。这一步会播放声音。原版客户端在试听关闭时禁用了整个远程音轨，本实验保持其默认静音策略。
3. Mac 用户再手动开启「输出到 EasyLink Microphone」，会议软件手动选择 **EasyLink Microphone**。需要预先安装经过签名并与同一 Team ID 配置匹配的 [HAL 组件](../)。没有可用组件时无法输出。
4. 手机静音或停止、关闭试听、离开预览、切换轨道、连接中断时停止输出。恢复时需重新手动开启。会议软件自身可能保留短暂的播放缓冲。

## 无设备验证

从 EasyLink-Drivers 根目录运行。使用 Flutter 3.41.9、CocoaPods、Python 3 和 Git。先将固定版本导出到一个新目录。脚本会直接修改传入的 app 副本。

```sh
lab="$(mktemp -d)"
mkdir "$lab/EasyLink"
git -C ../EasyLink archive 87f4a930b41a4f222918d02fcd00a4e59ba60b03 app tool | tar -xf - -C "$lab/EasyLink"
python3 macos/audio/rtc/prepare.py "$lab/EasyLink/app"
cd "$lab/EasyLink/app"
flutter pub get
flutter analyze --no-pub
flutter test --no-pub test/mac_audio_test.dart test/media_preview_test.dart
```

同时验证摄像头时，使用 [macos/bridge/prepare.py](../../bridge/prepare.py) 的 `--audio` 选项生成联合副本。它只调用这里的 `prepare(app)`，无需重复处理同一个目录。实验版插件使用 CocoaPods，构建环境须与 EasyLink 的 Apple 工作流一致。无需安装驱动即可运行测试。

## 实际配对还需要 EasyLink-Core

运行配对时，电脑端 [MediaHost.create](https://github.com/EasyLinkLabs/EasyLink/blob/87f4a930b41a4f222918d02fcd00a4e59ba60b03/app/lib/media_signal.dart) 通过原生 Core 的 `identity` 请求，为本次会话创建临时 TLS 证书、私钥和指纹。缺少 `libeasylink_core.dylib` 时，即使界面可以启动，电脑也无法提供配对服务。上面的合成测试和独立音频 CI 不会发起真实配对。

在已配置 Xcode、Rust stable、Flutter 3.41.9 和 CocoaPods 的 Mac 构建环境里，沿用上文同一终端中的 `$lab`。客户端和 Core 需放在同一父目录下。Core 固定为客户端工作流指定的 [aeaa308](https://github.com/EasyLinkLabs/EasyLink-Core/tree/aeaa30842f97706dac5579115399207baf0f0a26)。

```sh
git clone https://github.com/EasyLinkLabs/EasyLink-Core.git "$lab/EasyLink-Core"
git -C "$lab/EasyLink-Core" checkout --detach aeaa30842f97706dac5579115399207baf0f0a26
sh "$lab/EasyLink-Core/prepare.sh"
rustup target add aarch64-apple-darwin x86_64-apple-darwin
python3 "$lab/EasyLink/tool/build_core.py" macos --release
cd "$lab/EasyLink/app"
flutter build macos --release --no-pub
core=build/macos/Build/Products/Release/easylink.app/Contents/Frameworks/libeasylink_core.dylib
lipo "$core" -verify_arch arm64 x86_64
nm -gU "$core" | grep ' _el_start_v1$'
```

该流程只准备实验客户端，不会安装 HAL。构建机的 Flutter 依赖解析应采用 CocoaPods，与 [Apple 构建工作流](https://github.com/EasyLinkLabs/EasyLink/blob/87f4a930b41a4f222918d02fcd00a4e59ba60b03/.github/workflows/apple.yml) 保持一致。仅完成编译或使用临时签名均不能证明正式 HAL 写入授权可用。实际音频输出仍须由同一 Apple Team ID 签署标识符为 `io.easylinklabs.easylink` 的客户端，并按照 [HAL 发布与实机验收](../README.md) 完成验证。

## 数据与授权

- 依赖 `flutter_webrtc 1.8.0` 的 macOS CocoaPods 版本，锁定 [WebRTC-SDK 150.7871.09](https://github.com/webrtc-sdk/Specs/releases/tag/150.7871.09)。CI 按 SHA-256 校验二进制归档。SDK 的 `RTCAudioTrack.h` 提供 `addRenderer:` 和 `removeRenderer:`，`RTCAudioRenderer.h` 提供 `renderPCMBuffer:`。无需接入本机麦克风、混音器或系统环回设备。
- Flutter 使用 `EasyLink.AudioOutput` 通道调用 `easylinkOutput`，传入 connection、track、kind、action 和 confirmed。仅显式 start 可确认授权。原生端从当前 Flutter engine 的 `peerConnections` 中匹配已连接的远端接收器及对应启用音轨。完成后只移除自己的 renderer。
- 每 500 ms 续期。控制端每 250 ms 检查连接和授权。超过 1.5 秒没有续期或没有成功写入时拒绝新回调，丢弃失效授权。只暂存一个最新的 10 ms 音频块，超过 30 ms 的待写数据直接丢弃。串行线程写入 HAL，停止时撤销授权并清空音频，HAL 本身另有断流保护。
- 支持 8～48 kHz、每块恰好 10 ms 的单声道或双声道 Float32 / PCM16，支持交错和分平面存储。下混并线性插值为 48 kHz 单声道 PCM16。其他格式会被丢弃。
- [CI](../../../.github/workflows/mac-audio-rtc.yml) 使用实际 SDK 和合成 AVAudioPCMBuffer 验证转换、停止、超时、写入失败及客户端编译。测试只替换 HAL 写入端。Flutter 测试模拟平台通道和授权。尚需真实签名设备端到端验证会议软件、音质、授权撤销延迟以及 macOS HAL 沙箱内的进程身份校验。
