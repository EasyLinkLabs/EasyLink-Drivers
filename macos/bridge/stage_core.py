"""Build the pinned macOS Core for a disposable lab client on the host architecture."""
import argparse
import io
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

PIN = "aeaa30842f97706dac5579115399207baf0f0a26"
LIBRARY = "libeasylink_core.dylib"


def stage(source, app):
    if sys.platform != "darwin":
        raise SystemExit("Requires macOS with Xcode and Rust.")
    if not (app / "packages/easylink_camera/macos/easylink_camera.podspec").is_file():
        raise ValueError("Use the isolated lab/app directory from prepare.py")
    target = app / "macos/native/release" / LIBRARY
    if target.exists():
        raise FileExistsError("Choose a fresh output directory")
    with tempfile.TemporaryDirectory() as path:
        archive = subprocess.check_output(["git", "-C", str(source), "archive", PIN])
        with tarfile.open(fileobj=io.BytesIO(archive), mode="r:") as tar:
            tar.extractall(path, filter="data")
        subprocess.run(["sh", "prepare.sh"], cwd=path, check=True)
        subprocess.run(["cargo", "build", "--lib", "--locked", "--release",
                        "--target-dir", "target"], cwd=path, check=True,
                       env=dict(os.environ, MACOSX_DEPLOYMENT_TARGET="11.0"))
        target.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(Path(path) / "target/release" / LIBRARY, target)
    print("Prepared", target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Existing EasyLink-Core Git checkout")
    parser.add_argument("app", type=Path, help="Generated lab/app path")
    args = parser.parse_args()
    stage(args.source.resolve(), args.app.resolve())
