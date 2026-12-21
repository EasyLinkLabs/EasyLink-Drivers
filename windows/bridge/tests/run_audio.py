"""Linux only. Exercise the production bridge against an isolated null sink."""
import argparse
import hashlib
import os
from pathlib import Path
import platform
import runpy
import shutil
import subprocess
import tempfile
import urllib.request
import zipfile

HERE = Path(__file__).resolve().parent
HARNESS = runpy.run_path(str(HERE.parents[2] / "docs/rtc-loopback/run.py"))


def build(work, archive):
    if not archive:
        archive = work / "sdk.zip"
        with urllib.request.urlopen(HARNESS["URL"], timeout=90) as src, archive.open("wb") as dst:
            shutil.copyfileobj(src, dst)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != HARNESS["SHA256"]:
        raise RuntimeError("Unexpected SDK archive")
    with zipfile.ZipFile(archive) as sdk:
        sdk.extractall(work)
    root = work / "linux-x64-release"
    binary = work / "audio_test"
    subprocess.run([
        "g++", "-std=c++17", "-O2", "-pthread", "-DRTC_DESKTOP_DEVICE",
        "-DEASYLINK_DESKTOP_AUDIO", "-I", HERE, "-I", HERE.parent,
        "-I", HERE.parents[1] / "camera", "-I", root / "include",
        HERE / "audio_test.cpp", HERE.parent / "RemoteOutput.cpp",
        "-L", root / "lib", f"-Wl,-rpath,{root / 'lib'}",
        "-lwebrtc", "-l:libpulse-simple.so.0", "-o", binary,
    ], check=True)
    return binary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path)
    args = parser.parse_args()
    if platform.system() != "Linux" or platform.machine() != "x86_64" or os.getuid() == 0:
        parser.error("Use a non-root Linux x86_64 account")
    with tempfile.TemporaryDirectory(prefix="easylink-synthetic-", dir="/tmp") as directory:
        work = Path(directory)
        HARNESS["test"](work, build(work, args.archive))
