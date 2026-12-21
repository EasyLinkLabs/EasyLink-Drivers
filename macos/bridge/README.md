# 安卓手机画面接入 EasyLink Camera

## v0.6 客户端

在同一父目录放置匹配版本的 EasyLink、EasyLink-Drivers 和 EasyLink-Core。使用 Flutter 3.41.9、Xcode、CocoaPods、Python 3 和 Rust，在 EasyLink 根目录执行。构建前先按客户端说明准备双架构 macOS Core，配对依赖该库。

```sh
flutter config --no-enable-swift-package-manager
(cd app && flutter pub get --enforce-lockfile)
python3 tool/mac_plugins.py
(cd app && flutter build macos --release --no-pub)
python3 tool/mac_plugins.py --clean
```

- `tool/mac_plugins.py` 调用本目录的 `desktop.py`。脚本只使用 pub 缓存中锁定的 `flutter_webrtc 1.8.0`，将独立副本和两个原生插件放在 `dist/mac_plugins`。它通过临时 `app/pubspec_overrides.yaml` 和离线解析引入插件，不改原始 `pubspec.yaml`、客户端 Dart 代码或 pub 缓存。已有其他覆盖配置时会停止。
- 可重复执行接入命令。切换到其他平台前执行 `--clean` 恢复应用锁文件和插件注册。保持 iOS、Windows 各自的构建目录独立。
- 摄像头使用 `EasyLink.VideoOutput` 通道。无参 `easylinkVideoStatus` 查询 CMIO 设备及输出流，传 `{last: true}` 查看最近结果。状态为 `ready`、`missing`、`unsupported`、`busy` 或 `unavailable`。宿主还须核对签名、能力和用户批准状态。
- 只有双方授权且电脑用户点击开关后，才能发 `easylinkOutput`。参数为 `connection`、`track`、`kind: 'video'`、`action`、`confirmed` 和 `mirror`。首次 `start` 须明确传 `confirmed: true`。每 500 毫秒发 `renew`，每次同步镜像值，停止时发 `stop`。镜像作用于旋转、缩放后的画面。返回 false 后停止输出，不能靠续期恢复。
- [麦克风](../audio/rtc) 可独立启用，电脑无需先开启试听。临时签名构建用于验证插件注册与链接，不安装或激活系统组件。实际会议软件输出要求 macOS 13 及以上，以及按组件说明由同一 Apple 团队签署的宿主和系统组件。真实设备兼容性须另测。

## 旧版隔离回归

