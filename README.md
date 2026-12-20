# EasyLink-Drivers

Windows 和 macOS 上的 EasyLink 虚拟摄像头、麦克风适配与验证工具。

**当前仅提供只读检测脚本，尚无驱动或安装包。** 如果只用 EasyLink 传文件，无需运行这些脚本。普通用户也无需安装开发工具或修改安全设置。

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
