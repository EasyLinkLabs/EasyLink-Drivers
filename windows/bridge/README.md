# 安卓手机到 Windows 的 WebRTC 输出

## v0.5 桌面插件

在仓库根目录执行。需要 Python 3.12+，目标目录须不存在。将 Windows 构建使用的 `flutter_webrtc` 路径指向生成目录。脚本只准备插件源码，不安装设备或更改默认音频路由。

```powershell
python windows/bridge/prepare.py --desktop desktop-plugin
```

视频沿用下方 v0.4 协议。音频适用于 Windows 11 x64 工作站和[获支持的独立虚拟音频端点](../audio/README.md)，不随插件分发第三方驱动。电脑需先检查手机授权，用户手动启用后才可发送。所有调用使用 `MethodChannel('FlutterWebRTC.Method')`。

| 方法 | 参数和结果 |
| --- | --- |
| `easylinkIsolatedAudio` | 无参数，返回 `true` 表明插件具有独立控制接口。旧插件不支持时保持远端音轨禁用。 |
| `easylinkAudioStatus` | 无参数时在后台检查端点，不打开播放流。传 `{last: true}` 查询最近一次输出状态。可能返回 `ready`、`missing`、`incompatible`、`ambiguous`、`default_output`、`busy`、`format`、`changed`、`unsupported` 或 `unavailable`。 |
| `easylinkMonitorAudio` | 传 `connection`、`track`、`enabled`。首次收到音轨时用 `false` 确认本机静音。仅用户显式试听时传 `true`，每 500 毫秒续期。返回 `false` 时停止试听。 |
| `easylinkOutput` | 传 `kind: 'audio'`、`connection`、`track`、`action`、`confirmed`。启动和续期还须传布尔值 `muted`。启用时 `action: 'start'` 且 `confirmed: true`。每 500 毫秒发 `renew`，手机静音变化时立即续期。返回 `false` 后停止。结束时发 `stop`。 |

- 在发布远端音轨事件前，原生插件将本地播放音量设为零。试听和虚拟麦克风互斥。试听会核对默认输出，后台约每 400 毫秒重新检查，失去授权续期或检查失败时关闭。设备切换检测存在时间窗口，切换默认设备前应先关闭试听。用户不能把虚拟音频端点设为默认扬声器。
- 输出只从获准的远端接收器获取 PCM。一次只接入一条音轨。手机静音时清队列、暂停传入样本，保持独占端点和续期，解除静音自动恢复本次会话。断连、撤销、续期失败后释放接收器和专用端点，重新启用需要新的用户操作。缺少端点时不回退到扬声器。
- 两个状态查询都可在配对前调用，不会创建媒体工厂。设备探测的签名检查在后台执行，再通过 Flutter 任务队列回复。探测结果不能保证稍后的独占打开一定成功。

## v0.4 仅摄像头的客户端插件

用于 Windows 11 x64 的 EasyLink Camera。以下命令在仓库根目录生成独立的 `flutter_webrtc` 1.8.0 插件副本，保留第三方许可证，不改 pub 缓存。构建客户端时让 Windows 插件链接指向该目录。该命令不会注册或安装虚拟摄像头。

```powershell
python windows/bridge/prepare.py --camera-only camera-plugin
```

- 只接入视频管道。该副本不包含实验版的 `AudioFeed` 文件和控制界面，未定义 `EASYLINK_LAB_AUDIO`，也不修改上游的音轨播放逻辑。普通音视频预览仍由客户端控制。
- 手机和电脑两端均须授权。电脑端用 `Process.start` 直接启动 `EasyLinkCameraControl.exe serve`，保持标准输入打开，不能通过 shell 转发。收到 `READY` 后才调用 `MethodChannel('FlutterWebRTC.Method')` 上的 `easylinkOutput`，传入 `action`、`connection`（远程轨道所属 peer connection ID）、`track`（轨道 ID）、`kind: 'video'`、`confirmed` 和 `mirror`。桥接只信任本地客户端发来的授权决定，不自行处理网络上的授权请求。
- 用户开启时发送 `action: 'start'` 和 `confirmed: true`。每 500 毫秒发送 `renew`，镜像切换时也立即续期。每次均传布尔值 `mirror`，缺省为关闭。旋转后再水平镜像，不交换 UV 分量。没有会议程序读取画面时，仍可正常续期。成功只表示本机桥接接受了命令，无法证明会议程序已收到视频。
- 关闭时发 `stop`。返回 false、停止共享或连接失败时须停止输出并关闭控制程序标准输入，重新开启须再次授权。媒体源与控制程序请参阅[摄像头说明](../camera/README.md)。

## 独立的音视频实验版

以下实验版基于旧客户端的固定版本，另含[专用音频端点](../audio/README.md) 支持，需单独构建。它与仅摄像头的插件是两种构建方式。

**v0.4 系统摄像头请使用正式客户端。** 旧实验版保留授权、管道和专用音频测试。它不会启动控制程序，手动从终端启动控制程序也不能通过新版媒体源对父进程 ID 的核对，因此不能用旧实验版验证系统摄像头画面。

