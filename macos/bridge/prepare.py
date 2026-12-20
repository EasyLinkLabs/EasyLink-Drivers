"""Materialize a separate, pinned test client. Does not modify the source app or pub cache."""
import argparse
import io
from pathlib import Path
import runpy
import shutil
import subprocess
import tarfile

HERE = Path(__file__).resolve().parent
CAMERA = HERE.parent / "camera"
WINDOWS = HERE.parents[1] / "windows" / "bridge"
PIN = "87f4a930b41a4f222918d02fcd00a4e59ba60b03"


def replace(path, before, after):
    text = path.read_text(encoding="utf-8")
    if text.count(before) != 1:
        raise ValueError(f"Expected one match in {path.name}: {before[:60]}")
    path.write_text(text.replace(before, after), encoding="utf-8")


def between(path, first, last):
    text = path.read_text(encoding="utf-8")
    start = text.index(first)
    return text[start:text.index(last, start)]


def prepare(source, destination, with_audio=False):
    for checkout in (source, HERE.parents[1]):
        if destination.resolve().is_relative_to(checkout.resolve()):
            raise ValueError("Use a location outside both source checkouts")
    archive = subprocess.check_output(["git", "-C", str(source), "archive", PIN, "app"])
    destination.mkdir(parents=True, exist_ok=False)
    with tarfile.open(fileobj=io.BytesIO(archive), mode="r:") as tar:
        tar.extractall(destination, filter="data")
    app = destination / "app"
    screen = app / "lib/media.dart"
    rtc = app / "lib/media_rtc.dart"
    monitor = between(rtc, "  void monitor(", "  Future<void> switchCamera()")
    # Reuse the phone grant and wire protocol of the Windows lab client, but
    # do not use its forked plugin, platform builds or speaker volume policy.
    subprocess.run(["git", "apply", "--include=lib/media*.dart",
                    "--include=test/media_preview_test.dart",
                    str(WINDOWS / "client.patch")], cwd=app, check=True)
    replace(rtc, between(rtc, "  void monitor(", "  Future<void> switchCamera()"), monitor)
    replace(rtc, between(rtc, "        // The Windows plugin", "        if (_incomingAudio"),
            "        event.track.enabled = false;\n")
    replace(screen, "package:flutter_webrtc/easylink_output.dart",
            "package:easylink_camera/easylink_camera.dart")
    replace(screen, "Platform.isWindows) ...[", "Platform.isMacOS) ...[")
    replace(screen, between(screen, "        if (s.allowMicrophone && engine.receivedAudio",
                            "      ],\n      if (s.active && phone)"), "")
    replace(screen, "EasyLinkOutput(", "EasyLinkCameraOutput(")
    if not with_audio:
        replace(screen, "        if (_camera || _microphone)\n          const Text('以下授权",
                "        if (_camera)\n          const Text('以下授权")
        replace(screen, between(screen, "        if (_microphone)\n          CheckboxListTile(",
                                "        const SizedBox(height: 12),"), "")
        replace(screen, "  bool _micOutput = false;\n", "")
        replace(screen, "      _micOutput = false;\n", "")
        replace(screen, "            if (!v) _micOutput = false;\n", "")
        replace(screen, "                  outputMicrophone: _micOutput,\n", "")
        replace(screen, "if (!s.allowCamera && !s.allowMicrophone)", "if (s.camera && !s.allowCamera)")
        replace(app / "lib/media_session.dart",
                "_allowMicrophone = audio && message['outputMicrophone'] == true;",
                "_allowMicrophone = false;")
    replace(app / "macos/Runner/Info.plist", "\t<key>NSLocalNetworkUsageDescription</key>",
            "\t<key>NSCameraUsageDescription</key>\n"
            "\t<string>用于连接 EasyLink Camera 虚拟设备，仅发送你确认共享的手机画面。</string>\n"
            "\t<key>NSLocalNetworkUsageDescription</key>")
    package = app / "packages/easylink_camera"
    shutil.copytree(HERE / "plugin", package)
    shutil.copyfile(HERE.parents[1] / "LICENSE", package / "LICENSE")
    for file in ["Host/Writer.c", "Host/Writer.h", "Shared/Frame.c", "Shared/Frame.h",
                 "Shared/FramePolicy.h"]:
        output = package / "macos/Classes" / file
        # With Clang modules, CoreMediaIO imports Foundation through its
        # umbrella header. The standalone C writer therefore needs ObjC mode
        # in the generated CocoaPods target. Its C ABI stays unchanged.
        if file == "Host/Writer.c":
            output = output.with_suffix(".m")
        output.parent.mkdir(exist_ok=True)
        shutil.copyfile(CAMERA / file, output)
    replace(app / "pubspec.yaml", "  flutter_webrtc: 1.8.0",
            "  flutter_webrtc: 1.8.0\n  easylink_camera:\n    path: packages/easylink_camera")
    shutil.copyfile(HERE / "tests/camera_test.dart", app / "test/mac_camera_test.dart")
    if with_audio:
        runpy.run_path(str(HERE.parent / "audio/rtc/prepare.py"))["prepare"](app)
    # Preserve every hosted dependency checksum. Only local packages are new.
    packages = ["easylink_camera"]
    if with_audio:
        packages.append("easylink_mac_audio")
        replace(app / "pubspec.lock", '  flutter: ">=3.41.0"', '  flutter: ">=3.41.9"')
    entries = "".join(f'''  {name}:
    dependency: "direct main"
    description:
      path: "packages/{name}"
      relative: true
    source: path
    version: "0.1.0"
''' for name in packages)
    replace(app / "pubspec.lock", "  fake_async:", entries + "  fake_async:")
    print("Prepared", app)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Existing EasyLink git checkout with the pinned commit")
    parser.add_argument("destination", type=Path, help="Fresh output directory outside all checkouts")
    parser.add_argument("--audio", action="store_true", help="Also wire the experimental Mac audio plugin")
    args = parser.parse_args()
    prepare(args.source.resolve(), args.destination.resolve(), args.audio)
