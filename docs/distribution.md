# 虚拟设备正式分发前的检查项

Windows 11 x64 摄像头随 v0.4 客户端提供可选安装的测试组件，尚未做发布者签名。v0.5 支持配合用户独立安装的 [VB-CABLE 标准版](https://vb-audio.com/Cable/)输出会议麦克风。VB-CABLE 属于第三方非开源程序，应按[厂商许可](https://vb-audio.com/Services/licensing.htm)使用。易连只通过系统 WASAPI 接口定向输出，不分发或安装该驱动。自研 WaveRT 系统麦克风仍在实验阶段。v0.6 把 Mac 组件接入了开发构建，尚未取得完整发布签名。以下是稳定发布前的依赖和预算项。文件互传无需这些组件。

## Windows

| 组件 | 工程与签名 | 还需要确认 |
| --- | --- | --- |
| EasyLink Camera | Windows 11 Build 22000 起，使用 [MFCreateVirtualCamera](https://learn.microsoft.com/windows/win32/api/mfvirtualcamera/nf-mfvirtualcamera-mfcreatevirtualcamera) 和自定义媒体源 CLSID。管理员首次安装机器级 COM 源，运行时仅创建当前用户的会话设备。按用户态组件评估 DLL、宿主、安装程序的 Authenticode 签名与时间戳。 | 核实媒体源注册、相机隐私设置、系统服务访问权限及卸载清理。Windows Server 构建机的 SDK 回调测试无法证明 Windows 11 能列出摄像头。 |
| EasyLink Microphone | [当前实验](../windows/audio/)基于微软 [Simple Audio Sample](https://github.com/microsoft/Windows-driver-samples/tree/bc620750290b6bd463a8168ade5e54255ab9cac7/audio/simpleaudiosample)。正式版须验证端点访问控制、INF、内存队列和电源管理，按 [内核签名策略](https://learn.microsoft.com/windows-hardware/drivers/install/kernel-mode-code-signing-policy--windows-vista-and-later-) 申请 Microsoft 签名。 | 确认组织能注册[硬件开发者计划](https://learn.microsoft.com/windows-hardware/drivers/dashboard/hardware-program-register)，提交时有有效的[关联 EV 证书](https://learn.microsoft.com/windows-hardware/drivers/dashboard/code-signing-reqs)。生产方案按目标 Windows 版本评估 HLK 测试和 WHCP 认证。[Attestation 签名](https://learn.microsoft.com/windows-hardware/drivers/dashboard/driver-signing-offerings)不能用于面向零售用户的 Windows Update 分发。 |

**成本待报价。** 分项询价代码签名证书、硬件令牌或托管密钥、续期、测试机及 HLK 兼容性测试。微软文档列出条件和证书机构，没有统一采购价。现有测试 EXE 的发布不代表驱动已获签名。

## macOS

[本地打包和公证步骤](https://github.com/EasyLinkLabs/EasyLink/blob/main/SIGNING.md)使用同一团队的 Developer ID Application 和 Installer 身份，分别构建嵌入摄像头扩展的应用与独立麦克风包。两者都要通过签名和公证检查。CI 中的无签组件仅用于验证构建、包内容和拒绝未授权的访问，不要直接安装。

| 组件 | 工程与签名 | 还需要确认 |
| --- | --- | --- |
| EasyLink Camera | [Core Media I/O Camera Extension](https://developer.apple.com/documentation/coremediaio/creating-a-camera-extension-with-core-media-i-o) 从 macOS 12.3 提供，本项目先验收 13 及以上。宿主捆绑扩展、配置 System Extension 权限，宿主与扩展共享 App Group。 | 验证团队签名、描述文件、用户批准、撤销授权及升级卸载。独立进程需要限制 IPC 访问，客户端退出后清除旧帧。 |
| EasyLink Microphone | [当前组件](../macos/audio/)使用 [Core Audio HAL 插件](https://developer.apple.com/documentation/coreaudio/creating-an-audio-server-driver-plug-in)。Apple 样例将组件安装至 `/Library/Audio/Plug-Ins/HAL` 并重启。 | 评估管理员授权、安装包签名、音频服务实时线程安全、格式协商及重启恢复。不能假定样例的安装方式或音频格式符合产品要求。 |

站外分发按 [Apple 公证要求](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)准备 Developer ID 签名，应用和命令行工具启用 Hardened Runtime，检查嵌套组件、安装包签名及时间戳，以 `notarytool` 提交并装订票据。验收 Gatekeeper 在干净系统和离线环境的行为。

**成本。** [Apple Developer Program](https://developer.apple.com/support/enrollment/) 标准年费 99 美元，地区和本币价格以注册页为准。另计 Mac 测试机、开发及签名维护成本。组织注册、证书和权限状态均待核实。

## 发布门槛

- 确认软件、示例和二进制依赖的授权及再分发条款。密钥只在受控签名环境使用，公开 PR 无权访问。
- 在启用系统默认安全防护的干净电脑上完成安装、升级、撤销、卸载和重装，复查设备枚举。不得要求用户关闭驱动签名检查、系统完整性保护或 Gatekeeper。
- 在目标会议应用逐路选择设备并让通话对端确认音画。断开手机、撤销权限和应用崩溃时应立即停止输出旧内容。未通过的组件不随正式版本发布。