1. 在电脑上打开 EasyLink Lab 的「音视频预览」，点「允许手机配对」。手机打开同一页面，查找电脑或扫码，核对双方显示的配对码。
2. 手机上选择摄像头、麦克风或两者。要给会议软件使用，还需分别勾选「允许电脑把画面提供给其他应用」和「允许电脑把声音提供给其他应用」。这两项默认关闭，只在本次会话内有效。旧客户端未提供授权字段时仍可预览。
3. 电脑同意预览后，手机点「开始共享」。此时电脑只预览，默认不开扬声器。电脑收到第一帧画面后可单独打开「输出到 EasyLink Camera」。收到音轨且手机未静音时可另开「输出到 EasyLink Microphone」。在电脑上试听和输出到虚拟麦克风相互独立。
4. 已配置实验设备的隔离测试机可在会议应用中选择相应设备。实验版摄像头开关仅测试向管道发送画面。缺少专用播放端点、端点被占用或被设为系统默认时，麦克风开关会报错，不回退到扬声器。
5. 关闭开关、退出预览、隐藏窗口、手机停止共享或连接断开会停止输出。手机静音会停止麦克风输出，取消静音后需在电脑重新打开。重新配对不会沿用授权。

## 一次准备实验版两端源码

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
- 脚本固定 [EasyLink 87f4a93](https://github.com/EasyLinkLabs/EasyLink/tree/87f4a930b41a4f222918d02fcd00a4e59ba60b03)、[EasyLink-Core aeaa308](https://github.com/EasyLinkLabs/EasyLink-Core/tree/aeaa30842f97706dac5579115399207baf0f0a26)、[flutter_webrtc 1.8.0](https://pub.dev/packages/flutter_webrtc/versions/1.8.0) 与 Windows x64 libwebrtc m150.7871.10。下载后校验 SHA-256，客户端差异见 [client.patch](client.patch)。不带任何选项时仅生成含实验音频的独立插件。第三方许可保留在下载的项目中。
- 生成的桌面插件仅适用于 Windows x64。若要适配其他平台，还需要该平台的接收轨道、默认静音和设备实现。

## 实验版的数据与授权边界

- 配对请求仅在手机勾选时附加 `outputCamera: true` 或 `outputMicrophone: true`。电脑同时检查对应来源、会话状态及本地开关。缺字段、非布尔值、来源未获准、已关闭或已结束时均不允许输出。文件传输凭证与该流程无关。
- Flutter 控件只在点击时发出启动命令。Windows 插件只接收已连接的对应 peer connection 上唯一匹配的、仍存活且已启用的 receiver 轨道。每 500 毫秒重新核对连接、receiver ID、轨道 ID 与种类。原生层拒绝本地采集源，不读取电脑摄像头、麦克风、桌面或系统混音。桥本身不写录音录像文件。
- 关闭或释放连接时移除 sink。超过 1 秒未收到有效样本，或超过 2 秒未收到前台续期时，回调停止输出新内容，后续续期无法重新启动。摄像头媒体源丢弃过期帧，音频管线欠载输出静音。
- 视频输入限定为可读的 I420。保留步幅和旋转，按比例缩放、留黑边，输出 1280×720 NV12，目标上限 30 fps。当前按 BT.709 有限范围解释原始 YUV，未做色域转换。管道按用户 SID 分开，拒绝远程访问和重复发送端。
- 写端仅允许本用户写、LocalService 读。发送首字节前和传输期间每 500 毫秒核对管道客户端 PID 是否属于正在运行的 Windows `FrameServer` 服务。权限不足或核对失败则断开。媒体源还会核对管道所有者 SID 和控制程序父进程 PID，拒绝其他同账号进程抢占后冒充发送端。此检查不能区分同一服务宿主里的模块，也不能防止进程注入、管理员篡改或已获系统相机权限的应用在共享期间打开虚拟摄像头。
- 音频接收 10 毫秒的 PCM16 单声道或双声道块，转换为 48 kHz 双声道，独占写入硬件 ID 匹配的专用播放端。Windows 端点的跨账号隔离、驱动签名和真实会议应用兼容性仍需验证，详见音频实验说明。请勿在生产环境部署或关闭系统安全保护。

## 独立检查

从仓库根目录执行，无需连接手机或安装虚拟设备。Windows 管道测试使用独立测试名称和合成数据。测试宏仅在此名称下放宽授权，实际插件不会启用。

```powershell
cmake -S windows/bridge -B output-test -A x64
cmake --build output-test --config Release
ctest --test-dir output-test -C Release --output-on-failure
```

[Windows remote track bridge 工作流](../../.github/workflows/windows-bridge.yml) 检查双端 libwebrtc 协商、合成视频经真实管道输出、镜像、断开清黑、无读取者续期和陈旧帧失效。两个反向用例分别验证正式 ACL 拒绝同账号读取、测试 ACL 放行后非 FrameServer 进程仍无法获得首字节。正向管道测试只放行当前测试进程。工作流还会构建 Windows 和 Android 实验版。CI 不安装虚拟设备，也未验证真实手机传流、驱动加载、会议应用收音或画面。实测时需分别覆盖单摄像头、单麦克风、同时使用、撤销、断网、窗口隐藏、重新配对及跨账号拒绝。

### 隔离的音画回归

Linux x86_64 普通账号可运行 `python3 windows/bridge/tests/run_audio.py`。需 g++、PulseAudio、libpulse-dev 及 [libwebrtc 依赖](../../docs/rtc-loopback/README.md)。可用 `--archive 文件名` 指定已下载的固定版 SDK 压缩包。

测试复用正式版的 `RemoteOutput.cpp`、两端真实 WebRTC 连接和合成视频、音频。私有 PulseAudio 服务器只加载空输出，测量其监听流，先验证默认静音及专用音频回调有声，再用显式试听作正对照。音频端点和视频管道使用内存测试替身。Windows 工作流另外编译正式版插件并检查真实管道和未授权调用。此测试不能替代 Windows 实机上对扬声器、WASAPI、VB-CABLE 及会议软件的验证。
