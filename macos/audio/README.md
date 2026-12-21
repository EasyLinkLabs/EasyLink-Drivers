# EasyLink Microphone · macOS 候选组件

目标为 macOS 13 及以上的 Intel 和 Apple Silicon。这个 Core Audio HAL 插件只提供一个虚拟输入。会议软件选择 **EasyLink Microphone** 后，在同一用户的易连客户端授权共享期间接收手机音频。用户需另行安装已签名且经过公证的 HAL 组件。主应用只检测固定位置的组件和系统中的实际设备，不请求自动安装。临时签名、组件缺失或身份不符时不发送音频。此仓库的构建测试不会产生可供用户安装的签名发行包。

## 无硬件验证

从仓库根目录使用 CMake 3.24 及以上和 C++17。在 Linux 上只构建离线音频测试，不会拉取第三方代码。

```sh
cmake -S macos/audio -B build/audio -DCMAKE_BUILD_TYPE=Release
cmake --build build/audio --parallel 3
ctest --test-dir build/audio --output-on-failure
```

在装有 Xcode 的 Mac 上，配置时还可传入 `-DCMAKE_OSX_ARCHITECTURES='arm64;x86_64' -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0`。首次配置下载并校验固定版本的 libASPL。产物为 `build/audio/EasyLinkMicrophone.driver` 和 `build/audio/libEasyLinkMicClient.a`。构建及测试均不安装组件、不打开本机摄录设备、不改默认输入输出。

- `pcm_test` 验证格式、欠载补零、超时、满载丢旧帧、并发停止、用户和进程隔离。
- `hal_test` 在进程内创建插件和设备，使用测试程序内的合成身份写入 PCM，检查 HAL 属性与两阶段输入回调、多个客户端及拒绝写入。测试身份无法从发布插件的入口传入。
- 未设置 `-DEASYLINK_TEAM_ID` 时，驱动拒绝一切写入。发布构建应指定签署 `io.easylinklabs.easylink` 客户端的 Apple Team ID。该参数不承担签名功能。

## 接入已授权的远端轨道

链接 `libEasyLinkMicClient.a`、CoreAudio、CoreFoundation、Security 和 C++ 运行库，包含 [EasyLinkMic.h](EasyLinkMic.h)。调用方须先确认用户同意共享手机麦克风，只挂接本次会话的远端 WebRTC 音频轨道。不要接入本机麦克风、系统混音或其他轨道。

1. 在独立串行工作线程调用 `uint32_t device = 0;` 和 `el_mic_open(&device)`，按固定 UID 查找设备，检查该设备是否归属预期 HAL 插件，并核验固定路径的所有者、主应用与插件的团队和代码签名。所有函数返回 0 表示成功，其余值为 OSStatus。找不到设备时停用此功能，不切换到其他输入。
2. 仅传 48 kHz、单声道、16 位有符号小端 PCM，每 10 ms 调一次 `el_mic_write(device, samples, 480)`。其他格式先在客户端转换。调用包含同步 HAL 属性写入和签名核验，不在 WebRTC 或音频实时回调内调用。工作线程只保留最新待发帧，过期帧直接丢弃。
3. 用户静音、撤销、断线、切换会话或退出时，先移除轨道回调，清空待发帧，再串行调用 `el_mic_stop(device)`。此调用发送空包清空缓冲，不销毁设备 ID。用户主动取消静音且原授权仍有效时可继续写入。断线或撤销后须重新获得授权。调用失败时停止递交并向用户报告。

仅有一个输入流，无输出流或系统音频捕捉。自定义属性 `elp1` 接收 960 字节的 CFData 或表示停止的空 CFData，读取此属性始终返回空值。插件在控制线程根据 HAL 提供的 PID 检查发送进程的 Apple 签名、Team ID、标识符和系统用户，活动期间排斥其他写入进程。未取得身份时拒绝访问。共享的 ReadInput 始终为零，ProcessInput 仅给同一用户的已登记客户端填充 Float32。该用户允许访问麦克风的其他应用也可能选中此设备。

每个客户端有独立读取位置。内存最多保留 6 帧共 60 ms，缓冲满时丢旧帧，缺帧或争用时补零。显式停止会清空缓冲，意外断开时下次读写会丢弃年龄达到 80 ms 的帧。插件不保存音频到磁盘。会议软件已缓存的声音不会被追回。

## 独立安装包

在仓库根目录使用已经完成编译的通用插件创建单独的安装包。

```sh
bash macos/audio/package.sh build/audio build/components
```

默认生成无签名的 `EasyLinkMicrophone.pkg`，只允许使用没有设置团队 ID 的构建。此包用于在隔离目录解开并检查文件，不可分发或安装。[工作流](../../.github/workflows/mac-audio.yml) 检查包内文件清单、固定安装位置、不可重定位设置、无安装脚本及拒绝临时签名。

维护者使用真实 Team ID 重新编译，再使用同一团队的 Developer ID Application 和 Developer ID Installer 身份签名。

```sh
cmake -S macos/audio -B build/signed-mic -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES='arm64;x86_64' -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DEASYLINK_TEAM_ID="$TEAM_ID"
cmake --build build/signed-mic --parallel 3
bash macos/audio/package.sh build/signed-mic build/signed \
  "$TEAM_ID" "$APPLICATION_IDENTITY" "$INSTALLER_IDENTITY"
```

脚本只在输出目录内创建临时文件，不运行安装器、不停止音频服务、不改默认设备。最终安装目标为 `/Library/Audio/Plug-Ins/HAL/EasyLinkMicrophone.driver`。分发前另行完成公证、附加票据及验证。用户需在 macOS 安装器中核对开发者和权限，按系统提示重启，回到主应用检查状态。

## 发布和实机验收

- 在受控 Mac 上使用真实客户端签名验证 HAL 沙箱中的进程身份查询、逐帧签名校验开销、不同会议软件的 ProcessInput 回调和跨用户静音。若 HAL 无法提供可靠身份则保持静音。若延时或丢帧不可接受，须先改进传输方案再发布。单元测试无法替代这些验证。
- 发布前由维护者对插件和客户端做 Developer ID Application 签名，使用 Developer ID Installer 签署仅含目标组件的安装包，公证、附加票据并验证。用户确认安装时仅写入 `/Library/Audio/Plug-Ins/HAL/EasyLinkMicrophone.driver`，由 root:wheel 持有，普通用户无写权限。遵循系统提示重启。不要关闭 Gatekeeper、SIP 或任何安全检查。
- 用 `/usr/bin/osascript -l JavaScript tools/check-macos.js microphone` 对照安装前后枚举。由会议另一端确认只有授权手机声音，静音、停止、断网、异常退出及快速用户切换后无串音。分别验证 Intel 与 Apple Silicon。
- 卸载时结束共享和会议，使用同样经过签名、公证的卸载程序，验证路径和组件签名后只移除本组件，按系统提示重启，枚举应恢复至基线。仓库未提供自动卸载程序。

## 来源

[libASPL 633e0f7](https://github.com/gavv/libASPL/tree/633e0f70203edd87d320fc5a3cae901e1363aac5) 提供 HAL 对象与分发机制。工厂与打包方式参考其 SinewaveDevice 示例。CMake 固定归档 SHA-256，并把 [MIT 及 Apple 许可](third_party/libASPL/) 复制到插件资源目录。另见 [Apple 的 Audio Server Plug-in 指南](https://developer.apple.com/documentation/coreaudio/creating-an-audio-server-driver-plug-in)。
