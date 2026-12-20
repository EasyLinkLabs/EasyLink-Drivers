"""Prepare the optional macOS audio plugin in a disposable EasyLink app copy."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DRIVERS = HERE.parents[2]
PACKAGE = "easylink_mac_audio"


def replace(text, before, after):
    if text.count(before) != 1:
        raise ValueError(f"Expected a single pinned anchor: {before!r}")
    return text.replace(before, after)


def prepare(app):
    """Called by the combined macOS bridge after applying dual consent."""
    app = Path(app).resolve()
    target = app / "packages" / PACKAGE
    if target.exists():
        raise FileExistsError("Use a fresh app copy")
    rtc = (app / "lib/media_rtc.dart").read_text()
    session = (app / "lib/media_session.dart").read_text()
    if ("get receivedAudio" not in rtc or "event.track.enabled = false;" not in rtc or
            "get canOutputMicrophone" not in session):
        raise ValueError("Missing explicit phone consent or default speaker mute")
    manifest = app / "pubspec.yaml"
    pub = replace(manifest.read_text(), "\ndependencies:\n",
                  f"\ndependencies:\n  {PACKAGE}:\n    path: packages/{PACKAGE}\n")
    ui = app / "lib/media.dart"
    src = replace(ui.read_text(), "import 'package:flutter/material.dart';",
                  f"import 'package:{PACKAGE}/{PACKAGE}.dart';\n"
                  "import 'package:flutter/material.dart';")
    anchor = "            onChanged: engine.canMonitor ? s.setMonitor : null,\n          ),"
    src = replace(src, anchor, anchor + """
        if (!phone && Platform.isMacOS && s.allowMicrophone &&
            engine.receivedAudio != null)
          MacMicOutput(
            key: ValueKey((engine.receivedAudio, s.muteEpoch)),
            track: engine.receivedAudio!,
            approved: s.canOutputMicrophone,
            monitor: s.monitor,
          ),""")
    shutil.copytree(HERE / "plugin", target)
    for name in ["EasyLinkMic.cpp", "EasyLinkMic.h", "Property.hpp", "PcmBuffer.hpp"]:
        shutil.copyfile(HERE.parent / name, target / "macos/Classes" / name)
    shutil.copyfile(DRIVERS / "LICENSE", target / "LICENSE")
    manifest.write_text(pub)
    ui.write_text(src)


def standalone(app):
    """Share the Android opt-in protocol while retaining stock macOS mute."""
    paths = ["lib/media.dart", "lib/media_rtc.dart", "lib/media_session.dart",
             "test/media_preview_test.dart"]
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        (root / "lib").mkdir()
        (root / "test").mkdir()
        for path in paths:
            shutil.copyfile(app / path, root / path)
        subprocess.run(["git", "apply", "--include=lib/*", "--include=test/media_preview_test.dart",
                        str(DRIVERS / "windows/bridge/client.patch")], cwd=root, check=True)
        rtc = root / "lib/media_rtc.dart"
        src = rtc.read_text()
        start = src.index("        // The Windows plugin")
        end = src.index("        if (_incomingAudio != null)", start)
        src = src[:start] + "        event.track.enabled = false;\n" + src[end:]
        start = src.index("  void monitor(bool listen)")
        end = src.index("  Future<void> switchCamera()", start)
        rtc.write_text(src[:start] + "  void monitor(bool listen) => _incomingAudio?.enabled = listen;\n\n" + src[end:])
        ui = root / "lib/media.dart"
        src = replace(ui.read_text(), "import 'package:flutter_webrtc/easylink_output.dart';\n", "")
        start = src.index("      if (s.active && !phone && Platform.isWindows) ...[")
        end = src.index("      ],\n", start) + len("      ],\n")
        ui.write_text(src[:start] + src[end:])
        for path in paths:
            shutil.copyfile(root / path, app / path)
    prepare(app)
    shutil.copyfile(HERE / "tests/mac_audio_test.dart", app / "test/mac_audio_test.dart")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path, help="app directory in a fresh 87f4a93 checkout")
    standalone(parser.parse_args().app.resolve())
