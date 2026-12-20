# EasyLink Camera · macOS 13+ 开发验证

此目录提供 [Core Media I/O Camera Extension](https://developer.apple.com/documentation/coremediaio/creating-a-camera-extension-with-core-media-i-o)、用于演示系统授权和停用的 AppKit 宿主，以及可供客户端接入的 C 写入库。扩展创建一个名为 **EasyLink Camera** 的虚拟摄像头。源流供视频应用读取，接收流只允许经过验证的本地进程写入。

**当前没有可供用户安装的 Mac 摄像头包。** 这里的演示宿主只生成移动白条，不读取实体摄像头或麦克风。Flutter 客户端尚未把手机视频接入该库。驱动签名、系统授权、跨进程写入和会议应用兼容性均需在 Mac 上验收。

## 编译与自检

在已选中 Xcode 的 Mac 上，从仓库根目录运行：

```sh
bash macos/camera/check.sh
```

脚本打印 Xcode 和 Swift 版本，使用当前 macOS SDK 和本机架构，在独立临时目录编译两个未签名的 bundle 及 `libEasyLinkCameraWriter.a`。它检查 plist 和可执行文件，运行时间窗口、行跨度、BGRA 拷贝、时间戳和黑帧测试。脚本及 [GitHub Actions](../../.github/workflows/mac-camera.yml) 不启动宿主、不注册扩展、不访问摄像头，也不发布构建产物。其他平台只运行可移植的 C 边界测试。

## 画面路径和授权要求

- [Host/Writer.h](Host/Writer.h) 提供 C 接口。在用户核对设备、双方确认视频共享、且用户主动启用虚拟摄像头后，才可在同一串行队列调用 `ELCameraOpen(true)`。麦克风模式不创建写入端。该布尔参数是调用方约定，无法替代系统签名校验或用户同意。
- 应用将新解码的画面转换为 1280 × 720、BGRA、每秒最多 30 帧。只对新帧调用 `ELCameraPush(writer, pixels, strideBytes, bufferBytes)`。函数会复制像素并附加本机时钟时间，无需长期持有调用方内存。返回 false 时丢弃这一帧，禁止重新提交旧画面。解码层也应丢弃过期数据。
- 扩展只公布一种固定格式。收到帧后立即独立复制，去掉外部附件和多余字节。没有读者时仍排空输入，不缓存图像。读者重新打开时丢弃早于本次启动的帧。没有有效帧时持续输出不透明黑色，避免客户端因停止收到样本而停在最后一帧。
- 停止视频、撤销授权、连接丢失或应用退出时必须调用 `ELCameraClose` 并销毁句柄。检测到发送流停止后立即清空缓存。若写入端失联，扩展从该帧原始写入时间起满 200 ms 后，在下一个输出周期切换为黑帧。会议软件自身的缓冲和系统调度延迟需另测。
- 只允许一个写入方。[Extension/Trust.c](Extension/Trust.c) 使用系统代码签名服务检查 Apple 信任链、开发团队和两个明确的 Bundle ID。缺少签名信息、权限不足或检查失败时拒绝写入。不使用网络服务或可被任意本地进程写入的共享文件。
- **所有得到系统授权且选中此摄像头的应用都可能看到画面。** 主应用应在共享期间持续显示这一提醒并提供停止按钮。只在指定会议应用可见的能力仍需另行评估。

## 后续签名和真机验收

1. 按 Apple 的 Camera Extension 模板创建宿主及扩展目标。使用目录中的 Swift、C 和 plist 文件，两个目标都编译 `Shared/Frame.c`。宿主使用桥接头 `Host/Writer.h`，扩展使用 `Extension/Bridge.h`。按 [check.sh](check.sh) 配置链接框架。将扩展嵌入宿主的 `Contents/Library/SystemExtensions`。
2. 使用同一真实 Apple 团队配置两个目标的签名、App Group 和描述文件。核对 Team Identifier Prefix、扩展的 Mach 服务名及宿主的 System Extension 安装权限。示例标识须先确认可注册。若变更，须同步更新宿主申请 ID、代码签名要求和打包检查。正式分发前完成签名、公证和安装包验证。不要用无签产物申请激活，不关闭系统保护。
3. 在独立测试机的“应用程序”目录运行签名宿主。用户点「启用扩展」，按系统提示批准或拒绝。在需要管理员确认时保留系统授权流程。先确认 [设备枚举](../../tools/check-macos.js) 结果，再打开 QuickTime 或会议软件并选中 EasyLink Camera。
4. 确认默认黑屏。用户点「发送测试画面」后应看到移动白条。测试停止、进程退出、断流、重复启停、迟到帧、多个读者、第二个写入进程以及错误签名。若沙盒不允许按进程身份完成验证，须保持拒绝写入，查明可用的系统身份绑定方案。生产前还须验证客户端进程身份与签名检查之间的绑定和进程退出时序。
5. 点「停止发送」和「停用扩展」，完成系统要求的重启。复查设备消失。记录系统版本、CPU、签名方式、拒绝分支、黑帧延迟和会议另一端的实际结果。
