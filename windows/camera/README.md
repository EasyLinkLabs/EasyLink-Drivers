# EasyLink Camera · Windows 11 x64

摄像头组件由系统级 COM 媒体源和普通用户控制程序组成。用户主动启用视频输出期间，控制程序为当前用户创建临时虚拟摄像头。不会读取电脑的物理摄像头、修改默认设备或更改隐私设置。

## 会话协议

安装组件后，由桌面客户端以当前用户直接启动 `EasyLinkCameraControl.exe serve` 并接管标准输入和输出。请禁用 shell 包装，视频写入端必须与启动方位于同一进程。可执行文件无需请求提升权限。单个 Windows 登录会话中只允许一个控制程序，互斥量为 `Local\EasyLinkCamera.Active.v1`。

- 收到独立一行 `READY` 后，系统已接受虚拟摄像头启动请求。会议软件中的设备名称以 `EasyLink Camera` 开头，Windows 可能追加本地化后缀。应用仍需单独验证帧和连接状态。
- 结束时写入 `stop` 加换行，或关闭输入管道。控制程序会依次调用 `Stop`、`Remove` 和 `Shutdown`，成功退出码为 0。使用 `MFVirtualCameraLifetime_Session` 和 `MFVirtualCameraAccess_CurrentUser`，异常终止时系统随会话句柄关闭回收设备。
- 失败时返回非零退出码，标准输出一行 `ERROR <类别> 0xXXXXXXXX`。最后一项为 HRESULT。类别包括 `UNSUPPORTED`、`NOT_INSTALLED`、`ACCESS_DENIED`、`BUSY`、`INITIALIZE`、`START`、`STREAM`、`CLEANUP`、`COMMAND`。客户端应同时处理子进程未能启动、异常退出或启动超时。

## 数据与授权

- `CameraPipe.h` 定义字节流协议。管道名为 `\\.\pipe\EasyLinkCamera-v1-` 加当前用户的规范 SID。帧由 32 字节小端头和连续的 1280×720 NV12 像素组成，目标 30 fps，时间基准为本机 `GetTickCount64()`。
- 控制程序在 `Start` 前将令牌的 `TokenUser` SID 写入自定义 `IMFVirtualCamera::SetString` 属性，激活时经 `IMFActivate` 传给流。这遵循微软 [VirtualCameraRegistrar.cpp](https://github.com/microsoft/Windows-Camera/blob/626f8b19c5f367602f2e89c6b314573d3776c9df/Samples/VirtualCamera/VirtualCameraManager_WinRT/VirtualCameraRegistrar.cpp#L49-L63) 的自定义属性示例。`AddDeviceSourceInfo` 用于关联物理摄像头，`AddProperty` 用于附加设备属性。此源无需两者。
- 媒体源只读本机管道，验证管道所有者 SID，禁止服务端模拟摄像头宿主身份。不同用户、缺少有效 SID、无效帧或连接断开均不会产生新的有效画面。只保留最近完整帧，最后一帧超过一秒便输出黑帧。停止时释放管道和缓存。另一个自定义属性通过 `SetUINT32` 传递控制程序的实际父进程 PID，读取端用 `GetNamedPipeServerProcessId` 核对。同一用户下其他进程创建的管道也会被拒绝。
- 录制授权和远端视频接收由客户端管理。摄像头组件本身不会主动联网，停止共享时客户端应同时关闭视频管道和控制程序。

## 构建与测试

使用 Visual Studio 2022 或更新版本的 C++ 桌面工具、Windows 11 SDK 22621 或更新版本、CMake 3.22+ 和 Python 3.9+。在本目录运行以下命令。

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel 2
ctest --test-dir build -C Release --output-on-failure
```

`build/Release` 中的 `EasyLinkCameraSource.dll` 和 `EasyLinkCameraControl.exe` 静态链接 CRT。控制程序在运行时检查系统媒体组件。开发测试需要 Media Foundation。Linux 或 macOS 可省略 `-A x64`，只运行帧测试。

Windows Server 2022 和 2025 上的自动测试直接加载未注册的 DLL，通过实际 `IMFSourceReader` 读取和比较初始黑帧、合成测试图像的全部 1,382,400 字节及断流黑帧。这个单进程测试允许测试进程读取自己写入的图像，不验证系统服务的身份。测试不会使用用户画面，测试进程需独占该账号的输出管道。请保留相邻的 `../bridge` 目录，系统测试编译时需要其中的正式发送端。

系统设备探测仅在本仓库主分支的临时 GitHub 托管 Server 2025 环境上运行。测试先单独记录只读能力查询 `MFIsVirtualCameraTypeSupported` 的结果，再检查控制程序的实际启动结果。若 Frame Server、系统 API 或权限不支持，工作流摘要会明确标记系统设备未验证。

系统允许时，测试会用临时注册验证启动、重复启动、停止、EOF、强制结束后重新启动，并只打开本次虚拟设备的符号链接。此时使用正式的 `PipeWriter`，保留 Local Service 读取权限限制与 Frame Server 进程检查。收到第一幅合成画面后，等待超过 500 毫秒的进程复核周期，再逐字节比对一幅不同的画面。停止发送后检查黑帧、确认设备接口已停用或移除，并清除临时 COM 注册和文件。这些检查不代表已在 Windows 11、手机视频输入或会议软件中完成兼容性验证。

## 隔离测试机上的手动部署

1. 明确授权后，由管理员把已审查的两个二进制文件放在仅管理员可写的 `%ProgramFiles%\EasyLink\Camera`。在 x64 PowerShell 使用 `./source-registration.ps1 register-source -WhatIf` 预览。去掉 `-WhatIf` 后才会注册固定 CLSID 的系统级 COM 源。
2. 用普通用户主动启动共享，在会议软件中选择相机并由另一端核对画面。分别检查失去视频输入时的黑帧、停止共享和应用异常退出后的设备回收、其他用户不可读取视频。遇到策略或隐私限制请记录错误码，保留原保护设置。
3. 所有用户停止共享并关闭相关会议软件后，管理员执行 `./source-registration.ps1 unregister-source`，确认系统释放 DLL 后再移除测试文件。

## 来源与许可

`prepare.py` 校验两个归档的 SHA-256，只把需要的源码放入构建目录。它将 [Windows-Camera](https://github.com/microsoft/Windows-Camera/tree/626f8b19c5f367602f2e89c6b314573d3776c9df/Samples/VirtualCamera/VirtualCameraMediaSource) 的 SimpleMediaSource 和 COM 工厂适配到新的 CLSID，去掉物理摄像头包装、RGB 和颜色控件，用管道读取替换图案生成器。另使用 [WIL](https://github.com/microsoft/wil/tree/8bab4b25e77415ee737d2f3cd547c989c73bd920) 头文件。两者采用 MIT 许可。分发构建产物时须一并保留 `LICENSE.Windows-Camera` 和 `LICENSE.WIL`。
