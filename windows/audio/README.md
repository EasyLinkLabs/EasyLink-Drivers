# Windows 11 x64 虚拟麦克风

易连将手机授权的远端音频送入用户单独安装的标准版 VB-CABLE。会议软件从 `CABLE Output` 收音。EasyLink 安装包不包含 VB-CABLE、第三方驱动安装器或未签名驱动。文件互传和应用内预览不依赖虚拟线。

## 使用前检查

1. 如需虚拟麦克风，请自行从 [VB-Audio 官网](https://vb-audio.com/Cable/) 获取标准版驱动，依照厂商许可和说明操作。驱动安装后 Windows 可能更改默认设备，请先检查系统声音设置。
2. 保留耳机或扬声器作为默认播放和默认通信设备。请勿将 `CABLE Input` 或 `CABLE In 16 Ch` 作为默认播放端。建议保留原来的默认麦克风。关闭虚拟线的「侦听此设备」，避免转播到扬声器。
3. 将这根虚拟线专用于本次通话。关闭占用它的播放器和录音程序。在易连中明确授权后，在会议应用的麦克风列表选择 `CABLE Output (VB-Audio Virtual Cable)`。停止通话时关闭易连中的麦克风输出。
4. 独占模式只约束易连使用的播放端。其他获得录音权限的应用也可能读取虚拟线，用户配置的侦听或第三方转发也可能转播音频。易连不会更改默认设备、隐私权限或系统安全设置，也不会捕获电脑本地的声音。

## 端点识别与状态

依据 [Pack46](https://download.vb-audio.com/Download_CABLE/VBCABLE_Driver_Pack46.zip) 和 [Pack45](https://download.vb-audio.com/Download_CABLE/VBCABLE_Driver_Pack45.zip) 的 `vbMmeCable64_win10.inf`，仅接受对应的 3.5.2.0 和 3.3.1.7 版本。通过设备拓扑找到实际 PnP 实例，要求硬件 ID 为 `VBAudioVACWDM`、服务为 `VBAudioVACMME`、驱动提供商为 `VB-Audio Software`、产品为 `VB-Audio Virtual Cable`。用 [SetupVerifyInfFileW](https://learn.microsoft.com/windows/win32/api/setupapi/nf-setupapi-setupverifyinffilew) 核验驱动存储中 INF 对应的签名目录。这项检查不重新验证内核中加载的二进制文件。

播放端和录制端必须同属一个 PnP 实例，且处于启用状态。按照[厂商手册第 6–7 页](https://vb-audio.com/Cable/VBCABLE_ReferenceManual.pdf)，只选描述为 `CABLE Input` 的扬声器端口，排除 `CABLE In 16 Ch` 线路端口，并确认有对应的 `CABLE Output`。不会凭用户可修改的显示名选设备。只查询录制端元数据，不启动录制流。

| 状态 | 含义与处理 |
| --- | --- |
| `ready` | 端点身份及默认输出检查通过。独占和格式在用户开启时实际协商。 |
| `unsupported` | 需要 Windows 11 x64。 |
| `missing` | 没有活动的兼容设备，请检查驱动和设备启用状态。 |
| `driver_identity` / `driver_catalog` | 无法确认标准版身份或驱动签名目录。 |
| `port_name` / `port_type` | 未知端口描述或播放端类型异常。16ch 和 16 Ch 均排除。 |
| `pair_missing` / `incompatible` | 缺少一端或端点 ID 异常。 |
| `ambiguous` | 存在多组或重复端点，请只保留一组。 |
| `default_playback` | 修改默认播放设备。 |
| `default_communications` | 修改默认通信播放设备。 |
| `default_output` | 请把系统与通信默认播放设备切回耳机或扬声器。 |
| `busy` | 独占受限或端点被占用，请检查设备设置并关闭占用程序。 |
| `format` | 需要独占 48 kHz、双声道、16 位 PCM。 |
| `changed` | 设备或路由已变化，确认后重新开启。 |
| `unavailable` | 当前无法核验音频环境，请检查设备和系统音频服务。 |

`AudioFeed::Status()` 只读检查，`LastStatus()` 用于获取本次操作结果。系统、媒体、通信三个播放角色均须避开同一适配器。运行时订阅设备变更，并每 250 毫秒复查默认设备 ID。路由发生变化时停止输出，不自动重启。耳机试听使用独立的 `MonitorSafe()`，不要求安装虚拟线。

每块 PCM 长 10 毫秒，共 480 个双声道采样。内存队列最多存 4 块，预缓冲 2 块，欠载补零，丢弃超过 60 毫秒的旧块。静音会清空队列并重置音频流，在保持独占的同时输出静音。停止或断连后释放端点。

## 验证范围

[Windows 工作流](../../.github/workflows/windows-audio.yml) 编译正式和实验两套代码，并检查模拟设备、错误身份、重复/缺失端点、三角色默认路由、抖动队列与只读状态。构建机不安装驱动，不实际播放或录制。Linux 可执行 `c++ -std=c++17 policy_test.cpp -o policy-test && ./policy-test`，加 `-DEASYLINK_LAB_AUDIO` 验证实验版。

Windows 11 实机仍需验证实际设备属性、驱动签名与格式协商、静音恢复、拔插和默认设备切换、断网清音、应用退出、会议软件选择以及耳机回声。请只用合成测试音或明确授权的测试音频。

## 独立实验驱动

仅在开发构建中定义 `EASYLINK_LAB_AUDIO` 时使用原有的 EasyLink Feed。正式代码没有这条备用输出路径。

- [prepare.py](prepare.py) 在新目录生成 [Microsoft Simple Audio Sample 固定版本](https://github.com/microsoft/Windows-driver-samples/tree/bc620750290b6bd463a8168ade5e54255ab9cac7/audio/simpleaudiosample) 的派生工程。上游授权为 [MS-PL](https://github.com/microsoft/Windows-driver-samples/blob/bc620750290b6bd463a8168ade5e54255ab9cac7/LICENSE)，脚本保留上游版权和许可证，生成的派生工程遵循 MS-PL。仓库内原创接口和独立测试按主仓库许可发布。
- EasyLink Feed 是专用播放端，EasyLink Microphone 是对应的输入端。两个端点均设置 NeverSetAsDefaultEndpoint，原生格式固定为 48 kHz、双声道、16 位整数。移除样例中的正弦波生成和播放数据写文件路径。每个适配器独立分配最多 40 ms 的内存队列，欠载补零，过期、停止或受保护内容均清空。没有系统环回采集。
- 在 Windows 2022 构建机按 [工作流](../../.github/workflows/windows-audio.yml) 检查 MSVC 和 WDK。VS 2022 构建固定使用 SDK/WDK NuGet 10.0.26100.6584，生成目录与上游检出目录相互独立。[构建记录](https://github.com/EasyLinkLabs/EasyLink-Drivers/actions/runs/50648209241)覆盖 WASAPI 编译、内存队列测试和 x64 Release 驱动编译。独立队列测试也可在 Linux 执行 `c++ -std=c++17 test.cpp -o pipe-test && ./pipe-test`。
