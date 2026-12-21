# EasyLink Camera · macOS 13 及以上

[Core Media I/O 摄像头扩展](https://developer.apple.com/documentation/coremediaio/creating-a-camera-extension-with-core-media-i-o)提供 **EasyLink Camera**。主应用的 [MacOutputChannel.swift](https://github.com/EasyLinkLabs/EasyLink/blob/main/app/macos/Runner/MacOutputChannel.swift) 负责查询状态、提交启用或停用请求。旧演示宿主已经移除。

只有在扩展和主应用均取得同一 Apple 团队的有效签名、所需描述文件与权限，并由用户批准系统请求后，才能使用虚拟摄像头。临时签名的开发构建不发起激活。这里的编译检查没有完成真实授权或会议应用验证。

## 用户操作

1. 在「应用程序」目录打开经签名和公证的正式应用。仅在确认需要时启用摄像头扩展，核对系统显示的开发者并按提示批准。macOS 15 及以上可在「系统设置 → 通用 → 登录项与扩展」检查相机扩展，较早版本请检查「隐私与安全性」。
2. 核对手机与电脑，双方确认视频共享，再开启视频输出。在会议软件里选择 EasyLink Camera。**其他获准读取这台摄像头的应用也可能看到共享画面。**
3. 关闭视频输出会停止发送画面。若要移除扩展，请先停止共享，在易连中停用扩展并完成系统确认。按提示重启后再移除主应用。不要关闭系统保护。

## 隔离编译与签名

在仓库根目录运行以下命令。前一条进行自检。后一条在指定输出目录生成不带实际团队授权的独立通用扩展，仅供检查。

```sh
bash macos/camera/check.sh
bash macos/camera/build-extension.sh build/components
```

[工作流](../../.github/workflows/mac-camera.yml) 编译 arm64 与 x86_64，测试 BGRA 拷贝、时间窗口、行跨度、黑帧及临时签名拒绝。不会启动宿主、提交系统请求、打开相机或发布产物。非 macOS 平台只测可移植的 C 逻辑。

维护者在配置好 Developer ID 和匹配描述文件的构建机上，可使用以下命令单独签署扩展。输出目录可复用，脚本拒绝覆盖已有同名产物。

```sh
bash macos/camera/build-extension.sh build/signed \
  "$TEAM_ID" "$APPLICATION_IDENTITY" "$EXTENSION_PROFILE"
```

- 扩展标识为 `io.easylinklabs.easylink.Camera`。将 `io.easylinklabs.easylink.Camera.systemextension` 嵌入宿主的 `Contents/Library/SystemExtensions`，再签主应用。扩展版本更新时同步递增整数 `CFBundleVersion`。
- 宿主标识为 `io.easylinklabs.easylink`，须有 `com.apple.developer.system-extension.install` 权限。两个目标共享 `TEAM_ID.io.easylinklabs.easylink` App Group。扩展的 Mach 服务名为 `TEAM_ID.io.easylinklabs.easylink.Camera`。脚本核对描述文件、标识符、App Group 和签名要求，不负责创建开发者账户配置或提交公证。
- 分发前须完成主应用签名、公证、附加票据与验证。请在独立 Mac 上检查批准、拒绝、升级、停用、重启、跨用户访问、断线和会议应用选择。

## 画面与权限

- [Host/Writer.h](Host/Writer.h) 的 `ELCameraAvailable()` 只查询唯一的摄像头 UID 和输出流。用户确认后才在串行队列上调用 `ELCameraOpen(true)`。仅音频模式不创建写入端。
- [Extension/Trust.c](Extension/Trust.c) 核对 Apple 信任链、团队及主应用签名标识。无法验证身份时拒绝写入。只接受一个写入者。沙盒能否进行真实的进程签名检查、进程退出时序和身份绑定仍需实测。
- 调用 `ELCameraPush` 送入新解码的 1280 × 720 BGRA 画面，每秒最多 30 帧。写入端复制像素并附加本机时钟。丢帧后不得重送旧画面。扩展再独立复制，去掉外部附件和多余字节。无读者时排空输入，新读者不会见到启动前的缓存。
- 停止、撤销、断连或退出时调用 `ELCameraClose`。扩展检测到流停止后清空缓存。写入端失联时，最后一帧满 200 毫秒后在下一个输出周期变成不透明黑帧。会议软件和系统自身的缓冲时间需另测。
