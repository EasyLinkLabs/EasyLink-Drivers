# EasyLink-Drivers

Windows 和 macOS 上的 EasyLink 虚拟摄像头、麦克风适配与验证工具。

**这里提供开发验证工具，尚未发布可供普通用户安装的虚拟摄像头或麦克风。** 只传文件无需这些组件，无需安装开发工具或修改安全设置。

## 实验版的构成

公开客户端目前提供应用内预览。要开发会议软件可选的系统设备，请在受控环境使用以下代码。安卓实验端与桌面端需各自确认对应的系统输出。手机只同意预览时，不得把音视频送给其他应用。

| 平台 | 摄像头 | 麦克风 | WebRTC 接入 |
| --- | --- | --- | --- |
| Windows 11 x64 | [Media Foundation 媒体源与控制程序](windows/camera/) | [WaveRT 驱动与专用 WASAPI 写入端](windows/audio/) | [Windows 与安卓实验客户端](windows/bridge/) |
| macOS 13+ | [Core Media I/O Camera Extension](macos/camera/) | [Core Audio HAL 插件](macos/audio/) | [视频与组合实验客户端](macos/bridge/) · [音频接入](macos/audio/rtc/) |

目前各组件分开编译和测试。桌面端配对需要 EasyLink-Core 生成临时身份。接入测试区分轨道授权、数据写入和系统设备三个环节。仅生成客户端不会注册虚拟设备。

**公开分发前仍要完成**两端签名、设备授权与进程隔离、首次安装和卸载、断开后清理，以及真实手机通话。尤其需要解决 Windows 专用播放端的非易连进程访问风险，并验证 Apple 沙盒内的签名与用户查询。请勿更改系统安全策略来运行开发版。

## 验证原始画面和音频

[复现步骤与原生接口](docs/media.md) · [持续集成记录](https://github.com/EasyLinkLabs/EasyLink-Drivers/actions/workflows/media.yml) · [正式分发与签名清单](docs/distribution.md)

- Chromium 通过同机两个 WebRTC 端点传递合成画面和音调，检查解码像素、PCM、单独发送、静音、恢复及停用。
- Windows x64 用 Flutter 插件相同版本的 libwebrtc DLL，向自定义轨道注入 I420 与 PCM，校验 C++ 回调数据和独立移除。
- 这些检查不调用手机摄像头或麦克风。Android 到电脑的授权连接、系统虚拟设备和会议应用仍需另行验收。

## 检查系统能否列出设备

适合开发者在组件安装前、启用后、卸载后对照检查。进入本仓库根目录，在目标电脑上运行。默认查两项，将末尾的 `both` 换成 `camera` 或 `microphone` 可以单独检查。

**Windows 11** 使用系统自带的 Windows PowerShell 5.1 和 WinRT 采集设备枚举接口。

```powershell
powershell.exe -NoProfile -File .\tools\check-windows.ps1 both
$LASTEXITCODE
```

**macOS 13 及以上** 使用系统自带的 JavaScript for Automation 和 AVFoundation。命令在终端执行，无需 Node.js。

```sh
/usr/bin/osascript -l JavaScript tools/check-macos.js both
echo $?
```

脚本只枚举采集设备，不打开音视频流，不安装组件，也不输出其他设备的名称。Windows 检查已启用的设备。名称匹配忽略大小写，允许操作系统给 `EasyLink Camera` 和 `EasyLink Microphone` 添加前缀或后缀。

| 状态 | 退出码 | 含义 |
| --- | --- | --- |
| FOUND | 0 | 所选项目都匹配到设备名称 |
| MISSING | 1 | 至少一项未匹配到。尚未安装组件时属于正常现象 |
| 参数、平台或查询错误 | 2 | 按错误提示检查环境后重试 |

退出码适用于脚本成功启动后处理的情况。若系统策略禁止执行脚本，请遵循本机安全策略，勿关闭签名或执行策略检查。

## 真机验收

1. 安装前记录两项基线。只启用一个组件时，单独检查对应项目。分别验证摄像头、麦克风及同时启用。
2. 在会议软件中手动选择相应输入。让另一端确认画面、声音、静音和停止共享。名称匹配无法证明设备来源、媒体质量或具体应用的访问权限。
3. 卸载并按系统提示完成重启，再次检查是否恢复到基线。记录系统版本、芯片架构、组件版本、检测结果和会议软件实测结果。

脚本尚待 Windows 与 macOS 真机验证。后续分别评估 [Media Foundation](https://learn.microsoft.com/en-us/windows/win32/api/mfvirtualcamera/nf-mfvirtualcamera-mfcreatevirtualcamera)、[SysVAD](https://github.com/microsoft/Windows-driver-samples/tree/main/audio/sysvad)、[Camera Extension](https://developer.apple.com/documentation/coremediaio/creating-a-camera-extension-with-core-media-i-o) 和 [Core Audio HAL](https://developer.apple.com/documentation/coreaudio/creating-an-audio-server-driver-plug-in)。
