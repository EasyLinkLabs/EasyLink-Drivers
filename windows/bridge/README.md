# 安卓手机到 Windows 虚拟设备的实验版

适用于 **Windows 11 x64 开发验证**。这里把安卓手机发来的 WebRTC 画面和声音送到 [摄像头管道](../camera/README.md) 和 [专用音频端点](../audio/README.md)。实验版需要另行构建，普通 EasyLink 客户端仍只支持应用内预览。本目录没有安装器，不注册系统设备，也不随正式客户端发布。

## 使用方法

1. 在电脑上打开 EasyLink Lab 的「音视频预览」，点「允许手机配对」。手机打开同一页面，查找电脑或扫码，核对双方显示的配对码。
2. 手机上选择摄像头、麦克风或两者。要给会议软件使用，还需分别勾选「允许电脑把画面提供给其他应用」和「允许电脑把声音提供给其他应用」。这两项默认关闭，只在本次会话内有效。普通安卓客户端没有这些选项，仍可预览。
3. 电脑同意预览后，手机点「开始共享」。此时电脑只预览，默认不开扬声器。电脑收到第一帧画面后可单独打开「输出到 EasyLink Camera」。收到音轨且手机未静音时可另开「输出到 EasyLink Microphone」。在电脑上试听和输出到虚拟麦克风相互独立。
4. 已配置实验设备的隔离测试机可在会议应用中选择相应设备。摄像头开关表示向管道发送画面，不能证明视频源已注册或会议软件已读到帧。缺少专用播放端点、端点被占用或被设为系统默认时，麦克风开关会报错，不回退到扬声器。
5. 关闭开关、退出预览、隐藏窗口、手机停止共享或连接断开会停止输出。手机静音会停止麦克风输出，取消静音后需在电脑重新打开。重新配对不会沿用授权。

## 一次准备两端源码

在本仓库根目录运行。需要 Python 3.12+、Git、Flutter 3.41.9。Windows 构建需要 Git for Windows、Rust MSVC 工具链和 Visual Studio 2022 的 C++ 桌面开发组件，Android 构建需要 Android SDK 和 JDK 17。请选择**全新的短路径目录**。

```powershell
python windows/bridge/prepare.py --client --core lab
& "$env:ProgramFiles\Git\bin\bash.exe" lab/EasyLink-Core/prepare.sh
python lab/EasyLink/tool/build_core.py windows --release
cd lab/EasyLink/app
flutter pub get --enforce-lockfile
flutter analyze --no-pub lib/media.dart lib/media_rtc.dart lib/media_session.dart test/output_test.dart
flutter test --no-pub test/media_preview_test.dart test/output_test.dart
flutter build windows --release --no-pub
$core = (Resolve-Path 'build/windows/x64/runner/Release/easylink_core.dll').Path
flutter test --no-pub "--dart-define=EASYLINK_TEST_CORE=$core" test/media_signal_test.dart
flutter build apk --debug --no-pub --target-platform android-arm64
```

- Windows 可执行文件位于 `build/windows/x64/runner/Release/easylink_bridge.exe`，需保留同目录的 DLL 和 data。安卓调试包位于 `build/app/outputs/flutter-apk/app-debug.apk`，应用标识为 `io.easylinklabs.easylink.bridge`，便于与普通版并存。
- **Windows 配对必须带 EasyLink-Core**。它为每次配对生成临时 TLS 身份。构建脚本将 DLL 放入 `app/windows/native/release`，CMake 再将其复制到 Release 目录。配对测试需要局域网 IPv4 接口，使用最终打包的 DLL 检验一次性邀请和双向消息。脚本不会修改原客户端 checkout 或 pub 缓存。
- 安卓只接收邀请，单独构建伴侣时可用 `python windows/bridge/prepare.py --client lab` 并跳过桌面及 Core 步骤。此时安卓可以配对和共享，但文件收发会显示组件未加载。若需安卓文件收发，也要用 `--core` 准备源代码并运行上述 `prepare.sh`，安装 NDK、cargo-ndk 4.1.2 和 Rust 目标 `aarch64-linux-android`、`x86_64-linux-android`，在仓库根目录运行 `python lab/EasyLink/tool/build_core.py android` 后再打调试包。
- 脚本固定 [EasyLink 87f4a93](https://github.com/EasyLinkLabs/EasyLink/tree/87f4a930b41a4f222918d02fcd00a4e59ba60b03)、[EasyLink-Core aeaa308](https://github.com/EasyLinkLabs/EasyLink-Core/tree/aeaa30842f97706dac5579115399207baf0f0a26)、[flutter_webrtc 1.8.0](https://pub.dev/packages/flutter_webrtc/versions/1.8.0) 与 Windows x64 libwebrtc m150.7871.10。下载后校验 SHA-256，客户端差异见 [client.patch](client.patch)。不带 `--client` 时仅生成独立插件副本。第三方许可保留在下载的项目中。
- 生成的桌面插件仅适用于 Windows x64。若要适配其他平台，还需要该平台的接收轨道、默认静音和设备实现。

## 数据与授权边界

- 配对请求仅在手机勾选时附加 `outputCamera: true` 或 `outputMicrophone: true`。电脑同时检查对应来源、会话状态及本地开关。缺字段、非布尔值、来源未获准、已关闭或已结束时均不允许输出。文件传输凭证与该流程无关。
- Flutter 控件只在点击时发出启动命令。Windows 插件只接收已连接的对应 peer connection 上唯一匹配的、仍存活且已启用的 receiver 轨道。每 500 毫秒重新核对连接、receiver ID、轨道 ID 与种类。原生层拒绝本地采集源，不读取电脑摄像头、麦克风、桌面或系统混音。桥本身不写录音录像文件。
- 关闭或释放连接时移除 sink。超过 1 秒未收到有效样本，或超过 2 秒未收到前台续期时，回调停止输出新内容，后续续期无法重新启动。摄像头媒体源丢弃过期帧，音频管线欠载输出静音。
- 视频输入限定为可读的 I420。保留步幅和旋转，按比例缩放、留黑边，输出 1280×720 NV12，目标上限 30 fps。当前按 BT.709 有限范围解释原始 YUV，未做色域转换。视频管道拒绝远程访问和重复发送端，只授权本用户与 LocalService。读取端还会核对发送端所有者 SID，同一账号下的进程不能凭 SID 区分。
- 音频接收 10 毫秒的 PCM16 单声道或双声道块，转换为 48 kHz 双声道，独占写入硬件 ID 匹配的专用播放端。Windows 端点的跨账号隔离、驱动签名和真实会议应用兼容性仍需验证，详见音频实验说明。请勿在生产环境部署或关闭系统安全保护。

## 独立检查

从仓库根目录执行，无需连接手机或安装虚拟设备。Windows 管道测试使用合成数据和真实管道名，请在未运行 EasyLink 摄像头实验的隔离构建机上执行。

```powershell
cmake -S windows/bridge -B output-test -A x64
cmake --build output-test --config Release
ctest --test-dir output-test -C Release --output-on-failure
```

[Windows remote track bridge 工作流](../../.github/workflows/windows-bridge.yml) 检查转换、独占写入、同用户管道、旧帧失效、授权、手动启动与停止，并分别编译 Windows 客户端和 Android 伴侣。CI 不安装虚拟设备，也未验证真实手机传流、驱动加载、会议应用收音或画面。实测时需分别覆盖单摄像头、单麦克风、同时使用、撤销、断网、窗口隐藏、重新配对及跨账号拒绝。
