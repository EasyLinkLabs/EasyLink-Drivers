"""Exercise the real controller only inside the disposable Windows CI VM."""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess
import sys
import time


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def test_session(controller, how):
    with ThreadPoolExecutor(max_workers=1) as pool:
        with subprocess.Popen([controller, "serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              text=True, encoding="ascii") as child:
            try:
                startup = pool.submit(child.stdout.readline).result(timeout=30).strip()
                if how == "stop" and re.fullmatch(
                        r"ERROR (?:UNSUPPORTED|ACCESS_DENIED) 0x[0-9A-F]{8}|"
                        r"ERROR (?:START|INITIALIZE) 0x800704(?:22|24)", startup):
                    # No privacy changes, service installation or workarounds.
                    require(child.wait(timeout=5) == 1, "Unexpected unsupported exit status")
                    print(f"::warning title=System camera NOT verified::{startup}")
                    return False
                require(startup == "READY", f"Controller did not start: {startup}")
                if how == "stop":
                    other = subprocess.run([controller, "serve"], input="stop\n", text=True,
                                           capture_output=True, timeout=10)
                    require(other.returncode == 1 and other.stdout == "ERROR BUSY 0x800700AA\n",
                            "Concurrent controller not rejected")
                if how == "kill":
                    child.kill()
                remaining, _ = child.communicate(input="stop\n" if how == "stop" else None, timeout=20)
                require((how == "kill" or child.returncode == 0) and not remaining,
                        f"Controller teardown failed: {remaining}")
                print(f"Passed controller {how} lifecycle")
                return True
            finally:
                if child.poll() is None:
                    child.kill()
                    child.wait(timeout=10)


def main():
    require(os.name == "nt" and os.environ.get("GITHUB_ACTIONS") == "true" and
            os.environ.get("RUNNER_ENVIRONMENT") == "github-hosted" and
            os.environ.get("GITHUB_REPOSITORY") == "EasyLinkLabs/EasyLink-Drivers" and
            os.environ.get("GITHUB_REF") == "refs/heads/main", "Hosted main-branch CI only")
    controller = Path(sys.argv[1]).resolve()
    reader = Path(sys.argv[2]).resolve()
    # Report the read-only capability probe separately from the real helper.
    subprocess.run([reader, "--support"], check=True, timeout=15)
    for how in ("stop", "eof", "kill"):
        if not test_session(controller, how):
            return 77
        # Give Frame Server a moment to observe the released handle.
        time.sleep(2)
    # The same session implementation must reopen the device after hard exit.
    subprocess.run([reader, "--system"], check=True, timeout=45)
    return 0


if __name__ == "__main__":
    sys.exit(main())