以下流程仅用于回归测试。脚本从 [EasyLink 87f4a93](https://github.com/EasyLinkLabs/EasyLink/tree/87f4a930b41a4f222918d02fcd00a4e59ba60b03) 提取独立的 Flutter 客户端，接入 [CMIO 写入库](../camera/Host/Writer.h)。可选的 `--audio` 同时接入 [麦克风插件](../audio/rtc)。公开版客户端和 pub 缓存里的插件保持原样。

旧版无签构建只验证编译、链接和测试。真实输出要求同一 Apple 团队签名的客户端与 [Camera Extension](../camera)、用户批准系统扩展和正确的沙盒配置。此测试不启用设备、不发布安装包。跨进程写入、系统权限、延迟和会议应用兼容性仍需在 Mac 上验收。

## 共享需要两次单独选择

1. 使用支持输出授权的 [安卓实验客户端](../../windows/bridge) 和此处生成的 Mac 客户端，在同一可信局域网内打开「音视频预览」。Mac 允许配对，手机找到电脑，双方核对配对码。
2. 手机选择「摄像头」，另外勾选「允许电脑把画面提供给其他应用」。发出请求，双方确认并授权预览。仅勾选摄像头、使用旧版手机、授权字段缺失或类型错误时，均不会获得系统输出授权。
3. Mac 收到首帧后，用户手动开启「输出到 EasyLink Camera」。所有已经获得系统摄像头权限的应用都可能看到画面。切换到会议程序时保留易连窗口，选择 EasyLink Camera。单纯切换焦点不会关闭输出。
4. 关闭开关、撤销视频、退出预览、隐藏易连、换轨或断开连接都会停止输出。再次共享要重新开启。旧版麦克风控件仅用于界面测试，不提供新版原生静音能力。选择纯音频不会请求摄像头输出。

## 复现

准备包含上述提交的 EasyLink Git 仓库、[EasyLink-Core aeaa308](https://github.com/EasyLinkLabs/EasyLink-Core/tree/aeaa30842f97706dac5579115399207baf0f0a26) 仓库、Python 3.12、Flutter 3.41.9、Rust、Xcode 与 CocoaPods。在 EasyLink-Drivers 根目录运行以下命令，生成目录必须在两个源码仓库之外。若需同时验证麦克风，在 `prepare.py` 命令末尾加 `--audio`。

```sh
out="$(mktemp -d)"
python3 macos/bridge/prepare.py ../EasyLink "$out/lab"
python3 macos/bridge/stage_core.py ../EasyLink-Core "$out/lab/app"
cd "$out/lab/app"
flutter config --no-enable-swift-package-manager
flutter pub get --enforce-lockfile
flutter analyze --no-pub
flutter test --no-pub test/mac_camera_test.dart test/media_preview_test.dart
flutter build macos --config-only --release --no-pub
cd macos
pod install
xcodebuild -workspace Runner.xcworkspace -scheme Runner -configuration Release \
  -derivedDataPath "$out/derived" -destination 'platform=macOS' \
  CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" \
  ONLY_ACTIVE_ARCH=YES -quiet build
```

电脑配对需要通过 EasyLink-Core 生成临时身份。`stage_core.py` 提取锁定源码，在临时目录按当前 Mac 架构构建，生成 `macos/native/release/libeasylink_core.dylib`。Xcode 将它嵌入 App 的 `Contents/Frameworks`，CI 核对架构和五个 Dart FFI 入口，再用打包后的动态库测试单次 TLS 邀请、错误指纹拒绝和双向消息。授权消息和界面复用 [Windows 实验补丁](../../windows/bridge/client.patch) 的 Dart 部分。macOS 保留原有的默认禁用音轨和手动试听逻辑，使用官方 `flutter_webrtc 1.8.0` 与 `WebRTC-SDK 150.7871.09`。开发者切换回其他 Flutter 项目时请留意上面命令设置的 CocoaPods 选项。

## 数据路径与验收

- 画面直接从本次 Flutter 引擎的 WebRTC 远程视频接收器取出。原生插件校验连接、接收器 ID、视频轨道、活动状态和明确授权。拒绝本地轨道、音轨及不匹配的连接。手动开启之前不会创建 CMIO 写入端。
- WebRTC 交付的 I420 帧经过旋转、可选镜像、等比例缩放、黑边填充和 BT.601 有限范围色彩转换，写入 1280 × 720 BGRA。当前采用最近邻采样，极细文字和非 BT.601 源可能存在锯齿或色差。重复时间戳、乱序、处理超时或队列满时直接丢帧。转换缓冲区在调用后清零。
- Flutter 每 500 ms 续期。原生接收器每 250 ms 核对连接，解码线程独立检查 1.5 秒有效期。连续 3 秒未成功送帧则拒绝续期。即使界面卡住，断流后扩展仍按写入时间在 200 ms 过期后的下一输出周期改送黑帧。会议软件自身的延迟需另测。
- [工作流](../../.github/workflows/mac-bridge.yml) 覆盖 Dart 双端授权与撤销、带内存检查的 C 像素转换、来自真实 SDK 的合成 WebRTC 视频帧和无签 Xcode 构建。视频测试替换 CMIO 写入端，避免访问本机设备。它不能验证真实手机、签名检查或系统摄像头输出。
- 签名后的独立测试机应分别验证拒绝授权、旧版手机、横竖屏切换、前后镜头切换、断网、断开共享、隐藏窗口、多个读者和错误签名。检查旧画面不会因重新打开设备而重现。若真实系统拒绝写入，请保留拒绝行为并记录诊断信息，勿关闭系统保护。
