# EasyLink-Drivers

English · [简体中文](README.zh-CN.md)

Camera and microphone components for [EasyLink](https://github.com/EasyLinkLabs/EasyLink). For a regular installation, use the [app and setup guide](https://easylinklabs.github.io/EasyLink-Web/en.html#media). File transfers and in-app previews work without virtual devices.

## Windows 11 x64

- [Camera](windows/camera/) provides the EasyLink Camera source for meeting apps.
- [Audio](windows/audio/) includes experimental development work. The public app routes phone audio through standard [VB-CABLE](https://vb-audio.com/Cable/), a separately distributed proprietary product. The experimental WaveRT driver is not shipped with EasyLink.
- [Bridge](windows/bridge/) connects the app to native media components.

Leave the default playback and communications output on your headphones or speakers. EasyLink sends phone audio to CABLE Input. Choose CABLE Output as the microphone in your meeting app.

## macOS development

See the [camera](macos/camera/), [audio](macos/audio/) and [bridge](macos/bridge/) experiments. These sources do not imply that virtual devices are available in the public Mac preview.

## Verification

Read the [media interface](docs/media.md) and [distribution notes](docs/distribution.md). To check whether the OS lists both devices, run the corresponding command from the repository root.

**Windows**

```powershell
powershell.exe -NoProfile -File .\tools\check-windows.ps1 both
```

**macOS**

```sh
/usr/bin/osascript -l JavaScript tools/check-macos.js both
```

Device enumeration alone cannot confirm that a meeting app receives live media. Test video, audio and revoking access with a real phone. See the [device checklist](README.zh-CN.md#真机验收) in Chinese.
