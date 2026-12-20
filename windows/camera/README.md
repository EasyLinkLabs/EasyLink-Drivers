# EasyLink Camera · Windows 11 x64 开发验证

这个目录包含 Media Foundation 媒体源、摄像头控制程序、COM 注册脚本与无硬件测试。尚未签名，尚未在 Windows 11 的 Frame Server 或会议软件中完成验证。它不会随普通文件传输功能安装。

## 构建与测试

使用 Visual Studio 2022 的 C++ 桌面工具、Windows 11 SDK 22621 或更新版本、CMake 3.22+ 和 Python 3.9+。在本目录运行以下命令。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel 2
ctest --test-dir build -C Release --output-on-failure
```

构建产物位于 `build/Release`。CI 不执行注册脚本或控制程序。跨平台测试检查 NV12 帧头、时效和黑帧。Windows 额外使用隔离的本机测试管道验证部分写入、接收、拒绝错误 SID 和断开。测试还会直接加载 DLL，检查 COM 导出、工厂激活和 NV12 流描述符，不注册设备。缺少媒体运行库的 Windows Server 会明确跳过激活测试。测试需要 Windows SDK 编译但无需摄像头。Linux 或 macOS 可省略生成器和架构参数，仅编译和运行帧测试。

## 数据路径

- EasyLink 的 Windows 接收端在用户允许后向 `\\.\pipe\EasyLinkCamera-v1` 写入帧。格式定义见 `CameraPipe.h`，每帧含 32 字节小端头和连续的 1280×720 NV12 像素。目标 30 fps，时间基准为这台电脑的 `GetTickCount64()`。
- 控制程序将当前用户 SID 写入 MF 设备属性。媒体源只读本机管道，要求管道的所有者 SID 与该属性匹配，拒绝向管道服务端提供模拟权限。请以同一普通用户身份运行控制程序和 EasyLink。不同用户、无有效 SID、数据不完整或管道不可用都不会产生新的有效画面。
- 只保留最新完整帧，断开或无效数据回到黑帧。没有新数据时上一帧最多保留 1 秒。停止时释放管道和缓存。该原型只支持一个本地视频发送端，SID 校验不能区分同一账号下的不同进程。
- COM 源仅声明 NV12，不调用本机物理摄像头，不包含演示画面。应用能否识别设备还取决于系统设置、签名和格式兼容性。

## 仅供隔离测试机的手动验证

1. 明确授权后，管理员将审查过的 `EasyLinkCameraSource.dll` 放到仅管理员可写的 `%ProgramFiles%\EasyLink\Camera`。需具备 x64 Visual C++ 运行库。管理员在 x64 PowerShell 使用 `./source-registration.ps1 register-source -WhatIf` 检查固定路径和 CLSID。去掉 `-WhatIf` 才会写入系统级 COM 注册。
2. 回到普通用户，运行 `EasyLinkCameraControl.exe enable`。使用 `MFVirtualCameraAccess_CurrentUser`，设备在控制程序退出后保留。Windows 可能在名称后添加本地化的虚拟摄像头后缀。若权限、策略或签名阻止激活，请记录错误码，不要关闭保护。
3. 单独验证授权后有画面、取消共享后黑帧、切换用户不能接收、管道断开后恢复。可用仓库的 `tools/check-windows.ps1 camera` 检查枚举，还需在真实会议客户端由另一端确认实际画面。
4. `EasyLinkCameraControl.exe disable` 停用，`EasyLinkCameraControl.exe remove` 移除当前用户设备。清理所有使用过该设备的账号后，管理员执行 `./source-registration.ps1 unregister-source`，确认系统已释放 DLL，再移除测试文件。正式安装器、签名和升级回滚尚待实现。

## 来源与许可

`prepare.py` 校验两个归档的 SHA-256，只把需要的源码放入构建目录。它将 [Windows-Camera](https://github.com/microsoft/Windows-Camera/tree/626f8b19c5f367602f2e89c6b314573d3776c9df/Samples/VirtualCamera/VirtualCameraMediaSource) 的 SimpleMediaSource 和 COM 工厂适配到新的 CLSID，去掉物理摄像头包装、RGB 和颜色控件，用管道读取替换图案生成器。另使用 [WIL](https://github.com/microsoft/wil/tree/8bab4b25e77415ee737d2f3cd547c989c73bd920) 头文件。两者采用 MIT 许可。分发构建产物时须一并保留 `LICENSE.Windows-Camera` 和 `LICENSE.WIL`。
