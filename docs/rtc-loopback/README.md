# 在 Linux 上验证安卓到电脑的 WebRTC 接收路径

这个测试在同一进程里建立两个原生 WebRTC 连接，用明暗交替的合成画面和合成音频，检查接收端能否同时取得**解码后的视频和静音外放时的 PCM**。它调用与 [Windows 接收桥](../../windows/bridge/README.md) 相同的 [I420 转 NV12 和 PCM 转换函数](../../windows/bridge/MediaBlocks.h)。

## 复现

使用普通用户，在 Linux x86_64 上运行。需要 Python 3.10+、支持 C++17 的 g++、PulseAudio 服务程序，以及运行 libwebrtc 所需的 GLib、X11 和图形运行库。无需显示器。在干净的 Debian 13 环境中可用下列包准备依赖。

```sh
sudo apt-get install python3 g++ pulseaudio libglib2.0-0t64 libx11-6 libxcomposite1 libxdamage1 libxext6 libxfixes3 libxrandr2 libgbm1 libdrm2
```

在本仓库根目录运行。脚本在临时目录里编译和执行，完成后清理临时目录。请保留系统现有的防火墙和网络策略。

```sh
python3 docs/rtc-loopback/run.py
```

首次运行需要下载 [libwebrtc m150.7871.10 Linux x64](https://github.com/webrtc-sdk/webrtc-build/releases/tag/m150.7871.10)。如果已有压缩包，可离线运行。

```sh
python3 docs/rtc-loopback/run.py --archive /path/to/libwebrtc-linux-x64-release.zip
```

两种模式都会校验同一个 SHA-256。脚本为测试启动独立的 PulseAudio 实例，只加载空播放端点和临时 Unix 套接字，不发现物理设备，不接入当前桌面音频会话。双方的 SDP 只在进程内传递，媒体使用本机 WebRTC 连接，不配置 STUN 或 TURN 服务器。测试需要允许本机网络连接。

## 判断结果

本地一次运行的实际输出如下。数量随编码器、机器调度与音频后端启动时间而变化。

```text
decoded frames=61 dark=30 light=31 PCM blocks=74 non-silent=74 audio-only=26 callbacks after detach=0
```

成功时退出码为 0。测试要求收到两条有效远端轨道，转换结果包含明暗两种画面及非静音音频。移除画面接收器后，继续发送合成媒体，只有音频计数能增加。移除两路接收器后，两项计数都必须停止。脚本会在 35 秒后结束未完成的测试。

这里验证的是固定版本 Linux 原生 SDK 的协商、编解码、接收回调和格式转换。它没有运行安卓摄像头、Windows DLL、WASAPI 端点、驱动或会议软件，不能据此推断实机画质、延迟或虚拟设备兼容性。

## 来源与许可

测试代码采用仓库的 [Apache-2.0 许可](../../LICENSE)。脚本按需下载 SDK，不在仓库内分发 SDK 二进制。SDK 压缩包的 MIT 许可副本见 [LICENSE.libwebrtc](LICENSE.libwebrtc)。如另外分发二进制，还需核对 WebRTC 及其依赖的第三方许可。
