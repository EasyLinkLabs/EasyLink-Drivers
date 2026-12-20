# Windows 11 虚拟麦克风实验

目前仅在构建机编译。本目录不提供安装程序，不在开发机安装驱动。用户使用文件互传和应用内预览无需驱动。请勿将未签名的 SYS 文件作为正式驱动分发。

- [prepare.py](prepare.py) 在新目录生成 [Microsoft Simple Audio Sample 固定版本](https://github.com/microsoft/Windows-driver-samples/tree/bc620750290b6bd463a8168ade5e54255ab9cac7/audio/simpleaudiosample) 的派生工程。上游授权为 [MS-PL](https://github.com/microsoft/Windows-driver-samples/blob/bc620750290b6bd463a8168ade5e54255ab9cac7/LICENSE)，脚本保留上游版权和许可证，生成的派生工程遵循 MS-PL。仓库内原创接口和独立测试按主仓库许可发布。
- EasyLink Feed 是专用播放端，EasyLink Microphone 是对应的输入端。两个端点均设置 NeverSetAsDefaultEndpoint，原生格式固定为 48 kHz、双声道、16 位整数。移除样例中的正弦波生成和播放数据写文件路径。每个适配器独立分配最多 40 ms 的内存队列，欠载补零，过期、停止或受保护内容均清空。没有系统环回采集。
- [AudioFeed](AudioFeed.h) 仅由用户批准的接收端主动启动。通过设备拓扑匹配唯一硬件 ID，拒绝默认输出，独占打开专用端点。输入为每声道 480 个采样的交错 PCM。停止后清空缓冲。设备缺失、身份不符或独占失败均返回错误，不能回退到扬声器。
- 在 Windows 2022 构建机按 [工作流](../../.github/workflows/windows-audio.yml) 检查 MSVC 和 WDK。VS 2022 构建固定使用 SDK/WDK NuGet 10.0.26100.6584，生成目录与上游检出目录相互独立。[构建记录](https://github.com/EasyLinkLabs/EasyLink-Drivers/actions/runs/50648209241)覆盖 WASAPI 编译、内存队列测试和 x64 Release 驱动编译。独立队列测试也可在 Linux 执行 `c++ -std=c++17 test.cpp -o pipe-test && ./pipe-test`。

## 发布前必须验证

真实设备拓扑与驱动身份匹配、设备显示名称、独占模式和音频格式协商、跨用户隔离、拒收非易连来源、系统休眠和热插拔、断流静音、受保护内容处理、各会议软件选择与回声、HLK 和微软驱动签名。目前仅凭 Windows 音频端点无法强制其他进程在易连未运行时禁止访问该端点。这是正式分发前必须解决的授权边界。未将此实验驱动装入 EasyLink 安装包。
