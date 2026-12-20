# Copyright EasyLink contributors. SPDX-License-Identifier: Apache-2.0
"""Run only the isolated synthetic Linux WebRTC test, never install a device."""
import argparse
import hashlib
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
import time
import urllib.request
import zipfile

HERE = Path(__file__).resolve().parent
WINDOWS = HERE.parents[1] / "windows"
URL = ("https://github.com/webrtc-sdk/webrtc-build/releases/download/"
       "m150.7871.10/libwebrtc-linux-x64-release.zip")
SHA256 = "74472289b318d4302ac70ab6d1a55ae051b6914dac13935fd7a63954c3f407ab"


def build(work, archive):
    if not archive:
        archive = work / "sdk.zip"
        with urllib.request.urlopen(URL, timeout=90) as source, archive.open("wb") as output:
            shutil.copyfileobj(source, output)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != SHA256:
        raise RuntimeError("Unexpected SDK archive")
    with zipfile.ZipFile(archive) as sdk:
        sdk.extractall(work)
    root = work / "linux-x64-release"
    binary = work / "loop"
    subprocess.run([
        "g++", "-std=c++17", "-O2", "-DRTC_DESKTOP_DEVICE", "-I", root / "include",
        "-I", WINDOWS / "camera", "-I", WINDOWS / "bridge", HERE / "loop.cc",
        "-L", root / "lib", f"-Wl,-rpath,{root / 'lib'}", "-lwebrtc", "-o", binary,
    ], check=True)
    return binary


def test(work, binary):
    # The WebRTC factory needs an audio backend even with synthetic tracks.
    # Give it a separate socket, no hardware discovery and no audio routing
    # to any existing PulseAudio or PipeWire user session.
    socket = work / "null-audio"
    env = dict(os.environ, HOME=str(work), XDG_RUNTIME_DIR=str(work),
               XDG_CONFIG_HOME=str(work), PULSE_RUNTIME_PATH=str(work),
               PULSE_SERVER=f"unix:{socket}", PULSE_COOKIE=str(work / "cookie"))
    cmd = [
        "pulseaudio", "-n", "--daemonize=no", "--use-pid-file=no", "--exit-idle-time=-1",
        "--disallow-exit", "--log-level=error",
        "--load=module-null-sink sink_name=easylink_test",
        f"--load=module-native-protocol-unix socket={socket}",
    ]
    with (work / "pulse.log").open("wb") as log:
        daemon = subprocess.Popen(cmd, cwd=work, env=env, stdout=log, stderr=log)
        try:
            for _ in range(100):
                if socket.is_socket():
                    break
                if daemon.poll() is not None:
                    break
                time.sleep(0.05)
            if not socket.is_socket() or daemon.poll() is not None:
                raise RuntimeError((work / "pulse.log").read_text(errors="replace")[-1200:])
            subprocess.run([binary], cwd=work, env=env, check=True, timeout=35)
        finally:
            daemon.terminate()
            try:
                daemon.wait(timeout=5)
            except subprocess.TimeoutExpired:
                daemon.kill()
                daemon.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, help="Reuse the pinned SDK ZIP")
    args = parser.parse_args()
    if platform.system() != "Linux" or platform.machine() != "x86_64" or os.getuid() == 0:
        parser.error("Use a non-root Linux x86_64 account")
    for program in ("g++", "pulseaudio"):
        if not shutil.which(program):
            parser.error(f"{program} is required")
    with tempfile.TemporaryDirectory(prefix="easylink-synthetic-", dir="/tmp") as directory:
        work = Path(directory)
        test(work, build(work, args.archive))
